#include "WeatherClient.h"
#include <ArduinoJson.h>
#include <math.h>
#include "Platform.h"
#include "config.h"

// Current conditions, held across failed polls (the screen keeps the last good
// answer and marks it stale/offline instead of going blank).
static WeatherNow  g_now = {};
static bool        g_error = false;
static WeatherStage g_stage = WEATHER_IDLE;
static int         g_lastHttp = 0;
static uint32_t    g_lastOkMs = 0;
static uint32_t    g_lastTryMs = 0;
static uint32_t    g_nextPollMs = 0;
static float       g_homeLat = 1000.0f, g_homeLon = 1000.0f;  // impossible: first init clears
static String      g_lastUrl;

bool weatherWanted(const Settings& s) {
  return s.mode == MODE_WEATHER || (s.mode == MODE_CAROUSEL && s.carouselWeather);
}

bool             weatherValid()    { return g_now.valid; }
const WeatherNow& weatherNow()     { return g_now; }
bool             weatherError()    { return g_error; }
uint32_t         weatherLastOkMs() { return g_lastOkMs; }
uint32_t         weatherLastTryMs(){ return g_lastTryMs; }
const String&    weatherLastUrl()  { return g_lastUrl; }
WeatherStage     weatherStage()    { return g_stage; }
int              weatherLastHttp() { return g_lastHttp; }

bool weatherStale(const Settings& s) {
  if (!g_lastOkMs) return false;   // nothing held: the empty screen says why
  const uint32_t limit = (uint32_t)s.weather.pollSec * 1000UL + WEATHER_STALE_MS;
  return millis() - g_lastOkMs > limit;
}

const char* weatherStageName() {
  switch (g_stage) {
    case WEATHER_NO_HOME:      return "no location";
    case WEATHER_NO_URL:       return "no feed url";
    case WEATHER_CONNECT_FAIL: return "connect failed";
    case WEATHER_HTTP_ERROR:   return "http error";
    case WEATHER_TOO_LARGE:    return "reply too large";
    case WEATHER_PARSE_FAIL:   return "parse failed";
    case WEATHER_OK:           return "ok";
    default:                   return "idle";
  }
}

void weatherInit(const Settings& s) {
  if (!weatherWanted(s)) return;
  const float lat = weatherLat(s), lon = weatherLon(s);
  if (lat != g_homeLat || lon != g_homeLon) {
    // A different place: the held answer is for the old one.
    g_now.valid = false;
    g_lastOkMs = 0;
    g_homeLat = lat;
    g_homeLon = lon;
  }
  g_error = false;
  g_lastHttp = 0;
  g_stage = WEATHER_IDLE;
  g_lastUrl = "";
  g_nextPollMs = millis();   // poll on the first service()
}

void weatherForceRefresh() { g_nextPollMs = millis(); }

static bool readNum(JsonVariantConst v, float& out) {
  if (!(v.is<float>() || v.is<int>())) return false;
  out = v.as<float>();
  return true;
}

static bool dailyAt(JsonObjectConst daily, const char* key, uint8_t idx, float& out) {
  JsonArrayConst arr = daily[key].as<JsonArrayConst>();
  if (arr.isNull() || arr.size() <= idx) return false;
  return readNum(arr[idx], out);
}

// ---- one GET + parse -------------------------------------------------------
static bool fetchWeather(const Settings& s) {
  String url = s.weather.feedUrl;
  url += url.indexOf('?') >= 0 ? '&' : '?';
  url += F("lat=");
  url += String(weatherLat(s), 4);
  url += F("&lon=");
  url += String(weatherLon(s), 4);
  g_lastUrl = url;

  WiFiClient client;
  HTTPClient http;
  http.useHTTP10(true);   // close-delimited body; the local proxy sends no chunks
  http.setTimeout(s.httpTimeout);
  http.setReuse(false);
  if (!http.begin(client, url)) { g_stage = WEATHER_CONNECT_FAIL; return false; }
  http.addHeader(F("Accept"), F("application/json"));
  http.setUserAgent(F(WEATHER_USER_AGENT));
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

  int code = http.GET();
  g_lastHttp = code;
  if (code != HTTP_CODE_OK) {
    http.end();
    g_stage = (code < 0) ? WEATHER_CONNECT_FAIL : WEATHER_HTTP_ERROR;
    return false;
  }
  const int len = http.getSize();
  if (len > WEATHER_MAX_BODY) { http.end(); g_stage = WEATHER_TOO_LARGE; return false; }

  // Only the fields either shape uses; the filter keeps the parsed document
  // under ~200 bytes of pool on the ESP8266.
  JsonDocument filter;
  filter[F("ok")]      = true;
  filter[F("updated")] = true;
  filter[F("temp")]    = true;
  filter[F("feels")]   = true;
  filter[F("humidity")] = true;
  filter[F("wind")]    = true;
  filter[F("code")]    = true;
  filter[F("is_day")]  = true;
  filter[F("high")]    = true;
  filter[F("low")]     = true;
  filter[F("tomorrow_high")] = true;
  filter[F("tomorrow_low")]  = true;
  filter[F("tomorrow_code")] = true;
  JsonObject cur = filter[F("current")].to<JsonObject>();
  cur[F("temperature_2m")]       = true;
  cur[F("apparent_temperature")] = true;
  cur[F("relative_humidity_2m")] = true;
  cur[F("weather_code")]         = true;
  cur[F("wind_speed_10m")]       = true;
  cur[F("is_day")]               = true;
  JsonObject daily = filter[F("daily")].to<JsonObject>();
  daily[F("temperature_2m_max")] = true;
  daily[F("temperature_2m_min")] = true;
  daily[F("weather_code")]       = true;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
  http.end();
  if (err) { g_stage = WEATHER_PARSE_FAIL; return false; }

  JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root[F("ok")].is<bool>() && !root[F("ok")].as<bool>()) {
    g_stage = WEATHER_PARSE_FAIL;   // the proxy said the upstream failed
    return false;
  }

  WeatherNow n = {};
  bool haveTemp = false, haveFeels = false, haveHigh = false, haveLow = false;
  bool haveHum = false, haveWind = false, haveCode = false, haveDay = false;
  float v;

  if (readNum(root[F("temp")], v))    { n.tempC = v; haveTemp = true; }
  if (readNum(root[F("feels")], v))   { n.feelsC = v; haveFeels = true; }
  if (readNum(root[F("high")], v))    { n.highC = v; haveHigh = true; }
  if (readNum(root[F("low")], v))     { n.lowC = v; haveLow = true; }
  if (readNum(root[F("wind")], v))    { n.windKmh = v; haveWind = true; }
  if (readNum(root[F("humidity")], v)){ n.humidity = (uint8_t)constrain((int)lroundf(v), 0, 100); haveHum = true; }
  if (readNum(root[F("code")], v))    { n.code = (uint8_t)constrain((int)lroundf(v), 0, 99); haveCode = true; }
  if (root[F("is_day")].is<int>() || root[F("is_day")].is<bool>()) { n.isDay = root[F("is_day")].as<int>() != 0; haveDay = true; }
  n.updated = root[F("updated")].as<uint32_t>();
  if (readNum(root[F("tomorrow_high")], v)) n.tomorrowHighC = v;
  if (readNum(root[F("tomorrow_low")], v))  n.tomorrowLowC = v;
  if (readNum(root[F("tomorrow_code")], v)) n.tomorrowCode = (uint8_t)constrain((int)lroundf(v), 0, 99);

  // Open-Meteo-shaped answer (api.open-meteo.com/v1/forecast?current=...).
  JsonObjectConst c = root[F("current")].as<JsonObjectConst>();
  if (!c.isNull()) {
    if (!haveTemp && readNum(c[F("temperature_2m")], v))       { n.tempC = v; haveTemp = true; }
    if (!haveFeels && readNum(c[F("apparent_temperature")], v)){ n.feelsC = v; haveFeels = true; }
    if (!haveHum && readNum(c[F("relative_humidity_2m")], v))  { n.humidity = (uint8_t)constrain((int)lroundf(v), 0, 100); haveHum = true; }
    if (!haveWind && readNum(c[F("wind_speed_10m")], v))       { n.windKmh = v; haveWind = true; }
    if (!haveCode && readNum(c[F("weather_code")], v))         { n.code = (uint8_t)constrain((int)lroundf(v), 0, 99); haveCode = true; }
    if (!haveDay && (c[F("is_day")].is<int>() || c[F("is_day")].is<bool>()))
      { n.isDay = c[F("is_day")].as<int>() != 0; haveDay = true; }
  }
  JsonObjectConst d = root[F("daily")].as<JsonObjectConst>();
  if (!d.isNull()) {
    if (!haveHigh && dailyAt(d, "temperature_2m_max", 0, v)) { n.highC = v; haveHigh = true; }
    if (!haveLow  && dailyAt(d, "temperature_2m_min", 0, v)) { n.lowC = v; haveLow = true; }
    if (!haveCode && dailyAt(d, "weather_code", 0, v))    n.code = (uint8_t)constrain((int)lroundf(v), 0, 99);
    if (dailyAt(d, "temperature_2m_max", 1, v)) n.tomorrowHighC = v;
    if (dailyAt(d, "temperature_2m_min", 1, v)) n.tomorrowLowC = v;
    if (dailyAt(d, "weather_code", 1, v))    n.tomorrowCode = (uint8_t)constrain((int)lroundf(v), 0, 99);
  }

  if (!haveTemp || n.tempC < -90.0f || n.tempC > 70.0f) {
    g_stage = WEATHER_PARSE_FAIL;
    return false;
  }
  if (!haveFeels) n.feelsC = n.tempC;
  if (!haveHigh)  n.highC = n.tempC;
  if (!haveLow)   n.lowC = n.tempC;
  if (!haveWind)  n.windKmh = 0;
  if (!haveHum)   n.humidity = 0;
  if (!haveDay)   n.isDay = true;
  if (!haveCode)  n.code = 0;
  n.valid = true;
  g_now = n;
  g_lastOkMs = millis();
  g_error = false;
  g_stage = WEATHER_OK;
  return true;
}

void weatherService(const Settings& s) {
  if (!weatherWanted(s)) return;
  if (weatherLat(s) == 0.0f && weatherLon(s) == 0.0f) { g_stage = WEATHER_NO_HOME; return; }
  if (s.weather.feedUrl.length() < 8) { g_stage = WEATHER_NO_URL; return; }
  if ((int32_t)(millis() - g_nextPollMs) < 0) return;

  g_lastTryMs = millis();
  const bool ok = fetchWeather(s);
  if (ok) {
    g_nextPollMs = millis() + (uint32_t)s.weather.pollSec * 1000UL;
  } else {
    g_error = true;                 // keep the last good answer on screen
    g_nextPollMs = millis() + 60000UL;   // try again in a minute, not a full poll
  }
}
