# 3D-printed housing

A housing that sits under a Logitech MX Keys S and holds the fingerprint sensor and the ESP32-S3 board. It's a remix of **[Logitech MX Keys with Apple Touch ID](https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id)** by **MakePro** on Printables, adapted for this project's round R503-style sensor and ESP32-S3 Super Mini instead of Apple's Touch ID electronics.

## Files

| File | Part | Size (mm) |
|---|---|---|
| [`print/main_housing.3mf`](print/main_housing.3mf) / [`.stl`](print/main_housing.stl) | Main housing: 25 mm sensor hole and a built-in cradle that the ESP32 board snaps into | 248.9 × 57.7 × 20.9 |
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
- **Sensor box 3 mm deeper:** the plate with the sensor hole is moved 3 mm outwards, and the box's walls are 3 mm taller. The sensor now sits 3 mm further from the cover, so its back no longer sticks out past the bottom. The cover and the rest of the housing are unchanged.

**Length**
- **Long section** shortened by 12.5 mm so the housing still prints flat on a 250 × 210 mm bed. The total length is back to 248.9 mm.
- **Cover** lengthened and shortened by the same amounts, so it still lines up with the housing.

**ESP32 cradle**, where the Lightning connector holder used to be:
- **Removed** the two posts for the Lightning holder.
- **Pocket** for the 18 × 24 × 1.15 mm board, which lies flat on the floor, centred on the USB-C opening.
- **USB-C opening** widened from 9.0 × 2.5 mm to **9.8 × 3.95 mm**, keeping the rounded USB-C shape. The board's USB-C port (8.94 × 3.26 mm, sticking out 1.5 mm) sits inside the opening, flush with the outside of the wall, so a cable plugs in fully. This leaves at least 0.25 mm of clearance all round the port.
- **Guide rails** 1 mm tall along both long edges of the board, lower than the board's top so the sensor wires can pass over them.
- **Side snap catches:** each rail is a solid 1.2 mm wall (three perimeters) with a **6 mm long** hook. The hook's sloped top leads to a flat underside that overhangs the board's edge by **0.6 mm**. Pressing the board down pushes the rails apart until the hooks click over its top edge. Lifting the board doesn't push the rails apart, so the hooks hold until you pry them open.
  - Each rail's front end is fused to a block that's built into the front wall. Everything between that block and the back anchor spans a slot in the floor, so the rail can bow outwards the 0.6 mm the hook needs.
  - **Right rail** (the right edge of the board as you look down on it, with the USB-C port at the far end): it runs along pins 9–13 and is anchored to the corner of the back stop, giving a 23 mm span with the hook in the middle.
  - **Left rail:** it carries the yellow, brown and blue wires on pins 1, 2 and 4, so its hook sits further back, over the unused pins 5–7, where it can't press on a solder joint. To keep the strain down with the hook off-centre, this rail carries on 5 mm past the board to its own anchor block, giving a 28 mm span.
- **Back stop and back clip:** the back stop keeps a pushed-in cable from shoving the board backwards. It was moved 0.9 mm forward after a test print left a 1 mm gap, and on the next print the board rested against it.
  - **Taller stop:** the part behind the antenna now stands 10.5 mm high, 2 mm above the board's top, instead of 9.3 mm.
  - **Back clip:** this spring tab sits in a gap in the stop, over the clear strip of board edge between pin 8's corner and the ceramic antenna. Like the side hooks, it has a sloped top and a flat underside that overhangs the board's back edge by **0.6 mm**. The tab hangs from a 3.2 mm tall, 1.2 mm thick spring bar behind the stop. The bar is anchored 13 mm to the left and bridges a floor slot, so it bends back to let the board in and is stiff against lifting.
  - **Spring preload:** the tab sits 0.55 mm proud of the stop's face. If the antenna sticks out past the board's back edge, the stop rests on the antenna and the tab meets the board edge itself. If it doesn't, the tab is pushed back 0.55 mm and presses the board forwards against the front wall. Either way, the hook overlaps the board by 0.6 mm.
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
| Up | The two side catches and the back clip, then the three cover pads once the cover is on, plus the opening around the port |

Checked in Blender against a model of the board:
- Nothing collides with the housing except the back clip's intended spring preload.
- All three hooks clear the board's top by 0.1 mm.
- Every new part is at least 3 mm below the cover.
- Each spring part is free of the floor along its whole span.
- The bending strain at full deflection is about 1.6 % for the rails and 1 % for the back bar, which is within what PLA can take.

The back stop is positioned from the gap measured on the first print, and the second print confirmed the fit.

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
2. **Board:** hold the ESP32 board components up and tilted, and push its USB-C port into the opening until it's flush with the outside of the wall. Then press the back half down until both side catches and the back clip click over its edges. To take it out, push the back clip's spring bar backwards with a plastic spudger, ease the rails outwards and lift the back end.
3. **Wires:** run the sensor wires over the guide rails, not under the board.
4. **Cover:** close it with 4 × M2 × 4 screws in 4 × short M2 heat-set inserts. Tighten them evenly; you should feel the pads meet the board just before the cover seats. If the cover won't close flat, sand the pads down a little.
5. **Mount:** attach the housing under the MX Keys with double-sided tape.

## Known limitations

- **Thin floor under the solder channels:** about 0.4 mm (two layers). It's inside the housing and not load-bearing, but don't press hard on the board there.
- **Thin floor around the sensor hole:** about 0.3 mm, left over from the original Apple module's recess. That's fine for a sensor that's simply pushed in, but too thin to clamp with the sensor's nut.
- **Tight fit around the USB-C port:** at least 0.25 mm all round. If your printer prints holes small, scale the opening up slightly in the slicer, or clean it up with a file.
- **Snap catches:** the rails and the back spring bar bridge slots of 15–28 mm. Bridging works without supports, but print with a 0.4 mm nozzle and don't force the board in sideways. If the click is too stiff, sand the slopes of the hooks.
  - The first version (0.9 mm rails, 1.5 mm hooks, short anchors) broke off.
  - The second version's 0.3 mm hooks didn't grip enough.
  - In the second version, the board could ride up over the low back stop.
- **Unused screw holes:** the two small holes near the sensor are left over from the holder this build doesn't use.

## Licence

These files are a remix of MakePro's design and are shared under the same licence: **[Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International (CC BY-NC-SA 4.0)](https://creativecommons.org/licenses/by-nc-sa/4.0/)**. See [`LICENSE`](LICENSE).

- **Original:** "Logitech MX Keys with Apple Touch ID" by MakePro, <https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id>
- **Changes:** as listed above

This licence covers only the files in `hardware/`. It isn't affiliated with or endorsed by Apple, Logitech or MakePro.
