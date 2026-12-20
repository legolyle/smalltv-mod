// WeatherData.h — what the weather screen holds from the last good fetch.
//
// Metric units throughout (the feeds are metric); the mode converts for the
// panel when WeatherSettings.unitsF is set. Kept small: this struct is static
// in the ESP8266 image.
#pragma once
#include <Arduino.h>

struct WeatherNow {
  bool     valid;
  float    tempC;
  float    feelsC;
  float    highC;       // today
  float    lowC;        // today
  float    windKmh;
  uint8_t  humidity;    // 0..100 %
  uint8_t  code;        // WMO weather code (0..99)
  bool     isDay;
  uint32_t updated;     // feed's unix time, 0 when it sent none
  uint8_t  tomorrowCode;
  float    tomorrowHighC;
  float    tomorrowLowC;
};
