// WeatherMode.h — current conditions screen for the round 1.28" gadget.
//
// One screen: WMO condition icon, condition text, the current temperature in a
// large face, today's high/low, humidity and wind, and how old the answer is.
// Owns its fetch (WeatherClient) and its render/dirty state.
#pragma once
#include "Mode.h"
#include "config.h"

class WeatherMode : public DisplayMode {
 public:
  const char* id() const override { return "weather"; }
  uint8_t     modeConst() const override { return MODE_WEATHER; }

  void begin(const Settings& s) override;
  void service(const Settings& s) override;
  void invalidate(const Settings& s) override;
  void wake(const Settings& s) override { needRender_ = true; }

 private:
  void render(const Settings& s);

  uint32_t renderedOk_ = 0xFFFFFFFF;
  bool     renderedError_ = false;
  uint8_t  renderedStage_ = 0xFF;
  uint32_t renderedMinute_ = 0xFFFFFFFF;
  bool     needRender_ = true;
};

extern WeatherMode g_weatherMode;
