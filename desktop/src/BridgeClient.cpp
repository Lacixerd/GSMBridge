#include "BridgeClient.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSerialPort>
#include <utility>

namespace {
QJsonObject errorResponse(const QString &error) {
  return {{"type", "response"}, {"ok", false}, {"error", error}};
}

// PIN hiçbir ekranda veya terminal kaydında görünmesin.
QString masked(const QString &line) {
  static const QRegularExpression pin("^(pin\\s+|at\\s+at\\+cpin=).+$", QRegularExpression::CaseInsensitiveOption);
  return QString(line).replace(pin, "\\1****");
}
}

BridgeClient::~BridgeClient() {
  if (device_) device_->disconnect(this);
  delete device_;
}

bool BridgeClient::openSerial(const QString &port, QString *error) {
  auto *serial = new QSerialPort(port);
  serial->setBaudRate(QSerialPort::Baud9600);
  if (!serial->open(QIODevice::ReadWrite)) {
    *error = serial->errorString();
    delete serial;
    return false;
  }
  serial->setDataTerminalReady(true);
  connect(serial, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
    if (e == QSerialPort::ResourceError || e == QSerialPort::PermissionError)
      QTimer::singleShot(0, this, [this] { close("USB bağlantısı koptu"); });
  });
  open(serial);
  return true;
}

void BridgeClient::open(QIODevice *device) {
  close();
  device_ = device;
  buffer_.clear();
  ready_ = false;
  connect(device, &QIODevice::readyRead, this, &BridgeClient::readLines);

  commandTimer_.setSingleShot(true);
  bootTimer_.setSingleShot(true);
  commandTimer_.disconnect(this);
  bootTimer_.disconnect(this);
  connect(&commandTimer_, &QTimer::timeout, this, [this] { fail("no_response"); });
  // Port açılınca Uno resetlenir; "boot" gelmeden yazılan bayt bootloader'a gider.
  // Resetlenmeyen kartlar için bir süre sonra yine de başla.
  connect(&bootTimer_, &QTimer::timeout, this, &BridgeClient::setReady);
  bootTimer_.start(bootTimeoutMs);
  emit opened();
}

void BridgeClient::close(const QString &reason) {
  if (!device_) return;
  QIODevice *device = device_;
  device_ = nullptr;
  device->disconnect(this);
  device->close();
  device->deleteLater();
  ready_ = false;
  bootTimer_.stop();
  commandTimer_.stop();

  const Command sent = std::exchange(current_, {});
  const QList<Command> waiting = std::exchange(queue_, {});
  if (sent.id) emit finished(sent.id, errorResponse("disconnected"));
  for (const Command &c : waiting) emit finished(c.id, errorResponse("not_sent"));
  emit closed(reason);
}

int BridgeClient::send(const QString &line, bool urgent, bool quiet) {
  Command c{++lastId_, line.simplified().isEmpty() ? QString() : line.trimmed(), quiet};
  c.line.replace('\n', ' ').replace('\r', ' ');
  if (!device_ || c.line.isEmpty()) {
    QTimer::singleShot(0, this, [this, id = c.id] { emit finished(id, errorResponse("not_sent")); });
    return c.id;
  }
  if (urgent) queue_.prepend(c);
  else queue_.append(c);
  // Çağıran, id'yi kaydetmeden sonuç gelmesin diye gönderimi olay döngüsüne bırak.
  QTimer::singleShot(0, this, &BridgeClient::sendNext);
  return c.id;
}

void BridgeClient::sendNext() {
  if (!ready_ || !device_ || current_.id || queue_.isEmpty()) return;
  current_ = queue_.takeFirst();
  commandTimer_.start(commandTimeoutMs);
  device_->write(current_.line.toUtf8() + '\n');
  emit lineSent(masked(current_.line), current_.quiet);
}

void BridgeClient::setReady() {
  bootTimer_.stop();
  ready_ = true;
  sendNext();
}

void BridgeClient::readLines() {
  if (!device_) return;
  buffer_ += device_->readAll();
  qsizetype end;
  while (device_ && (end = buffer_.indexOf('\n')) >= 0) {
    const QByteArray line = buffer_.left(end).trimmed();
    buffer_.remove(0, end + 1);
    if (!line.isEmpty()) handleLine(line);
  }
  if (buffer_.size() > 65536) buffer_.clear();  // yanlış cihaz/hız: satır sonu hiç gelmiyor
}

void BridgeClient::handleLine(const QByteArray &line) {
  const QJsonObject json = QJsonDocument::fromJson(line).object();
  const QString type = json["type"].toString();
  const QString text = QString::fromUtf8(line);

  if (type == "response") {
    const QString cmd = json["cmd"].toString();
    const bool mine = current_.id && (cmd.isEmpty() || cmd == current_.line.section(' ', 0, 0).toLower());
    emit lineReceived(text, mine && current_.quiet);
    if (mine) complete(json);
    return;
  }
  emit lineReceived(text, false);
  if (type != "event") return;
  if (json["event"] == QLatin1String("boot") && current_.id) fail("device_reset");
  emit deviceEvent(json);
  if (!ready_ && device_) setReady();
}

void BridgeClient::complete(const QJsonObject &response) {
  commandTimer_.stop();
  const Command done = std::exchange(current_, {});
  emit finished(done.id, response);
  sendNext();
}

void BridgeClient::fail(const QString &error) {
  if (current_.id) complete(errorResponse(error));
}
