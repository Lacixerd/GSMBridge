#pragma once
#include <QString>

// Tek parça SMS kuralları; firmware'deki Sim800::sendSms ile aynı olmalı (testte karşılaştırılıyor).
namespace Sms {
struct Size {
  int used;
  int limit;  // 160, ya da Türkçe karakter/emoji varsa 70
};
Size measure(const QString &text);

QString command(const QString &number, const QString &text);

// Boşluk ve ayraçları atar, "0555..." biçimini "+90555..." yapar: gelen ve giden
// mesajlar aynı sohbette toplansın.
QString normalizeNumber(const QString &input);
bool isValidNumber(const QString &number);
}
