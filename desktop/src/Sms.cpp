#include "Sms.h"
#include <QRegularExpression>

Sms::Size Sms::measure(const QString &text) {
  bool unicode = false;
  for (QChar c : text)
    if (c.unicode() >= 0x7F || QStringLiteral("`^{}[]~\\|").contains(c)) unicode = true;
  return {int(text.size()), unicode ? 70 : 160};
}

QString Sms::command(const QString &number, const QString &text) {
  QString escaped = text;
  escaped.remove('\r').replace('\\', "\\\\").replace('\n', "\\n").replace('\t', ' ');
  return "sms " + number + ' ' + escaped;
}

QString Sms::normalizeNumber(const QString &input) {
  static const QRegularExpression separators("[\\s()\\-./]");
  static const QRegularExpression mobile("^0?(5\\d{9})$");
  QString n = input;
  n.remove(separators);
  if (n.startsWith("00")) n = '+' + n.mid(2);
  const auto m = mobile.match(n);
  return m.hasMatch() ? "+90" + m.captured(1) : n;
}

bool Sms::isValidNumber(const QString &number) {
  static const QRegularExpression valid("^\\+?[0-9]{3,15}$");
  return valid.match(number).hasMatch();
}
