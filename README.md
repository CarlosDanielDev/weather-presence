<h1 align="center">weather-presence</h1>

<p align="center">
  A presence-aware weather console for the ESP32 — wakes when you walk up,
  shows the local forecast in a cyberpunk OLED UI, and sleeps the panel when
  the room empties.
</p>

<p align="center">
  <img alt="platform" src="https://img.shields.io/badge/platform-ESP32-000000?logo=espressif&logoColor=white">
  <img alt="framework" src="https://img.shields.io/badge/framework-Arduino-00979D?logo=arduino&logoColor=white">
  <img alt="build" src="https://img.shields.io/badge/build-PlatformIO-FF7F00?logo=platformio&logoColor=white">
  <img alt="license" src="https://img.shields.io/badge/license-MIT-blue">
</p>

---

## What it does

A PIR motion sensor decides when anyone is nearby. When you approach, the ESP32
pulls the current weather for your city from OpenWeatherMap and renders it on a
128×64 SSD1306 OLED with a console/cyberpunk aesthetic — corner brackets, an
inverted title bar, `>`-prompted lines, and a braille spinner while it works.
Walk away and the panel blanks itself to save the display.

```
┌ // SAO PAULO,BR ──────────────┐
│ > TEMP 19.4C                  │
│ > FEEL 18.9C                  │
│ > HUM  72%                    │
│ > LIGHT RAIN              ●   │   ● filled = presence, ○ hollow = idle
│ ───────────────────────────── │
│ UPD 12s ago                   │
└───────────────────────────────┘
```

## Features

- **Presence-driven** — PIR on GPIO 23 gates everything; no one around, no draw.
- **Idle blanking** — OLED powers off after 1 min with no presence (anti burn-in).
- **API caching** — weather is fetched at most once every 5 min, then served from
  memory, so presence stays snappy without hammering the API.
- **Live presence dot** — the title-bar dot tracks the PIR in real time.
- **Cyberpunk UI** — hand-drawn frame, inverted title bar, braille loading spinner.
- **Fails loud, keeps going** — WiFi/API errors render a readable status screen
  (`HTTP 401=KEY 404=CITY`) instead of hanging.
- **Secrets stay local** — credentials live in a gitignored `secrets.h`.

## Hardware

| Component            | Detail                          |
|---------------------|----------------------------------|
| MCU                 | ESP32 dev board (`esp32dev`)     |
| Display             | SSD1306 128×64 OLED, I²C @ `0x3C`|
| Presence sensor     | PIR motion sensor (digital out)  |

### Wiring

| Signal      | ESP32 pin |
|-------------|-----------|
| OLED SDA    | GPIO 21   |
| OLED SCL    | GPIO 22   |
| OLED VCC    | 3V3       |
| OLED GND    | GND       |
| PIR OUT     | GPIO 23   |
| PIR VCC     | 5V        |
| PIR GND     | GND       |

> Some OLED modules answer on `0x3D` — change `OLED_ADDR` in `main.cpp` if the
> screen stays dark.

## Quick start

This is a [PlatformIO](https://platformio.org/) project.

```bash
# 1. Clone
git clone https://github.com/CarlosDanielDev/weather-presence.git
cd weather-presence

# 2. Configure secrets (never committed)
cp src/secrets.h.example src/secrets.h
$EDITOR src/secrets.h        # WiFi + OpenWeatherMap key + city

# 3. Build & flash
pio run --target upload

# 4. Watch the serial monitor
pio device monitor
```

Get a free API key at [openweathermap.org/api](https://openweathermap.org/api).

## Configuration

| Where           | Knob            | Default          | Meaning                                  |
|-----------------|-----------------|------------------|------------------------------------------|
| `src/secrets.h` | `WIFI_SSID/PASS`| —                | Your network                             |
| `src/secrets.h` | `OWM_API_KEY`   | —                | OpenWeatherMap key                       |
| `src/secrets.h` | `CITY`          | `Sao Paulo,BR`   | `"City,CountryCode"`                     |
| `src/main.cpp`  | `CACHE_MS`      | 5 min            | Min time between API calls               |
| `src/main.cpp`  | `IDLE_MS`       | 1 min            | No-presence delay before the panel sleeps|
| `src/main.cpp`  | `PIN_PIR`       | 23               | PIR data pin                             |

## How it works

```
        ┌─────────┐   presence    ┌──────────────┐  cache miss   ┌─────────────┐
PIR ───▶│  loop   │──────────────▶│ fetchWeather │──────────────▶│ OpenWeather │
        └────┬────┘               └──────┬───────┘   (≤ every     └─────────────┘
             │ no presence > IDLE_MS     │ JSON         5 min)
             ▼                           ▼
     panel off (sleep)            render OLED (cyberpunk UI)
```

The main loop reads the PIR every ~300 ms. Presence refreshes an idle timer and,
if the 5-minute cache has expired, triggers a blocking HTTP fetch + JSON parse
(ArduinoJson). The parsed temperature, feels-like, humidity and description are
cached and redrawn each tick so the presence dot stays live. With no RTC, "last
updated" is derived from `millis()` since the last successful fetch.

## License

[MIT](LICENSE) © Carlos Daniel
