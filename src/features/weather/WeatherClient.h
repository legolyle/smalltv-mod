// WeatherClient.h — fetches current conditions from a small HTTP JSON feed.
//
// The default feed is the local cached Open-Meteo proxy (radar-tools/
// adsb-weather-feed). It accepts the normalized shape this client's feed uses
// and also understands an Open-Meteo "current"+"daily" answer, so pointing the
// URL straight at api.open-meteo.com works too (plain HTTP only on the
// ESP8266: no BearSSL allocation in the radar's tight heap).
#pragma once
#include <Arduino.h>
#include "Settings.h"
#include "WeatherData.h"

void weatherInit(const Settings& s);     // reset + poll ASAP
void weatherService(const Settings& s);  // call often; self-times the polling
void weatherForceRefresh();              // poll on the next service() call

bool             weatherWanted(const Settings& s);  // weather mode or carousel
bool             weatherValid();                    // a good answer is held
const WeatherNow& weatherNow();
bool             weatherError();                    // most recent fetch failed
bool             weatherStale(const Settings& s);   // held answer is too old
uint32_t         weatherLastOkMs();
uint32_t         weatherLastTryMs();
const String&    weatherLastUrl();

// ---- diagnostics, reported by /api/status ---------------------------------
enum WeatherStage : uint8_t {
  WEATHER_IDLE = 0,
  WEATHER_NO_HOME,       // location still 0,0
  WEATHER_NO_URL,        // feed URL not set
  WEATHER_CONNECT_FAIL,  // begin() or transport error before the response
  WEATHER_HTTP_ERROR,    // server answered something other than 200
  WEATHER_TOO_LARGE,     // announced body over WEATHER_MAX_BODY
  WEATHER_PARSE_FAIL,    // 200, but the JSON had no usable current conditions
  WEATHER_OK,
};

WeatherStage weatherStage();
const char*  weatherStageName();   // short machine-readable name
int          weatherLastHttp();    // >0 HTTP, <0 client error, 0 none
