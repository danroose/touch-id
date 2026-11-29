# 3D-printed housing

A housing that sits under a Logitech MX Keys S and holds the fingerprint sensor and the ESP32-S3 board. It's a remix of **[Logitech MX Keys with Apple Touch ID](https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id)** by **MakePro** on Printables, adapted for this project's round R503-style sensor and ESP32-S3 Super Mini instead of Apple's Touch ID electronics.

## Files

| File | Part | Size (mm) |
|---|---|---|
| [`print/main_housing.3mf`](print/main_housing.3mf) / [`.stl`](print/main_housing.stl) | Main housing: 25 mm sensor hole and a built-in cradle for the ESP32 board | 248.9 × 57.7 × 17.9 |
| [`print/housing_cover.3mf`](print/housing_cover.3mf) / [`.stl`](print/housing_cover.stl) | Bottom cover, shortened to match, with pads that clamp the ESP32 board | 248.9 × 57.8 × 9.8 |
| [`source/touch-id-housing.blend`](source/touch-id-housing.blend) | Blender file with the two parts above, assembled in place | |

All files are in millimetres and open in PrusaSlicer, Bambu Studio and similar slicers. The 3MF and STL versions of each part are the same shape.

Two parts from the original design aren't needed:
- **Touch ID holder:** the sensor sits in its hole without a holder or its nut.
- **Lightning connector holder:** the ESP32 board's cradle is built into the housing instead.

## Changes from the original

**Sensor end**
- **Sensor hole** widened to **25.0 mm**, for a 23.8 mm sensor with a little clearance. Tested: the sensor fits.
- **Sensor end of the housing** enlarged by 12.5 mm so the bigger hole fits. The curve where the keyboard sits is unchanged.

**Length**
- **Long section** shortened by 12.5 mm so the housing still prints flat on a 250 × 210 mm bed. The total length is back to 248.9 mm.
- **Cover** lengthened and shortened by the same amounts, so it still lines up with the housing.

**ESP32 cradle**, where the Lightning connector holder used to be:
- **Removed** the two posts for the Lightning holder.
- **Pocket** for the 18 × 24 × 1.15 mm board, which lies flat on the floor, centred on the USB-C opening.
- **USB-C opening** widened from 9.0 × 2.5 mm to **9.8 × 3.95 mm**, keeping the rounded USB-C shape. The board's USB-C port (8.94 × 3.26 mm, sticking out 1.5 mm) sits inside the opening, flush with the outside of the wall, so a cable plugs in fully. This leaves at least 0.25 mm of clearance all round the port.
- **Guide rails** 1 mm tall along both long edges of the board, lower than the board's top so the sensor wires can pass over them.
- **Back stop** behind the board, so pushing a cable in doesn't shove the board backwards.
- **Solder relief:** two 0.6 mm deep channels under the board's pin rows, so the solder joints on the back don't lift the board.

**Clamp pads on the cover.** Closing the cover holds the board down:
- **One pad (6 × 3.9 mm) on the USB-C port's metal shell.** That's the board's strongest point, and it's where cable forces arrive.
- **Two pads (2.2 × 2.1 mm) on the far corners,** over the unused pins 7 and 8, away from the wires, the chip and the antenna.
- Each pad presses **0.1 mm** into what it holds, so the cover screws clamp the board without straining it.

**How the board is held:**

| Direction | What stops it |
|---|---|
| Pulling the cable out | The front wall, which the board's edge rests against |
| Pushing a cable in | The back stop |
| Sideways | The guide rails, plus the opening that surrounds the port |
| Up | The three cover pads, plus the opening around the port |

Checked in Blender against a model of the board: nothing collides with the housing, and the only contact with the cover is the intended 0.1 mm at the three clamp pads.

## Printing

Settings from the original design, which work for these parts too:

- **Material:** PLA
- **Nozzle:** 0.4 mm
- **Layer height:** 0.2 mm
- **Walls:** 3 perimeters
- **Infill:** 15–20 %
- **Supports:** needed for the main housing only. Print the cover with its inside face (the side with the clamp pads) facing up, so the pads build straight up without supports.
- **Brim:** not needed under normal conditions

The main housing is 248.9 mm long, so it only just fits flat on a 250 × 210 mm bed. On a smaller bed, rotate it diagonally.

## Assembly

1. **Sensor:** push the fingerprint sensor into the 25 mm hole from the outside and route its wires along the inside of the housing towards the board.
2. **Board:** lay the ESP32 board flat in the cradle, components up, with its USB-C port pushed into the opening until it's flush with the outside of the wall. A small piece of double-sided tape underneath holds it while you close the cover. The cover's pads do the real clamping.
3. **Wires:** run the sensor wires over the guide rails, not under the board.
4. **Cover:** close it with 4 × M2 × 4 screws in 4 × short M2 heat-set inserts. Tighten them evenly; you should feel the pads meet the board just before the cover seats. If the cover won't close flat, sand the pads down a little.
5. **Mount:** attach the housing under the MX Keys with double-sided tape.

## Known limitations

- **Thin floor under the solder channels:** about 0.4 mm (two layers). It's inside the housing and not load-bearing, but don't press hard on the board there.
- **Thin floor around the sensor hole:** about 0.3 mm, left over from the original Apple module's recess. That's fine for a sensor that's simply pushed in, but too thin to clamp with the sensor's nut.
- **Tight fit around the USB-C port:** at least 0.25 mm all round. If your printer prints holes small, scale the opening up slightly in the slicer, or clean it up with a file.
- **Unused screw holes:** the two small holes near the sensor are left over from the holder this build doesn't use.

## Licence

These files are a remix of MakePro's design and are shared under the same licence: **[Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International (CC BY-NC-SA 4.0)](https://creativecommons.org/licenses/by-nc-sa/4.0/)**. See [`LICENSE`](LICENSE).

- **Original:** "Logitech MX Keys with Apple Touch ID" by MakePro, <https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id>
- **Changes:** as listed above

This licence covers only the files in `hardware/`. It isn't affiliated with or endorsed by Apple, Logitech or MakePro.
