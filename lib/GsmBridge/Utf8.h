#pragma once
#include <stdint.h>

// Sıradaki karakterin Unicode kodunu döndürür, p'yi ilerletir. Bozuk bayt -> U+FFFD.
inline uint32_t utf8Next(const char *&p) {
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) return c;
  uint8_t extra = (c >= 0xF0 && c < 0xF5) ? 3 : (c >= 0xE0 && c < 0xF0) ? 2 : (c >= 0xC2 && c < 0xE0) ? 1 : 0;
  if (!extra) return 0xFFFD;
  uint32_t cp = c & (0x3F >> extra);
  while (extra--) {
    if (((uint8_t)*p & 0xC0) != 0x80) return 0xFFFD;
    cp = (cp << 6) | ((uint8_t)*p++ & 0x3F);
  }
  return cp;
}
