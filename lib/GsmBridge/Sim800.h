#pragma once
#include <Arduino.h>

// SIM800L sürücüsü. Hiçbir yerde beklemez (delay yok): poll() her loop'ta çağrılır,
// sonuçlar ModemListener üzerinden bildirilir. Arayüzden/protokolden habersizdir.

enum class ModemState : uint8_t { Offline, Starting, SimPin, SimPuk, SimError, Ready };
enum class CallState : uint8_t { Idle, Dialing, Ringing, Active, Held, Incoming };
enum class EndReason : uint8_t { Normal, Busy, NoAnswer, NoDialtone };
enum class Op : uint8_t { None, Probe, Init, Heartbeat, Status, Sms, Dial, Answer, Hangup, Pin, Raw };
enum class Error : uint8_t {
  None, NotReady, Timeout, Modem, Cme, Cms, CallFailed,
  CallInProgress, NoIncomingCall, BadNumber, BadPin, TextEmpty, TextTooLong
};

struct ModemInfo {
  int16_t csq = -1;       // 0-31, 99/-1: bilinmiyor
  int16_t network = -1;   // +CREG durumu, -1: bilinmiyor
  uint16_t millivolts = 0;
  char oper[24] = "";
};

class ModemListener {
public:
  virtual void onModemState(ModemState state) = 0;
  virtual void onModemRestart() = 0;  // modül kendi kendine resetlendi
  virtual void onPowerWarning(const char *message) = 0;
  virtual void onNetwork(int16_t creg) = 0;
  virtual void onCall(CallState state, const char *number, EndReason reason) = 0;
  // Gelen SMS RAM'de tutulmaz, karakter karakter aktarılır.
  virtual void onSmsBegin(const char *from, const char *time) = 0;
  virtual void onSmsChar(uint32_t codepoint) = 0;
  virtual void onSmsEnd(bool complete) = 0;
  virtual void onRawLine(const char *line) = 0;
  virtual void onDone(Op op, Error error, int16_t detail) = 0;
};

class Sim800 {
public:
  Sim800(Stream &io, ModemListener &listener) : io_(io), listener_(listener) {}

  void poll();

  // Error::None dönerse işlem başladı; sonuç onDone ile gelir.
  Error status();
  Error sendSms(const char *number, const char *text);  // işaretçiler onDone'a kadar geçerli kalmalı
  Error dial(const char *number);
  Error answer();
  Error hangup();
  Error enterPin(const char *pin);
  Error raw(const char *command);

  bool receivingSms() const { return inBody_; }
  bool userBusy() const { return op_ >= Op::Status; }
  // Modem açıkken kısa süren iç işlemler (init/heartbeat) bitmeden komut verilmez.
  bool internalBusy() const { return state_ != ModemState::Offline && op_ != Op::None && op_ < Op::Status; }
  ModemState state() const { return state_; }
  CallState call() const { return call_; }
  const ModemInfo &info() const { return info_; }

private:
  void begin(Op op) { op_ = op; step_ = 0; }
  void sent(uint32_t timeoutMs);
  void sendStep();
  void finish(Error error, int16_t detail = 0);
  void finalResult(Error error, int16_t detail = 0);
  void background();
  void setState(ModemState state);
  void setNetwork(int16_t creg);
  void setCall(CallState state, const char *number);
  void endCall(EndReason reason);
  void handleChar(char c);
  void handleLine(char *line);
  void handleCallList(const char *line);
  void handleBodyChar(char c);
  void bodyUnit(uint16_t unit);
  void endBody(bool complete);
  void writeSmsText();
  void writeHex4(uint16_t unit);

  Stream &io_;
  ModemListener &listener_;
  ModemInfo info_;

  ModemState state_ = ModemState::Offline;
  ModemState simState_ = ModemState::SimError;
  Op op_ = Op::None;
  uint8_t step_ = 0;
  uint32_t sentAt_ = 0, timeout_ = 0, idleSince_ = 0;
  uint8_t missed_ = 0;
  bool charsetOk_ = false;

  char line_[160];
  uint8_t len_ = 0;

  const char *number_ = nullptr;
  const char *text_ = nullptr;
  bool unicode_ = false;
  int16_t smsRef_ = 0;
  Error smsError_ = Error::None;
  int16_t smsDetail_ = 0;

  bool inBody_ = false, bodyHex_ = false;
  uint8_t hexCount_ = 0;
  uint16_t hexValue_ = 0, highSurrogate_ = 0;
  uint32_t bodyAt_ = 0;

  CallState call_ = CallState::Idle;
  char callNumber_[24] = "";
  uint8_t callIndex_ = 0;
  bool callEnding_ = false;
  uint32_t callEndAt_ = 0;
};
