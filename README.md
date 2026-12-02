# touch-id

A fingerprint unlock button for computers that share one keyboard through a KVM switch.

Apple's Touch ID keyboards are paired to one Mac, so they don't work across a KVM switch. This project uses a fingerprint sensor and an ESP32-S3 that shows up as an ordinary USB keyboard instead:

- Add each computer on your switch (one or several, up to 8), each with its own login password.
- Enrol fingers and assign each one to a computer. For example, your index finger for the work MacBook and your middle finger for the home one.
- Touch the sensor and the board types that finger's computer's password and presses Return.

Because it's a USB device, the KVM switch moves it to whichever computer is selected, along with the monitors, keyboard and mouse. The board can't tell which computer it's plugged into, so the finger you use picks the password. It's built into a 3D-printed housing that clips onto a Logitech MX Keys.

**Status:** working. Built, flashed and used to unlock a MacBook through the KVM switch on 2026-11-29.

**In progress:** an optional battery and Bluetooth build, so each computer can be unlocked directly over Bluetooth whichever one the KVM has selected. Firmware and app are written but not yet tested on hardware. See [Battery and Bluetooth](docs/battery-bluetooth.md).

## Hardware

| Part | Details |
|---|---|
| Microcontroller | **ESP32-S3 Super Mini** (board marked HW-747 V0.0.2): ESP32-S3FH4R2, 4 MB flash, 2 MB PSRAM, native USB-C |
| Fingerprint sensor | **R503-style round capacitive sensor** with an RGB LED ring: 3.3 V, UART at 57600 baud, MX1.0 6-pin connector |
| Housing | 3D-printed, in [`hardware/`](hardware): a remix of MakePro's MX Keys Touch ID housing with a 25 mm sensor hole and a built-in cradle for the ESP32 board, shortened to print flat on a 250 × 210 mm bed (CC BY-NC-SA 4.0) |
| Cable | USB-C to USB-A or USB-C data cable, plugged into a normal USB port on the KVM switch |

My desk: Kensington dock (monitors) → Cable Matters KVM switch → two MacBooks. The fingerprint board plugs into the KVM switch.

| | |
|---|---|
| ![Fingerprint sensor](docs/images/fingerprint-sensor.webp) | ![Sensor pinout](docs/images/sensor-pinout.png) |
| ![ESP32-S3 Super Mini, top](docs/images/esp32-s3-supermini-top.jpg) | ![ESP32-S3 Super Mini, bottom](docs/images/esp32-s3-supermini-bottom.jpg) |

## Wiring

Step-by-step instructions, including why two wires share the 3V3 hole, are in the **[soldering guide](docs/soldering.md)**.

![Soldering diagram](docs/wiring.svg)

| Sensor pin | Wire | Function | Board pin |
|---|---|---|---|
| 1 | Red | 3.3 V power | 3V3 |
| 2 | Black | Ground | GND |
| 3 | Yellow | TXD (sensor sends) | GPIO 1 |
| 4 | Brown | RXD (sensor receives) | GPIO 2 |
| 5 | Blue | WAKEUP (finger detected) | GPIO 4 |
| 6 | White | 3.3VT (touch-detect power) | 3V3 |

- **Wire colours vary between sensor batches.** The datasheet shows green for pin 4; this project's cable has brown. Go by position in the plug: red is pin 1, white is pin 6.
- TX and RX cross over: the sensor's TXD goes to the pin the ESP32 receives on.
- Red and white both go into the 3V3 hole: they're the sensor's two separate power inputs (main module and always-on touch detector). Twist and tin them into one lead, under heat shrink, before soldering.
- Leave 5V and the BAT/B+/B− pads unconnected. The sensor's data lines are 3.3 V only, and USB powers the board.
- Avoid GPIO 0, 3, 45 and 46, because they affect how the chip boots. GPIO 48 is the on-board RGB LED.
- The board's labels are on the top side. Soldering from the back mirrors the columns, so check the labels before heating anything.

## Build and flash

The firmware lives in [`firmware/`](firmware) and builds with PlatformIO. You don't need to install it: `uvx` runs it.

```bash
uvx platformio run -d firmware -t upload
```

- **First flash:** a new board shows up on the Mac as Espressif's *USB JTAG/serial debug unit* (USB ID `303a:1001`) and accepts the upload directly.
- **Later flashes:** once our firmware is running, it owns the USB port and shows up as *Fingerprint Unlock*. `platformio.ini` sends the standard 1200-baud reset so the board drops into its bootloader on its own before uploading.
- **If an upload still can't connect,** hold **BOOT**, tap **RST**, release **BOOT**, then run the command again.

After flashing, the sensor's ring blinks blue twice when the board starts and finds the sensor.

## Manager app

[`app/`](app) is a small web page for managing computers, fingers and passwords. It talks to the board over USB using Chrome's Web Serial, so there's nothing to install. It lets you:

- add, rename and remove computers (up to 8)
- add, name and remove fingers, with step-by-step prompts that match the sensor's LED ring
- move a finger to a different computer without scanning it again
- set or change each computer's password (typed twice, sent straight to the board, never stored in the page)
- test which computer a finger unlocks
- watch unlock attempts while the page is open
- erase the board

Run it locally and open it in **Chrome or Edge** (Safari doesn't support Web Serial):

```bash
python3 -m http.server 8765 --bind 127.0.0.1 -d app
```

Then open <http://localhost:8765>, click **Connect** and choose *Fingerprint Unlock*. Chrome remembers the board, and the page reconnects when the KVM switch brings the board back to this computer. To try it without hardware, open <http://localhost:8765/?demo>.

The page sends the same commands as the serial console, prefixed with `@`, and the board answers in JSON lines (see the top of `firmware/src/main.cpp`).

> Only one program can have the board's serial port open at a time. Close the page before opening the serial console or flashing from a terminal.

## Using it with your other computers

**Nothing needs to be installed on the other computers.** To them the board is a plain USB keyboard (plus a serial port they can ignore). Everything the board knows (computers, fingers and passwords) is stored on the board itself.

- **Set everything up from one computer.** You can add every computer and set every password from whichever computer runs the manager app. The passwords don't have to be typed on the computer they belong to.
- **Allow the accessory once on each Mac.** Apple-silicon Mac laptops ask before talking to a new USB accessory, and a *locked* Mac won't connect to one it hasn't seen before. The first time, switch the KVM to the other Mac **while it's unlocked** and click **Allow** if asked. After that it's remembered, and the board works at the lock screen.
- **Keyboard Setup Assistant** may open the first time a Mac sees the board, because it identifies as a keyboard. Close it, or click through and choose ANSI.
- Passwords are typed with a US keyboard layout, so stick to standard US-keyboard characters.

## First-time setup from a terminal

You can also do the setup from a terminal instead of the app.

1. Open the board's serial console. Typed commands are echoed back; passwords are not.

   ```bash
   uvx platformio device monitor -d firmware
   ```

2. Type these commands. Each `setpw` asks for the password twice, without showing it. Each `enroll` asks you to place the finger twice.

   ```text
   add Work MacBook          -> computer 1
   add Home MacBook          -> computer 2
   setpw 1                   password for computer 1
   setpw 2                   password for computer 2
   enroll 1 Right index      a finger that unlocks computer 1
   enroll 2 Right middle     a finger that unlocks computer 2
   test                      check which computer a finger unlocks
   status
   ```

   Other commands: `rename C name`, `remove C`, `name N text`, `assign N C` (move finger #N to computer C), `delete N`, `wipe`, `wake`. Type `help` for the list.

   Once the first finger is enrolled, changing passwords and fingers (`setpw`, `enroll`, `assign`, `delete`, `remove`, `wipe`) asks for an enrolled finger first. That stops anyone from plugging in a terminal and adding their own finger. One confirming touch covers further changes for 2 minutes.

3. Plug the board into a USB port on the KVM switch.

## What the lights mean

**Sensor ring**

| Ring | Meaning |
|---|---|
| 2 blue blinks at power-up | Board started and found the sensor |
| Solid purple | Reading your finger |
| Blue blinks | Matched: the number of blinks is the computer number, then it types that computer's password |
| 3 red blinks | No match |
| 5 red blinks | Matched, but that finger's computer has no password yet |
| 2 red blinks | Locked out for 30 s after 5 failed scans |
| Breathing blue | Battery build: waiting for a paired computer to reconnect over Bluetooth, or a `pair` window is open |
| 4 red blinks | Battery build: matched, but that computer isn't reachable over USB or Bluetooth |

**On the ESP32 board**

| Light | Meaning |
|---|---|
| Solid red | Power |
| Flickering blue | The battery charger finding no battery. Normal when powered over USB only |

## How an unlock works

1. The sensor's touch detector pulls the WAKEUP line low when a finger lands. (Some R503 batches pull it high instead; see Troubleshooting.)
2. The board asks the sensor for an image. If there's no real finger, the touch is ignored and doesn't count as a failed scan.
3. The sensor searches its own template store and returns the matching finger's ID.
4. The board looks up which computer that finger is assigned to, and that computer's password, in the ESP32's flash.
5. The ESP32 wakes the computer from USB sleep if it needs to, taps Shift to bring up the lock screen, waits 1.2 s, then types the password and presses Return.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| Upload fails with "No serial data received" | The firmware owns the USB port. Make sure `platformio.ini` has the 1200-baud reset lines, or hold **BOOT**, tap **RST**, release **BOOT** and retry |
| The app can't connect, or connects and then says the board didn't answer | Another program has the serial port open (a terminal monitor or another Chrome tab), or the board still has its factory firmware. Close the other program, or flash the firmware |
| "Fingerprint sensor not found" | Yellow (TXD) and brown (RXD) are swapped, or red/black isn't connected |
| Board seems locked out straight after power-up, or the ring flashes red with nobody touching it | WAKEUP polarity is reversed. Run `wake` in the serial console without touching the sensor. If it reads HIGH at rest, set `WAKE_ACTIVE_HIGH = false` (this project's setting); if LOW, set `true`. Then reflash |
| Touching the sensor does nothing | White (3.3VT) isn't connected, blue (WAKEUP) isn't on GPIO 4, or the polarity is reversed (see above) |
| Unlock works on one Mac but not the other | That Mac hasn't allowed the accessory yet. Switch to it while it's unlocked and click **Allow** |
| Board doesn't show up on USB at all | The cable is charge-only, or a pin is shorted to GND |

## Security notes

- **Passwords are stored in the ESP32's flash without encryption.** Anyone who has the board can read them with `esptool`. Turning on ESP32 flash encryption would fix this, but it's a one-way eFuse change. It hasn't been done yet.
- **Only touch the sensor at the lock screen.** The board can't tell whether a computer is locked. If you touch it while a computer is unlocked, it types the password into whichever app is focused.
- Fingerprint templates stay inside the sensor. The ESP32 only receives a match ID.
- A finger used on the wrong computer just types the wrong password, which counts as one failed login.
- Changes need a touch from an enrolled finger, so someone with a terminal can't add their own finger or swap a password. Reflashing the board is still possible for anyone with physical access.

## Ideas for later

- Battery and Bluetooth: in progress, see [docs/battery-bluetooth.md](docs/battery-bluetooth.md).
- Install and update the firmware from the manager app (Espressif's `esptool-js` over Web Serial), with a readiness check and guided troubleshooting.
- Turn on ESP32 flash encryption to protect the stored passwords.

## Licences

The 3D-printed housing in [`hardware/`](hardware) is a remix of [MakePro's design](https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id) and is licensed **CC BY-NC-SA 4.0**, like the original.
