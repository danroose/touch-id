# 3D-printed housing

A housing that sits under a Logitech MX Keys S and holds the fingerprint sensor and the ESP32-S3 board. It's a remix of **[Logitech MX Keys with Apple Touch ID](https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id)** by **MakePro** on Printables, adapted for this project's round R503-style sensor instead of Apple's Touch ID module.

## Files

| File | Part | Size (mm) |
|---|---|---|
| [`print/main_housing.3mf`](print/main_housing.3mf) / [`.stl`](print/main_housing.stl) | Main housing with the 25 mm sensor hole | 248.9 × 57.7 × 17.9 |
| [`print/housing_cover.3mf`](print/housing_cover.3mf) / [`.stl`](print/housing_cover.stl) | Bottom cover, shortened to match | 248.9 × 57.8 × 7.1 |
| [`print/sensor_holder.3mf`](print/sensor_holder.3mf) / [`.stl`](print/sensor_holder.stl) | Plate that holds the sensor in from behind | 24.8 × 22.4 × 2.8 |
| [`source/touch-id-housing.blend`](source/touch-id-housing.blend) | Blender file with the original and modified parts | |

All files are in millimetres and open in PrusaSlicer, Bambu Studio and similar slicers. The 3MF and STL versions of each part are the same shape.

The original design's Lightning connector holder isn't included, because this build doesn't use Apple's Lightning electronics.

## Changes from the original

- **Sensor hole** widened from the original Touch ID opening to **25.0 mm**, for a 23.8 mm sensor with a little clearance. Tested: the sensor fits.
- **Sensor end of the housing** enlarged by 12.5 mm so the bigger hole fits. The curve where the keyboard sits is unchanged.
- **Long section** shortened by 12.5 mm so the housing still prints flat on a 250 × 210 mm bed. The total length is back to 248.9 mm.
- **Cover** lengthened and shortened by the same amounts, so it still lines up with the housing.
- **Sensor holder** redrawn: a 24.8 × 22.4 mm rounded plate with a centre boss that presses on the sensor, and two M2 screw holes. The original holder would have fallen through the larger hole.

## Printing

Settings from the original design, which work for these parts too:

- **Material:** PLA
- **Nozzle:** 0.4 mm
- **Layer height:** 0.2 mm
- **Walls:** 3 perimeters
- **Infill:** 15–20 %
- **Supports:** needed for the main housing only
- **Brim:** not needed under normal conditions

The main housing is 248.9 mm long, so it only just fits flat on a 250 × 210 mm bed. On a smaller bed, rotate it diagonally.

## Hardware

- 4 × M2 × 4 screws and 4 × short M2 heat-set inserts, for the cover
- 2 × M2 × 3 screws, for the sensor holder
- Double-sided tape to attach the housing under the MX Keys

## Known limitations

- **The wall beside the holder's screw holes is thin.** With the 25 mm hole, only about 0.9 mm of plastic is left between each screw hole and the sensor hole. Don't overtighten those screws. Moving the holes about 1 mm further into the corners would leave roughly 1.8 mm.
- **The USB-C slot is tight.** It's 9.0 × 2.5 mm, unchanged from the original design. It fits the metal tip of a USB-C plug but not most plastic plug ends. Widen it, or feed the cable through before plugging it into the board.

## Licence

These files are a remix of MakePro's design and are shared under the same licence: **[Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International (CC BY-NC-SA 4.0)](https://creativecommons.org/licenses/by-nc-sa/4.0/)**. See [`LICENSE`](LICENSE).

- **Original:** "Logitech MX Keys with Apple Touch ID" by MakePro, <https://www.printables.com/model/1853263-logitech-mx-keys-with-apple-touch-id>
- **Changes:** as listed above

This licence covers only the files in `hardware/`. It isn't affiliated with or endorsed by Apple, Logitech or MakePro.
