# Battery and Bluetooth (exploration)

**Status:** firmware and app written and compiling; **not built or tested on hardware yet.** This branch explores running the board from a battery and unlocking computers over Bluetooth as well as USB.

Labels used below:
- **Confirmed:** checked in this repo, the datasheet or by compiling.
- **Inference:** follows from something confirmed, but not measured.
- **Guess:** a starting estimate to check on the bench.

## What changes

**Bluetooth targets the right computer.** Over USB the board types into whichever computer the KVM switch has selected, because it can't tell which one that is. Over Bluetooth each computer pairs with the board separately. The board then sends a finger's password straight to that finger's computer, whichever one the KVM has selected.

For each unlock the board picks:
1. **Bluetooth,** if that finger's computer is paired and connected.
2. **USB,** if a computer has the board enumerated, as before.
3. **Bluetooth after a wait,** if that finger's computer is paired but not connected. The board waits up to 6 s for it to reconnect, with the ring breathing blue.
4. **Nothing.** The ring blinks red 4 times and the app logs that the computer couldn't be reached.

Computers that aren't paired over Bluetooth keep working over USB as before.

**Battery.** A single-cell LiPo on the board's B+/B− pads. With no computer attached over USB, the board switches the sensor's scanner off when idle. After 30 s with nothing to do it deep-sleeps, and a touch wakes it.

## Two builds

| Build | What's in it | Flash with |
|---|---|---|
| `supermini-s3` (default) | USB only, sensor always on. Same behaviour as `main` | `uvx platformio run -d firmware -t upload` |
| `supermini-s3-battery` | Adds Bluetooth, sensor power switching, battery reading and deep sleep | `uvx platformio run -d firmware -e supermini-s3-battery -t upload` |

The battery build expects the extra parts below. Without the MOSFET, GPIO 13 does nothing and the sensor stays on. Without the divider, the battery reading is meaningless. Bluetooth works either way.

## Hardware

![Battery wiring](battery-wiring.svg)

| Part | Connection | Notes |
|---|---|---|
| 1-cell LiPo, 3.7 V, with a protection board | Plugs into a JST-PH lead soldered to **B+** and **B−** (back of the board) | 500 mAh flat pouch, 29 × 36 × 4.75 mm (see [Parts to buy](#parts-to-buy)) |
| 1 A Schottky diode, 1N5817 or SS14 | Anode (no band) to **B+**, cathode (band) to the **5V** pin | Backs up the board's weak battery diode (see [The battery diode](#the-battery-diode)) |
| P-MOSFET, AO3401A (SOT-23) | S to **3V3**, D to the sensor's **red** wire, G to **GPIO 13** | Switches the scanner, matcher and LED ring |
| 100 kΩ resistor | gate to source (3V3) | Keeps the sensor off while the board sleeps or boots |
| 2 × 1 MΩ + 100 nF | B+ → 1 MΩ → **GPIO 9** → 1 MΩ → GND, and 100 nF from GPIO 9 to GND | Battery voltage divider. About 2 µA drain |

Changes to the existing wiring:
- **Red and white are no longer joined.** White (3.3VT, the touch detector) stays on 3V3. Red goes through the MOSFET. This is the split the sensor was designed for: see [Why red and white share the 3V3 hole](soldering.md#why-red-and-white-share-the-3v3-hole).
- **Remove the board's red power LED,** or its resistor. **Guess:** it draws 1–3 mA all the time, more than everything else combined while asleep.

### The battery diode

On the ESP32-S3 Super Mini, the battery reaches the 3.3 V regulator through a single small Schottky diode. One owner reports it's a 200 mA part that burned out after uploading code with both a battery and USB connected. After that, the board ran on USB and still charged the battery, but wouldn't run from the battery: the 3V3 pin read 2.3–2.4 V. ([esp32.com forum thread](https://esp32.com/viewtopic.php?p=149991))

**Inference:** the HW-747 is very likely the same layout. Two precautions:
- **Add a 1 A Schottky** (1N5817 or SS14) from B+ to the 5V pin, in parallel with the board's diode. The board's diode is too small to replace by hand, because it sits right next to the USB-C connector.
- **Unplug the battery before flashing.** That's why the battery goes on a JST-PH lead rather than being soldered on.

**Inference:** the Schottky drops about 0.3 V, so the regulator sees about 3.4 V from a 3.7 V cell. That's enough for the ESP32 down to roughly 3.5 V of battery, which is where `power.cpp` already calls the cell nearly empty.

Why these parts:
- **Charging is already on the board (confirmed).** The B+/B− pads and the "flickering blue = charger finding no battery" light are documented in the README. USB-C charges the battery with nothing extra. **Inference:** I don't know which charger chip the HW-747 uses or its charge current. Check it before picking a cell much smaller than 300 mAh, and only use a cell with its own protection board.
- **GPIO 13 and 9 (inference):** they're on the right-hand header and avoid the boot pins and the pins already in use. GPIO 9 is on ADC1, which works alongside Bluetooth. Both can be changed in `platformio.ini`.
- **A MOSFET rather than a GPIO (inference):** the sensor's main module can draw tens of mA while scanning, which is too much to power from a pin directly.

### Housing

Not changed yet. Open questions:
- **Battery pads on the back:** the board lies flat in its pocket, so wires on B+/B− need a channel in the floor, like the existing solder relief channels.
- **Where the cell goes.** **Guess:** there's room for a 29 × 36 × 4.75 mm pouch in the long section under the keyboard, but I haven't measured the inside of the `.blend`.
- **GPIO 9 and 13 solder joints vs the right rail's hook.** The right rail runs along pins 9–13 with its hook in the middle (see `hardware/README.md`). Check that the new joints don't sit under the hook. If they do, move them to free pins elsewhere and change the pin numbers in `platformio.ini`.
- **The JST-PH socket** needs a spot where it can be unplugged before flashing.
- **The MOSFET, diode and resistors** need a spot off the board. They could be soldered inline on the red wire under heat shrink.

## Parts to buy

Bluetooth needs nothing extra: the ESP32-S3 has Bluetooth LE built in.

| Qty | Part | Spec | Example |
|---|---|---|---|
| 1 | LiPo battery | 1 cell, 3.7 V, ~500 mAh, built-in protection circuit, 2-pin JST-PH | [Adafruit #1578](https://www.adafruit.com/product/1578), 29 × 36 × 4.75 mm |
| 1 | Battery lead | 2-pin JST-PH socket with ~100 mm red/black wires | [Adafruit #261](https://www.adafruit.com/product/261) |
| 1–2 | Schottky diode | 1 A, 1N5817 (through-hole) or SS14 (SMD) | any |
| 1–2 | P-MOSFET | AO3401A, SOT-23, Vgs(th) ≤ 1.3 V | [DigiKey AO3401A](https://www.digikey.com/en/products/detail/alpha-omega-semiconductor-inc/AO3401A/1855773) |
| 1 | SOT-23 adapter board | SOT-23 to DIP or pads, to make the MOSFET easy to solder | any |
| 1 | Resistor | 100 kΩ, 1/4 W | any |
| 2 | Resistor | 1 MΩ, 1/4 W | any |
| 1 | Capacitor | 100 nF ceramic | any |
| — | Supplies | 28–30 AWG silicone wire, small heat shrink, Kapton tape | |
| 1 | Optional | USB-C power meter, for measuring sleep and awake current | |

Before ordering:
- **Check the cell's polarity** with a multimeter before plugging it in. Generic cells sometimes have the JST wires the other way round from Adafruit's.
- **Charge current is unknown.** I couldn't find which charger chip the HW-747 uses. Read the marking on the small chip near the battery pads. A 500 mAh cell is fine with any charge current up to 500 mA.
- **The cell hasn't been fitted in the housing yet.** See [Housing](#housing).

## Firmware

| File | What it does |
|---|---|
| [`firmware/src/ble_kbd.cpp`](../firmware/src/ble_kbd.cpp) | Bluetooth LE keyboard (NimBLE-Arduino 2.x), one bond per computer, US-layout typing, battery level shown on the Mac |
| [`firmware/src/power.cpp`](../firmware/src/power.cpp) | Sensor power switch, battery reading, deep sleep and wake on the WAKEUP pin |
| [`firmware/src/main.cpp`](../firmware/src/main.cpp) | Picks USB or Bluetooth per unlock, adds the `pair`, `unpair` and `power` commands, and handles the idle timers |

New commands (serial console or manager app):

```text
pair C      pair computer C over Bluetooth: opens a 60 s window
unpair C    forget computer C's Bluetooth pairing
power       battery, sensor power, USB host and Bluetooth state
```

`pair` and `unpair` need an enrolled finger, like the other changes. `status` and the app now show each computer's Bluetooth state and the battery level.

To pair a computer, run `pair 2` (or click **Pair** in the app). Then on that computer open **System Settings › Bluetooth** and click **Connect** next to *Fingerprint Unlock*.

**Compiled (confirmed):** both builds compile against Arduino-ESP32 2.0.17, the core PlatformIO's `espressif32` platform uses, with Adafruit Fingerprint 2.1.4 and NimBLE-Arduino 2.6.0:

| Build | Flash | RAM |
|---|---|---|
| `supermini-s3` | 366 KB (27 %) | 32 KB |
| `supermini-s3-battery` | 604 KB (46 %) | 43 KB |

## Power budget

All **guesses** until measured with a USB power meter and a multimeter on the battery lead.

| State | Draw | Notes |
|---|---|---|
| Deep sleep | ~50–150 µA | ESP32-S3 deep sleep (~10 µA), touch detector (~5 µA), the board's regulator and charger standby (unknown), divider (~2 µA). Assumes the power LED is removed |
| Awake on battery, sensor off | ~40–80 mA | CPU at 240 MHz plus Bluetooth |
| Scanning | +15–25 mA | Sensor main module and LED ring |

One unlock keeps the board awake about 30 s, or roughly 0.5 mAh. At 10 unlocks a day plus sleep, that's about 8 mAh a day: **roughly 6–8 weeks on 500 mAh.** The main costs are the awake time, not sleep.

**Why not stay connected and light-sleep:** keeping Bluetooth connected between touches needs automatic light sleep. The prebuilt Arduino-ESP32 2.0.17 core has power management turned off (`CONFIG_PM_ENABLE` isn't set: confirmed in its `sdkconfig.h`). So the board stays fully awake while connected, at tens of mA. Deep sleep drops the Bluetooth links, and the board reconnects after each wake.

Ways to stretch it:
- Shorten `SLEEP_IDLE_MS` (30 s) to about 10 s.
- Run the CPU at 80 MHz on battery (`setCpuFrequencyMhz(80)`).
- Build with ESP-IDF or pioarduino, with `CONFIG_PM_ENABLE` and tickless idle, so Bluetooth can stay connected in light sleep. **Guess:** a few mA, giving near-instant unlocks.

## What to test first

1. **Bluetooth unlock at the macOS lock screen.** Pair, lock the Mac, touch. Does it type into the password field?
2. **Reconnect time after deep sleep.** From touch to typing, with the Mac awake but locked, and with its display asleep. If it's regularly over the 6 s wait, raise `BLE_RECONNECT_MS` or keep the board awake longer between touches.
3. **Mac fully asleep.** Does a reconnecting Bluetooth keyboard wake it? macOS has a "Allow Bluetooth devices to wake this computer" option on some models. If it won't wake, USB through the KVM still covers the selected Mac.
4. **Two Macs paired at once,** with the KVM on the other one: the right Mac should unlock.
5. **Sensor start-up after power-off.** `ensureSensor()` allows 100 ms for start-up plus the existing 250 ms. If the first scan after sleep fails, increase it.
6. **Back-powering.** With the sensor off, its LED ring should stay fully dark. A faint glow means the UART pins are feeding it.
7. **Battery reading** against a multimeter, then adjust `TOUCHID_BATTERY_DIVIDER` if needed.
8. **Sleep current** with the power LED removed.
9. **Running from the battery alone** after the first flash, to confirm the board's battery diode (or the added Schottky) is doing its job.

## Security notes

- **Passwords now travel over the air.** The link uses an LE Secure Connections bond, so traffic is encrypted. Pairing is "Just Works" because the board has no screen or keypad, so it has no protection against someone intercepting the pairing itself. The pairing window only opens after an enrolled finger, lasts 60 s, and accepts one computer. Outside the window the board deletes new bonds and disconnects them.
- **The board advertises while awake** if any computer is paired, so its name is visible to nearby Bluetooth scans.
- **The failed-scan count survives deep sleep,** and the board doesn't sleep during a lockout, so sleeping doesn't reset the limit.
- The existing notes still apply: passwords are stored unencrypted in flash, and a touch while a computer is unlocked types the password into the focused app.

## Not done yet

- Housing changes for the battery, MOSFET and wiring.
- Testing on hardware (everything above).
- Light sleep with Bluetooth connected (needs a different framework build).
- The manager app talks over USB serial, so it only shows battery and Bluetooth state while the board is plugged into the computer running it.
