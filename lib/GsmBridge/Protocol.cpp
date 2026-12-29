#include "Protocol.h"
#include <string.h>

namespace {

typedef const __FlashStringHelper *Flash;

Flash name(ModemState s) {
  switch (s) {
    case ModemState::Offline: return F("offline");
    case ModemState::Starting: return F("starting");
    case ModemState::SimPin: return F("sim_pin_required");
    case ModemState::SimPuk: return F("sim_puk_required");
    case ModemState::SimError: return F("sim_error");
    default: return F("ready");
  }
}

Flash name(CallState s) {
  switch (s) {
    case CallState::Dialing: return F("dialing");
    case CallState::Ringing: return F("ringing");
    case CallState::Active: return F("active");
    case CallState::Held: return F("held");
    case CallState::Incoming: return F("incoming");
    default: return F("idle");
  }
}

Flash name(EndReason r) {
  switch (r) {
    case EndReason::Busy: return F("busy");
    case EndReason::NoAnswer: return F("no_answer");
    case EndReason::NoDialtone: return F("no_dialtone");
    default: return F("normal");
  }
}

Flash networkName(int16_t creg) {
  switch (creg) {
    case 0: return F("not_registered");
    case 1: return F("registered");
    case 2: return F("searching");
    case 3: return F("denied");
    case 5: return F("roaming");
    default: return F("unknown");
  }
}

Flash name(Error e) {
  switch (e) {
    case Error::NotReady: return F("not_ready");
    case Error::Timeout: return F("timeout");
    case Error::Cme: return F("cme_error");
    case Error::Cms: return F("cms_error");
    case Error::CallFailed: return F("call_failed");
    case Error::CallInProgress: return F("call_in_progress");
    case Error::NoIncomingCall: return F("no_incoming_call");
    case Error::BadNumber: return F("bad_number");
    case Error::BadPin: return F("bad_pin");
    case Error::TextEmpty: return F("text_empty");
    case Error::TextTooLong: return F("text_too_long");
    default: return F("modem_error");
  }
}

Flash name(Op op) {
  switch (op) {
    case Op::Status: return F("status");
    case Op::Sms: return F("sms");
    case Op::Dial: return F("call");
    case Op::Answer: return F("answer");
    case Op::Hangup: return F("hangup");
    case Op::Pin: return F("pin");
    default: return F("at");
  }
}

// Sıradaki kelimeyi ayırır; p kalan metnin başına gelir.
char *word(char *&p) {
  char *start = p;
  while (*p && *p != ' ') p++;
  if (*p) *p++ = 0;
  return start;
}

// "\n" -> satır sonu, "\\" -> ters bölü
void unescape(char *s) {
  char *out = s;
  for (; *s; s++) {
    if (*s == '\\' && (s[1] == 'n' || s[1] == '\\')) *out++ = *++s == 'n' ? '\n' : '\\';
    else *out++ = *s;
  }
  *out = 0;
}

}  // namespace

void Protocol::begin() {
  event(F("boot"));
  field(F("protocol"), (int32_t)1);
  end();
}

void Protocol::poll() {
  modem_.poll();
  if (modem_.receivingSms()) {
    // Yarım JSON satırının içine yazmamak için yalnızca oku.
    if (!modem_.userBusy()) readHost();
    return;
  }
  readHost();
  if (ready_ && !modem_.internalBusy()) {
    ready_ = false;
    execute();
  }
}

void Protocol::readHost() {
  while (!ready_ && host_.available()) {
    char c = (char)host_.read();
    bool eol = c == '\n' || c == '\r';
    if (discard_ || (modem_.userBusy() && !eol)) {
      // line_ şu an gönderilen SMS'in metnini tutuyor olabilir, üzerine yazma.
      discard_ = !eol;
      if (eol) fail(nullptr, F("busy"));
    } else if (eol) {
      if (overflow_) fail(nullptr, F("line_too_long"));
      else if (len_) { line_[len_] = 0; ready_ = true; }
      len_ = 0;
      overflow_ = false;
    } else if (c == 0x08 || c == 0x7F) {
      while (len_ && ((uint8_t)line_[--len_] & 0xC0) == 0x80) {}
    } else if ((uint8_t)c >= 0x20 && (len_ || c != ' ')) {
      if (len_ < sizeof line_ - 1) line_[len_++] = c;
      else overflow_ = true;
    }
  }
}

void Protocol::execute() {
  char *args = line_;
  char *command = word(args);
  Op op;
  Error error;

  if (!strcasecmp_P(command, PSTR("sms"))) {
    char *number = word(args);
    unescape(args);
    op = Op::Sms;
    error = modem_.sendSms(number, args);
  } else if (!strcasecmp_P(command, PSTR("call"))) {
    op = Op::Dial;
    error = modem_.dial(args);
  } else if (!strcasecmp_P(command, PSTR("answer"))) {
    op = Op::Answer;
    error = modem_.answer();
  } else if (!strcasecmp_P(command, PSTR("hangup"))) {
    op = Op::Hangup;
    error = modem_.hangup();
  } else if (!strcasecmp_P(command, PSTR("status"))) {
    op = Op::Status;
    error = modem_.status();
  } else if (!strcasecmp_P(command, PSTR("pin"))) {
    op = Op::Pin;
    error = modem_.enterPin(args);
  } else if (!strcasecmp_P(command, PSTR("at"))) {
    op = Op::Raw;
    error = modem_.raw(args);
  } else if (!strcasecmp_P(command, PSTR("help"))) {
    response(F("help"), true);
    field(F("commands"), F("status | sms <no> <metin> | call <no> | answer | hangup | pin <kod> | at <AT komutu>"));
    end();
    return;
  } else {
    fail(nullptr, F("unknown_command"));
    return;
  }
  if (error != Error::None) fail(name(op), name(error));
}

// ---------------------------------------------------------------- modem olayları

void Protocol::onModemState(ModemState state) {
  event(F("modem"));
  field(F("state"), name(state));
  end();
}

void Protocol::onModemRestart() {
  event(F("modem"));
  field(F("state"), F("restarted"));
  end();
}

void Protocol::onPowerWarning(const char *message) {
  event(F("power"));
  field(F("message"), message);
  end();
}

void Protocol::onNetwork(int16_t creg) {
  event(F("network"));
  field(F("state"), networkName(creg));
  end();
}

void Protocol::onCall(CallState state, const char *number, EndReason reason) {
  event(F("call"));
  bool ended = state == CallState::Idle;
  field(F("state"), ended ? F("ended") : name(state));
  field(F("number"), number);
  if (ended) field(F("reason"), name(reason));
  end();
}

void Protocol::onSmsBegin(const char *from, const char *time) {
  event(F("sms"));
  field(F("from"), from);
  timeField(time);
  key(F("text"));
  host_.print('"');
}

void Protocol::onSmsChar(uint32_t cp) {
  if (cp < 0x80) { jsonChar((char)cp); return; }
  if (cp < 0x800) host_.write((uint8_t)(0xC0 | cp >> 6));
  else {
    if (cp < 0x10000) host_.write((uint8_t)(0xE0 | cp >> 12));
    else {
      host_.write((uint8_t)(0xF0 | cp >> 18));
      host_.write((uint8_t)(0x80 | (cp >> 12 & 0x3F)));
    }
    host_.write((uint8_t)(0x80 | (cp >> 6 & 0x3F)));
  }
  host_.write((uint8_t)(0x80 | (cp & 0x3F)));
}

void Protocol::onSmsEnd(bool complete) {
  host_.print('"');
  if (!complete) { key(F("truncated")); host_.print(F("true")); }
  end();
}

void Protocol::onRawLine(const char *line) {
  event(F("raw"));
  field(F("line"), line);
  end();
}

void Protocol::onDone(Op op, Error error, int16_t detail) {
  response(name(op), error == Error::None);
  if (error != Error::None) {
    field(F("error"), name(error));
    if (error == Error::Cme || error == Error::Cms) field(F("code"), (int32_t)detail);
  } else if (op == Op::Sms) {
    field(F("ref"), (int32_t)detail);
  } else if (op == Op::Status) {
    const ModemInfo &info = modem_.info();
    field(F("modem"), name(modem_.state()));
    field(F("network"), networkName(info.network));
    field(F("operator"), info.oper);
    if (info.csq >= 0 && info.csq <= 31) field(F("signal_dbm"), (int32_t)(-113 + 2 * info.csq));
    if (info.millivolts) field(F("voltage_mv"), (int32_t)info.millivolts);
    field(F("call"), name(modem_.call()));
  }
  end();
}

// ---------------------------------------------------------------- JSON yazımı

void Protocol::event(Flash n) {
  host_.print(F("{\"type\":\"event\""));
  field(F("event"), n);
}

void Protocol::response(Flash command, bool ok) {
  host_.print(F("{\"type\":\"response\""));
  if (command) field(F("cmd"), command);
  key(F("ok"));
  host_.print(ok ? F("true") : F("false"));
}

void Protocol::fail(Flash command, Flash error) {
  response(command, false);
  field(F("error"), error);
  end();
}

void Protocol::key(Flash n) {
  host_.print(F(",\""));
  host_.print(n);
  host_.print(F("\":"));
}

void Protocol::field(Flash n, Flash value) {
  key(n);
  host_.print('"');
  host_.print(value);
  host_.print('"');
}

void Protocol::field(Flash n, const char *value) {
  key(n);
  host_.print('"');
  while (*value) jsonChar(*value++);
  host_.print('"');
}

void Protocol::field(Flash n, int32_t value) {
  key(n);
  host_.print((long)value);
}

void Protocol::jsonChar(char c) {
  if (c == '"' || c == '\\') { host_.print('\\'); host_.print(c); }
  else if (c == '\n') host_.print(F("\\n"));
  else if ((uint8_t)c < 0x20) host_.print(' ');
  else host_.print(c);
}

// "26/12/25,20:14:00+12" (çeyrek saat) -> "2026-12-25T20:14:00+03:00"
void Protocol::timeField(const char *t) {
  if (strlen(t) != 20) { field(F("time"), t); return; }
  uint8_t quarters = (t[18] - '0') * 10 + (t[19] - '0');
  char zone[6] = {(char)('0' + quarters / 40), (char)('0' + quarters / 4 % 10), ':',
                  (char)('0' + quarters % 4 * 15 / 10), (char)('0' + quarters % 4 * 15 % 10), 0};
  key(F("time"));
  host_.print(F("\"20"));
  for (uint8_t i = 0; i < 18; i++) host_.print(t[i] == '/' ? '-' : t[i] == ',' ? 'T' : t[i]);
  host_.print(zone);
  host_.print('"');
}
