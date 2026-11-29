// Fingerprint unlock for computers behind a KVM switch.
//
// The ESP32-S3 acts as a USB keyboard. The KVM switch routes it to whichever
// computer is selected. You add up to MAX_COMPUTERS computers, each with a
// name and a login password, and assign each enrolled finger to one of them.
// A match types that computer's password and presses Return.
//
// Hardware: ESP32-S3 Super Mini + R503-style 6-wire fingerprint sensor.
//
// Setup happens over the USB serial port, two ways:
//   - a person types commands (`help`), and gets plain-text answers
//   - the web manager app (app/) sends the same commands prefixed with `@`,
//     and gets one JSON object per line. Every @command ends with an
//     {"event":"ok"} or {"event":"error"} line.
//
// Stored in NVS (namespace "fpunlock"):
//   c<N>n  name of computer N (its presence means computer N exists)
//   c<N>p  password of computer N
//   m<ID>  computer number that finger ID unlocks
//   f<ID>  name of finger ID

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
constexpr int PIN_FP_TX   = 2;  // ESP32 transmits -> sensor pin 4 RXD (brown)
constexpr int PIN_FP_WAKE = 4;  // sensor pin 5 WAKEUP (blue)

// ===== Settings =====
constexpr bool     USE_WAKE_PIN     = true;   // false = poll the sensor instead
constexpr bool     WAKE_ACTIVE_HIGH = false;  // this project's R503 pulls WAKEUP low on touch; flip if `wake` shows the opposite
constexpr uint32_t FP_BAUD          = 57600;
constexpr uint32_t WAKE_DELAY_MS    = 1200;   // time for the lock screen to appear
constexpr uint32_t KEY_DELAY_MS     = 12;     // pause between typed characters
constexpr uint8_t  MAX_FAILS        = 5;      // failed scans before a lockout
constexpr uint32_t LOCKOUT_MS       = 30000;
constexpr uint32_t AUTH_WINDOW_MS   = 120000; // one confirming touch covers 2 minutes of changes
constexpr uint8_t  MAX_COMPUTERS    = 8;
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

// ---------- storage ----------

String compKey(uint8_t c, char field) { return String("c") + c + field; }
String fingerNameKey(uint16_t id) { return String("f") + id; }
String fingerMapKey(uint16_t id) { return String("m") + id; }

bool computerExists(long c) {
  return c >= 1 && c <= MAX_COMPUTERS && prefs.isKey(compKey(c, 'n').c_str());
}
String computerName(uint8_t c) {
  return computerExists(c) ? prefs.getString(compKey(c, 'n').c_str()) : String("Computer ") + c;
}
bool hasPw(uint8_t c) { return prefs.isKey(compKey(c, 'p').c_str()); }
bool loadPw(uint8_t c, char* out, size_t n) {
  if (!hasPw(c)) return false;
  return prefs.getString(compKey(c, 'p').c_str(), out, n) > 0 && out[0] != 0;
}

uint8_t fingerComputer(uint16_t id) {
  String k = fingerMapKey(id);
  return prefs.isKey(k.c_str()) ? prefs.getUChar(k.c_str(), 0) : 0;
}
String fingerName(uint16_t id) {
  String k = fingerNameKey(id);
  return prefs.isKey(k.c_str()) ? prefs.getString(k.c_str()) : String();
}
void forgetFinger(uint16_t id) {
  prefs.remove(fingerNameKey(id).c_str());
  prefs.remove(fingerMapKey(id).c_str());
}

// ---------- helpers ----------

void led(uint8_t mode, uint8_t color, uint8_t count = 0, uint8_t speed = 80) {
  if (sensorOk) finger.LEDcontrol(mode, speed, color, count);
}

bool lockedOut() {
  return lockoutUntil != 0 && (int32_t)(lockoutUntil - millis()) > 0;
}

bool printableAscii(const char* s) {
  for (; *s; ++s) if (*s < 0x20 || *s > 0x7E) return false;
  return true;
}
bool validName(const String& s) {
  return s.length() <= MAX_NAME && printableAscii(s.c_str());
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

bool fingerExists(long id) {
  return id >= 1 && id < capacity && finger.loadModel(id) == FINGERPRINT_OK;
}

// Calls fn(id) for every enrolled finger.
template <typename F>
void forEachFinger(F fn) {
  uint16_t count = templateCount();
  uint16_t found = 0;
  for (uint16_t i = 1; i < capacity && found < count; i++) {
    if (finger.loadModel(i) != FINGERPRINT_OK) continue;
    found++;
    fn(i);
  }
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
    "\nComputers:\n"
    "  add [name]          add a computer, e.g. add Work MacBook\n"
    "  rename C text       rename computer C\n"
    "  setpw C             store computer C's login password (typed hidden, twice)\n"
    "  remove C            remove computer C, its password and its fingers\n"
    "Fingers:\n"
    "  enroll C [name]     add a finger that unlocks computer C, e.g. enroll 1 Right index\n"
    "  name N text         name finger #N\n"
    "  assign N C          make finger #N unlock computer C instead\n"
    "  delete N            remove finger #N\n"
    "Other:\n"
    "  status              computers, fingers and which passwords are set\n"
    "  test                scan a finger and show which computer it unlocks (types nothing)\n"
    "  wipe                remove everything\n"
    "  wake                show the WAKEUP pin level for 10 s (to check polarity)\n"
    "After the first finger is enrolled, changes to passwords and fingers ask for an enrolled finger.");
}

void cmdStatus() {
  uint16_t count = templateCount();
  if (wantJson()) {
    String comps;
    for (uint8_t c = 1; c <= MAX_COMPUTERS; c++) {
      if (!computerExists(c)) continue;
      if (comps.length()) comps += ',';
      comps += "{" + kv("n", c) + "," + ks("name", computerName(c)) + "," + kb("pw", hasPw(c)) + "}";
    }
    String fingers;
    forEachFinger([&](uint16_t id) {
      if (fingers.length()) fingers += ',';
      fingers += "{" + kv("id", id) + "," + kv("computer", fingerComputer(id)) + "," +
                 ks("name", fingerName(id)) + "}";
    });
    emit("info", kv("capacity", capacity) + "," + kv("count", count) + "," +
                 kv("max", MAX_COMPUTERS) + "," + kb("locked", lockedOut()) +
                 ",\"computers\":[" + comps + "],\"fingers\":[" + fingers + "]", "");
    ok();
    return;
  }
  Serial.printf("Sensor: OK, capacity %u, %u finger(s) enrolled\n", capacity, count);
  bool anyComp = false;
  for (uint8_t c = 1; c <= MAX_COMPUTERS; c++) {
    if (!computerExists(c)) continue;
    anyComp = true;
    Serial.printf("Computer %u: %s, password %s\n", c, computerName(c).c_str(), hasPw(c) ? "set" : "NOT set");
  }
  if (!anyComp) Serial.println("No computers yet. Add one with: add Work MacBook");
  forEachFinger([&](uint16_t id) {
    uint8_t c = fingerComputer(id);
    String n = fingerName(id);
    Serial.printf("  finger #%u -> %s%s\n", id,
                  computerExists(c) ? computerName(c).c_str() : "(not assigned)",
                  n.length() ? ("  (" + n + ")").c_str() : "");
  });
}

void cmdAdd(const String& name) {
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  uint8_t c = 0;
  for (uint8_t i = 1; i <= MAX_COMPUTERS; i++) if (!computerExists(i)) { c = i; break; }
  if (!c) { fail(String("You can have up to ") + MAX_COMPUTERS + " computers."); return; }
  prefs.putString(compKey(c, 'n').c_str(), name.length() ? name : String("Computer ") + c);
  ok(kv("computer", c), String("Added computer ") + c + ": " + computerName(c) + ".");
}

void cmdRename(long c, const String& name) {
  if (!computerExists(c)) { fail("No such computer. See status."); return; }
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  prefs.putString(compKey(c, 'n').c_str(), name.length() ? name : String("Computer ") + c);
  ok(kv("computer", c), "Renamed.");
}

void cmdRemove(long c) {
  if (!computerExists(c)) { fail("No such computer. See status."); return; }
  if (!authorize()) return;
  uint16_t removed = 0;
  forEachFinger([&](uint16_t id) {
    if (fingerComputer(id) != c) return;
    if (finger.deleteModel(id) == FINGERPRINT_OK) { forgetFinger(id); removed++; }
  });
  prefs.remove(compKey(c, 'p').c_str());
  prefs.remove(compKey(c, 'n').c_str());
  ok(kv("computer", c) + "," + kv("fingers", removed),
     String("Removed the computer and ") + removed + " finger(s).");
}

void cmdSetPw(long c) {
  if (!computerExists(c)) { fail("No such computer. See status."); return; }
  if (!authorize()) return;
  char a[MAX_PW + 1], b[MAX_PW + 1];
  int la, lb;
  if (jsonCmd) {
    // The app asks twice and checks the entries match before sending one line.
    emit("password", kv("computer", c), "");
    la = readHidden(a, sizeof a);
    memcpy(b, a, sizeof a);
    lb = la;
  } else {
    Serial.printf("Type the %s password and press Enter (nothing is shown):\n", computerName(c).c_str());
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
    prefs.putString(compKey(c, 'p').c_str(), a);
    ok(kv("computer", c), "Saved the " + computerName(c) + " password.");
  }
  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
}

void cmdEnroll(long c, const String& name) {
  if (!computerExists(c)) { fail("No such computer. Add one first (add Work MacBook)."); return; }
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  if (!authorize()) return;
  int id = -1;
  for (uint16_t i = 1; i < capacity; i++) {
    if (finger.loadModel(i) != FINGERPRINT_OK) { id = i; break; }
  }
  if (id < 0) { fail("The sensor is full."); return; }

  emit("enrolling", kv("id", id) + "," + kv("computer", c),
       String("Enrolling finger #") + id + " for " + computerName(c) + ".");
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
      uint8_t dc = fingerComputer(dup);
      led(LED_FLASH, C_RED, 3);
      waitForLift();
      fail(String("That finger is already enrolled as #") + dup +
           (computerExists(dc) ? " for " + computerName(dc) : String()) + ". Use a different finger.");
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
  forgetFinger(id);  // clear anything left over in this slot
  prefs.putUChar(fingerMapKey(id).c_str(), (uint8_t)c);
  if (name.length()) prefs.putString(fingerNameKey(id).c_str(), name);
  led(LED_FLASH, C_BLUE, 3);
  ok(kv("id", id) + "," + kv("computer", c),
     String("Saved finger #") + id + " for " + computerName(c) + ".");
}

void cmdName(long id, const String& name) {
  if (!fingerExists(id)) { fail("No such finger. See status."); return; }
  if (!validName(name)) { fail("Names can be up to 24 plain characters."); return; }
  if (name.length()) prefs.putString(fingerNameKey(id).c_str(), name);
  else prefs.remove(fingerNameKey(id).c_str());
  ok(kv("id", id), "Named.");
}

void cmdAssign(long id, long c) {
  if (!fingerExists(id)) { fail("No such finger. See status."); return; }
  if (!computerExists(c)) { fail("No such computer. See status."); return; }
  if (!authorize()) return;
  prefs.putUChar(fingerMapKey(id).c_str(), (uint8_t)c);
  ok(kv("id", id) + "," + kv("computer", c),
     String("Finger #") + id + " now unlocks " + computerName(c) + ".");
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
  uint8_t c = fingerComputer(id);
  if (!computerExists(c)) c = 0;
  led(LED_FLASH, c ? C_BLUE : C_PURPLE, c ? c : 1);
  waitForLift();
  String n = fingerName(id);
  ok(kv("id", id) + "," + kv("computer", c) + "," + ks("name", n),
     String("Finger #") + id + (n.length() ? " (" + n + ")" : "") + " -> " +
     (c ? computerName(c) : String("not assigned to a computer")) + ".");
}

void cmdDelete(long id) {
  if (!fingerExists(id)) { fail("No such finger. See status."); return; }
  if (!authorize()) return;
  if (finger.deleteModel(id) != FINGERPRINT_OK) { fail("Couldn't delete that finger."); return; }
  forgetFinger(id);
  ok(kv("id", id), "Deleted.");
}

void cmdWipe() {
  if (!authorize()) return;
  finger.emptyDatabase();
  prefs.clear();
  authUntil = 0;
  ok("", "All computers, fingers, names and passwords removed.");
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
  // First argument as a number, and the text after it, e.g. "enroll 1 Right index".
  long n = arg.toInt();
  int sp2 = arg.indexOf(' ');
  String rest = sp2 < 0 ? String() : arg.substring(sp2 + 1);
  rest.trim();

  inCommand = true;
  jsonCmd = fromApp;
  if (fromApp) appMode = true;

  if (cmd == "help") { cmdHelp(); if (fromApp) ok(); }
  else if (cmd == "hello") ok(ks("fw", "touch-id 3") + "," + kb("sensor", sensorOk), "Hello.");
  else if (cmd == "wake") { cmdWake(); if (fromApp) ok(); }
  else if (!sensorOk) fail("Sensor not connected. Check the wiring.");
  else if (cmd == "status" || cmd == "info") cmdStatus();
  else if (cmd == "add")     cmdAdd(arg);
  else if (cmd == "rename")  cmdRename(n, rest);
  else if (cmd == "remove")  cmdRemove(n);
  else if (cmd == "setpw")   cmdSetPw(n);
  else if (cmd == "enroll")  cmdEnroll(n, rest);
  else if (cmd == "name")    cmdName(n, rest);
  else if (cmd == "assign")  cmdAssign(n, rest.toInt());
  else if (cmd == "delete")  cmdDelete(n);
  else if (cmd == "test")    cmdTest();
  else if (cmd == "wipe")    cmdWipe();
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

  // Confirm with the sensor itself, so a noisy or wrongly set WAKEUP line
  // never counts as a failed scan.
  if (!capture(1, 1500)) return;

  if (lockedOut()) {
    led(LED_FLASH, C_RED, 2);
    emit("lockout", "", "");
    waitForLift();
    return;
  }

  led(LED_ON, C_PURPLE);
  int id = finger.fingerSearch(1) == FINGERPRINT_OK ? finger.fingerID : -1;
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

  uint8_t c = fingerComputer(id);
  char pw[MAX_PW + 1] = {0};
  if (!computerExists(c) || !loadPw(c, pw, sizeof pw)) {
    emit("nopw", kv("id", id) + "," + kv("computer", computerExists(c) ? c : 0),
         String("Finger #") + id + " matched, but " +
         (computerExists(c) ? computerName(c) + " has no password set." : String("it isn't assigned to a computer.")));
    led(LED_FLASH, C_RED, 5);
    waitForLift();
    return;
  }

  led(LED_FLASH, C_BLUE, c);  // blinks = computer number
  wakeHost();
  typeSecret(pw);
  memset(pw, 0, sizeof pw);
  emit("unlock", kv("id", id) + "," + kv("computer", c) + "," + ks("name", fingerName(id)),
       String("Finger #") + id + " matched: typed the " + computerName(c) + " password.");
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
                    : "Fingerprint sensor not found: check yellow->GPIO1, brown->GPIO2, power.");
    }
    return;
  }

  handleTouch();
  delay(USE_WAKE_PIN ? 20 : 150);
}
