#include "Sim800.h"
#include "Utf8.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace {

const uint8_t INIT_CPIN = 2, INIT_CLCC = 8, INIT_COUNT = 10;
const uint8_t STATUS_COUNT = 4;
enum SmsStep : uint8_t { SMS_CHARSET, SMS_PARAMS, SMS_NUMBER, SMS_TEXT, SMS_RESTORE };

const __FlashStringHelper *initCommand(uint8_t step) {
  switch (step) {
    case 0: return F("ATE0");
    case 1: return F("AT+CMEE=1");
    case INIT_CPIN: return F("AT+CPIN?");
    case 3: return F("AT+CMGF=1");
    case 4: return F("AT+CSCS=\"UCS2\"");         // gelen SMS her zaman hex -> Türkçe karakterler bozulmaz
    case 5: return F("AT+CNMI=2,2,0,0,0");        // gelen SMS doğrudan seri porta
    case 6: return F("AT+CLIP=1");
    case 7: return F("AT+CREG=1");
    case INIT_CLCC: return F("AT+CLCC=1");        // arama durumu bildirimi; eski firmware'de olmayabilir
    default: return F("AT+CREG?");
  }
}

const __FlashStringHelper *statusCommand(uint8_t step) {
  switch (step) {
    case 0: return F("AT+CSQ");
    case 1: return F("AT+CREG?");
    case 2: return F("AT+CBC");
    default: return F("AT+COPS?");
  }
}

int8_t hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// "002B0039..." gibi UCS2-hex mi? Numara ve operatör adlarında her grup 00 ile başlar.
bool isUcs2(const char *s, size_t n) {
  if (n < 4 || n % 4) return false;
  for (size_t i = 0; i < n; i++)
    if (hexDigit(s[i]) < 0 || (i % 4 < 2 && s[i] != '0')) return false;
  return true;
}

// Satırdaki index'inci tırnaklı alanı kopyalar (gerekirse UCS2 çözerek). UCS2 ise true döner.
bool quoted(const char *line, uint8_t index, char *out, size_t size) {
  out[0] = 0;
  const char *start, *end;
  for (;; index--) {
    start = strchr(line, '"');
    if (!start) return false;
    end = strchr(++start, '"');
    if (!end) return false;
    if (!index) break;
    line = end + 1;
  }
  size_t n = end - start, o = 0;
  bool ucs2 = isUcs2(start, n);
  for (size_t i = 0; i < n && o + 1 < size; i += ucs2 ? 4 : 1) {
    char c = ucs2 ? (char)(hexDigit(start[i + 2]) << 4 | hexDigit(start[i + 3])) : start[i];
    out[o++] = (c >= 0x20 && c < 0x7F) ? c : '?';
  }
  out[o] = 0;
  return ucs2;
}

int16_t intAfter(const char *line, char separator, uint8_t count) {
  while (count--) {
    line = strchr(line, separator);
    if (!line) return -1;
    line++;
  }
  return atoi(line);
}

bool startsWith(const char *line, const __FlashStringHelper *prefix) {
  PGM_P p = reinterpret_cast<PGM_P>(prefix);
  return strncmp_P(line, p, strlen_P(p)) == 0;
}

bool equals(const char *line, const __FlashStringHelper *other) {
  return strcmp_P(line, reinterpret_cast<PGM_P>(other)) == 0;
}

bool digitsOnly(const char *s, uint8_t min, uint8_t max) {
  uint8_t n = 0;
  for (; *s; s++)
    if (*s < '0' || *s > '9' || ++n > max) return false;
  return n >= min;
}

bool validNumber(const char *s) { return digitsOnly(*s == '+' ? s + 1 : s, 3, 15); }

// SMS tek parçada 160 temel karakter ya da (Türkçe/emoji varsa) 70 UCS2 birimi alır.
bool needsUnicode(uint32_t cp) {
  return cp >= 0x7F || (cp < 0x80 && cp != 0 && strchr("`^{}[]~\\|", (char)cp));
}

}  // namespace

// ---------------------------------------------------------------- komutlar

Error Sim800::status() {
  int16_t network = info_.network;
  info_ = ModemInfo();
  info_.network = network;
  begin(Op::Status);
  if (state_ == ModemState::Offline) finish(Error::None);
  else sendStep();
  return Error::None;
}

Error Sim800::sendSms(const char *number, const char *text) {
  if (state_ != ModemState::Ready) return Error::NotReady;
  if (!validNumber(number)) return Error::BadNumber;
  if (!*text) return Error::TextEmpty;
  uint16_t units = 0;
  unicode_ = false;
  for (const char *p = text; *p;) {
    uint32_t cp = utf8Next(p);
    if (needsUnicode(cp)) unicode_ = true;
    units += cp > 0xFFFF ? 2 : 1;
  }
  if (units > (unicode_ ? 70 : 160)) return Error::TextTooLong;
  number_ = number;
  text_ = text;
  smsError_ = Error::None;
  smsDetail_ = 0;
  smsRef_ = 0;
  begin(Op::Sms);
  sendStep();
  return Error::None;
}

Error Sim800::dial(const char *number) {
  if (state_ != ModemState::Ready) return Error::NotReady;
  if (call_ != CallState::Idle) return Error::CallInProgress;
  if (!validNumber(number)) return Error::BadNumber;
  number_ = number;
  begin(Op::Dial);
  io_.print(F("ATD"));
  io_.print(number);
  io_.print(F(";\r"));
  sent(20000);
  return Error::None;
}

Error Sim800::answer() {
  if (state_ != ModemState::Ready) return Error::NotReady;
  if (call_ != CallState::Incoming) return Error::NoIncomingCall;
  begin(Op::Answer);
  io_.print(F("ATA\r"));
  sent(20000);
  return Error::None;
}

Error Sim800::hangup() {
  if (state_ != ModemState::Ready) return Error::NotReady;
  begin(Op::Hangup);
  io_.print(F("ATH\r"));
  sent(20000);
  return Error::None;
}

Error Sim800::enterPin(const char *pin) {
  // Yalnızca SIM gerçekten PIN isterken gönder: 3 yanlış deneme kartı kilitler.
  if (state_ != ModemState::SimPin) return Error::NotReady;
  if (!digitsOnly(pin, 4, 8)) return Error::BadPin;
  begin(Op::Pin);
  io_.print(F("AT+CPIN=\""));
  io_.print(pin);
  io_.print(F("\"\r"));
  sent(10000);
  return Error::None;
}

Error Sim800::raw(const char *command) {
  if (state_ == ModemState::Offline) return Error::NotReady;
  begin(Op::Raw);
  io_.print(command);
  io_.print('\r');
  sent(10000);
  return Error::None;
}

// ---------------------------------------------------------------- akış

void Sim800::sent(uint32_t timeoutMs) {
  sentAt_ = millis();
  timeout_ = timeoutMs;
}

void Sim800::sendStep() {
  if (op_ == Op::Init) io_.print(initCommand(step_));
  else if (op_ == Op::Status) io_.print(statusCommand(step_));
  else if (op_ == Op::Sms) {
    switch (step_) {
      case SMS_CHARSET: io_.print(unicode_ ? F("AT+CSCS=\"UCS2\"") : F("AT+CSCS=\"IRA\"")); break;
      case SMS_PARAMS: io_.print(unicode_ ? F("AT+CSMP=17,167,0,8") : F("AT+CSMP=17,167,0,0")); break;
      case SMS_NUMBER:
        io_.print(F("AT+CMGS=\""));
        if (unicode_) for (const char *p = number_; *p; p++) writeHex4(*p);
        else io_.print(number_);
        io_.print('"');
        break;
      default: io_.print(F("AT+CSCS=\"UCS2\"")); break;
    }
  }
  io_.print('\r');
  sent(op_ == Op::Sms && step_ == SMS_NUMBER ? 10000 : 5000);
}

void Sim800::poll() {
  while (io_.available()) handleChar((char)io_.read());

  uint32_t now = millis();
  if (inBody_) {
    if (now - bodyAt_ > 2000) endBody(false);
    return;  // SMS metni aktarılırken araya başka olay girmesin
  }
  if (callEnding_ && now - callEndAt_ > 500) endCall(EndReason::Normal);
  if (op_ == Op::None) background();
  else if (now - sentAt_ > timeout_) {
    // Yarım kalmış '>' istemini iptal et.
    if (op_ == Op::Raw || (op_ == Op::Sms && step_ == SMS_NUMBER)) io_.write((uint8_t)0x1B);
    finalResult(Error::Timeout);
  }
}

void Sim800::background() {
  uint32_t wait = state_ == ModemState::Offline ? 1000 : state_ == ModemState::Starting ? 2000
                : state_ == ModemState::Ready ? 15000 : 5000;
  if (millis() - idleSince_ < wait) return;
  if (state_ == ModemState::Offline) {
    begin(Op::Probe);
    io_.print(F("AT\r"));
    sent(1000);
  } else if (state_ == ModemState::Ready) {
    // Modül sessizce resetlendiyse karakter seti varsayılana döner; buradan yakalıyoruz.
    begin(Op::Heartbeat);
    charsetOk_ = false;
    io_.print(F("AT+CSCS?\r"));
    sent(2000);
  } else {
    begin(Op::Init);
    sendStep();
  }
}

void Sim800::finish(Error error, int16_t detail) {
  Op done = op_;
  op_ = Op::None;
  idleSince_ = millis();
  if (done >= Op::Status) listener_.onDone(done, error, detail);
}

// Modemin OK / ERROR / zaman aşımı sonucunu çalışan işleme uygular.
void Sim800::finalResult(Error error, int16_t detail) {
  bool ok = error == Error::None;
  if (error != Error::Timeout) missed_ = 0;

  switch (op_) {
    case Op::None: return;

    case Op::Probe:
      if (ok) {
        setState(ModemState::Starting);
        begin(Op::Init);
        sendStep();
        return;
      }
      if (missed_ < 5 && ++missed_ == 5) listener_.onModemState(ModemState::Offline);
      break;

    case Op::Init:
      if (error == Error::Timeout) {
        if (++missed_ >= 3) { missed_ = 0; setState(ModemState::Offline); }
        break;
      }
      if (step_ == INIT_CPIN) {
        if (!ok) {
          // 14 = SIM meşgul: henüz açılıyor, tekrar dene.
          setState(error == Error::Cme && detail == 14 ? ModemState::Starting : ModemState::SimError);
          break;
        }
        if (simState_ != ModemState::Ready) { setState(simState_); break; }
      } else if (!ok && step_ < INIT_CLCC) {
        setState(ModemState::Starting);
        break;
      }
      if (++step_ < INIT_COUNT) { sendStep(); return; }
      setState(ModemState::Ready);
      break;

    case Op::Heartbeat:
      if (error == Error::Timeout) {
        if (++missed_ >= 3) {
          missed_ = 0;
          endCall(EndReason::Normal);
          setState(ModemState::Offline);
        }
      } else if (ok && !charsetOk_) {  // hata cevabı reset kanıtı değildir, sonraki turda yine sorulur
        endCall(EndReason::Normal);
        info_.network = -1;
        listener_.onModemRestart();
        setState(ModemState::Starting);
        begin(Op::Init);
        sendStep();
        return;
      }
      break;

    case Op::Status:
      if (error == Error::Timeout) break;
      if (++step_ < STATUS_COUNT) { sendStep(); return; }
      finish(Error::None);  // tek tek sorgu hataları "bilinmiyor" demektir
      return;

    case Op::Sms:
      if (step_ == SMS_RESTORE) { finish(smsError_, smsError_ == Error::None ? smsRef_ : smsDetail_); return; }
      if (ok && step_ < SMS_NUMBER) step_++;
      else {
        smsError_ = ok && step_ == SMS_NUMBER ? Error::Modem : error;
        smsDetail_ = detail;
        step_ = SMS_RESTORE;
      }
      sendStep();
      return;

    case Op::Dial:
      if (ok && call_ == CallState::Idle) setCall(CallState::Dialing, number_);
      break;
    case Op::Answer:
      if (ok) setCall(CallState::Active, "");
      break;
    case Op::Hangup:
      if (ok) endCall(EndReason::Normal);
      break;
    case Op::Pin:
      if (ok) setState(ModemState::Starting);
      break;
    case Op::Raw: break;
  }
  finish(error, detail);
}

void Sim800::setState(ModemState state) {
  if (state == state_) return;
  state_ = state;
  if (state != ModemState::Ready) info_.network = -1;
  listener_.onModemState(state);
}

void Sim800::setNetwork(int16_t creg) {
  if (creg == info_.network) return;
  info_.network = creg;
  listener_.onNetwork(creg);
}

// ---------------------------------------------------------------- arama durumu

void Sim800::setCall(CallState state, const char *number) {
  if (callEnding_) endCall(EndReason::Normal);
  if (state == call_ && (!*number || *callNumber_)) return;  // aynı olay CLIP ve CLCC'den iki kez gelir
  call_ = state;
  if (*number) {
    strncpy(callNumber_, number, sizeof callNumber_ - 1);
    callNumber_[sizeof callNumber_ - 1] = 0;
  }
  listener_.onCall(state, callNumber_, EndReason::Normal);
}

void Sim800::endCall(EndReason reason) {
  callEnding_ = false;
  if (call_ == CallState::Idle) return;
  call_ = CallState::Idle;
  callIndex_ = 0;
  listener_.onCall(CallState::Idle, callNumber_, reason);
  callNumber_[0] = 0;
}

// +CLCC: index,yön,durum,mod,konferans,"numara",...
void Sim800::handleCallList(const char *line) {
  uint8_t index = intAfter(line, ' ', 1);
  int16_t stat = intAfter(line, ',', 2);
  // Görüşme sürerken gelen ikinci çağrı ilkinin durumunu bozmasın.
  if (call_ != CallState::Idle && callIndex_ && index != callIndex_) return;
  if (stat == 6) {
    // Meşgul/cevapsız bilgisi hemen ardından gelebilir, kısa süre bekle.
    if (call_ != CallState::Idle && !callEnding_) { callEnding_ = true; callEndAt_ = millis(); }
    return;
  }
  char number[24];
  quoted(line, 0, number, sizeof number);
  switch (stat) {
    case 0: setCall(CallState::Active, number); break;
    case 1: setCall(CallState::Held, number); break;
    case 2: setCall(CallState::Dialing, number); break;
    case 3: setCall(CallState::Ringing, number); break;
    case 4: setCall(CallState::Incoming, number); break;
    default: return;
  }
  callIndex_ = index;
}

// ---------------------------------------------------------------- modemden gelen veri

void Sim800::handleChar(char c) {
  if (inBody_) { handleBodyChar(c); return; }
  if (c == '\n') {
    if (!len_) return;
    line_[len_] = 0;
    len_ = 0;
    handleLine(line_);
    return;
  }
  if (c == '>' && !len_ && op_ == Op::Sms && step_ == SMS_NUMBER) {
    step_ = SMS_TEXT;
    writeSmsText();
    sent(60000);
    return;
  }
  if ((uint8_t)c < 0x20 || (c == ' ' && !len_)) return;
  if (len_ < sizeof line_ - 1) line_[len_++] = c;
}

void Sim800::handleLine(char *line) {
  if (startsWith(line, F("+CMT: "))) {
    char from[24], time[24];
    // Gönderen UCS2 kodluysa metin de öyledir (SMS gönderimi sırasında IRA olabilir).
    bodyHex_ = quoted(line, 0, from, sizeof from);
    quoted(line, 2, time, sizeof time);
    inBody_ = true;
    hexCount_ = 0;
    hexValue_ = highSurrogate_ = 0;
    bodyAt_ = millis();
    listener_.onSmsBegin(from, time);
    return;
  }

  if (op_ == Op::Raw) listener_.onRawLine(line);

  if (equals(line, F("OK"))) finalResult(Error::None);
  else if (equals(line, F("ERROR"))) finalResult(Error::Modem);
  else if (startsWith(line, F("+CME ERROR:"))) finalResult(Error::Cme, intAfter(line, ':', 1));
  else if (startsWith(line, F("+CMS ERROR:"))) finalResult(Error::Cms, intAfter(line, ':', 1));
  else if (startsWith(line, F("+CLCC: "))) handleCallList(line);
  else if (startsWith(line, F("+CLIP: "))) {
    char number[24];
    quoted(line, 0, number, sizeof number);
    setCall(CallState::Incoming, number);
  } else if (startsWith(line, F("+CREG: "))) {
    // Bildirim "+CREG: 1", sorgu cevabı "+CREG: 1,1"
    setNetwork(strchr(line, ',') ? intAfter(line, ',', 1) : intAfter(line, ' ', 1));
  } else if (startsWith(line, F("+CPIN: "))) {
    const char *value = line + 7;
    simState_ = equals(value, F("READY")) ? ModemState::Ready
              : equals(value, F("SIM PIN")) ? ModemState::SimPin
              : equals(value, F("SIM PUK")) ? ModemState::SimPuk : ModemState::SimError;
  } else if (startsWith(line, F("+CSCS: "))) charsetOk_ = strstr(line, "\"UCS2\"") != nullptr;
  else if (startsWith(line, F("+CMGS: "))) smsRef_ = intAfter(line, ' ', 1);
  else if (startsWith(line, F("+CSQ: "))) info_.csq = intAfter(line, ' ', 1);
  else if (startsWith(line, F("+CBC: "))) info_.millivolts = intAfter(line, ',', 2);
  else if (startsWith(line, F("+COPS: "))) quoted(line, 0, info_.oper, sizeof info_.oper);
  else if (strstr(line, "VOLTAGE") || strstr(line, "POWER DOWN")) listener_.onPowerWarning(line);
  else {
    EndReason reason;
    if (equals(line, F("NO CARRIER"))) reason = EndReason::Normal;
    else if (equals(line, F("BUSY"))) reason = EndReason::Busy;
    else if (equals(line, F("NO ANSWER"))) reason = EndReason::NoAnswer;
    else if (equals(line, F("NO DIALTONE"))) reason = EndReason::NoDialtone;
    else return;
    endCall(reason);
    if (op_ == Op::Dial || op_ == Op::Answer) finalResult(Error::CallFailed);
  }
}

void Sim800::handleBodyChar(char c) {
  bodyAt_ = millis();
  if (c == '\n') { endBody(true); return; }
  if (c == '\r') return;
  if (!bodyHex_) { listener_.onSmsChar((uint8_t)c < 0x80 ? (uint8_t)c : 0xFFFD); return; }
  int8_t digit = hexDigit(c);
  if (digit < 0) return;
  hexValue_ = hexValue_ << 4 | digit;
  if (++hexCount_ == 4) {
    hexCount_ = 0;
    bodyUnit(hexValue_);
  }
}

void Sim800::bodyUnit(uint16_t unit) {
  bool low = unit >= 0xDC00 && unit <= 0xDFFF;
  if (highSurrogate_) {
    uint16_t high = highSurrogate_;
    highSurrogate_ = 0;
    if (low) {
      listener_.onSmsChar(0x10000UL + ((uint32_t)(high - 0xD800) << 10) + (unit - 0xDC00));
      return;
    }
    listener_.onSmsChar(0xFFFD);
  }
  if (unit >= 0xD800 && unit <= 0xDBFF) highSurrogate_ = unit;
  else listener_.onSmsChar(low ? 0xFFFD : unit);
}

void Sim800::endBody(bool complete) {
  if (highSurrogate_) listener_.onSmsChar(0xFFFD);
  inBody_ = false;
  listener_.onSmsEnd(complete);
}

void Sim800::writeSmsText() {
  if (!unicode_) io_.print(text_);
  else for (const char *p = text_; *p;) {
    uint32_t cp = utf8Next(p);
    if (cp > 0xFFFF) {
      cp -= 0x10000;
      writeHex4(0xD800 + (cp >> 10));
      writeHex4(0xDC00 + (cp & 0x3FF));
    } else writeHex4(cp);
  }
  io_.write((uint8_t)0x1A);  // Ctrl+Z: gönder
}

void Sim800::writeHex4(uint16_t unit) {
  for (int8_t shift = 12; shift >= 0; shift -= 4) {
    uint8_t digit = unit >> shift & 0xF;
    io_.print((char)(digit < 10 ? '0' + digit : 'A' + digit - 10));
  }
}
