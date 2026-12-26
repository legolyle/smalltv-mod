# Radar 1.28 fork notes

This fork adds a **GeekMagic “Aircraft Radar” 1.28"** build (`env:radar128`) to
[smalltv-mod](https://github.com/giovi321/smalltv-mod). It keeps the upstream
code and web UI, and adds what this round gadget needs:

- GC9A01 240×240 round panel support (`src/board_esp8266_radar128.h`)
- the vendor-style green/amber radar screen
- the physical button on **GPIO16** (the SmallTV uses GPIO4; this unit does not)
- a **weather screen** from a local JSON feed
- **local + public ADS-B merge**: the local RTL-SDR feed is supplemented by a
  public feed over a LAN relay, deduplicated by ICAO address
- button actions configurable in the web UI

## Hardware

| Function | GPIO | Notes |
|---|---|---|
| SPI SCLK | 14 | hardware SPI |
| SPI MOSI | 13 | hardware SPI |
| DC | 0 | |
| RST | 2 | |
| CS | 15 | |
| Backlight | 5 | active-low, PWM |
| Button | **16** | active-low to GND, external pull-up; no internal pull-up on GPIO16 |

The button is **not** on GPIO4 like the 1.54" SmallTV. A pin scan found GPIO16
toggling on every press while GPIO4 stayed idle.

## Build and flash

```sh
pio run -e radar128
```

The image is `3.19.1-radar128` and is built with:

- `WITH_WEATHER=1`
- ticker, usage, theme, HA, rain and notify compiled out
- GitHub self-update off (so it cannot pull the ST7789 SmallTV image)

Flash `/.pio/build/radar128/firmware.bin` through the device web UI
(System → Upload & flash) or:

```sh
curl -F "firmware=@.pio/build/radar128/firmware.bin" http://<device-ip>/update
```

**Power-cycle after OTA on this unit.** The first boot after an OTA sometimes
stops answering HTTP/TCP while mDNS/ARP still reply; unplugging and replugging
USB fixes it.

## Button

Defaults on this board (web UI → Display → Button):

| Press | Action |
|---|---|
| short | cycle the configured range steps (default 5/10/15/25/50/75/100/150/200/250/300/400/460 km; Max range caps them) |
| double | toggle radar ↔ weather |
| triple | toggle the public ADS-B supplement on/off |
| long | toggle radar ↔ weather |

The mode chosen with the button is saved, so the device boots into it. Every
action in the web UI selects can be assigned to short/double/triple/long,
including weather, radar, public-data toggle, brightness, refresh, screen off,
network info and notification acknowledge.

## Weather

The Weather tab takes a plain-HTTP JSON feed URL. The bundled host relay
(`tools/radar128-host/adsb-weather-feed`, port 8082) returns Open-Meteo current
and daily conditions; the device appends `lat` and `lon`.

The screen shows a WMO condition icon, the temperature, today's high/low,
humidity, wind and the age of the answer. A failed fetch keeps the last good
answer and marks it offline. Units are metric unless °F/mph is selected.

## Local + public ADS-B merge

Public ADS-B APIs answer over HTTPS with 16 KB TLS records. The ESP8266 cannot
hold a record that large, so a direct public poll fails with:

```
server needs 16 KB TLS records
```

The fork therefore supports a **supplemental feed**: a second plain-HTTP URL in
Radar → Range & data. The device fetches the primary feed (local receiver) and
the supplement, then merges them:

- duplicate ICAO addresses are dropped
- the primary (local) position wins
- the merged list is sorted by distance and capped at `radar.maxAircraft`
  (default 128, compile-time ceiling 128; 200 does not fit the ESP8266 safely)
- when traffic exceeds the cap, the radar count reads `N ac MAX` and the web UI
  shows a warning instead of silently hiding aircraft
- regional marker tiers: neighbour count within `radar.tierRadiusPx` (default
  14 px) selects one of five tiers (0, 1, 2–3, 4–5, 6+). Each tier has an
  enable switch, shape (plane/arrow/circle/line, restricted per tier), size in
  pixels and a text switch. Disabled tiers fall through to the next enabled
  higher tier.
- **Auto marker tiers** keeps sizes (14/11/8/6/4 px) and text (tier 0 only)
  automatic; the user only chooses shapes. Manual mode exposes every field.
- Radar plot rotation 0–359° in 1° steps (labels stay upright; the rest of the
  UI does not rotate). The optional heading API updates it live:
  `POST /api/radar/heading` with `{"deg":123}` (or `?deg=123`) while the
  checkbox is enabled. The API value is RAM-only; the Radar-tab value is the
  boot default.
- `/api/status` reports `radar.supplement` with its own stage, HTTP code,
  `seenAc` and `added`, plus `radar.truncated`

Range is capped at **460 km** (250 nm is 463 km; the public APIs refuse more).
The web UI's Max range follows the radar km/mi unit choice, and the
comma-separated **Button range steps** field controls both the dropdown and the
button cycle (460 km is always appended as the top step).

Run `tools/radar-merge/adsb-public-feed` on a LAN host (port 8083). It caches
adsb.lol/adsb.fi for 10 s and serves normalized JSON over plain HTTP. Point the
supplement field at:

```
http://<host>:8083/public-aircraft.json
```

`provider=fi` selects adsb.fi instead of adsb.lol. The relay serves the last
good answer if the upstream fails.

## Direct public ADS-B (opt-in)

The vendor v3.3.8 binary was inspected: it fetches the public feeds **directly**
over HTTPS (`opendata.adsb.fi`, fallback `api.adsb.lol`) and weather from
`api.open-meteo.com`. Its strings include `[radar] TLS MFLN probe`,
`[radar] TLS rx=`, `/radar.cache` and `[radar] rgb332-... tiles`, i.e. a BearSSL
path with a large RX buffer plus cache/tile rendering to make room.

This fork's default direct path uses a 4 KB BearSSL buffer and refuses a feed
that sends 16 KB TLS records. The Status tab then says:

```
server needs 16 KB TLS records
tlsRx: 4096
```

For a direct `adsbfi`/`adsblol` source, enable **Radar → Try direct public HTTPS
(16 KB TLS buffer)**. It switches the BearSSL RX buffer to 16,384 bytes and
allows the poll without MFLN, mirroring the vendor approach. This is opt-in
because it consumes most of the contiguous heap: the firmware needs ~22 KB of
largest free block and reports `skipped, low heap` instead of crashing when it
does not fit. If the heap is short, keep the primary source on the LAN webhook
or use the public supplement; both are plain HTTP and need no TLS buffer.

## Host services used by this unit

`tools/radar128-host/` holds the scripts that run beside the RTL-SDR receiver:

| Script | Port | What it does |
|---|---|---|
| `adsb-radar-feed` | 8080 (lighttpd) | converts dump1090 `aircraft.json` to `radar-aircraft.json` |
| `adsb-weather-feed` | 8082 | cached Open-Meteo JSON for the weather screen |
| `adsb-public-feed` (in `tools/radar-merge`) | 8083 | public ADS-B relay for the radar supplement |

`adsb-start` / `adsb-stop` start and stop the set inside the receiver
container. Paths assume the scripts are installed at `/usr/local/bin/` and the
container is named `sdr`; adjust for your host.

## Web UI additions

- **Weather** tab: location (follow radar or independent), feed URL, refresh,
  units, feed status
- **Radar** tab: range and max range (km/mi aware), custom comma-separated
  button range steps (460 km / 250 nm max), max aircraft, supplemental feed
  URL + enable switch, direct-public TLS opt-in, marker-tier editor (radius,
  five tiers, shapes/sizes/text, auto mode), radar plot rotation and heading
  API switch
- **Button** card: short / double / triple / long action selects, including
  radar range, radar/weather, public-data toggle, brightness and refresh
- Status lines for radar (primary + public supplement, cap/truncation) and
  weather

## Incident notes: apparent reset and TLS error (Dec 2026)

The unit moved from `10.132.1.250` (`rickbubba`, local relay at
`10.132.1.186`) to `192.168.4.115` (`McNielNetwork`). After a UI/WiFi change it
looked factory-reset: only one WiFi entry remained, `hostname` and `apSsid`
were empty, and radar showed no aircraft.

Findings:

- No crash record; reset reason was a normal `Software/System restart`.
- The config was **not** factory defaults: it kept the KCRG location, 5 km
  range, 3 s poll, miles, airport KCRG and a custom weather feed.
- Radar source had become `adsblol` direct with no webhook and no supplement.
  The ESP8266 status showed `server needs 16 KB TLS records` / `tlsRx 4096`.
- The WiFi list is replaced wholesale by a WiFi save; if the new network does
  not join, the device falls back to AP. With `apSsid` empty, that AP is
  effectively unnamed. This is the likely reason it looked like it had lost
  its WiFi settings.
- The weather feed was switched to an **HTTPS** aviationweather.gov URL. The
  weather client is plain-HTTP only, so that feed will not work as configured.

Workaround used: re-add WiFi, keep the radar on the LAN relay/webhook, and use
the new opt-in 16 KB direct TLS path only if the heap allows it. Recommended
housekeeping: fill `hostname` and `apSsid`, keep a config export, and avoid
changing the WiFi list without re-checking the saved networks.

## Upstream base

Forked from `giovi321/smalltv-mod` at `3.19.1` (commit `23a0c5a`). The upstream
project and this fork are WTFPL.
