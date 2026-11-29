# touch-id

A fingerprint unlock button for two Macs that share one keyboard through a KVM switch.

Apple's Touch ID keyboards are paired to one Mac, so they don't work across a KVM switch. This project uses a fingerprint sensor and an ESP32-S3 that shows up as an ordinary USB keyboard instead:

- Touch the sensor with a finger enrolled for **Mac 1** and it types Mac 1's password and presses Return.
- Touch it with a finger enrolled for **Mac 2** and it types Mac 2's password.

Because it's a USB device, the KVM switch moves it to whichever Mac is selected, along with the monitors, keyboard and mouse. It's built into a 3D-printed housing that clips onto a Logitech MX Keys.

## Hardware

| Part | Details |
|---|---|
| Microcontroller | **ESP32-S3 Super Mini** (board marked HW-747 V0.0.2): ESP32-S3FH4R2, 4 MB flash, 2 MB PSRAM, native USB-C |
| Fingerprint sensor | **R503-style round capacitive sensor** with an RGB LED ring: 3.3 V, UART at 57600 baud, MX1.0 6-pin connector |
| Housing | MX Keys Touch ID housing, modified to a 25 mm sensor hole and shortened to fit the print bed (STL/3MF kept locally in `~/3D/Touch Id`) |
| Cable | USB-C to USB-A or USB-C, plugged into a normal USB port on the KVM switch |

Desk setup: Kensington dock (monitors) → Cable Matters KVM switch → two MacBooks. The fingerprint board plugs into the KVM switch.

| | |
|---|---|
| ![Fingerprint sensor](docs/images/fingerprint-sensor.webp) | ![Sensor pinout](docs/images/sensor-pinout.png) |
| ![ESP32-S3 Super Mini, top](docs/images/esp32-s3-supermini-top.jpg) | ![ESP32-S3 Super Mini, bottom](docs/images/esp32-s3-supermini-bottom.jpg) |

## Wiring

![Soldering diagram](docs/wiring.svg)

| Sensor pin | Wire | Function | Board pin |
|---|---|---|---|
| 1 | Red | 3.3 V power | 3V3 |
| 2 | Black | Ground | GND |
| 3 | Yellow | TXD (sensor sends) | GPIO 1 |
| 4 | Green | RXD (sensor receives) | GPIO 2 |
| 5 | Blue/grey | WAKEUP (finger detected) | GPIO 4 |
| 6 | White | 3.3VT (touch-detect power) | 3V3 |

- TX and RX cross over: the sensor's TXD goes to the pin the ESP32 receives on.
- Red and white both go into the 3V3 hole. Twist and tin them together first.
- Leave 5V and the BAT/B+/B− pads unconnected. The sensor's data lines are 3.3 V only, and USB powers the board.
- Avoid GPIO 0, 3, 45 and 46, because they affect how the chip boots. GPIO 48 is the on-board RGB LED.
- The board's labels are on the top side. Soldering from the back mirrors the columns, so check the labels before heating anything.

## Build and flash

The firmware lives in [`firmware/`](firmware) and builds with PlatformIO. You don't need to install it: `uvx` runs it.

```bash
uvx platformio run -d firmware -t upload
```

If the upload can't find the board, hold **BOOT**, tap **RST**, release **BOOT**, then run the command again.

## First-time setup

1. Open the board's serial console. Typed commands are echoed back; passwords are not.

   ```bash
   uvx platformio device monitor -d firmware
   ```

2. Type these commands. Each `setpw` asks for the password twice, without showing it. Each `enroll` asks you to place the finger twice.

   ```text
   setpw 1      password for Mac 1
   setpw 2      password for Mac 2
   enroll 1     e.g. right index finger  -> Mac 1
   enroll 2     e.g. right middle finger -> Mac 2
   test         check which Mac each finger maps to
   status
   ```

   Enrol more fingers with `enroll 1` / `enroll 2`, for example the same finger on your other hand. Once the first finger is enrolled, `setpw`, `enroll`, `delete` and `wipe` ask for an enrolled finger first. That stops anyone from plugging in a terminal and adding their own finger.

3. Plug the board into a USB port on the KVM switch.

If touches aren't detected, run `wake` and touch the sensor. If the pin goes LOW when touched, set `WAKE_ACTIVE_HIGH = false` in `firmware/src/main.cpp`.

## What the LED ring means

| Ring | Meaning |
|---|---|
| Solid purple | Reading your finger |
| 1 blue blink | Matched a Mac 1 finger, typing Mac 1's password |
| 2 blue blinks | Matched a Mac 2 finger, typing Mac 2's password |
| 3 red blinks | No match |
| 5 red blinks | Matched, but that Mac's password isn't set yet |
| 2 red blinks | Locked out for 30 s after 5 failed scans |

## How an unlock works

1. The WAKEUP line goes high when a finger touches the sensor.
2. The sensor captures the print and searches its own template store.
3. The finger's ID decides which Mac it belongs to: the lower half of the sensor's slots is Mac 1, the upper half is Mac 2.
4. The ESP32 wakes the Mac from USB sleep if it needs to, taps Shift to bring up the lock screen, waits 1.2 s, then types the password and presses Return.

## Security notes

- **Passwords are stored in the ESP32's flash without encryption.** Anyone who has the board can read them with `esptool`. Turning on ESP32 flash encryption would fix this, but it's a one-way eFuse change. It hasn't been done yet.
- **Only touch the sensor at the lock screen.** The board can't tell whether a Mac is locked. If you touch it while a Mac is unlocked, it types the password into whichever app is focused.
- Fingerprint templates stay inside the sensor. The ESP32 only receives a match ID.
- A finger used on the wrong Mac just types the wrong password, which counts as one failed login.
- Passwords must be standard US-keyboard characters, because the board types them as a US keyboard.
