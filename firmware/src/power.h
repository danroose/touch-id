// Battery, sensor power and sleep.
//
// All of this is optional and switched on by build flags in platformio.ini
// (env:supermini-s3-battery). Without them the board behaves as before:
// sensor always powered, never sleeps, no battery reading.
//
//   TOUCHID_SENSOR_POWER_PIN  GPIO driving the sensor's main-module power switch
//                             (P-MOSFET gate: LOW = on). The touch detector
//                             (white, 3.3VT) stays on 3V3 and wakes the board.
//   TOUCHID_BATTERY_PIN       ADC1 GPIO on the battery voltage divider
//   TOUCHID_BATTERY_DIVIDER   divider ratio, e.g. 2.0 for two equal resistors
//   TOUCHID_SLEEP             deep sleep when idle and no USB host is connected

#pragma once
#include <Arduino.h>

namespace power {

void begin(int wakePin, bool wakeActiveHigh);

// Sensor main module (scanner, matcher, LED ring).
bool canSwitchSensor();
void sensorOn();
void sensorOff();          // also releases the UART pins so they can't back-power it
bool sensorIsOn();

// Battery. mv and percent are -1 if there is no battery input.
bool hasBattery();
int  batteryMv();          // averaged, refreshed by poll()
int  batteryPercent();
void poll();               // call from loop()

// A USB host (computer or KVM port) has the board enumerated.
bool usbHost();

// Sleep.
bool canSleep();
bool wokeByTouch();        // this boot came from a touch during deep sleep
[[noreturn]] void deepSleep();

}  // namespace power
