#pragma once
#include "Sim800.h"

// Bilgisayar tarafı: satır satır komut alır, satır başına bir JSON nesnesi yazar.
// Terminal, web arayüzü ve Qt aynı protokolü kullanır (bkz. README.md).
class Protocol final : public ModemListener {
public:
  Protocol(Stream &host, Stream &modem) : host_(host), modem_(modem, *this) {}

  void begin();
  void poll();

  void onModemState(ModemState state) override;
  void onModemRestart() override;
  void onPowerWarning(const char *message) override;
  void onNetwork(int16_t creg) override;
  void onCall(CallState state, const char *number, EndReason reason) override;
  void onSmsBegin(const char *from, const char *time) override;
  void onSmsChar(uint32_t codepoint) override;
  void onSmsEnd(bool complete) override;
  void onRawLine(const char *line) override;
  void onDone(Op op, Error error, int16_t detail) override;

private:
  void readHost();
  void execute();
  void event(const __FlashStringHelper *name);
  void response(const __FlashStringHelper *command, bool ok);
  void fail(const __FlashStringHelper *command, const __FlashStringHelper *error);
  void key(const __FlashStringHelper *name);
  void field(const __FlashStringHelper *name, const __FlashStringHelper *value);
  void field(const __FlashStringHelper *name, const char *value);
  void field(const __FlashStringHelper *name, int32_t value);
  void jsonChar(char c);
  void timeField(const char *time);
  void end() { host_.print(F("}\r\n")); }

  Stream &host_;
  Sim800 modem_;
  char line_[256];
  uint8_t len_ = 0;
  bool ready_ = false;     // line_ içinde çalıştırılmayı bekleyen komut var
  bool overflow_ = false;
  bool discard_ = false;   // işlem sürerken gelen satır: yok say, "busy" dön
};
