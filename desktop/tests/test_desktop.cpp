// Arayüzü gerçek firmware kodu + taklit modemle uçtan uca dener.
#include "BridgeClient.h"
#include "DemoDevice.h"
#include "History.h"
#include "MainWindow.h"
#include "Sms.h"
#include <QtTest>
#include <QtWidgets>

// Elle beslenen cihaz: cevapların zamanını ve parçalanmasını test belirler.
class FakePort : public QIODevice {
public:
  FakePort() { open(ReadWrite | Unbuffered); }
  QByteArray in, written;
  void feed(const QByteArray &d) { in += d; emit readyRead(); }
  bool isSequential() const override { return true; }
  qint64 bytesAvailable() const override { return in.size(); }
  qint64 readData(char *d, qint64 max) override {
    const qint64 n = qMin(max, qint64(in.size()));
    memcpy(d, in.constData(), n);
    in.remove(0, n);
    return n;
  }
  qint64 writeData(const char *d, qint64 n) override { written.append(d, n); return n; }
};

static const QByteArray BOOT = "{\"type\":\"event\",\"event\":\"boot\",\"protocol\":1}\r\n";

class DesktopTest : public QObject {
  Q_OBJECT
  static QJsonObject last(const QSignalSpy &spy) { return spy.last().at(1).toJsonObject(); }
  template <class T> static T *find(MainWindow &w, const char *name) {
    T *found = w.findChild<T *>(name);
    if (!found) qFatal("bulunamadi: %s", name);
    return found;
  }
  static void shot(QWidget &w, const char *name) {
    const QString dir = qEnvironmentVariable("SHOT_DIR");
    if (!dir.isEmpty()) { QTest::qWait(60); w.grab().save(dir + '/' + name + ".png"); }
  }
  static QString lastMessage(MainWindow &w) {
    auto *list = find<QListWidget>(w, "conversations");
    return list->count() ? list->item(0)->text() : QString();
  }

private slots:
  void waitsForBootAndSendsOneAtATime() {
    BridgeClient c;
    auto *port = new FakePort;
    c.open(port);
    QSignalSpy done(&c, &BridgeClient::finished);
    c.send("status");
    c.send("help");
    const int urgent = c.send("hangup", true);
    QTest::qWait(20);
    QCOMPARE(port->written, QByteArray());
    port->feed("\x00\xff bozuk\r\n" + BOOT.left(20));
    port->feed(BOOT.mid(20));
    QCOMPARE(port->written, QByteArray("hangup\n"));
    port->feed("{\"type\":\"response\",\"cmd\":\"sms\",\"ok\":true}\r\n");  // başkasının geç cevabı
    QCOMPARE(done.count(), 0);
    port->feed("{\"type\":\"response\",\"cmd\":\"hangup\",\"ok\":true}\r\n");
    QCOMPARE(done.first().at(0).toInt(), urgent);
    QCOMPARE(port->written, QByteArray("hangup\nstatus\n"));
  }
  void timeoutResetAndDisconnect() {
    BridgeClient c;
    c.commandTimeoutMs = 50;
    auto *port = new FakePort;
    c.open(port);
    QSignalSpy done(&c, &BridgeClient::finished);
    port->feed(BOOT);
    c.send("status");
    QTRY_COMPARE(done.count(), 1);
    QCOMPARE(last(done)["error"].toString(), QString("no_response"));
    c.commandTimeoutMs = 60000;
    c.send("status");
    QTRY_VERIFY(port->written.endsWith("status\nstatus\n"));
    port->feed(BOOT);
    QCOMPARE(last(done)["error"].toString(), QString("device_reset"));
    c.send("status");
    c.send("help");
    QTest::qWait(10);
    c.close();
    QCOMPARE(done.at(2).at(1).toJsonObject()["error"].toString(), QString("disconnected"));
    QCOMPARE(done.at(3).at(1).toJsonObject()["error"].toString(), QString("not_sent"));
  }
  void hidesPin() {
    BridgeClient c;
    auto *port = new FakePort;
    c.open(port);
    port->feed(BOOT);
    QSignalSpy sent(&c, &BridgeClient::lineSent);
    c.send("PIN 1234");
    QTRY_COMPARE(sent.count(), 1);
    QCOMPARE(sent.first().first().toString(), QString("PIN ****"));
    QCOMPARE(port->written, QByteArray("PIN 1234\n"));
  }
  void numbers() {
    for (const char *n : {"0555 123 45 67", "555-123-4567", "0090 555 1234567", "+90 (555) 1234567"})
      QCOMPARE(Sms::normalizeNumber(n), QString("+905551234567"));
    QCOMPARE(Sms::normalizeNumber("TURKCELL"), QString("TURKCELL"));
    QVERIFY(!Sms::isValidNumber("TURKCELL"));
  }
  void limitsMatchFirmware() {
    BridgeClient c;
    c.open(new DemoDevice(nullptr, 100));
    QSignalSpy done(&c, &BridgeClient::finished), events(&c, &BridgeClient::deviceEvent);
    QTRY_VERIFY(!events.isEmpty() && events.last().first().toJsonObject()["state"] == QLatin1String("ready"));
    const QStringList texts{QString(160, 'a'), QString(161, 'a'), QString(70, QChar(u'ş')), QString(71, QChar(u'ş')),
                            QString::fromUtf8("👍").repeated(35), QString::fromUtf8("👍").repeated(36),
                            QString(70, '\n') + "x", QString(35, '\\') + "\n", QString(71, '~'), QString(71, '@')};
    for (const QString &text : texts) {
      const Sms::Size size = Sms::measure(text);
      const int before = done.count();
      c.send(Sms::command("+905551234567", text));
      QTRY_COMPARE(done.count(), before + 1);
      QCOMPARE(last(done)["ok"].toBool(), size.used <= size.limit);
    }
  }
  void historyPersists() {
    QTemporaryDir dir;
    const QString path = dir.filePath("h.json");
    {
      History h;
      h.open(path);
      QVERIFY(h.error().isEmpty() && h.conversations().isEmpty());
      h.addMessage("+90555", "yarım \"ğ\"\n👍", QDateTime::currentDateTime(), History::Sending);
      h.addMessage("", "", QDateTime::currentDateTime(), History::Received);
      h.addCall({"+90555", QDateTime::currentDateTime(), true, 12, "normal"});
      History second;
      second.open(path);
      QVERIFY(second.error().contains("Başka"));
      second.addMessage("+1", "yazılmamalı", QDateTime::currentDateTime(), History::Received);
    }
    History h;
    h.open(path);
    QCOMPARE(h.error(), QString());
    QCOMPARE(h.conversations().size(), 2);
    QCOMPARE(h.messages("+90555").first().status, History::Unknown);
    QCOMPARE(h.messages("+90555").first().text, QString("yarım \"ğ\"\n👍"));
    QVERIFY(qAbs(h.messages("+90555").first().time.secsTo(QDateTime::currentDateTime())) < 5);
    QCOMPARE(h.calls().first().seconds, 12);
  }
  void historyEmptiedAndBroken() {
    QTemporaryDir dir;
    const QString path = dir.filePath("h.json");
    const auto write = [&](const QByteArray &d) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(d) == d.size(); };
    QVERIFY(write("{}"));
    {
      History h;
      h.open(path);
      QVERIFY(h.error().isEmpty() && h.conversations().isEmpty());
    }
    QVERIFY(write("{\"messages\": [ bozuk"));
    History h;
    h.open(path);
    QVERIFY(h.error().contains("bozuk"));
    h.addMessage("+90555", "yeni", QDateTime::currentDateTime(), History::Received);
    QCOMPARE(h.error(), QString());
    const QStringList kept = QDir(dir.path()).entryList({"*.bozuk-*"});
    QCOMPARE(kept.size(), 1);
    QFile old(dir.filePath(kept.first()));
    QVERIFY(old.open(QIODevice::ReadOnly) && old.readAll().contains("[ bozuk"));
  }
  void windowSmsAndCalls() {
    QTemporaryDir dir;
    MainWindow w(dir.filePath("h.json"));
    w.show();
    auto *demo = new DemoDevice(nullptr, 20);
    w.startDemo(demo);
    auto *send = find<QPushButton>(w, "send");
    QVERIFY(!send->isEnabled());
    QTRY_COMPARE(find<QLabel>(w, "networkChip")->text(), QString("Demo GSM"));

    find<QLineEdit>(w, "recipient")->setFocus();
    QTest::keyClicks(find<QLineEdit>(w, "recipient"), "0555 123 45 67");
    auto *composer = find<QPlainTextEdit>(w, "composer");
    composer->setPlainText("Merhaba, akşam görüşelim mi?\nŞu adreste: ğüşiöç");
    QVERIFY(send->isEnabled());
    QTest::keyClick(composer, Qt::Key_Return);
    QVERIFY(composer->toPlainText().isEmpty());
    QTRY_VERIFY(lastMessage(w).contains("Demo cevabı"));
    QTest::qWait(50);
    int bubbles = 0;
    for (auto *l : w.findChildren<QLabel *>()) {
      if (!l->property("bubble").isValid()) continue;
      bubbles++;
      QVERIFY2(l->height() >= l->heightForWidth(l->width()), qPrintable(l->text()));  // metin kesilmesin
    }
    QCOMPARE(bubbles, 2);
    demo->incomingSms("+905550001122", "<b>HTML</b> yorumlanmamalı");
    QTRY_VERIFY(lastMessage(w).contains("(1 yeni)"));
    QVERIFY(lastMessage(w).contains("<b>HTML</b>"));
    shot(w, "1-mesajlar");
    composer->setPlainText(QString(71, QChar(u'ş')));
    QVERIFY(!send->isEnabled());

    const auto openPage = [&w](const QString &name) {
      for (auto *b : w.findChildren<QPushButton *>()) if (b->text() == name) b->click();
    };
    openPage("Telefon");
    auto *dial = find<QLineEdit>(w, "dial");
    auto *calls = find<QListWidget>(w, "calls");
    const int old = calls->count();
    dial->setText("05551234569");  // 9: meşgul
    find<QPushButton>(w, "dialButton")->click();
    QTRY_COMPARE(calls->count(), old + 1);
    QVERIFY(calls->item(0)->text().contains("meşgul"));

    dial->setText("05551234567");
    find<QPushButton>(w, "dialButton")->click();
    auto *hangup = find<QPushButton>(w, "hangup");
    auto *title = hangup->parentWidget()->findChild<QLabel *>("title");
    QTRY_VERIFY(hangup->isVisible() && title->text().startsWith("Görüşme: +905551234567"));
    shot(w, "2-telefon");
    hangup->click();
    QTRY_COMPARE(calls->count(), old + 2);
    QVERIFY(!hangup->isVisible());

    demo->incomingCall("+905550001122");
    auto *answer = find<QPushButton>(w, "answer");
    QTRY_VERIFY(answer->isVisible());
    shot(w, "3-gelen");
    answer->click();
    QTRY_VERIFY(title->text().startsWith("Görüşme"));
    QVERIFY(!answer->isVisible());

    // Terminal sekmesi aynı bağlantıyı kullanır.
    openPage("Terminal");
    auto *command = find<QLineEdit>(w, "command");
    for (const char *line : {"hangup", "status", "olmayan"}) {
      command->setText(line);
      QTest::keyClick(command, Qt::Key_Return);
    }
    QTRY_COMPARE(calls->count(), old + 3);
    QTRY_VERIFY(find<QPlainTextEdit>(w, "log")->toPlainText().contains("unknown_command"));
    shot(w, "4-terminal");
    QFile saved(dir.filePath("h.json"));  // demoda yapılanlar da dosyaya yazılır
    QVERIFY(saved.open(QIODevice::ReadOnly) && saved.readAll().contains("Demo cevabı"));
    find<QPushButton>(w, "connect")->click();
    QCOMPARE(find<QLabel>(w, "modemChip")->text(), QString("Bağlı değil"));
  }
  void windowPinAndDenied() {
    QTemporaryDir dir;
    MainWindow w(dir.filePath("h.json"));
    w.show();
    auto *demo = new DemoDevice(nullptr, 20, "4321");
    w.startDemo(demo);
    auto *pin = find<QLineEdit>(w, "pin");
    auto *chip = find<QLabel>(w, "modemChip");
    QTRY_VERIFY(pin->isVisible());
    shot(w, "5-pin");
    pin->setText("1111");
    QTest::keyClick(pin, Qt::Key_Return);
    QTRY_VERIFY(find<QLabel>(w, "message")->text().contains("CME 16"));
    QVERIFY(pin->isVisible() && pin->isEnabled() && pin->text().isEmpty());
    pin->setText("4321");
    QTest::keyClick(pin, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(chip->text(), QString("Modül hazır"), 8000);
    QVERIFY(!pin->isVisible());
    demo->inject("\r\n+CREG: 3\r\n\r\n+CREG: 0\r\n");
    QTRY_VERIFY(find<QLabel>(w, "noticeText")->text().contains("reddetti"));
    shot(w, "6-red");
    QVERIFY(!find<QPlainTextEdit>(w, "log")->toPlainText().contains("4321"));
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QApplication::setStyle("Fusion");
  DesktopTest test;
  return QTest::qExec(&test, argc, argv);
}
#include "test_desktop.moc"
