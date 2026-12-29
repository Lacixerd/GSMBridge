#pragma once
#include <QIODevice>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

// Arduino ile konuşan katman. Komutları sıraya koyar (cihaz aynı anda tek komut kabul eder),
// gelen JSON satırlarını sinyale çevirir. Arayüz, uygulama içi terminal ve kabuk aynı nesneyi kullanır.
class BridgeClient : public QObject {
  Q_OBJECT
public:
  using QObject::QObject;
  ~BridgeClient() override;

  bool openSerial(const QString &port, QString *error);
  void open(QIODevice *device);  // açık cihazı devralır
  void close(const QString &reason = {});
  bool isOpen() const { return device_ != nullptr; }
  bool isIdle() const { return ready_ && !current_.id && queue_.isEmpty(); }

  // Sonuç finished(id, ...) ile gelir. urgent: sıranın önüne geçer (aç/kapat).
  int send(const QString &line, bool urgent = false, bool quiet = false);

  int commandTimeoutMs = 100000;  // firmware'in en uzun işlemi (SMS) ~85 sn
  int bootTimeoutMs = 4000;

signals:
  void opened();
  void closed(const QString &reason);
  void lineSent(const QString &line, bool quiet);
  void lineReceived(const QString &line, bool quiet);
  void deviceEvent(const QJsonObject &event);
  // response["error"] cihaz hatalarına ek olarak şunlar olabilir:
  // no_response, device_reset, disconnected (gönderilmişti, sonucu bilinmiyor), not_sent
  void finished(int id, const QJsonObject &response);

private:
  struct Command {
    int id = 0;
    QString line;
    bool quiet = false;
  };
  void readLines();
  void handleLine(const QByteArray &line);
  void setReady();
  void sendNext();
  void complete(const QJsonObject &response);
  void fail(const QString &error);

  QPointer<QIODevice> device_;
  QByteArray buffer_;
  QList<Command> queue_;
  Command current_;
  int lastId_ = 0;
  bool ready_ = false;
  QTimer commandTimer_, bootTimer_;
};
