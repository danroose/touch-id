#ifdef TOUCHID_BLE

#include "ble_kbd.h"
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <Preferences.h>

namespace blekbd {

namespace {

constexpr uint8_t  MAXC          = 8;
constexpr uint16_t NO_CONN       = BLE_HS_CONN_HANDLE_NONE;
constexpr uint16_t APPEARANCE_KB = 0x03C1;  // HID keyboard
constexpr uint8_t  REPORT_ID     = 1;

// Standard keyboard: 8 modifier bits, a reserved byte, 6 key slots, plus the
// LED output report hosts expect a keyboard to have.
uint8_t REPORT_MAP[] = {  // not const: setReportMap() takes a non-const pointer
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,        // Usage Page (Desktop), Usage (Keyboard), Collection (App)
  0x85, REPORT_ID,                           //   Report ID
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,        //   Usage Page (Keys), modifiers E0..E7
  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,  // 8 x 1 bit, Input (Var)
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,        //   reserved byte, Input (Const)
  0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,  // 5 LEDs, Output
  0x95, 0x01, 0x75, 0x03, 0x91, 0x01,        //   LED padding
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,  // 6 key slots, Input (Array)
  0xC0,
};

Preferences          store;          // namespace "fpble": a<N> = identity address, t<N> = its type
NimBLEServer*        server = nullptr;
NimBLEHIDDevice*     hid    = nullptr;
NimBLECharacteristic* input = nullptr;
uint8_t              maxComputers = MAXC;

portMUX_TYPE         mux = portMUX_INITIALIZER_UNLOCKED;
volatile uint16_t    connFor[MAXC + 1];     // connection handle per computer
volatile uint8_t     pairFor      = 0;      // computer waiting to pair, 0 = window closed
volatile uint32_t    pairUntil    = 0;
volatile int         pairResult   = -1;
volatile bool        wantAdvertise = false;

String addrKey(char kind, uint8_t c) { return String(kind) + c; }

bool hasBond(uint8_t c) { return store.isKey(addrKey('a', c).c_str()); }

NimBLEAddress storedAddress(uint8_t c) {
  return NimBLEAddress(std::string(store.getString(addrKey('a', c).c_str()).c_str()),
                       store.getUChar(addrKey('t', c).c_str(), 0));
}

// The computer this peer was paired as, or 0.
uint8_t computerFor(const NimBLEAddress& id) {
  for (uint8_t c = 1; c <= maxComputers; c++) {
    if (hasBond(c) && storedAddress(c) == id) return c;
  }
  return 0;
}

bool anyBond() {
  for (uint8_t c = 1; c <= maxComputers; c++) if (hasBond(c)) return true;
  return false;
}

// Advertise only when someone may connect: a paired computer, or an open pairing window.
void updateAdvertising() {
  bool want = pairFor != 0 || anyBond();
  bool room = server && server->getConnectedCount() < CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
  auto* adv = NimBLEDevice::getAdvertising();
  if (want && room) { if (!adv->isAdvertising()) adv->start(); }
  else if (adv->isAdvertising()) adv->stop();
}

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo&) override {
    wantAdvertise = true;  // keep advertising for the other computers
  }

  void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int) override {
    portENTER_CRITICAL(&mux);
    for (uint8_t c = 1; c <= MAXC; c++) if (connFor[c] == info.getConnHandle()) connFor[c] = NO_CONN;
    portEXIT_CRITICAL(&mux);
    wantAdvertise = true;
  }

  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    uint16_t h = info.getConnHandle();
    if (!info.isEncrypted()) { server->disconnect(h); return; }
    NimBLEAddress id = info.getIdAddress();
    uint8_t c = computerFor(id);

    if (!c) {
      // A new bond. Keep it only while a pairing window is open.
      uint8_t want = pairFor;
      if (want && (int32_t)(pairUntil - millis()) > 0) {
        if (hasBond(want)) NimBLEDevice::deleteBond(storedAddress(want));
        store.putString(addrKey('a', want).c_str(), id.toString().c_str());
        store.putUChar(addrKey('t', want).c_str(), id.getType());
        c = want;
        pairFor = 0;
        pairResult = want;
      } else {
        NimBLEDevice::deleteBond(id);
        server->disconnect(h);
        return;
      }
    }
    portENTER_CRITICAL(&mux);
    connFor[c] = h;
    portEXIT_CRITICAL(&mux);
  }
} serverCallbacks;

bool send(uint8_t c, uint8_t mods, uint8_t key) {
  uint16_t h = connFor[c];
  if (h == NO_CONN || !input) return false;
  uint8_t report[8] = {mods, 0, key, 0, 0, 0, 0, 0};
  // A notification can fail if the radio's buffers are full; retry briefly.
  for (int i = 0; i < 20; i++) {
    if (input->notify(report, sizeof report, h)) return true;
    delay(5);
  }
  return false;
}

// US layout. Returns false for characters a US keyboard can't type.
bool asciiToKey(char ch, uint8_t& key, bool& shift) {
  static const char* SHIFTED_DIGITS = ")!@#$%^&*(";
  static const char  PUNCT[]   = "-=[]\\;'`,./";
  static const char  PUNCT_S[] = "_+{}|:\"~<>?";
  static const uint8_t PUNCT_KEYS[] = {0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38};
  shift = false;
  if (ch >= 'a' && ch <= 'z') { key = 0x04 + (ch - 'a'); return true; }
  if (ch >= 'A' && ch <= 'Z') { key = 0x04 + (ch - 'A'); shift = true; return true; }
  if (ch >= '1' && ch <= '9') { key = 0x1E + (ch - '1'); return true; }
  if (ch == '0') { key = 0x27; return true; }
  if (ch == ' ') { key = 0x2C; return true; }
  if (ch == '\n') { key = 0x28; return true; }
  for (uint8_t i = 0; i < 10; i++) {
    if (SHIFTED_DIGITS[i] == ch) { key = i == 0 ? 0x27 : 0x1E + (i - 1); shift = true; return true; }
  }
  for (uint8_t i = 0; i < sizeof PUNCT_KEYS; i++) {
    if (PUNCT[i] == ch)   { key = PUNCT_KEYS[i]; return true; }
    if (PUNCT_S[i] == ch) { key = PUNCT_KEYS[i]; shift = true; return true; }
  }
  return false;
}

}  // namespace

bool enabled() { return server != nullptr; }

void begin(const char* deviceName, uint8_t maxComps) {
  maxComputers = min<uint8_t>(maxComps, MAXC);
  for (uint8_t c = 0; c <= MAXC; c++) connFor[c] = NO_CONN;
  store.begin("fpble", false);

  NimBLEDevice::init(deviceName);
  // Bonded, LE Secure Connections, "Just Works" (the board has no display or
  // keypad). Pairing is only accepted inside a window opened by `pair C`,
  // which itself needs an enrolled finger.
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setPower(3);  // dBm: a desk-length link doesn't need more

  // Drop bonds the computer list doesn't know about (e.g. left over from a crash mid-pairing).
  for (int i = NimBLEDevice::getNumBonds() - 1; i >= 0; i--) {
    NimBLEAddress a = NimBLEDevice::getBondedAddress(i);
    if (!computerFor(a)) NimBLEDevice::deleteBond(a);
  }
  // ...and computers whose bond the stack no longer has.
  for (uint8_t c = 1; c <= maxComputers; c++) {
    if (hasBond(c) && !NimBLEDevice::isBonded(storedAddress(c))) {
      store.remove(addrKey('a', c).c_str());
      store.remove(addrKey('t', c).c_str());
    }
  }

  server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks);
  server->advertiseOnDisconnect(false);  // updateAdvertising() decides

  hid = new NimBLEHIDDevice(server);
  input = hid->getInputReport(REPORT_ID);
  hid->getOutputReport(REPORT_ID);  // LED report; ignored
  hid->setManufacturer("DIY");
  hid->setPnp(0x02, 0x303A, 0x8001, 0x0100);  // USB-IF vendor source, Espressif VID
  hid->setHidInfo(0x00, 0x01);
  hid->setReportMap(REPORT_MAP, sizeof REPORT_MAP);
  hid->startServices();

  auto* adv = NimBLEDevice::getAdvertising();
  adv->setAppearance(APPEARANCE_KB);
  adv->addServiceUUID(hid->getHidService()->getUUID());
  adv->setName(deviceName);
  updateAdvertising();
}

Link link(uint8_t c) {
  if (c < 1 || c > maxComputers || !hasBond(c)) return LINK_NONE;
  return connFor[c] != NO_CONN ? LINK_CONNECTED : LINK_PAIRED;
}

bool waitConnected(uint8_t c, uint32_t ms) {
  if (link(c) == LINK_NONE) return false;
  uint32_t t0 = millis();
  while (link(c) != LINK_CONNECTED && millis() - t0 < ms) { poll(); delay(20); }
  return link(c) == LINK_CONNECTED;
}

uint8_t connectedCount() {
  uint8_t n = 0;
  for (uint8_t c = 1; c <= maxComputers; c++) if (connFor[c] != NO_CONN) n++;
  return n;
}

void startPairing(uint8_t c, uint32_t ms) {
  pairResult = 0;
  pairUntil = millis() + ms;
  pairFor = c;
  updateAdvertising();
}

int pairingResult() {
  if (pairFor && (int32_t)(pairUntil - millis()) <= 0) { pairFor = 0; pairResult = -1; updateAdvertising(); }
  return pairResult;
}

void cancelPairing() {
  pairFor = 0;
  if (pairResult == 0) pairResult = -1;
  updateAdvertising();
}

void forget(uint8_t c) {
  if (!hasBond(c)) return;
  NimBLEAddress a = storedAddress(c);
  uint16_t h = connFor[c];
  if (h != NO_CONN) server->disconnect(h);
  NimBLEDevice::deleteBond(a);
  store.remove(addrKey('a', c).c_str());
  store.remove(addrKey('t', c).c_str());
  connFor[c] = NO_CONN;
  updateAdvertising();
}

void forgetAll() {
  for (uint8_t c = 1; c <= maxComputers; c++) forget(c);
  NimBLEDevice::deleteAllBonds();
  store.clear();
  updateAdvertising();
}

bool tap(uint8_t c, uint8_t mods, uint8_t key) {
  if (!send(c, mods, key)) return false;
  delay(12);
  return send(c, 0, 0);
}

bool typeChar(uint8_t c, char ch) {
  uint8_t key;
  bool shift;
  if (!asciiToKey(ch, key, shift)) return false;
  return tap(c, shift ? MOD_LEFT_SHIFT : 0, key);
}

void setBattery(uint8_t percent) {
  if (hid) hid->setBatteryLevel(percent, true);
}

void poll() {
  pairingResult();  // closes an expired window
  if (wantAdvertise) { wantAdvertise = false; updateAdvertising(); }
}

}  // namespace blekbd

#endif  // TOUCHID_BLE
