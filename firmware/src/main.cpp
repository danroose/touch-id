// Fingerprint unlock for two Macs behind a KVM switch.
//
// The ESP32-S3 acts as a USB keyboard. The KVM switch routes it to whichever
// Mac is selected. Each enrolled finger belongs to Mac 1 or Mac 2; a match
// types that Mac's password and presses Return.
//
// Hardware: ESP32-S3 Super Mini + R503-style 6-wire fingerprint sensor.
// Setup commands run over the USB serial port (type `help`).

#include <Arduino.h>
#include <Preferences.h>
#include <Adafruit_Fingerprint.h>
#include "USB.h"
#include "USBHIDKeyboard.h"
#if __has_include("tusb.h")
#include "tusb.h"
#define HAVE_TUSB 1
#endif

// ===== Wiring (matches the soldering diagram) =====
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
constexpr size_t   MAX_PW           = 64;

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
uint32_t lastRetry    = 0;
String   cmdLine;

// ---------- helpers ----------

void led(uint8_t mode, uint8_t color, uint8_t count = 0, uint8_t speed = 80) {
  if (sensorOk) finger.LEDcontrol(mode, speed, color, count);
}

// Fingers 1..capacity/2-1 unlock Mac 1; the upper half unlocks Mac 2.
uint16_t firstId(uint8_t mac) { return mac == 1 ? 1 : capacity / 2; }
uint16_t lastId(uint8_t mac)  { return mac == 1 ? capacity / 2 - 1 : capacity - 1; }
uint8_t  macForId(uint16_t id) { return id < capacity / 2 ? 1 : 2; }
const char* pwKey(uint8_t mac) { return mac == 1 ? "pw1" : "pw2"; }

bool lockedOut() {
  return lockoutUntil != 0 && (int32_t)(lockoutUntil - millis()) > 0;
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

// Admin commands need an enrolled finger, so nobody can plug in a terminal
// and add their own finger or replace a password. Skipped until the first
// finger is enrolled.
bool authorize() {
  if (finger.getTemplateCount() == FINGERPRINT_OK && finger.templateCount == 0) return true;
  Serial.println("Touch an enrolled finger to confirm (10 s)...");
  led(LED_BREATH, C_PURPLE);
  int id = identify(10000);
  if (id < 0) {
    Serial.println("Not authorised.");
    led(LED_FLASH, C_RED, 3);
    waitForLift();
    return false;
  }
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

bool printableAscii(const char* s) {
  for (; *s; ++s) if (*s < 0x20 || *s > 0x7E) return false;
  return true;
}

// ---------- commands ----------

void cmdHelp() {
  Serial.println(
    "\nCommands:\n"
    "  status      sensor info, enrolled fingers, which passwords are set\n"
    "  setpw 1|2   store the password for Mac 1 or Mac 2 (typed hidden, twice)\n"
    "  enroll 1|2  add a finger that unlocks Mac 1 or Mac 2\n"
    "  test        scan a finger and show which Mac it unlocks (types nothing)\n"
    "  delete N    remove finger #N\n"
    "  wipe        remove all fingers and both passwords\n"
    "  wake        show the WAKEUP pin level for 10 s (to check polarity)\n"
    "After the first finger is enrolled, setpw/enroll/delete/wipe ask for an enrolled finger.");
}

void cmdStatus() {
  if (!sensorOk) { Serial.println("Sensor: not connected."); return; }
  finger.getTemplateCount();
  Serial.printf("Sensor: OK, capacity %u, %u finger(s) enrolled\n", capacity, finger.templateCount);
  for (uint8_t mac = 1; mac <= 2; mac++) {
    Serial.printf("Mac %u: password %s; fingers:", mac, hasPw(mac) ? "set" : "NOT set");
    bool any = false;
    for (uint16_t i = firstId(mac); i <= lastId(mac); i++) {
      if (finger.loadModel(i) == FINGERPRINT_OK) { Serial.printf(" #%u", i); any = true; }
    }
    Serial.println(any ? "" : " none");
  }
}

void cmdSetPw(uint8_t mac) {
  if (!authorize()) return;
  char a[MAX_PW + 1], b[MAX_PW + 1];
  Serial.printf("Type the Mac %u password and press Enter (nothing is shown):\n", mac);
  int la = readHidden(a, sizeof a);
  Serial.println("Type it again:");
  int lb = readHidden(b, sizeof b);
  bool same = la > 0 && la == lb && memcmp(a, b, la) == 0;
  if (!same) {
    Serial.println("Not saved: the two entries didn't match, timed out, or were over 64 characters.");
  } else if (!printableAscii(a)) {
    Serial.println("Not saved: only standard US-keyboard characters can be typed.");
  } else {
    prefs.putString(pwKey(mac), a);
    Serial.printf("Saved the Mac %u password.\n", mac);
  }
  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
}

void cmdEnroll(uint8_t mac) {
  if (!authorize()) return;
  int id = -1;
  for (uint16_t i = firstId(mac); i <= lastId(mac); i++) {
    if (finger.loadModel(i) != FINGERPRINT_OK) { id = i; break; }
  }
  if (id < 0) { Serial.println("No free slots for that Mac."); return; }

  Serial.printf("Enrolling finger #%d for Mac %u.\n", id, mac);
  for (uint8_t pass = 1; pass <= 2; pass++) {
    Serial.printf("Place the finger on the sensor (%u of 2)...\n", pass);
    led(LED_BREATH, C_BLUE);
    if (!capture(pass, 15000)) {
      Serial.println("No finger read. Enrolment cancelled.");
      led(LED_FLASH, C_RED, 3);
      return;
    }
    if (pass == 1 && finger.fingerSearch(1) == FINGERPRINT_OK) {
      Serial.printf("That finger is already enrolled as #%u for Mac %u. Use a different finger.\n",
                    finger.fingerID, macForId(finger.fingerID));
      led(LED_FLASH, C_RED, 3);
      waitForLift();
      return;
    }
    led(LED_FLASH, C_BLUE, 1);
    Serial.println("Lift your finger.");
    waitForLift(10000);
    delay(300);
  }
  if (finger.createModel() != FINGERPRINT_OK) {
    Serial.println("The two scans didn't match. Run enroll again.");
    led(LED_FLASH, C_RED, 3);
    return;
  }
  if (finger.storeModel(id) != FINGERPRINT_OK) {
    Serial.println("The sensor couldn't save the finger.");
    led(LED_FLASH, C_RED, 3);
    return;
  }
  Serial.printf("Saved finger #%d for Mac %u.\n", id, mac);
  led(LED_FLASH, C_BLUE, 3);
}

void cmdTest() {
  Serial.println("Touch the sensor (10 s)...");
  led(LED_BREATH, C_PURPLE);
  int id = identify(10000);
  if (id < 0) { Serial.println("No match."); led(LED_FLASH, C_RED, 3); }
  else { Serial.printf("Finger #%d -> Mac %u.\n", id, macForId(id)); led(LED_FLASH, C_BLUE, macForId(id)); }
  waitForLift();
}

void cmdDelete(int id) {
  if (id <= 0 || id >= capacity) { Serial.println("Usage: delete N (see status)"); return; }
  if (!authorize()) return;
  Serial.println(finger.deleteModel(id) == FINGERPRINT_OK ? "Deleted." : "Couldn't delete that finger.");
}

void cmdWipe() {
  if (!authorize()) return;
  finger.emptyDatabase();
  prefs.clear();
  Serial.println("All fingers and both passwords removed.");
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

void runCommand(String line) {
  line.trim();
  if (line.isEmpty()) return;
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? String() : line.substring(sp + 1);
  arg.trim();
  cmd.toLowerCase();
  long n = arg.toInt();

  if (cmd == "help") { cmdHelp(); return; }
  if (cmd == "wake") { cmdWake(); return; }
  if (!sensorOk) { Serial.println("Sensor not connected. Check wiring, then type status."); return; }

  if      (cmd == "status") cmdStatus();
  else if (cmd == "test")   cmdTest();
  else if (cmd == "wipe")   cmdWipe();
  else if (cmd == "delete") cmdDelete((int)n);
  else if ((cmd == "setpw" || cmd == "enroll") && (n == 1 || n == 2)) {
    if (cmd == "setpw") cmdSetPw((uint8_t)n); else cmdEnroll((uint8_t)n);
  }
  else Serial.println("Unknown command. Type help.");
  led(LED_OFF, C_BLUE);
}

void handleSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (cmdLine.length()) {
        Serial.println();
        String line = cmdLine;
        cmdLine = "";
        runCommand(line);
        Serial.print("> ");
      }
    } else if (c == 8 || c == 127) {
      if (cmdLine.length()) { cmdLine.remove(cmdLine.length() - 1); Serial.print("\b \b"); }
    } else if (cmdLine.length() < 80) {
      cmdLine += c;
      Serial.print(c);  // echo commands (passwords are never echoed)
    }
  }
}

// ---------- unlock ----------

void handleTouch() {
  if (!fingerOn()) return;

  if (lockedOut()) {
    led(LED_FLASH, C_RED, 2);
    waitForLift();
    return;
  }

  led(LED_ON, C_PURPLE);
  int id = identify(1500);
  if (id < 0) {
    if (++failCount >= MAX_FAILS) {
      failCount = 0;
      lockoutUntil = millis() + LOCKOUT_MS;
      Serial.println("Too many failed scans: locked for 30 seconds.");
    }
    led(LED_FLASH, C_RED, 3);
    waitForLift();
    return;
  }
  failCount = 0;

  uint8_t mac = macForId(id);
  char pw[MAX_PW + 1] = {0};
  if (!loadPw(mac, pw, sizeof pw)) {
    Serial.printf("Finger #%d is for Mac %u, but no password is set (setpw %u).\n", id, mac, mac);
    led(LED_FLASH, C_RED, 5);
    waitForLift();
    return;
  }

  led(LED_FLASH, C_BLUE, mac);  // 1 blink = Mac 1, 2 blinks = Mac 2
  wakeHost();
  typeSecret(pw);
  memset(pw, 0, sizeof pw);
  Serial.printf("Finger #%d matched: typed the Mac %u password.\n", id, mac);
  waitForLift();
  led(LED_OFF, C_BLUE);
}

// ---------- Arduino ----------

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never block when no terminal is open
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
      Serial.println(sensorOk ? "Fingerprint sensor connected."
                              : "Fingerprint sensor not found: check yellow->GPIO1, green->GPIO2, power.");
    }
    return;
  }

  handleTouch();
  delay(USE_WAKE_PIN ? 20 : 150);
}
