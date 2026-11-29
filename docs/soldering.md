# Soldering guide

How to connect the R503-style fingerprint sensor to the ESP32-S3 Super Mini.

![Detailed soldering diagram](wiring.svg)

## Connections

| Sensor pin | Wire | Function | Board pin |
|---|---|---|---|
| 1 | Red | 3.3 V power for the main module | 3V3 (joined with white) |
| 2 | Black | Ground | GND |
| 3 | Yellow | TXD (sensor sends) | GPIO 1 |
| 4 | Brown | RXD (sensor receives) | GPIO 2 |
| 5 | Blue | WAKEUP (finger detected) | GPIO 4 |
| 6 | White | 3.3VT, power for the touch detector | 3V3 (joined with red) |

Leave **5V**, **TX**, **RX** and the **B+ / B−** battery pads on the back unconnected.

> **Wire colours vary between sensor batches.** These are the colours on this project's sensor. The datasheet shows green for pin 4, and some cables use grey for pin 5. Always go by **position in the plug**: pin 1 is the red wire at one end, pin 6 is the white wire at the other, and the order between them is pin 2, 3, 4, 5. If your cable's order isn't red, black, yellow, brown, blue, white, follow the pin numbers rather than the colours.

## Why red and white share the 3V3 hole

![The sensor's two power inputs](power-inputs.svg)

The sensor has two separate power inputs, and both take 3.3 V:

- **Red (pin 1)** powers the main module: the scanner, the matching chip and the LED ring.
- **White (pin 6, "3.3VT")** powers only a small touch-detector circuit. It stays on all the time, uses about 5 µA, and drives the WAKEUP wire (pin 5) when a finger lands.

They're separate so that battery-powered devices, like door locks, can switch the main module off and keep only the touch detector running. A touch then wakes everything up. This board is always powered over USB, so both inputs just get a constant 3.3 V. The Super Mini has only one 3V3 hole, so both wires go there.

Don't leave white disconnected. Without it the touch detector has no power, WAKEUP never fires, and the board never notices a finger.

## Steps

### 1. Prepare the wires

1. Cut off the small white plug, leaving as much wire as you can.
2. Strip about **2 mm** from the black, yellow, brown and blue wires, and about **8 mm** from red and white.
3. Tin each stripped end.

### 2. Join red and white

1. Slide a short piece of heat shrink over the red and white wires. Do this first; you can't add it after soldering.
2. Twist the bare ends of red and white together and tin them into one solid lead.
3. Trim the joined lead to about **3 mm**.

Other ways that also work:

- **Both wires in the hole.** If two wires fit through together (the sensor's wires are thin, about 28 AWG), push both through and solder them at once.
- **One wire on each side.** Solder red through the 3V3 hole from the top, then solder white onto the same pad from the back. The hole is plated through, so both sides are the same connection.

### 3. Solder to the board

Hold the board with the **component side up and the USB-C port at the top**, as in the diagram. Then solder:

| Wire | Hole |
|---|---|
| Yellow | Left edge, **1** (third hole down) |
| Brown | Left edge, **2** (fourth hole down) |
| Blue | Left edge, **4** (sixth hole down) |
| Black | Right edge, **GND** (second hole down) |
| Red + white | Right edge, **3V3** (third hole down) |

The labels are printed on the top side. If you solder from the back, the left and right columns swap, so check the printed labels before heating anything.

Finish by sliding the heat shrink over the red and white joint and shrinking it.

### 4. Check before plugging in

Set a multimeter to continuity mode and check:

- Red and white both connect to **3V3**.
- **3V3** is not connected to **GND**.
- No two neighbouring holes are bridged with solder.

Then plug the board into USB.

- **Before flashing,** you'll only see the board's own lights: solid red for power, and a flickering blue light from the battery charger finding no battery. Both are normal.
- **After flashing** (see the README), the sensor's ring blinks blue twice when the firmware starts and finds the sensor.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| "Fingerprint sensor not found" in the console or app | Yellow and brown are swapped, or red/black isn't connected |
| The board seems locked out right after power-up, or the ring flashes red with nobody touching it | WAKEUP polarity is reversed. Run `wake` in the console without touching the sensor: HIGH at rest means `WAKE_ACTIVE_HIGH = false` (this project's sensor), LOW means `true` |
| The app connects, but touching the sensor does nothing | White isn't connected, blue isn't on GPIO 4, or the WAKEUP polarity is reversed (see above) |
| The board doesn't show up on USB | The USB-C cable is charge-only, or a pin is shorted to GND |
