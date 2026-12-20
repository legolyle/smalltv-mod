// board_esp8266_radar128.h — pin map + panel quirks for the GeekMagic
// "Aircraft Radar" 1.28" round gadget (ESP-12F / ESP8266, 1.28" 240x240
// GC9A01 round IPS over hardware SPI).
//
// Derived from board_esp8266.h: same ESP-12F carrier pin map as the SmallTV
// (the backlight on GPIO5 was confirmed working on this unit), but the panel
// is a GC9A01 round LCD driven through Arduino_GFX's Arduino_GC9A01 class
// instead of the ST7789 with its SPI-mode-3 quirk.
#pragma once

// Selects the GC9A01 panel path in Gfx.cpp (SPI mode 0, GC9A01 rotation
// MADCTL, no ST7789 row offsets).
#define TFT_PANEL_GC9A01 1

// Display wiring (GC9A01 240x240 round over hardware SPI)
//   ESP8266 HW-SPI fixed pins: SCLK=GPIO14, MOSI=GPIO13.
#define TFT_SCLK   14   // D5  (HW SPI clock, fixed)
#define TFT_MOSI   13   // D7  (HW SPI data,  fixed)
#define TFT_DC      0   // D3  (data/command)
#define TFT_RST     2   // D4  (reset)
#define TFT_CS     15   // D8  (chip select)
#define TFT_BL      5   // D1  (backlight, PWM capable)

// GC9A01 MADCTL's reset default (0x08) has the BGR bit set; most modules wire
// the panel BGR. Runtime-overridable in the Display tab via colorOrder.
#define TFT_BGR     1

// Backlight is active-low. Runtime-overridable.
#define TFT_BL_DEFAULT_INVERTED true

// Ambient light sensor (LDR) on the ESP8266 ADC. Not populated on the round
// radar units; auto-brightness stays opt-in via settings, so this is unused
// unless someone turns it on.
#define HAS_LDR     1
#define LDR_PIN    A0
#define ADC_MAX  1023   // ESP8266 ADC is 10-bit

// Physical button on the top of the case. The Radar 1.28 wires it to GPIO16
// (D0), not the SmallTV's GPIO4: a scan during bring-up saw GPIO16 toggle on
// every press while GPIO4 stayed quiet. GPIO16 has no internal pull-up, so the
// board must carry one (it reads high at rest here); the switch shorts the pin
// to GND. GPIO16 has no boot-strap role, so a press held during reset cannot
// change the boot mode.
#define BTN_PIN        16
#define BTN_DIGITAL    1
#define BTN_ACTIVE_LOW 1

// Vendor-style defaults: single click cycles the radar range, double and long
// press switch between the radar and the weather screen (the vendor's long
// press also saves the screen for the next boot, which this firmware does by
// persisting the mode). Values are BTN_ACT_*; see config.h.
#define BTN_DEFAULT_SHORT   7   // BTN_ACT_RANGE
#define BTN_DEFAULT_DOUBLE  8   // BTN_ACT_TOGGLE_WX
#define BTN_DEFAULT_TRIPLE  13  // BTN_ACT_TOGGLE_PUBLIC
#define BTN_DEFAULT_LONG    8   // BTN_ACT_TOGGLE_WX
