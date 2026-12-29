#include "History.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

static const char *const STATUS_NAMES[] = {"received", "sending", "sent", "failed", "unknown"};

static History::Status statusFrom(const QString &name) {
  for (int i = 0; i < 5; i++)
    // "sending" ile kapandıysa sonucu bilinmiyor.
    if (name == QLatin1String(STATUS_NAMES[i])) return i == History::Sending ? History::Unknown : History::Status(i);
  return History::Unknown;
}

void History::open(const QString &path) {
  messages_.clear();
  calls_.clear();
  error_.clear();
  path_ = path;
  QDir().mkpath(QFileInfo(path).path());

  // İki pencere aynı dosyayı yazarsa biri diğerinin mesajlarını siler.
  lock_ = std::make_unique<QLockFile>(path + ".lock");
  lock_->setStaleLockTime(0);
  const bool locked = lock_->tryLock(0);
  if (!locked) {
    error_ = lock_->error() == QLockFile::LockFailedError
               ? "Başka bir GSMBridge penceresi açık, bu pencerenin geçmişi kaydedilmeyecek"
               : "Geçmiş klasörüne yazılamıyor, bu oturum kaydedilmeyecek";
    path_.clear();
  }

  QFile file(path);
  if (!file.exists()) return;
  if (!file.open(QIODevice::ReadOnly)) {
    error_ = "Geçmiş okunamadı, bu oturum kaydedilmeyecek: " + file.errorString();
    path_.clear();
    return;
  }
  const bool valid = parse(file.readAll());
  file.close();
  if (valid || !locked) return;
  // Bozuk dosyanın üstüne yazma; elle kurtarılabilsin diye kenara al.
  const QString backup = path + ".bozuk-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
  if (QFile::rename(path, backup)) {
    error_ = "Geçmiş dosyası bozuktu, şuraya taşındı: " + backup;
  } else {
    error_ = "Geçmiş dosyası bozuk, bu oturum kaydedilmeyecek";
    path_.clear();
  }
}

bool History::parse(const QByteArray &json) {
  const QJsonDocument document = QJsonDocument::fromJson(json);
  if (!document.isObject()) return false;
  const QJsonObject root = document.object();
  for (const QJsonValue &value : root["messages"].toArray()) {
    const QJsonObject m = value.toObject();
    messages_.append({messages_.size() + 1, m["number"].toString(), m["text"].toString(),
                      QDateTime::fromString(m["time"].toString(), Qt::ISODate).toLocalTime(),
                      statusFrom(m["status"].toString())});
  }
  for (const QJsonValue &value : root["calls"].toArray()) {
    const QJsonObject c = value.toObject();
    calls_.append({c["number"].toString(), QDateTime::fromString(c["time"].toString(), Qt::ISODate).toLocalTime(),
                   c["outgoing"].toBool(), c["seconds"].toInt(-1), c["reason"].toString()});
  }
  return true;
}

void History::save() {
  if (path_.isEmpty()) return;
  const auto iso = [](const QDateTime &t) { return t.toOffsetFromUtc(t.offsetFromUtc()).toString(Qt::ISODate); };
  QJsonArray messages, calls;
  for (const Message &m : messages_)
    messages.append(QJsonObject{{"number", m.number}, {"text", m.text}, {"time", iso(m.time)},
                                {"status", QString(STATUS_NAMES[m.status])}});
  for (const Call &c : calls_)
    calls.append(QJsonObject{{"number", c.number}, {"time", iso(c.time)}, {"outgoing", c.outgoing},
                             {"seconds", c.seconds}, {"reason", c.reason}});
  const QByteArray json = QJsonDocument(QJsonObject{{"version", 1}, {"messages", messages}, {"calls", calls}}).toJson();
  // shortcut: her değişiklikte dosyanın tamamı yazılır; on binlerce mesajda yavaşlarsa ekleme tabanlı kayda geç.
  QSaveFile file(path_);  // yazma yarıda kalırsa eski dosya bozulmaz
  const bool ok = file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
                  file.write(json) == json.size() && file.commit();
  error_ = ok ? QString() : "Geçmiş kaydedilemedi: " + file.errorString();
}

qint64 History::addMessage(const QString &number, const QString &text, const QDateTime &time, Status status) {
  messages_.append({messages_.size() + 1, number, text, time, status});
  save();
  return messages_.size();
}

void History::setStatus(qint64 id, Status status) {
  if (id < 1 || id > messages_.size()) return;
  messages_[id - 1].status = status;
  save();
}

QList<History::Message> History::conversations() const {
  QList<Message> list;
  QSet<QString> seen;
  for (auto m = messages_.crbegin(); m != messages_.crend(); ++m) {
    if (seen.contains(m->number)) continue;
    seen.insert(m->number);
    list.append(*m);
  }
  return list;
}

QList<History::Message> History::messages(const QString &number, int limit) const {
  QList<Message> list;
  for (const Message &m : messages_)
    if (m.number == number) list.append(m);
  return list.size() > limit ? list.last(limit) : list;
}

void History::addCall(const Call &call) {
  calls_.append(call);
  save();
}

QList<History::Call> History::calls(int limit) const {
  QList<Call> list;
  for (auto c = calls_.crbegin(); c != calls_.crend() && list.size() < limit; ++c) list.append(*c);
  return list;
}
