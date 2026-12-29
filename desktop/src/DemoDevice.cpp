#include "DemoDevice.h"
#include <QDateTime>
#include <utility>
// Arduino makroları Qt başlıklarını bozmasın diye en sonda.
#include <Arduino.h>
#include <Protocol.h>

uint32_t fakeMillis;

struct DemoDevice::Firmware {
  Stream host, modem;
  Protocol protocol{host, modem};
};

namespace {
QByteArray ucs2(const QString &text) {
  QByteArray hex;
  for (QChar c : text) hex += QByteArray::number(c.unicode(), 16).rightJustified(4, '0').toUpper();
  return hex;
}
}

DemoDevice::DemoDevice(QObject *parent, int speed, const QByteArray &pin)
    : QIODevice(parent), firmware_(new Firmware), pin_(pin), speed_(speed) {
  fakeMillis = 0;
  firmware_->protocol.begin();
  connect(&timer_, &QTimer::timeout, this, &DemoDevice::tick);
  clock_.start();
  timer_.start(10);
  QIODevice::open(QIODevice::ReadWrite | QIODevice::Unbuffered);
}

DemoDevice::~DemoDevice() = default;

qint64 DemoDevice::readData(char *data, qint64 max) {
  const qint64 n = qMin(max, qint64(output_.size()));
  memcpy(data, output_.constData(), n);
  output_.remove(0, n);
  return n;
}

qint64 DemoDevice::writeData(const char *data, qint64 size) {
  firmware_->host.in.append(data, size);
  return size;
}

void DemoDevice::inject(const QByteArray &s) { firmware_->modem.in.append(s.constData(), s.size()); }

void DemoDevice::later(int ms, std::function<void()> action) {
  events_.append({fakeMillis + quint32(ms), std::move(action)});
}

void DemoDevice::tick() {
  // Hızlandırılmış testte de firmware'in zamanı küçük adımlarla aksın.
  for (qint64 left = qMin<qint64>(clock_.restart(), 200) * speed_; left > 0; left -= 10) {
    fakeMillis += 10;
    firmware_->protocol.poll();
    const std::string sent = std::exchange(firmware_->modem.out, {});
    for (char c : sent) modemInput(c);
    for (qsizetype i = 0; i < events_.size();) {
      if (events_[i].at <= fakeMillis) events_.takeAt(i).run();
      else i++;
    }
  }
  const std::string out = std::exchange(firmware_->host.out, {});
  if (out.empty()) return;
  output_.append(out.data(), out.size());
  emit readyRead();
}

void DemoDevice::modemInput(char c) {
  if (readingText_) {
    if (c == 0x1B) readingText_ = false;
    if (c != 0x1A) return;
    readingText_ = false;
    later(800, [this] { inject("\r\n+CMGS: " + QByteArray::number(++smsRef_) + "\r\n\r\nOK\r\n"); });
    later(3000, [this, to = QString::fromLatin1(smsNumber_)] { incomingSms(to, "Demo cevabı: mesajını aldım 👍"); });
  } else if (c == '\r') {
    modemCommand(std::exchange(command_, {}));
  } else if (uint8_t(c) >= 0x20) {
    command_ += c;
  }
}

void DemoDevice::callState(int stat) {
  inject("\r\n+CLCC: 1," + QByteArray(incoming_ ? "1" : "0") + ',' + QByteArray::number(stat) + ",0,0,\"" + number_ +
         "\",145,\"\"\r\n");
  inCall_ = stat != 6;
  if (!inCall_) call_++;
}

void DemoDevice::incomingCall(const QByteArray &number) {
  if (inCall_) return;
  incoming_ = true;
  number_ = number;
  inject("\r\nRING\r\n\r\n+CLIP: \"" + number + "\",145,\"\",0,\"\",0\r\n");
  callState(4);
}

void DemoDevice::incomingSms(const QString &number, const QString &text) {
  inject("\r\n+CMT: \"" + ucs2(number) + "\",\"\",\"" +
         QDateTime::currentDateTimeUtc().toString("yy/MM/dd,HH:mm:ss").toLatin1() + "+00\"\r\n" + ucs2(text) + "\r\n");
}

void DemoDevice::modemCommand(const QByteArray &cmd) {
  QByteArray reply;
  if (cmd == "AT+CPIN?") reply = pin_.isEmpty() ? "+CPIN: READY" : "+CPIN: SIM PIN";
  else if (cmd.startsWith("AT+CPIN=")) {
    if (cmd != "AT+CPIN=\"" + pin_ + '"') { inject("\r\n+CME ERROR: 16\r\n"); return; }
    pin_.clear();
  } else if (cmd.startsWith("AT+CSCS=")) charset_ = cmd.mid(9).chopped(1);
  else if (cmd == "AT+CSCS?") reply = "+CSCS: \"" + charset_ + '"';
  else if (cmd == "AT+CREG?") reply = "+CREG: 1,1";
  else if (cmd == "AT+CSQ") reply = "+CSQ: 21,0";
  else if (cmd == "AT+CBC") reply = "+CBC: 0,80,3987";
  else if (cmd == "AT+COPS?") reply = "+COPS: 0,0,\"" + ucs2("Demo GSM") + '"';
  else if (cmd.startsWith("AT+CMGS=")) {
    smsNumber_ = cmd.mid(9).chopped(1);
    if (charset_ == "UCS2") {
      QByteArray plain;
      for (qsizetype i = 0; i + 4 <= smsNumber_.size(); i += 4) plain += char(smsNumber_.mid(i, 4).toUShort(nullptr, 16));
      smsNumber_ = plain;
    }
    readingText_ = true;
    inject("\r\n> ");
    return;
  } else if (cmd.startsWith("ATD")) {
    number_ = cmd.mid(3).chopped(1);
    incoming_ = false;
    inject("\r\nOK\r\n");
    callState(2);
    // Bu arada kapatıldıysa zamanlanmış adımlar sonraki aramaya karışmasın.
    later(1500, [this, call = call_] { if (call == call_) callState(3); });
    later(4000, [this, call = call_] {
      if (call != call_) return;
      const bool busy = number_.endsWith('9');
      callState(busy ? 6 : 0);
      if (busy) inject("\r\nBUSY\r\n");
    });
    return;
  } else if (cmd == "ATA") {
    inject("\r\nOK\r\n");
    callState(0);
    return;
  } else if (cmd == "ATH") {
    if (inCall_) callState(6);
  }
  inject((reply.isEmpty() ? QByteArray() : "\r\n" + reply + "\r\n") + "\r\nOK\r\n");
}
