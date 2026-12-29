#pragma once
#include <QElapsedTimer>
#include <QIODevice>
#include <QTimer>
#include <functional>
#include <memory>

// Donanımsız çalışma: gerçek firmware kodu (lib/GsmBridge) + taklit SIM800L.
// Seri port yerine BridgeClient'a verilir. Aynı anda tek örnek kullanılabilir.
// Sonu 9 ile biten numaralar meşguldür; her SMS'e otomatik cevap gelir.
class DemoDevice : public QIODevice {
  Q_OBJECT
public:
  explicit DemoDevice(QObject *parent = nullptr, int speed = 1, const QByteArray &pin = {});
  ~DemoDevice() override;

  void incomingCall(const QByteArray &number);
  void incomingSms(const QString &number, const QString &text);
  void inject(const QByteArray &modemOutput);

  bool isSequential() const override { return true; }
  qint64 bytesAvailable() const override { return output_.size() + QIODevice::bytesAvailable(); }

protected:
  qint64 readData(char *data, qint64 max) override;
  qint64 writeData(const char *data, qint64 size) override;

private:
  struct Firmware;
  void tick();
  void modemInput(char c);
  void modemCommand(const QByteArray &command);
  void callState(int stat);
  void later(int ms, std::function<void()> action);

  struct Event {
    quint32 at;
    std::function<void()> run;
  };
  std::unique_ptr<Firmware> firmware_;
  QByteArray output_, command_, pin_, charset_ = "IRA", number_, smsNumber_;
  QList<Event> events_;
  bool readingText_ = false, inCall_ = false, incoming_ = false;
  int speed_, smsRef_ = 0, call_ = 0;
  QTimer timer_;
  QElapsedTimer clock_;
};
