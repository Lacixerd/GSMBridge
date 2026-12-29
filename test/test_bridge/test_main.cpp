// Gerçek modül yerine AT komutlarına cevap veren sahte bir SIM800L.
#include <Arduino.h>
#include <Protocol.h>
#include <unity.h>
#include <map>
#include <memory>
#include <vector>

uint32_t fakeMillis;
static Stream host, modem;
static std::unique_ptr<Protocol> bridge;
static std::map<std::string, std::string> replies;
static std::vector<std::string> sentCommands;
static std::string smsBody;
static bool alive;

static void modemReply() {
  size_t end;
  while ((end = modem.out.find_first_of("\r\x1A")) != std::string::npos) {
    std::string cmd = modem.out.substr(0, end);
    bool body = modem.out[end] == 0x1A;
    modem.out.erase(0, end + 1);
    if (!alive) continue;
    if (body) { smsBody = cmd; modem.in += replies["body"]; continue; }
    sentCommands.push_back(cmd);
    if (replies.count(cmd)) modem.in += replies[cmd];
    else if (cmd.compare(0, 8, "AT+CMGS=") == 0) modem.in += "\r\n> ";
    else modem.in += "\r\nOK\r\n";
  }
}
static void run(uint32_t ms) {
  for (uint32_t i = 0; i < ms; i += 10) { fakeMillis += 10; bridge->poll(); modemReply(); }
}
static std::string take() { std::string s = host.out; host.out.clear(); return s; }
static std::string cmd(const char *s, uint32_t ms = 500) { host.in += s; host.in += "\r\n"; run(ms); return take(); }
static std::string urc(const char *s, uint32_t ms = 50) { modem.in += s; run(ms); return take(); }
static bool sent(const char *s) { for (auto &c : sentCommands) if (c == s) return true; return false; }

#define EQ(a, b) TEST_ASSERT_EQUAL_STRING(a, (b).c_str())
#define HAS(text, part) TEST_ASSERT_TRUE_MESSAGE((text).find(part) != std::string::npos, (text).c_str())

void setUp() {
  fakeMillis = 0; host = Stream(); modem = Stream(); smsBody.clear(); alive = true;
  replies = {
    {"AT+CPIN?", "\r\n+CPIN: READY\r\n\r\nOK\r\n"}, {"AT+CSCS?", "\r\n+CSCS: \"UCS2\"\r\n\r\nOK\r\n"},
    {"AT+CREG?", "\r\n+CREG: 1,1\r\n\r\nOK\r\n"}, {"AT+CSQ", "\r\n+CSQ: 18,0\r\n\r\nOK\r\n"},
    {"AT+CBC", "\r\n+CBC: 0,80,3987\r\n\r\nOK\r\n"},
    {"AT+COPS?", "\r\n+COPS: 0,0,\"005400750072006B00630065006C006C\"\r\n\r\nOK\r\n"},
    {"body", "\r\n+CMGS: 42\r\n\r\nOK\r\n"}};
  bridge.reset(new Protocol(host, modem));
  bridge->begin();
}
void tearDown() {}
static void boot() { run(3000); HAS(take(), "\"state\":\"ready\""); sentCommands.clear(); }

void test_boot_and_status() {
  run(3000);
  EQ("{\"type\":\"event\",\"event\":\"boot\",\"protocol\":1}\r\n"
     "{\"type\":\"event\",\"event\":\"modem\",\"state\":\"starting\"}\r\n"
     "{\"type\":\"event\",\"event\":\"network\",\"state\":\"registered\"}\r\n"
     "{\"type\":\"event\",\"event\":\"modem\",\"state\":\"ready\"}\r\n", take());
  EQ("{\"type\":\"response\",\"cmd\":\"status\",\"ok\":true,\"modem\":\"ready\",\"network\":\"registered\","
     "\"operator\":\"Turkcell\",\"signal_dbm\":-77,\"voltage_mv\":3987,\"call\":\"idle\"}\r\n", cmd("status"));
}
void test_sms_ascii() {
  boot();
  EQ("{\"type\":\"response\",\"cmd\":\"sms\",\"ok\":true,\"ref\":42}\r\n", cmd("sms +905551234567 Merhaba dunya\\nsatir2"));
  EQ("Merhaba dunya\nsatir2", smsBody);
  TEST_ASSERT_TRUE(sent("AT+CMGS=\"+905551234567\""));
  EQ("AT+CSCS=\"UCS2\"", sentCommands.back());
}
void test_sms_turkish_and_emoji() {
  boot();
  HAS(cmd("sms +905 ğİ😀"), "\"ok\":true");
  EQ("011F0130D83DDE00", smsBody);
  TEST_ASSERT_TRUE(sent("AT+CMGS=\"002B003900300035\""));
  TEST_ASSERT_TRUE(sent("AT+CSMP=17,167,0,8"));
}
void test_sms_limits() {
  boot();
  HAS(cmd(("sms +905551234567 " + std::string(160, 'a')).c_str()), "\"ok\":true");
  HAS(cmd(("sms +905551234567 " + std::string(161, 'a')).c_str()), "text_too_long");
  std::string tr; for (int i = 0; i < 70; i++) tr += "ş";
  HAS(cmd(("sms +905551234567 " + tr).c_str()), "\"ok\":true");
  HAS(cmd(("sms +905551234567 " + tr + "a").c_str()), "text_too_long");
  HAS(cmd(("sms +905551234567 " + std::string(400, 'a')).c_str()), "line_too_long");
  HAS(cmd("sms 555\"; selam"), "bad_number");
  HAS(cmd("sms +905551234567"), "text_empty");
}
void test_sms_errors() {
  boot();
  replies["body"] = "\r\n+CMS ERROR: 500\r\n";
  HAS(cmd("sms +905551234567 x"), "\"error\":\"cms_error\",\"code\":500");
  EQ("AT+CSCS=\"UCS2\"", sentCommands.back());
  replies["body"] = "";
  EQ("", cmd("sms +905551234567 ilk"));
  HAS(cmd("sms +905551234567 ikinci"), "\"error\":\"busy\"");
  run(61000);
  HAS(take(), "\"cmd\":\"sms\",\"ok\":false,\"error\":\"timeout\"");
}
void test_incoming_sms() {
  boot();
  // Metin parça parça gelir; ortasında verilen komut JSON'u bölmemeli.
  EQ("{\"type\":\"event\",\"event\":\"sms\",\"from\":\"+905\",\"time\":\"2026-12-25T20:14:00+03:00\",\"text\":\"ş",
     urc("\r\n+CMT: \"002B003900300035\",\"\",\"26/12/25,20:14:00+12\"\r\n015F00"));
  EQ("", cmd("help", 50));
  std::string rest = urc("22000AD83DDE00\r\n");
  TEST_ASSERT_EQUAL(0, rest.find("\\\"\\n😀\"}\r\n"));
  HAS(rest, "\"cmd\":\"help\"");
}
void test_outgoing_call() {
  boot();
  EQ("{\"type\":\"event\",\"event\":\"call\",\"state\":\"dialing\",\"number\":\"+905551234567\"}\r\n"
     "{\"type\":\"response\",\"cmd\":\"call\",\"ok\":true}\r\n", cmd("call +905551234567"));
  TEST_ASSERT_TRUE(sent("ATD+905551234567;"));
  EQ("", urc("\r\n+CLCC: 1,0,2,0,0,\"+905551234567\",145,\"\"\r\n"));
  HAS(urc("\r\n+CLCC: 1,0,3,0,0,\"+905551234567\",145,\"\"\r\n"), "\"ringing\"");
  HAS(cmd("call +905551234567"), "call_in_progress");
  EQ("{\"type\":\"event\",\"event\":\"call\",\"state\":\"ended\",\"number\":\"+905551234567\",\"reason\":\"busy\"}\r\n",
     urc("\r\n+CLCC: 1,0,6,0,0,\"+905551234567\",145,\"\"\r\n\r\nBUSY\r\n", 1000));
}
void test_incoming_call() {
  boot();
  HAS(cmd("answer"), "no_incoming_call");
  HAS(urc("\r\nRING\r\n\r\n+CLIP: \"+905551234567\",145,\"\",0,\"\",0\r\n"), "\"incoming\",\"number\":\"+905551234567\"");
  EQ("", urc("\r\nRING\r\n\r\n+CLIP: \"+905551234567\",145,\"\",0,\"\",0\r\n"));
  HAS(cmd("answer"), "\"active\"");
  EQ("", urc("\r\n+CLCC: 1,1,0,0,0,\"+905551234567\",145,\"\"\r\n"));
  EQ("", urc("\r\n+CLCC: 2,1,5,0,0,\"+90555\",145,\"\"\r\n\r\n+CLCC: 2,1,6,0,0,\"+90555\",145,\"\"\r\n", 1000));
  HAS(cmd("hangup"), "\"ended\"");
}
void test_modem_restart_and_loss() {
  boot();
  replies["AT+CSCS?"] = "\r\n+CME ERROR: 3\r\n";
  run(16000);
  TEST_ASSERT_TRUE(sent("AT+CSCS?"));
  EQ("", take());
  replies["AT+CSCS?"] = "AT+CSCS?\r\r\n+CSCS: \"IRA\"\r\n\r\nOK\r\n";
  run(16000);
  std::string s = take();
  HAS(s, "\"restarted\""); HAS(s, "\"ready\"");
  replies["AT+CSCS?"] = "\r\n+CSCS: \"UCS2\"\r\n\r\nOK\r\n";
  alive = false;
  run(60000);
  HAS(take(), "\"offline\"");
  HAS(cmd("status"), "\"modem\":\"offline\"");
  HAS(cmd("call +905551234567"), "not_ready");
}
void test_never_connected() {
  alive = false;
  run(15000);
  HAS(take(), "\"offline\"");
}
void test_pin() {
  replies["AT+CPIN?"] = "\r\n+CPIN: SIM PIN\r\n\r\nOK\r\n";
  run(3000);
  HAS(take(), "sim_pin_required");
  HAS(cmd("pin 12a4"), "bad_pin");
  replies["AT+CPIN?"] = "\r\n+CPIN: READY\r\n\r\nOK\r\n";
  std::string s = cmd("pin 1234", 4000);
  TEST_ASSERT_TRUE(sent("AT+CPIN=\"1234\""));
  HAS(s, "\"cmd\":\"pin\",\"ok\":true"); HAS(s, "\"ready\"");
  HAS(cmd("pin 1234"), "not_ready");
}
void test_raw_and_misc() {
  boot();
  HAS(cmd("at AT+CSQ"), "\"line\":\"+CSQ: 18,0\"");
  HAS(cmd("yok"), "unknown_command");
  HAS(cmd("heş\x7f\x7flp"), "unknown_command");  // "hlp"
  HAS(cmd("hex\x7flp"), "\"cmd\":\"help\"");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_boot_and_status);
  RUN_TEST(test_sms_ascii);
  RUN_TEST(test_sms_turkish_and_emoji);
  RUN_TEST(test_sms_limits);
  RUN_TEST(test_sms_errors);
  RUN_TEST(test_incoming_sms);
  RUN_TEST(test_outgoing_call);
  RUN_TEST(test_incoming_call);
  RUN_TEST(test_modem_restart_and_loss);
  RUN_TEST(test_never_connected);
  RUN_TEST(test_pin);
  RUN_TEST(test_raw_and_misc);
  return UNITY_END();
}
