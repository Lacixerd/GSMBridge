#pragma once
#include <QDateTime>
#include <QList>
#include <QLockFile>
#include <QString>
#include <memory>

// Mesaj ve arama geçmişi, tek bir JSON dosyasında. Modül SMS'leri saklamadığı için tek kopya burasıdır.
class History {
public:
  enum Status { Received, Sending, Sent, Failed, Unknown };
  struct Message {
    qint64 id;
    QString number, text;
    QDateTime time;
    Status status;
  };
  struct Call {
    QString number;
    QDateTime time;
    bool outgoing;
    int seconds;     // -1: cevaplanmadı
    QString reason;  // protokoldeki "reason"
  };

  // Sorun olsa da geçmiş bellekte çalışmaya devam eder; error() boş değilse kullanıcıya gösterilmeli.
  void open(const QString &path);
  QString error() const { return error_; }

  qint64 addMessage(const QString &number, const QString &text, const QDateTime &time, Status status);
  void setStatus(qint64 id, Status status);
  QList<Message> conversations() const;  // her numaranın son mesajı, yeniden eskiye
  QList<Message> messages(const QString &number, int limit = 200) const;  // eskiden yeniye
  void addCall(const Call &call);
  QList<Call> calls(int limit = 200) const;  // yeniden eskiye

private:
  bool parse(const QByteArray &json);
  void save();

  QList<Message> messages_;  // id = sıra + 1
  QList<Call> calls_;
  QString path_;  // boş: diske yazılmaz
  QString error_;
  std::unique_ptr<QLockFile> lock_;
};
