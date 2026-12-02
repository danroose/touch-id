// Bluetooth LE keyboard, one bond per computer.
//
// Over USB the board can't tell which computer the KVM switch has selected,
// so a finger's password goes to whichever one is on. Over Bluetooth each
// computer pairs with the board on its own, so the board can send a finger's
// password straight to the computer that finger belongs to.
//
// Compiled in when TOUCHID_BLE is defined (env:supermini-s3-battery).
// Without it every function here is a no-op and the board is USB-only.

#pragma once
#include <Arduino.h>

namespace blekbd {

enum Link : uint8_t {
  LINK_NONE      = 0,  // this computer isn't paired over Bluetooth
  LINK_PAIRED    = 1,  // paired, but not connected right now
  LINK_CONNECTED = 2,  // connected and encrypted: ready to type
};

#ifdef TOUCHID_BLE

bool enabled();
void begin(const char* deviceName, uint8_t maxComputers);

Link link(uint8_t computer);
// Waits up to `ms` for a paired computer to (re)connect. True if it's connected.
bool waitConnected(uint8_t computer, uint32_t ms);
uint8_t connectedCount();

// Opens a pairing window: the next new computer that pairs within `ms`
// becomes `computer`. Any other new pairing is refused.
void startPairing(uint8_t computer, uint32_t ms);
// 0 while waiting, the computer number once paired, -1 if the window closed.
int pairingResult();
void cancelPairing();

void forget(uint8_t computer);  // drop this computer's bond
void forgetAll();

// Press and release one key on `computer`. `mods` uses the HID modifier bits.
bool tap(uint8_t computer, uint8_t mods, uint8_t key);
// Type one printable US-ASCII character, or '\n' for Return.
bool typeChar(uint8_t computer, char c);

void setBattery(uint8_t percent);
void poll();  // call from loop(): keeps advertising going

#else

inline bool enabled() { return false; }
inline void begin(const char*, uint8_t) {}
inline Link link(uint8_t) { return LINK_NONE; }
inline bool waitConnected(uint8_t, uint32_t) { return false; }
inline uint8_t connectedCount() { return 0; }
inline void startPairing(uint8_t, uint32_t) {}
inline int pairingResult() { return -1; }
inline void cancelPairing() {}
inline void forget(uint8_t) {}
inline void forgetAll() {}
inline bool tap(uint8_t, uint8_t, uint8_t) { return false; }
inline bool typeChar(uint8_t, char) { return false; }
inline void setBattery(uint8_t) {}
inline void poll() {}

#endif

constexpr uint8_t MOD_LEFT_SHIFT = 0x02;
constexpr uint8_t KEY_SHIFT_ONLY = 0x00;  // tap(c, MOD_LEFT_SHIFT, KEY_SHIFT_ONLY) = tap Shift

}  // namespace blekbd
