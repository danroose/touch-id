// Fingerprint unlock for two Macs behind a KVM switch.
//
// The ESP32-S3 acts as a USB keyboard. The KVM switch routes it to whichever
// Mac is selected. Each enrolled finger belongs to Mac 1 or Mac 2; a match
// types that Mac's password and presses Return.
//
// Hardware: ESP32-S3 Super Mini + R503-style 6-wire fingerprint sensor.
//
// Setup happens over the USB serial port, two ways:
//   - a person types commands (`help`), and gets plain-text answers
//   - the web manager app (app/) sends the same commands prefixed with `@`,
//     and gets one JSON object per line. Every @command ends with an
//     {"event":"ok"} or {"event":"error"} line.

#include <Arduino.h>
#include <Preferences.h>
#include <Adafruit_Fingerprint.h>
#include "USB.h"
#include "USBHIDKeyboard.h"
#if __has_include("tusb.h")
#include "tusb.h"
#define HAVE_TUSB 1
#endif

// ===== Wiring (matches docs/wiring.svg) =====
constexpr int PIN_FP_RX   = 1;  // ESP32 receives  <- sensor pin 3 TXD (yellow)
constexpr int PIN_FP_TX   = 2;  // ESP32 transmits -> sensor pin 4 RXD (green)
constexpr int PIN_FP_WAKE = 4;  // sensor pin 5 WAKEUP (blue/grey)

// ===== Settings =====
constexpr bool     USE_WAKE_PIN     = true;   // false = poll the sensor instead
constexpr bool     WAKE_ACTIVE_HIGH = true;   // flip if `wake` shows the opposite
constexpr uint32_t FP_BAUD          = 57600;
constexpr uint32_t WAKE_DELAY_MS    = 1200;   // time for the lock screen to appear
constexpr uint32_t KEY_DELAY_MS     = 12;     // pause between typed characters
constexpr uint8_t  MAX_FAILS        = 5;      // failed scans before a lockout
constexpr uint32_t LOCKOUT_MS       = 30000;
constexpr uint32_t AUTH_WINDOW_MS   = 120000; // one confirming touch covers 2 minutes of changes
constexpr size_t   MAX_PW           = 64;
constexpr size_t   MAX_NAME         = 24;

// R503 LED ring. Only red/blue/purple are used because every R503 variant has them.
enum : uint8_t { LED_BREATH = 1, LED_FLASH = 2, LED_ON = 3, LED_OFF = 4 };
enum : uint8_t { C_RED = 1, C_BLUE = 2, C_PURPLE = 3 };

HardwareSerial fpSerial(1);
Adafruit_Fingerprint finger(&fpSerial);
USBHIDKeyboard Keyboard;
Preferences prefs;

bool     sensorOk     = false;
uint16_t capacity     = 200;
uint8_t  failCount    = 0;
uint32_t lockoutUntil = 0;
uint32_t authUntil    = 0;
uint32_t lastRetry    = 0;
String   cmdLine;
bool     lineIsApp    = false;  // current input line started with '@'
bool     appMode      = false;  // the app has talked to us since boot
bool     inCommand    = false;
bool     jsonCmd      = false;  // the running command came from the app

// ---------- output ----------

String jsonEscape(const String& s) {
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) out += ' ';
    else out += c;
  }
  return out;
}
String kv(const char* k, long v) { return String("\"") + k + "\":" + v; }
String kb(const char* k, bool v) { return String("\"") + k + "\":" + (v ? "true" : "false"); }
String ks(const char* k, const String& v) { return String("\"") + k + "\":\"" + jsonEscape(v) + "\""; }

bool wantJson() { return inCommand ? jsonCmd : appMode; }

// One event: a JSON line for the app, or `human` for a person (if not empty).
void emit(const char* event, const String& fields, const String& human) {
  if (wantJson()) {
    Serial.print("{\"event\":\"");
    Serial.print(event);
    Serial.print('"');
    if (fields.length()) { Serial.print(','); Serial.print(fields); }
    Serial.println('}');
  } else if (human.length()) {
    Serial.println(human);
  }
}
void ok(const String& fields = String(), const String& human = String()) { emit("ok", fields, human); }
void fail(const String& msg) { emit("error", ks("msg", msg), msg); }

// ---------- helpers ----------

void led(uint8_t mode, uint8_t color, uint8_t count = 0, uint8_t speed = 80) {
  if (sensorOk) finger.LEDcontrol(mode, speed, color, count);
}

// Fingers 1..capacity/2-1 unlock Mac 1; the upper half unlocks Mac 2.
uint16_t firstId(uint8_t mac) { return mac == 1 ? 1 : capacity / 2; }
uint16_t lastId(uint8_t mac)  { return mac == 1 ? capacity / 2 - 1 : capacity - 1; }
uint8_t  macForId(uint16_t id) { return id < capacity / 2 ? 1 : 2; }
const char* pwKey(uint8_t mac) { return mac == 1 ? "pw1" : "pw2"; }
String nameKey(uint16_t id) { return String("f") + id; }
const char* macNameKey(uint8_t mac) { return mac == 1 ? "mac1" : "mac2"; }

String fingerName(uint16_t id) {
  String k = nameKey(id);
  return prefs.isKey(k.c_str()) ? prefs.getString(k.c_str()) : String();
}
String macName(uint8_t mac) {
  return prefs.isKey(macNameKey(mac)) ? prefs.getString(macNameKey(mac)) : String("Mac ") + mac;
}

bool lockedOut() {
  return lockoutUntil != 0 && (int32_t)(lockoutUntil - millis()) > 0;
}

bool printableAscii(const char* s) {
  for (; *s; ++s) if (*s < 0x20 || *s > 0x7E) return false;
  return true;
}

bool connectSensor() {
  // Pins are set here; finger.begin() is skipped because it would reset them.
  fpSerial.begin(FP_BAUD, SERIAL_8N1, PIN_FP_RX, PIN_FP_TX);
  delay(250);
  if (!finger.verifyPassword()) return false;
  if (finger.getParameters() == FINGERPRINT_OK && finger.capacity >= 2) {
    capacity = finger.capacity;
  }
  return true;
}

bool fingerOn() {
  if (USE_WAKE_PIN) return digitalRead(PIN_FP_WAKE) == (WAKE_ACTIVE_HIGH ? HIGH : LOW);
  return finger.getImage() == FINGERPRINT_OK;
}

void waitForLift(uint32_t timeoutMs = 5000) {
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (finger.getImage() == FINGERPRINT_NOFINGER) return;
    delay(50);
  }
}

// Scan one finger into char buffer `slot`. Retries until a usable image or timeout.
bool capture(uint8_t slot, uint32_t timeoutMs) {
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (finger.getImage() == FINGERPRINT_OK && finger.image2Tz(slot) == FINGERPRINT_OK) return true;
    delay(50);
  }
  return false;
}

// Returns the matched finger ID, or -1.
int identify(uint32_t timeoutMs) {
  if (!capture(1, timeoutMs)) return -1;
  return finger.fingerSearch(1) == FINGERPRINT_OK ? finger.fingerID : -1;
}

uint16_t templateCount() {
  return finger.getTemplateCount() == FINGERPRINT_OK ? finger.templateCount : 0;
}

bool hasPw(uint8_t mac) { return prefs.isKey(pwKey(mac)); }

bool loadPw(uint8_t mac, char* out, size_t n) {
  if (!hasPw(mac)) return false;
  return prefs.getString(pwKey(mac), out, n) > 0 && out[0] != 0;
}

void wakeHost() {
#ifdef HAVE_TUSB
  if (tud_suspended()) {
    tud_remote_wakeup();
    delay(1000);
  }
#endif
  // Shift on its own wakes the display without typing anything.
  Keyboard.press(KEY_LEFT_SHIFT);
  delay(40);
  Keyboard.releaseAll();
  delay(WAKE_DELAY_MS);
}

void typeSecret(const char* s) {
  for (; *s; ++s) {
    Keyboard.write((uint8_t)*s);
    delay(KEY_DELAY_MS);
  }
  delay(60);
  Keyboard.write(KEY_RETURN);
}

// Changes need an enrolled finger, so nobody can plug in a terminal and add
// their own finger or replace a password. Skipped until the first finger is
// enrolled. One touch covers AUTH_WINDOW_MS of further changes.
// On failure this emits the command's error itself.
bool authorize() {
  if (templateCount() == 0) return true;
  if (authUntil != 0 && (int32_t)(authUntil - millis()) > 0) return true;
  emit("auth", "", "Touch an enrolled finger to confirm (10 s)...");
  led(LED_BREATH, C_PURPLE);
  int id = identify(10000);
  if (id < 0) {
    led(LED_FLASH, C_RED, 3);
    waitForLift();
    fail("Not authorised: no enrolled finger was read.");
    return false;
  }
  authUntil = millis() + AUTH_WINDOW_MS;
  emit("auth_ok", kv("id", id), "Confirmed.");
  led(LED_FLASH, C_BLUE, 1);
  waitForLift();
  return true;
}

// Reads a line from the serial port without echoing it.
// Returns its length, or -1 on timeout or if it is longer than n-1.
int readHidden(char* buf, size_t n, uint32_t timeoutMs = 60000) {
  size_t len = 0;
  bool tooLong = false;
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (Serial.available()) {
      int c = Serial.read();
      if (c == '\r' || c == '\n') {
        if (len == 0 && !tooLong) continue;  // leftover line ending
        buf[len] = 0;
        return tooLong ? -1 : (int)len;
      }
      if (c == 8 || c == 127) { if (len) len--; continue; }
      if (len < n - 1) buf[len++] = (char)c; else tooLong = true;
    }
    delay(5);
  }
  buf[0] = 0;
  return -1;
}

// ---------- commands ----------

void cmdHelp() {
  Serial.println(
    "\nCommands:\n"
    "  status            sensor info, enrolled fingers, which passwords are set\n"
    "  setpw 1|2         store the password for Mac 1 or Mac 2 (typed hidden, twice)\n"
    "  enroll 1|2 [name] add a finger that unlocks Mac 1 or Mac 2\n"
    "  name N text       name finger #N, e.g. name 1 Right index\n"
    "  macname 1|2 text  name a Mac, e.g. macname 1 Work MacBook\n"
    "  test              scan a finger and show which Mac it unlocks (types nothing)\n"
    "  delete N          remove finger #N\n"
    "  wipe              remove all fingers, names and both passwords\n"
    "  wake              show the WAKEUP pin level for 10 s (to check polarity)\n"
    "After the first finger is enrolled, setpw/enroll/delete/wipe ask for an enrolled finger.");
}

void cmdStatus() {
  uint16_t count = templateCount();
  String fingers;
  uint16_t found = 0;
  for (uint16_t i = 1; i < capacity && found < count; i++) {
    if (finger.loadModel(i) != FINGERPRINT_OK) continue;
    found++;
    if (wantJson()) {
      if (fingers.length()) fingers += ',';
      fingers += "{" + kv("id", i) + "," + kv("mac", macForId(i)) + "," + ks("name", fingerName(i)) + "}";
    } else {
      String n = fingerName(i);
      fingers += String("  #") + i + " -> " + macName(macForId(i)) + (n.length() ? "  (" + n + ")" : "") + "\n";
    }
  }
  if (wantJson()) {
    String macs;
    for (uint8_t m = 1; m <= 2; m++) {
      if (m > 1) macs += ',';
      macs += "{" + kv("n", m) + "," + ks("name", macName(m)) + "," + kb("pw", hasPw(m)) + "}";
    }
    emit("info", kv("capacity", capacity) + "," + kv("count", count) + "," +
                 kb("locked", lockedOut()) + ",\"macs\":[" + macs + "],\"fingers\":[" + fingers + "]", "");
    ok();
    return;
  }
  Serial.printf("Sensor: OK, capacity %u, %u finger(s) enrolled\n", capacity, count);
  for (uint8_t m = 1; m <= 2; m++) {
    Serial.printf("%s (Mac %u): password %s\n", macName(m).c_str(), m, hasPw(m) ? "set" : "NOT set");
  }
  Serial.print(fingers.length() ? fingers : String("  no fingers enrolled\n"));
}

void cmdSetPw(uint8_t mac) {
  if (!authorize()) return;
  char a[MAX_PW + 1], b[MAX_PW + 1];
  int la, lb;
  if (jsonCmd) {
    // The app asks twice and checks the entries match before sending one line.
    emit("password", kv("mac", mac), "");
    la = readHidden(a, sizeof a);
    memcpy(b, a, sizeof a);
    lb = la;
  } else {
    Serial.printf("Type the %s password and press Enter (nothing is shown):\n", macName(mac).c_str());
    la = readHidden(a, sizeof a);
    Serial.println("Type it again:");
    lb = readHidden(b, sizeof b);
  }
  bool same = la > 0 && la == lb && memcmp(a, b, la) == 0;
  if (!same) {
    fail("Not saved: the entries didn't match, timed out, or were over 64 characters.");
  } else if (!printableAscii(a)) {
    fail("Not saved: only standard US-keyboard characters can be typed.");
  } else {
    prefs.putString(pwKey(mac), a);
    ok(kv("mac", mac), "Saved the " + macName(mac) + " password.");
  }
  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
}

bool validName(const String& s) {
  return s.length() <= MAX_NAME && printableAscii(s.c_str());
}

void cmdEnroll(uint8_t mac, const String& name) {
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  if (!authorize()) return;
  int id = -1;
  for (uint16_t i = firstId(mac); i <= lastId(mac); i++) {
    if (finger.loadModel(i) != FINGERPRINT_OK) { id = i; break; }
  }
  if (id < 0) { fail("No free slots for that Mac."); return; }

  emit("enrolling", kv("id", id) + "," + kv("mac", mac),
       String("Enrolling finger #") + id + " for " + macName(mac) + ".");
  for (uint8_t pass = 1; pass <= 2; pass++) {
    emit("place", kv("step", pass), String("Place the finger on the sensor (") + pass + " of 2)...");
    led(LED_BREATH, C_BLUE);
    if (!capture(pass, 15000)) {
      led(LED_FLASH, C_RED, 3);
      fail("No finger was read. Enrolment cancelled.");
      return;
    }
    if (pass == 1 && finger.fingerSearch(1) == FINGERPRINT_OK) {
      uint16_t dup = finger.fingerID;
      led(LED_FLASH, C_RED, 3);
      waitForLift();
      fail(String("That finger is already enrolled as #") + dup + " for " + macName(macForId(dup)) +
           ". Use a different finger.");
      return;
    }
    led(LED_FLASH, C_BLUE, 1);
    emit("lift", kv("step", pass), "Lift your finger.");
    waitForLift(10000);
    delay(300);
  }
  if (finger.createModel() != FINGERPRINT_OK) {
    led(LED_FLASH, C_RED, 3);
    fail("The two scans didn't match. Try again.");
    return;
  }
  if (finger.storeModel(id) != FINGERPRINT_OK) {
    led(LED_FLASH, C_RED, 3);
    fail("The sensor couldn't save the finger.");
    return;
  }
  if (name.length()) prefs.putString(nameKey(id).c_str(), name);
  led(LED_FLASH, C_BLUE, 3);
  ok(kv("id", id) + "," + kv("mac", mac), String("Saved finger #") + id + " for " + macName(mac) + ".");
}

void cmdName(int id, const String& name) {
  if (id <= 0 || id >= capacity) { fail("Usage: name N text"); return; }
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  if (name.length()) prefs.putString(nameKey(id).c_str(), name);
  else prefs.remove(nameKey(id).c_str());
  ok(kv("id", id), "Named.");
}

void cmdMacName(int mac, const String& name) {
  if (mac != 1 && mac != 2) { fail("Usage: macname 1|2 text"); return; }
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  if (name.length()) prefs.putString(macNameKey(mac), name);
  else prefs.remove(macNameKey(mac));
  ok(kv("mac", mac), "Named.");
}

void cmdTest() {
  emit("touch", "", "Touch the sensor (10 s)...");
  led(LED_BREATH, C_PURPLE);
  int id = identify(10000);
  if (id < 0) {
    led(LED_FLASH, C_RED, 3);
    waitForLift();
    fail("No match.");
    return;
  }
  uint8_t mac = macForId(id);
  led(LED_FLASH, C_BLUE, mac);
  waitForLift();
  String n = fingerName(id);
  ok(kv("id", id) + "," + kv("mac", mac) + "," + ks("name", n),
     String("Finger #") + id + (n.length() ? " (" + n + ")" : "") + " -> " + macName(mac) + ".");
}

void cmdDelete(int id) {
  if (id <= 0 || id >= capacity) { fail("Usage: delete N (see status)"); return; }
  if (!authorize()) return;
  if (finger.deleteModel(id) != FINGERPRINT_OK) { fail("Couldn't delete that finger."); return; }
  prefs.remove(nameKey(id).c_str());
  ok(kv("id", id), "Deleted.");
}

void cmdWipe() {
  if (!authorize()) return;
  finger.emptyDatabase();
  prefs.clear();
  authUntil = 0;
  ok("", "All fingers, names and both passwords removed.");
}

void cmdWake() {
  Serial.println("Touch and release the sensor a few times...");
  int last = -1;
  uint32_t t0 = millis();
  while (millis() - t0 < 10000) {
    int v = digitalRead(PIN_FP_WAKE);
    if (v != last) { Serial.printf("WAKEUP pin: %s\n", v ? "HIGH" : "LOW"); last = v; }
    delay(20);
  }
  Serial.println("WAKE_ACTIVE_HIGH should be true if the pin goes HIGH when touched, false if LOW.");
}

void runCommand(String line, bool fromApp) {
  line.trim();
  if (line.isEmpty()) return;
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? String() : line.substring(sp + 1);
  arg.trim();
  cmd.toLowerCase();
  // Second argument (names), e.g. "enroll 1 Right index".
  int sp2 = arg.indexOf(' ');
  long n = arg.toInt();
  String rest = sp2 < 0 ? String() : arg.substring(sp2 + 1);
  rest.trim();

  inCommand = true;
  jsonCmd = fromApp;
  if (fromApp) appMode = true;

  if (cmd == "help") { cmdHelp(); if (fromApp) ok(); }
  else if (cmd == "hello") ok(ks("fw", "touch-id 2") + "," + kb("sensor", sensorOk), "Hello.");
  else if (cmd == "wake") { cmdWake(); if (fromApp) ok(); }
  else if (!sensorOk) fail("Sensor not connected. Check the wiring.");
  else if (cmd == "status" || cmd == "info") cmdStatus();
  else if (cmd == "test")    cmdTest();
  else if (cmd == "wipe")    cmdWipe();
  else if (cmd == "delete")  cmdDelete((int)n);
  else if (cmd == "name")    cmdName((int)n, rest);
  else if (cmd == "macname") cmdMacName((int)n, rest);
  else if (cmd == "setpw"  && (n == 1 || n == 2)) cmdSetPw((uint8_t)n);
  else if (cmd == "enroll" && (n == 1 || n == 2)) cmdEnroll((uint8_t)n, rest);
  else fail("Unknown command. Type help.");

  led(LED_OFF, C_BLUE);
  inCommand = false;
  jsonCmd = false;
}

void handleSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (cmdLine.length()) {
        bool fromApp = lineIsApp;
        String line = fromApp ? cmdLine.substring(1) : cmdLine;
        cmdLine = "";
        lineIsApp = false;
        if (!fromApp) Serial.println();
        runCommand(line, fromApp);
        if (!fromApp) Serial.print("> ");
      }
    } else if (c == 8 || c == 127) {
      if (cmdLine.length()) {
        cmdLine.remove(cmdLine.length() - 1);
        if (!lineIsApp) Serial.print("\b \b");
      }
    } else if (cmdLine.length() < 100) {
      if (cmdLine.isEmpty()) lineIsApp = (c == '@');
      cmdLine += c;
      if (!lineIsApp) Serial.print(c);  // echo typed commands (never passwords)
    }
  }
}

// ---------- unlock ----------

void handleTouch() {
  if (!fingerOn()) return;

  if (lockedOut()) {
    led(LED_FLASH, C_RED, 2);
    emit("lockout", "", "");
    waitForLift();
    return;
  }

  led(LED_ON, C_PURPLE);
  int id = identify(1500);
  if (id < 0) {
    bool nowLocked = false;
    if (++failCount >= MAX_FAILS) {
      failCount = 0;
      lockoutUntil = millis() + LOCKOUT_MS;
      nowLocked = true;
    }
    emit("denied", kb("locked", nowLocked),
         nowLocked ? "Too many failed scans: locked for 30 seconds." : "");
    led(LED_FLASH, C_RED, 3);
    waitForLift();
    return;
  }
  failCount = 0;

  uint8_t mac = macForId(id);
  char pw[MAX_PW + 1] = {0};
  if (!loadPw(mac, pw, sizeof pw)) {
    emit("nopw", kv("id", id) + "," + kv("mac", mac),
         String("Finger #") + id + " is for " + macName(mac) + ", but no password is set (setpw " + mac + ").");
    led(LED_FLASH, C_RED, 5);
    waitForLift();
    return;
  }

  led(LED_FLASH, C_BLUE, mac);  // 1 blink = Mac 1, 2 blinks = Mac 2
  wakeHost();
  typeSecret(pw);
  memset(pw, 0, sizeof pw);
  emit("unlock", kv("id", id) + "," + kv("mac", mac) + "," + ks("name", fingerName(id)),
       String("Finger #") + id + " matched: typed the " + macName(mac) + " password.");
  waitForLift();
  led(LED_OFF, C_BLUE);
}

// ---------- Arduino ----------

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(100);  // don't stall for long if a terminal isn't reading
  USB.productName("Fingerprint Unlock");
  USB.manufacturerName("DIY");
  Keyboard.begin();
  USB.begin();

  prefs.begin("fpunlock", false);
  pinMode(PIN_FP_WAKE, WAKE_ACTIVE_HIGH ? INPUT_PULLDOWN : INPUT_PULLUP);

  sensorOk = connectSensor();
  if (sensorOk) {
    led(LED_FLASH, C_BLUE, 2);
    delay(600);
    led(LED_OFF, C_BLUE);
  }
}

void loop() {
  handleSerial();

  if (!sensorOk) {
    if (millis() - lastRetry > 3000) {
      lastRetry = millis();
      sensorOk = connectSensor();
      emit(sensorOk ? "sensor_ok" : "sensor_missing", "",
           sensorOk ? "Fingerprint sensor connected."
                    : "Fingerprint sensor not found: check yellow->GPIO1, green->GPIO2, power.");
    }
    return;
  }

  handleTouch();
  delay(USE_WAKE_PIN ? 20 : 150);
}
