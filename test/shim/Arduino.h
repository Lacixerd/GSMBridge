#pragma once
// Yalnızca native testler için: kütüphanenin kullandığı kadar Arduino API'si.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <string>
#define PSTR(s) (s)
#define PGM_P const char *
#define strncmp_P strncmp
#define strcmp_P strcmp
#define strlen_P strlen
#define strcasecmp_P strcasecmp
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(s))

extern uint32_t fakeMillis;
inline uint32_t millis() { return fakeMillis; }

class Stream {
public:
  std::string in, out;
  int available() { return (int)in.size(); }
  int read() { int c = (uint8_t)in[0]; in.erase(0, 1); return c; }
  size_t write(uint8_t c) { out += (char)c; return 1; }
  void print(const char *s) { out += s; }
  void print(const __FlashStringHelper *s) { out += reinterpret_cast<const char *>(s); }
  void print(char c) { out += c; }
  void print(long v) { out += std::to_string(v); }
};
