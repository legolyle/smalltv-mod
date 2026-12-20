#include "WeatherMode.h"
#include <Arduino_GFX_Library.h>
#include <math.h>
#include "Gfx.h"
#include "WeatherClient.h"
#include "config.h"

WeatherMode g_weatherMode;

#define WX_GRAY gfxTint(RGB565(200, 208, 218))
#define WX_BLUE gfxTint(RGB565(77, 166, 255))

static void centerText(Arduino_GFX* gfx, const char* s, int y, uint8_t size, uint16_t color) {
  int w = (int)strlen(s) * GFX_FONT_W * size;
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor((TFT_WIDTH - w) / 2, y);
  gfx->print(s);
}

static const char* wxText(uint8_t code) {
  if (code == 0) return "Clear";
  if (code <= 2) return "Partly cloudy";
  if (code == 3) return "Overcast";
  if (code == 45 || code == 48) return "Fog";
  if (code >= 51 && code <= 57) return "Drizzle";
  if (code >= 61 && code <= 67) return "Rain";
  if (code >= 71 && code <= 77) return "Snow";
  if (code >= 80 && code <= 82) return "Showers";
  if (code >= 85 && code <= 86) return "Snow showers";
  if (code >= 95) return "Thunderstorm";
  return "Weather";
}

static void drawSun(Arduino_GFX* gfx, int x, int y, int r, uint16_t color) {
  gfx->fillCircle(x, y, r, color);
  for (int i = 0; i < 8; i++) {
    float a = i * (float)PI / 4.0f;
    int x1 = x + (int)lroundf(sinf(a) * (r + 4));
    int y1 = y - (int)lroundf(cosf(a) * (r + 4));
    int x2 = x + (int)lroundf(sinf(a) * (r + 10));
    int y2 = y - (int)lroundf(cosf(a) * (r + 10));
    gfx->drawLine(x1, y1, x2, y2, color);
  }
}

static void drawMoon(Arduino_GFX* gfx, int x, int y, int r) {
  gfx->fillCircle(x, y, r, C_WHITE);
  gfx->fillCircle(x + r * 55 / 100, y - r * 35 / 100, r * 90 / 100, C_BLACK);
}

static void drawCloud(Arduino_GFX* gfx, int x, int y, int r, uint16_t color) {
  gfx->fillCircle(x - r, y, r, color);
  gfx->fillCircle(x, y - r / 2, r + 2, color);
  gfx->fillCircle(x + r, y, r - 2, color);
  gfx->fillRect(x - r, y, 2 * r + 1, r, color);
}

static void weatherIcon(Arduino_GFX* gfx, int x, int y, uint8_t code, bool day) {
  if (code == 0) {
    if (day) drawSun(gfx, x, y, 18, C_YELLOW);
    else     drawMoon(gfx, x, y, 18);
    return;
  }
  if (code <= 2) {
    if (day) drawSun(gfx, x - 14, y - 10, 11, C_YELLOW);
    else     drawMoon(gfx, x - 14, y - 10, 11);
    drawCloud(gfx, x + 6, y + 6, 14, WX_GRAY);
    return;
  }
  if (code == 45 || code == 48) {
    for (int i = 0; i < 4; i++) {
      int w = (i == 0 || i == 3) ? 34 : 46;
      gfx->drawFastHLine(x - w / 2, y - 9 + i * 7, w, WX_GRAY);
    }
    return;
  }
  const bool rain   = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
  const bool snow   = (code >= 71 && code <= 77) || (code >= 85 && code <= 86);
  const bool storm  = code >= 95;
  drawCloud(gfx, x, y - 8, 14, WX_GRAY);
  if (rain) {
    for (int i = -1; i <= 1; i++) {
      int x0 = x + i * 12;
      gfx->drawLine(x0, y + 8, x0 - 2, y + 18, WX_BLUE);
    }
  } else if (snow) {
    for (int i = -1; i <= 1; i++) gfx->fillCircle(x + i * 12, y + 12, 2, C_WHITE);
  } else if (storm) {
    gfx->drawLine(x + 3, y + 6, x - 4, y + 17, C_YELLOW);
    gfx->drawLine(x - 4, y + 17, x + 2, y + 17, C_YELLOW);
    gfx->drawLine(x + 2, y + 17, x - 5, y + 28, C_YELLOW);
  }
}

// Large temperature: digits, a drawn degree ring and the unit letter. The
// built-in font has no reliable degree glyph, so the ring is two circles.
static void drawTemperature(Arduino_GFX* gfx, float c, bool fahrenheit) {
  long t = lroundf(fahrenheit ? c * 9.0f / 5.0f + 32.0f : c);
  char digits[8];
  snprintf(digits, sizeof(digits), "%ld", t);
  const uint8_t size = 6;
  const int digitW = gfxTextW(digits, size);
  const int ringR = 3;
  const int gap = 5;
  const int unitW = GFX_FONT_W * 3;
  const int total = digitW + gap + ringR * 2 + 2 + unitW;
  int x = (TFT_WIDTH - total) / 2;
  const int y = 112;

  gfx->setTextSize(size);
  gfx->setTextColor(C_WHITE);
  gfx->setCursor(x, y);
  gfx->print(digits);

  int ringX = x + digitW + gap + ringR;
  gfx->drawCircle(ringX, y + 7, ringR, C_WHITE);

  gfx->setTextSize(3);
  gfx->setTextColor(C_WHITE);
  gfx->setCursor(ringX + ringR + 3, y + 3);
  gfx->print(fahrenheit ? "F" : "C");
}

static void ageText(uint32_t agoMs, bool offline, char* out, size_t n) {
  char base[16];
  if (agoMs < 60000UL)        snprintf(base, sizeof(base), "now");
  else if (agoMs < 3600000UL) snprintf(base, sizeof(base), "%u min", (unsigned)(agoMs / 60000UL));
  else                        snprintf(base, sizeof(base), "%u h", (unsigned)(agoMs / 3600000UL));
  if (offline) snprintf(out, n, "%s  offline", base);
  else         snprintf(out, n, "%s%s", base, agoMs < 60000UL ? "" : " ago");
}

static void drawEmpty() {
  Arduino_GFX* gfx = gfxDev();
  if (!gfx) return;
  gfx->fillScreen(C_BLACK);
  centerText(gfx, "Weather", 54, 3, C_WHITE);
  const char* msg = "Waiting for data";
  if (weatherStage() == WEATHER_NO_HOME) msg = "Set the location";
  else if (weatherStage() == WEATHER_NO_URL) msg = "Set the feed URL";
  centerText(gfx, msg, 102, 2, C_YELLOW);
  if (weatherStage() != WEATHER_NO_HOME && weatherStage() != WEATHER_NO_URL)
    centerText(gfx, weatherStageName(), 128, 1, C_GRAY);
}

static void drawWeather(const Settings& s, const WeatherNow& n) {
  Arduino_GFX* gfx = gfxDev();
  if (!gfx) return;
  gfx->fillScreen(C_BLACK);

  const bool f = s.weather.unitsF;
  weatherIcon(gfx, TFT_WIDTH / 2, 58, n.code, n.isDay);
  centerText(gfx, wxText(n.code), 90, 2, C_WHITE);
  drawTemperature(gfx, n.tempC, f);

  const int hi = (int)lroundf(f ? n.highC * 9.0f / 5.0f + 32.0f : n.highC);
  const int lo = (int)lroundf(f ? n.lowC * 9.0f / 5.0f + 32.0f : n.lowC);
  char hl[28];
  snprintf(hl, sizeof(hl), "H %d   L %d", hi, lo);
  centerText(gfx, hl, 164, 2, WX_GRAY);

  char hw[36];
  if (f) snprintf(hw, sizeof(hw), "%u%%  %.0f mph", n.humidity, n.windKmh * 0.621371f);
  else   snprintf(hw, sizeof(hw), "%u%%  %.0f km/h", n.humidity, n.windKmh);
  centerText(gfx, hw, 186, 2, C_WHITE);

  const bool err = weatherError() || weatherStale(s);
  char age[28];
  ageText(weatherLastOkMs() ? millis() - weatherLastOkMs() : 0, err, age, sizeof(age));
  centerText(gfx, age, 204, 1, err ? C_RED : C_GRAY);
  if (err) gfx->fillCircle(178, 42, 4, C_RED);
}

// ---- DisplayMode ----------------------------------------------------------
void WeatherMode::begin(const Settings& s) {
  weatherInit(s);
  renderedOk_ = 0xFFFFFFFF;
  renderedError_ = false;
  renderedStage_ = 0xFF;
  renderedMinute_ = 0xFFFFFFFF;
  needRender_ = true;
}

void WeatherMode::invalidate(const Settings& s) {
  weatherInit(s);
  weatherForceRefresh();
  renderedOk_ = 0xFFFFFFFF;
  renderedError_ = false;
  renderedStage_ = 0xFF;
  renderedMinute_ = 0xFFFFFFFF;
  needRender_ = true;
}

void WeatherMode::render(const Settings& s) {
  if (weatherValid()) drawWeather(s, weatherNow());
  else                drawEmpty();
}

void WeatherMode::service(const Settings& s) {
  weatherService(s);

  const uint32_t ok = weatherLastOkMs();
  const bool err = weatherError();
  const uint8_t stage = (uint8_t)weatherStage();
  const uint32_t minute = millis() / 60000UL;   // the age line moves once a minute
  if (ok != renderedOk_ || err != renderedError_ || stage != renderedStage_ || minute != renderedMinute_) {
    renderedOk_ = ok;
    renderedError_ = err;
    renderedStage_ = stage;
    renderedMinute_ = minute;
    needRender_ = true;
  }

  if (needRender_) {
    render(s);
    needRender_ = false;
  }
}
