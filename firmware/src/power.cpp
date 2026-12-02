#include "power.h"
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#if __has_include("tusb.h")
#include "tusb.h"
#define POWER_HAVE_TUSB 1
#endif

namespace power {

namespace {

int  wakePinNum   = -1;
bool wakeHigh     = false;
bool sensorPowered = true;
int  mvAvg        = -1;
uint32_t lastRead = 0;

#ifdef TOUCHID_SENSOR_POWER_PIN
constexpr int SENSOR_PWR = TOUCHID_SENSOR_POWER_PIN;
#endif

#ifdef TOUCHID_BATTERY_PIN
#ifndef TOUCHID_BATTERY_DIVIDER
#define TOUCHID_BATTERY_DIVIDER 2.0f
#endif

int readBatteryMv() {
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(TOUCHID_BATTERY_PIN);
  return (int)(sum / 8 * TOUCHID_BATTERY_DIVIDER);
}
#endif

// Rough resting-voltage curve for a single-cell LiPo. Under load, or while
// charging, the reading is off by up to ~0.1 V, so treat it as a fuel gauge
// with big ticks, not a meter.
int mvToPercent(int mv) {
  static const int16_t CURVE[][2] = {
    {4200, 100}, {4100, 90}, {4000, 78}, {3900, 63}, {3800, 48},
    {3700, 30}, {3600, 15}, {3500, 6}, {3400, 2}, {3300, 0},
  };
  if (mv >= CURVE[0][0]) return 100;
  for (size_t i = 1; i < sizeof CURVE / sizeof CURVE[0]; i++) {
    if (mv >= CURVE[i][0]) {
      int v0 = CURVE[i][0], p0 = CURVE[i][1], v1 = CURVE[i - 1][0], p1 = CURVE[i - 1][1];
      return p0 + (mv - v0) * (p1 - p0) / (v1 - v0);
    }
  }
  return 0;
}

}  // namespace

void begin(int wakePin, bool wakeActiveHigh) {
  wakePinNum = wakePin;
  wakeHigh = wakeActiveHigh;
  // After a deep-sleep wake the WAKEUP pin is still an RTC input; hand it back to the GPIO matrix.
  if (wokeByTouch()) rtc_gpio_deinit((gpio_num_t)wakePin);
#ifdef TOUCHID_SENSOR_POWER_PIN
  // Deep sleep releases this pin; the gate's pull-up resistor then keeps the
  // sensor off. Drive it here so the sensor starts powered.
  if (rtc_gpio_is_valid_gpio((gpio_num_t)SENSOR_PWR)) rtc_gpio_hold_dis((gpio_num_t)SENSOR_PWR);
  pinMode(SENSOR_PWR, OUTPUT);
  digitalWrite(SENSOR_PWR, LOW);
#endif
  sensorPowered = true;
#ifdef TOUCHID_BATTERY_PIN
  analogSetPinAttenuation(TOUCHID_BATTERY_PIN, ADC_11db);
  mvAvg = readBatteryMv();
  lastRead = millis();
#endif
}

bool canSwitchSensor() {
#ifdef TOUCHID_SENSOR_POWER_PIN
  return true;
#else
  return false;
#endif
}

void sensorOn() {
#ifdef TOUCHID_SENSOR_POWER_PIN
  digitalWrite(SENSOR_PWR, LOW);
  sensorPowered = true;
#endif
}

void sensorOff() {
#ifdef TOUCHID_SENSOR_POWER_PIN
  digitalWrite(SENSOR_PWR, HIGH);
  sensorPowered = false;
#endif
}

bool sensorIsOn() { return sensorPowered; }

bool hasBattery() {
#ifdef TOUCHID_BATTERY_PIN
  return true;
#else
  return false;
#endif
}

int batteryMv() { return mvAvg; }

int batteryPercent() { return mvAvg < 0 ? -1 : mvToPercent(mvAvg); }

void poll() {
#ifdef TOUCHID_BATTERY_PIN
  if (millis() - lastRead > 30000) {
    lastRead = millis();
    int mv = readBatteryMv();
    mvAvg = (mvAvg * 3 + mv) / 4;
  }
#endif
}

bool usbHost() {
#ifdef POWER_HAVE_TUSB
  return tud_mounted();
#else
  return false;
#endif
}

bool canSleep() {
#ifdef TOUCHID_SLEEP
  return wakePinNum >= 0 && rtc_gpio_is_valid_gpio((gpio_num_t)wakePinNum);
#else
  return false;
#endif
}

bool wokeByTouch() {
  return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
}

void deepSleep() {
  sensorOff();
  gpio_num_t w = (gpio_num_t)wakePinNum;
  // The touch detector stays powered from 3.3VT and pulls WAKEUP on a touch.
  rtc_gpio_init(w);
  rtc_gpio_set_direction(w, RTC_GPIO_MODE_INPUT_ONLY);
  if (wakeHigh) { rtc_gpio_pullup_dis(w); rtc_gpio_pulldown_en(w); }
  else          { rtc_gpio_pulldown_dis(w); rtc_gpio_pullup_en(w); }
  esp_sleep_enable_ext0_wakeup(w, wakeHigh ? 1 : 0);
#ifdef TOUCHID_SENSOR_POWER_PIN
  if (rtc_gpio_is_valid_gpio((gpio_num_t)SENSOR_PWR)) {
    rtc_gpio_hold_en((gpio_num_t)SENSOR_PWR);  // keep the sensor off, as well as the pull-up does
  }
#endif
  esp_deep_sleep_start();
}

}  // namespace power
