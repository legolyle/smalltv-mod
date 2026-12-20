# Public ADS-B supplement relay

The SmallTV radar firmware can merge a second feed with the local receiver's
feed. This directory holds the small LAN relay for the public feed.

Public ADS-B APIs (adsb.lol, adsb.fi) answer over HTTPS with 16 KB TLS records.
The ESP8266's BearSSL stack cannot hold a record that large, so a direct poll
from the device fails with `server needs 16 KB TLS records`. The relay fetches
the public feed on a LAN host and serves normalized JSON over plain HTTP:

```
http://<host>:8083/public-aircraft.json?lat=30.50&lon=-81.56&dist=25
```

`dist` is kilometres (the firmware appends it); the relay converts to nautical
miles. `provider=lol` (default) uses api.adsb.lol, `provider=fi` uses
opendata.adsb.fi.

## Run it

Python 3 standard library only:

```sh
python3 adsb-public-feed
```

For the container setup in this project, copy it to the container and add it to
the startup script beside `adsb-radar-feed` and `adsb-weather-feed`. The
service listens on port 8083; keep that port on the LAN only.

## Point the device at it

Radar tab -> Range & data -> **Supplemental feed**:

```
http://<host>:8083/public-aircraft.json
```

Leave it empty to use only the primary feed. The device appends `lat`, `lon`
and `dist`. Duplicate ICAO addresses are dropped and the primary (local) feed
wins, so aircraft heard by the receiver keep the receiver's position.

The relay caches for 10 seconds and relays only the nearest 160 aircraft (the
device keeps the nearest `radar.maxAircraft`, default 128, ceiling 128, of the
merged list). If the upstream fails it
serves the last good answer with `X-Supplement-Stale: 1`, or HTTP 502 when there
is none. `dist` is capped at 250 nm / 460 km.
