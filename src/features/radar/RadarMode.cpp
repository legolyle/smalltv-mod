#include "RadarMode.h"
#include <Arduino_GFX_Library.h>
#include <math.h>
#include "Gfx.h"
#include "RadarClient.h"
#include "config.h"
#if !defined(WITH_RAIN) || WITH_RAIN
#include "RainMap.h"
#define RADAR_HAS_MAP RAIN_MAP_SUPPORTED
#else
#define RADAR_HAS_MAP 0
#endif

RadarMode g_radarMode;

#define C_MAGENTA gfxTint(0x00F81F)   // speed vector (not in the shared palette)

static uint16_t tintRadarColor(uint32_t rgb) {
  return gfxTint(RGB565(rgb >> 16, rgb >> 8, rgb & 0xFF));
}

// Radar geometry (square 240x240 panel; the circle leaves the corners empty).
static const int CX = TFT_WIDTH / 2;
static const int CY = TFT_HEIGHT / 2;
static const int RR = 112;                 // outer ring radius, px

// dist/bearing polar -> screen xy (bearing 0 = N = up, cw).
static void polar(float distPx, float brgDeg, int& x, int& y, float offsetDeg = 0.0f) {
  float a = (brgDeg + offsetDeg) * (float)PI / 180.0f;
  x = CX + (int)lroundf(distPx * sinf(a));
  y = CY - (int)lroundf(distPx * cosf(a));
}

// Flat-earth home-relative dist/bearing (mirrors RadarClient, for airports).
static void geo(float homeLat, float homeLon, float lat, float lon,
                float& distKm, float& brg) {
  float dLat = (lat - homeLat) * 111.0f;
  float dLon = (lon - homeLon) * 111.0f * cosf(homeLat * (float)PI / 180.0f);
  distKm = sqrtf(dLat * dLat + dLon * dLon);
  brg = atan2f(dLon, dLat) * 180.0f / (float)PI;
  if (brg < 0) brg += 360.0f;
}

// The background: black, or the map (land, sea, coast, borders) from the
// map file uploaded in the Rain tab, drawn a band of rows at a time.
static void drawBackground(Arduino_GFX* gfx, const Settings& s) {
#if RADAR_HAS_MAP
  if (radarMapReady(s)) {
    static const int BAND = 8;
    uint8_t*  cls = (uint8_t*)malloc(TFT_WIDTH / 4 * BAND);
    uint16_t* row = (uint16_t*)malloc(sizeof(uint16_t) * TFT_WIDTH);
    bool ok = cls && row;
    if (ok) {
      const uint16_t col[4] = {
        gfxTint(RGB565(4, 12, 30)),      // sea
        gfxTint(RGB565(30, 34, 26)),     // land
        gfxTint(RGB565(70, 85, 105)),    // coast: dimmer than on the rain screen, under the rings
        gfxTint(RGB565(120, 100, 50)),   // border
      };
      for (int y0 = 0; ok && y0 < TFT_HEIGHT; y0 += BAND) {
        const int n = TFT_HEIGHT - y0 < BAND ? TFT_HEIGHT - y0 : BAND;
        ok = rainMapRows(radarMapPath(), y0, n, cls);
        for (int r = 0; ok && r < n; r++) {
          const uint8_t* c = cls + r * (TFT_WIDTH / 4);
          for (int x = 0; x < TFT_WIDTH; x++) row[x] = col[(c[x >> 2] >> ((x & 3) * 2)) & 3];
          gfx->draw16bitRGBBitmap(0, y0 + r, row, TFT_WIDTH, 1);
        }
      }
    }
    free(cls);
    free(row);
    if (ok) return;
  }
#else
  (void)s;
#endif
  gfx->fillScreen(C_BLACK);
}

// Marker radius scaled by the UI-size factor (min 2 px so it stays visible).
static int scaleR(float base, float k) {
  int v = (int)lroundf(base * k);
  return v < 2 ? 2 : v;
}

// Rotate a local point (lx = right wing, ly = nose) around (x,y) by a track.
static inline void rotLocal(int x, int y, float ct, float st, float lx, float ly,
                            int& ox, int& oy) {
  ox = x + (int)lroundf(lx * ct + ly * st);
  oy = y + (int)lroundf(lx * st - ly * ct);
}

static void triLocal(Arduino_GFX* gfx, int x, int y, float ct, float st, float k,
                     float ax, float ay, float bx, float by, float cx, float cy,
                     uint16_t color) {
  int x1, y1, x2, y2, x3, y3;
  rotLocal(x, y, ct, st, ax * k, ay * k, x1, y1);
  rotLocal(x, y, ct, st, bx * k, by * k, x2, y2);
  rotLocal(x, y, ct, st, cx * k, cy * k, x3, y3);
  gfx->fillTriangle(x1, y1, x2, y2, x3, y3, color);
}

// Little top-down plane silhouette (fuselage, swept main wings, tailplane)
// rotated to the aircraft's ground track. Local frame: +y = nose, +x = right.
static void planeIcon(Arduino_GFX* gfx, int x, int y, float trackDeg, float k,
                      uint16_t color) {
  float th = trackDeg * (float)PI / 180.0f;
  float ct = cosf(th), st = sinf(th);
  // Fuselage: pointed nose and tapered body.
  triLocal(gfx, x, y, ct, st, k, 0.0f, -7.4f, 1.15f, -0.2f, -1.15f, -0.2f, color);
  triLocal(gfx, x, y, ct, st, k, 1.15f, -0.2f, 0.75f, 6.4f, -1.15f, -0.2f, color);
  triLocal(gfx, x, y, ct, st, k, 0.75f, 6.4f, -0.75f, 6.4f, -1.15f, -0.2f, color);
  // Swept main wings.
  triLocal(gfx, x, y, ct, st, k, -1.05f, -1.9f, -1.05f, 1.0f, -6.2f, 3.0f, color);
  triLocal(gfx, x, y, ct, st, k,  1.05f, -1.9f,  6.2f, 3.0f,  1.05f, 1.0f, color);
  // Tailplane.
  triLocal(gfx, x, y, ct, st, k, -0.70f, 4.7f, -0.70f, 6.1f, -3.1f, 6.8f, color);
  triLocal(gfx, x, y, ct, st, k,  0.70f, 4.7f,  3.1f, 6.8f,  0.70f, 6.1f, color);
}

// Marker tiers. The density band is the number of other aircraft within
// radar.tierRadiusPx pixels: 0, 1, 2-3, 4-5, 6+. A disabled manual tier
// funnels to the next enabled higher tier, then to the nearest lower one.
static const uint8_t kAutoSize[RADAR_TIERS] = {14, 11, 8, 6, 4};

static uint8_t tierBand(uint8_t neighbours) {
  return neighbours == 0 ? 0 : neighbours == 1 ? 1
       : neighbours <= 3  ? 2 : neighbours <= 5 ? 3 : 4;
}

static uint8_t resolveTier(const Settings& s, uint8_t band) {
  for (uint8_t i = band; i < RADAR_TIERS; i++)
    if (s.radar.tierAuto || s.radar.tiers[i].enabled) return i;
  for (int i = (int)band - 1; i >= 0; i--)
    if (s.radar.tierAuto || s.radar.tiers[i].enabled) return (uint8_t)i;
  return 0xFF;
}

static void tierLook(const Settings& s, uint8_t i, uint8_t& shape, uint8_t& size, bool& text) {
  shape = s.radar.tiers[i].shape;
  size  = s.radar.tiers[i].size;
  text  = s.radar.tiers[i].text;
  if (s.radar.tierAuto) { size = kAutoSize[i]; text = (i == 0); }
  if (i == 0) shape = RADAR_SHAPE_PLANE;
  else if (i >= 3 && shape == RADAR_SHAPE_PLANE) shape = RADAR_SHAPE_ARROW;
  if (shape > RADAR_SHAPE_MAX) shape = RADAR_SHAPE_CIRCLE;
  size = constrain(size, 2, 32);
}

static void drawMarker(Arduino_GFX* gfx, int x, int y, float track,
                       uint8_t shape, uint8_t size, uint16_t color) {
  const float sz = (float)size;
  if (shape == RADAR_SHAPE_CIRCLE) {
    gfx->fillCircle(x, y, size / 2 < 2 ? 2 : size / 2, color);
    return;
  }
  if (shape == RADAR_SHAPE_LINE) {
    if (!isnan(track)) {
      const float th = track * (float)PI / 180.0f;
      const float dx = sinf(th) * sz * 0.5f, dy = cosf(th) * sz * 0.5f;
      gfx->drawLine(x - (int)lroundf(dx), y + (int)lroundf(dy),
                    x + (int)lroundf(dx), y - (int)lroundf(dy), color);
    } else {
      gfx->fillCircle(x, y, 2, color);
    }
    return;
  }
  if (shape == RADAR_SHAPE_ARROW) {
    if (!isnan(track)) {
      const float th = track * (float)PI / 180.0f;
      const float ct = cosf(th), st = sinf(th);
      const float half = sz * 0.5f;
      triLocal(gfx, x, y, ct, st, 1.0f,
               0.0f, -half, half * 0.7f, half, -half * 0.7f, half, color);
    } else {
      gfx->fillCircle(x, y, 2, color);
    }
    return;
  }
  // Plane: the silhouette is about 14 px across at scale 1.
  if (!isnan(track)) planeIcon(gfx, x, y, track, sz / 14.0f, color);
  else               gfx->fillCircle(x, y, size / 4 < 2 ? 2 : size / 4, color);
}

// Label bounding box + AABB overlap test, used to declutter callsigns. All
// labels stay fully inside the round GC9A01 glass (radius ~120 px).
struct LblBox { int16_t x, y, w, h; };
static const int LABEL_SAFE_R = 117;

static bool boxHit(const LblBox& a, const LblBox& b) {
  return !(a.x + a.w + 2 <= b.x || b.x + b.w + 2 <= a.x ||
           a.y + a.h + 2 <= b.y || b.y + b.h + 2 <= a.y);
}

static bool boxInCircle(int x, int y, int w, int h) {
  static const int dxs[4] = {0, 1, 0, 1};
  static const int dys[4] = {0, 0, 1, 1};
  for (int i = 0; i < 4; i++) {
    int px = x + dxs[i] * w - CX;
    int py = y + dys[i] * h - CY;
    if (px * px + py * py > LABEL_SAFE_R * LABEL_SAFE_R) return false;
  }
  return true;
}

static void drawCardinal(Arduino_GFX* gfx, const char* t, float deg, int r,
                         uint16_t color) {
  float a = deg * (float)PI / 180.0f;
  int px = CX + (int)lroundf(r * sinf(a));
  int py = CY - (int)lroundf(r * cosf(a));
  int w = gfxTextW(t, 1);
  gfx->setTextSize(1);
  gfx->setTextColor(color);
  gfx->setCursor(px - w / 2, py - GFX_FONT_H / 2);
  gfx->print(t);
}

// A callsign tag chosen during the placement pass, drawn before the icons so
// its black backing never hides a plane.
struct PlacedLabel {
  uint8_t  idx;
  int16_t  x, y, w, h;
  uint8_t  fs;
  bool     hasAlt;
};

// ---- the radar view --------------------------------------------------------
static void drawRadar(const Settings& s) {
  Arduino_GFX* gfx = gfxDev();
  if (!gfx) return;
  const float range = (float)s.radar.rangeKm;
  const float off = (float)s.radar.headingDeg;   // radar plot rotation, text upright
  const uint8_t sc = s.radar.uiScale;                             // 0=small,1=med,2=large
  const uint8_t txt = (sc == 0) ? 1 : 2;                          // overlay text scale
  const uint8_t labelSize = (sc == 2) ? 2 : 1;                    // tag font scale
  const float   k = (sc == 0) ? 0.65f : (sc == 2 ? 1.5f : 1.0f);  // marker geometry scale
  drawBackground(gfx, s);

  // Independent radar colors.
  const uint16_t markerColor  = tintRadarColor(s.radar.markerColor);
  const uint16_t gridColor    = tintRadarColor(s.radar.lineColor);
  const uint16_t textColor    = tintRadarColor(s.radar.textColor);
  const uint16_t airportColor = tintRadarColor(s.radar.airportColor);
  const uint16_t vectorColor  = tintRadarColor(0xFF5CB4);   // pink leader lines

  // Sonar grid: outer + two inner range rings, crosshairs, compass ticks.
  gfx->drawCircle(CX, CY, RR, gridColor);
  gfx->drawCircle(CX, CY, (RR * 2) / 3, gridColor);
  gfx->drawCircle(CX, CY, RR / 3, gridColor);
  {
    int x1, y1, x2, y2;
    polar(RR, off, x1, y1);
    polar(RR, off + 180.0f, x2, y2);
    gfx->drawLine(x1, y1, x2, y2, gridColor);
    polar(RR, off + 90.0f, x1, y1);
    polar(RR, off + 270.0f, x2, y2);
    gfx->drawLine(x1, y1, x2, y2, gridColor);
  }
  for (int deg = 15; deg < 360; deg += 15) {
    if (deg % 90 == 0) continue;                // axis lines already there
    int len = (deg % 45 == 0) ? 6 : 3;
    float a = (deg + off) * (float)PI / 180.0f;
    float sa = sinf(a), ca = cosf(a);
    int x1 = CX + (int)lroundf((float)(RR - len) * sa);
    int y1 = CY - (int)lroundf((float)(RR - len) * ca);
    int x2 = CX + (int)lroundf((float)RR * sa);
    int y2 = CY - (int)lroundf((float)RR * ca);
    gfx->drawLine(x1, y1, x2, y2, gridColor);
  }

  // Compass cardinals just inside the outer ring.
  const int cardR = RR - 11;
  drawCardinal(gfx, "N", off, cardR, textColor);
  drawCardinal(gfx, "E", off + 90.0f, cardR, textColor);
  drawCardinal(gfx, "S", off + 180.0f, cardR, textColor);
  drawCardinal(gfx, "W", off + 270.0f, cardR, textColor);

  // Home-area airports (projected like aircraft).
  int ad = scaleR(5, k);
  for (uint8_t i = 0; i < s.radar.airportCount; i++) {
    float d, b;
    geo(radarLat(s), radarLon(s), s.radar.airports[i].lat, s.radar.airports[i].lon, d, b);
    if (d > range) continue;
    int x, y;
    polar(d / range * RR, b, x, y, off);
    // Airport diamonds and names share one color.
    gfx->drawLine(x, y - ad, x + ad, y, airportColor);
    gfx->drawLine(x + ad, y, x, y + ad, airportColor);
    gfx->drawLine(x, y + ad, x - ad, y, airportColor);
    gfx->drawLine(x - ad, y, x, y - ad, airportColor);
    if (s.radar.airports[i].icao[0]) {
      gfx->setTextSize(txt);
      gfx->setTextColor(airportColor);
      gfx->setCursor(x + ad + 3, y - ad - 1);
      gfx->print(s.radar.airports[i].icao);
    }
  }

  const uint8_t n = radarCount();
  const bool labels = s.radar.showLabels;
  const uint8_t radius = constrain((int)s.radar.tierRadiusPx, 4, 40);

  // Regional density: count other aircraft within the configured radius.
  // The count selects a configurable tier (shape/size/text). Positions are
  // computed once and reused by the three passes below.
  static int16_t sx[MAX_AIRCRAFT];
  static int16_t sy[MAX_AIRCRAFT];
  static uint8_t nearCount[MAX_AIRCRAFT];
  static uint8_t tierIdx[MAX_AIRCRAFT];
  const int nearR2 = (int)radius * radius;
  for (uint8_t i = 0; i < n; i++) {
    const Aircraft& a = aircraftAt(i);
    int px, py;
    polar(a.distKm / range * RR, a.bearingDeg, px, py, off);
    sx[i] = (int16_t)px;
    sy[i] = (int16_t)py;
    nearCount[i] = 0;
  }
  for (uint8_t i = 0; i < n; i++) {
    if (aircraftAt(i).distKm > range) continue;
    for (uint8_t j = 0; j < n; j++) {
      if (j == i || aircraftAt(j).distKm > range) continue;
      const int dx = (int)sx[i] - (int)sx[j];
      const int dy = (int)sy[i] - (int)sy[j];
      if (dx * dx + dy * dy <= nearR2) nearCount[i]++;
    }
  }
  for (uint8_t i = 0; i < n; i++)
    tierIdx[i] = resolveTier(s, tierBand(nearCount[i]));

  // Round-screen overlays inside the visible circle: range bottom centre,
  // aircraft count under the N marker.
  char rng[16];
  if (s.radar.unitsMi) snprintf(rng, sizeof(rng), "%d mi", (int)lroundf(s.radar.rangeKm * 0.621371f));
  else                 snprintf(rng, sizeof(rng), "%d km", s.radar.rangeKm);
  const int rw = gfxTextW(rng, txt);
  const int rh = GFX_FONT_H * txt;
  const int rx = CX - rw / 2;
  const int ry = CY + RR - 8 - rh;

  char cnt[16];
  const bool truncated = radarTruncated();
  snprintf(cnt, sizeof(cnt), truncated ? "%d ac MAX" : "%d ac", n);
  const int cw = gfxTextW(cnt, 1);
  const int cx = CX - cw / 2;
  const int cy = CY - RR + 18;

  // Reserve overlays + the home marker so aircraft tags never cover them.
  static LblBox lbl[MAX_AIRCRAFT + 4];
  uint8_t nLbl = 0;
  lbl[nLbl++] = {(int16_t)(rx - 2), (int16_t)(ry - 1), (int16_t)(rw + 4), (int16_t)(rh + 2)};
  lbl[nLbl++] = {(int16_t)(cx - 2), (int16_t)(cy - 1), (int16_t)(cw + 4), (int16_t)(GFX_FONT_H + 2)};
  lbl[nLbl++] = {(int16_t)(CX - 6), (int16_t)(CY - 6), 12, 12};

  // First pass: place callsign/altitude tags around each aircraft, keeping
  // them inside the round glass and clear of other tags and overlays.
  static PlacedLabel placed[MAX_AIRCRAFT];
  uint8_t nPlaced = 0;
  for (uint8_t i = 0; i < n; i++) {
    const Aircraft& a = aircraftAt(i);
    if (a.distKm > range || !labels || tierIdx[i] >= RADAR_TIERS || !a.callsign[0]) continue;
    uint8_t tShape, tSize;
    bool tText;
    tierLook(s, tierIdx[i], tShape, tSize, tText);
    if (!tText) continue;
    const int x = sx[i];
    const int y = sy[i];
    int csW = (int)strlen(a.callsign) * GFX_FONT_W * labelSize;
    char alt[16];
    bool hasAlt = a.altFt > 0;
    if (hasAlt) snprintf(alt, sizeof(alt), "FL%03d", (int)(a.altFt / 100));
    int altW = hasAlt ? (int)strlen(alt) * GFX_FONT_W * labelSize : 0;
    int lw = csW > altW ? csW : altW;
    int lineGap = (labelSize == 2) ? 2 : 1;
    int lh = GFX_FONT_H * labelSize + (hasAlt ? lineGap + GFX_FONT_H * labelSize : 0);
    int gap = scaleR(9, k);
    int candX[4] = { x + gap, x - gap - lw, x - lw / 2, x - lw / 2 };
    int candY[4] = { y - lh / 2, y - lh / 2, y - gap - lh, y + gap };
    for (int c = 0; c < 4; c++) {
      LblBox box = {(int16_t)candX[c], (int16_t)candY[c], (int16_t)lw, (int16_t)lh};
      if (!boxInCircle(box.x, box.y, box.w, box.h)) continue;
      bool clash = false;
      for (uint8_t j = 0; j < nLbl; j++) if (boxHit(box, lbl[j])) { clash = true; break; }
      if (clash) continue;
      if (nLbl < MAX_AIRCRAFT + 4) lbl[nLbl++] = box;
      if (nPlaced < MAX_AIRCRAFT)
        placed[nPlaced++] = {i, box.x, box.y, box.w, box.h, labelSize, hasAlt};
      break;
    }
  }

  // Second pass: leader vectors and beyond-range rim dots (under the tags).
  for (uint8_t i = 0; i < n; i++) {
    const Aircraft& a = aircraftAt(i);
    if (a.distKm > range) {
      if (s.radar.showRimDots) {
        int x, y;
        polar(RR, a.bearingDeg, x, y, off);
        gfx->fillCircle(x, y, scaleR(3, k), markerColor);
      }
      continue;
    }
    if (s.radar.showVectors && nearCount[i] < 4 && !isnan(a.gs) && !isnan(a.track)) {
      const int x = sx[i], y = sy[i];
      float th = a.track * (float)PI / 180.0f;
      float len = constrain(a.gs * 0.08f, 6.0f, 24.0f) * k;
      int ex, ey;
      if (nearCount[i]) {
        // Crowded: a short trail behind the arrow, not a leader line.
        len = 9.0f;
        ex = x - (int)lroundf(sinf(th) * len);
        ey = y + (int)lroundf(cosf(th) * len);
      } else {
        ex = x + (int)lroundf(sinf(th) * len);
        ey = y - (int)lroundf(cosf(th) * len);
      }
      gfx->drawLine(x, y, ex, ey, vectorColor);
    }
  }

  // Draw tags with a black backing so they stay readable over the grid.
  for (uint8_t j = 0; j < nPlaced; j++) {
    const PlacedLabel& pl = placed[j];
    const Aircraft& a = aircraftAt(pl.idx);
    gfx->fillRect(pl.x - 2, pl.y - 1, pl.w + 4, pl.h + 2, C_BLACK);
    int altY = pl.y + GFX_FONT_H * pl.fs + (pl.fs == 2 ? 2 : 1);
    gfx->setTextSize(pl.fs);
    gfx->setTextColor(markerColor);
    gfx->setCursor(pl.x, pl.y);
    gfx->print(a.callsign);
    if (pl.hasAlt) {
      char alt[16];
      snprintf(alt, sizeof(alt), "FL%03d", (int)(a.altFt / 100));
      gfx->setTextColor(textColor);
      gfx->setCursor(pl.x, altY);
      gfx->print(alt);
    }
  }

  // Third pass: marker on top of tags/vectors, chosen by the resolved tier.
  for (uint8_t i = 0; i < n; i++) {
    const Aircraft& a = aircraftAt(i);
    if (a.distKm > range) continue;
    const int x = sx[i], y = sy[i];
    if (tierIdx[i] >= RADAR_TIERS) {
      gfx->fillCircle(x, y, 2, markerColor);   // all tiers disabled: minimal dot
      continue;
    }
    uint8_t tShape, tSize;
    bool tText;
    tierLook(s, tierIdx[i], tShape, tSize, tText);
    drawMarker(gfx, x, y, a.track, tShape, tSize, markerColor);
  }

  // Home marker on top.
  gfx->fillCircle(CX, CY, scaleR(4, k), C_GREEN);

  // Overlays (with black backing).
  gfx->fillRect(rx - 2, ry - 1, rw + 4, rh + 2, C_BLACK);
  gfx->setTextSize(txt);
  gfx->setTextColor(textColor);
  gfx->setCursor(rx, ry);
  gfx->print(rng);

  gfx->fillRect(cx - 2, cy - 1, cw + 4, GFX_FONT_H + 2, C_BLACK);
  gfx->setTextSize(1);
  gfx->setTextColor(truncated ? C_YELLOW : textColor);
  gfx->setCursor(cx, cy);
  gfx->print(cnt);

  if (radarError()) gfx->fillCircle(CX - 52, CY + RR - 26, 3, C_RED);
}

// ---- DisplayMode ----------------------------------------------------------
void RadarMode::begin(const Settings& s) {
  radarInit(s);
  renderedOk_ = 0xFFFFFFFF;
  renderedError_ = false;
  needRender_ = true;
}

void RadarMode::invalidate(const Settings& s) {
  radarInit(s);
  radarForceRefresh();
  renderedOk_ = 0xFFFFFFFF;
  needRender_ = true;
}

void RadarMode::render(const Settings& s) {
  if (radarLat(s) == 0.0f && radarLon(s) == 0.0f) {
    gfxMessage("Plane radar", "Set home location", C_YELLOW);
    return;
  }
  drawRadar(s);
}

void RadarMode::service(const Settings& s) {
  radarService(s);

  uint32_t ok = radarLastOkMs();
  bool err = radarError();
  if (ok != renderedOk_ || err != renderedError_) {
    renderedOk_ = ok;
    renderedError_ = err;
    needRender_ = true;
  }

  if (needRender_) {
    render(s);
    needRender_ = false;
  }
}
