# Host services for the Radar 1.28

These are the receiver-side scripts used with the `env:radar128` build. They
run beside dump1090 (the `sdr` container in this setup) and keep the ESP8266 on
plain HTTP, away from BearSSL's 16 KB TLS records.

## Files

| File | Port | Purpose |
|---|---|---|
| `adsb-radar-feed` | written to `/run/dump1090-mutability/radar-aircraft.json`, served by lighttpd on 8080 | converts dump1090-mutability's `aircraft.json` into the compact shape the firmware parses |
| `adsb-weather-feed` | 8082 | cached Open-Meteo current + daily JSON for the weather screen |
| `adsb-start` | — | starts dump1090, lighttpd, the radar feed, weather feed and public relay |
| `adsb-stop` | — | stops all of them |
| `../radar-merge/adsb-public-feed` | 8083 | public adsb.lol/adsb.fi relay for the radar supplement |

## Install (container example)

```sh
podman exec sdr install -m 755 adsb-radar-feed adsb-weather-feed adsb-public-feed adsb-start adsb-stop /usr/local/bin/
```

Then start the receiver service. In this setup a user unit runs:

```sh
podman exec sdr /usr/local/bin/adsb-start
```

`adsb-start` waits on any child exiting and then stops the rest, which is what
the service manager expects.

## Device URLs

- Radar primary feed (custom webhook):
  `http://<host>:8080/data/radar-aircraft.json`
- Weather feed:
  `http://<host>:8082/radar-weather.json`
- Radar supplemental feed:
  `http://<host>:8083/public-aircraft.json`

The firmware appends `lat`, `lon` and `dist` (km). The public relay converts
`dist` to nautical miles for the upstream API.
