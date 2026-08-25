# How `esp32weather.ino` works

This sketch turns an ESP32 + TFT display into a small desk weather station: it
shows the current time/date and periodically fetches live weather data from
OpenWeatherMap, drawing icons and readings on screen.

## 1. Libraries and assets

```cpp
#include <TFT_eSPI.h>      // driver for the TFT display
#include <WiFi.h>          // Wi-Fi connectivity
#include <NTPClient.h>     // network time sync
#include <WiFiUdp.h>       // UDP transport used by NTPClient
#include <HTTPClient.h>    // HTTP requests to the weather API
#include <ArduinoJson.h>   // JSON parsing of the API response
```

The `.h` files included after that (`rain.h`, `haze.h`, `cloudy.h`, `cloud.h`,
`clearsky.h`, `tempIcon.h`, `windIcon.h`, `humidIcon.h`, `sunsetIcon.h`,
`arialFont.h`, `timeFont.h`) are not real headers — each is a big
`const uint16_t ... PROGMEM = { ... }` array of RGB565 pixel values (icons)
or a font table generated for TFT_eSPI. They must stay next to the `.ino`
file so the Arduino IDE compiles them together with the sketch.

## 2. Global objects and configuration

```cpp
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite timeSprite = TFT_eSprite(&tft);
```

- `tft` drives the whole screen.
- `timeSprite` is an off-screen buffer (sprite) used just for the clock, so
  redrawing the time every minute doesn't flicker or require clearing the
  whole screen.

```cpp
#include "config.h"   // defines ssid, password, apiKey — gitignored, not committed

const long timeZone = 2 * 3600;      // UTC+2, in seconds
const String city = "Paris";
```

The Wi-Fi credentials and OpenWeatherMap API key live in `config.h`, which is
listed in `.gitignore` so it never gets committed. `config.h.example` is the
template committed to the repo instead — copy it to `config.h` and fill in
your own values before building:

```cpp
// config.h
const char* ssid = "your-wifi-name";
const char* password = "your-wifi-password";
const String apiKey = "your-openweathermap-api-key";
```

`config.h` must sit in the same folder as `esp32weather.ino` (same rule as
the icon/font `.h` files) — the Arduino IDE compiles everything in that
folder together.

Timezone offset and target city stay as plain constants in the sketch since
they aren't secrets.

State variables (`weatherMain`, `weatherCondition`, `windSpeed`,
`temperature`, `humidity`, `cloudPercentage`, `sunsetTime`, `currentDate`,
`currentDay`) hold the latest values fetched/formatted, so the drawing
functions can just read them.

`weatherInterval = 300000UL` (5 minutes) controls how often the weather is
re-fetched from the API.

## 3. `setup()`

Runs once at boot:

1. Starts Serial (for debug logs) and disables Wi-Fi modem sleep for a more
   responsive connection.
2. Initializes the TFT display, sets rotation, byte order, and clears the
   screen to black.
3. Creates the `timeSprite` (110×48 px), loads the custom time font, sets
   text color/alignment for it.
4. Connects to Wi-Fi (`WiFi.begin`), blocking in a `while` loop with `.`
   printed every 300 ms until connected, then logs the assigned IP.
5. Starts the NTP client (`timeClient.begin()`/`.update()`) to get real time
   over the network.
6. Draws the static UI (city name + "Weather Info" title) once via
   `drawStaticUI()`.
7. Does an initial weather fetch (`getWeather()`) and draws it
   (`updateWeatherUI()`).
8. Records `lastWeatherUpdate = millis()` as the baseline for the refresh
   timer used in `loop()`.

## 4. `loop()`

Runs continuously, non-blocking:

**Clock/date, once per minute:**
- Refreshes the NTP client and computes `currentMinute` from the epoch time.
- If the minute changed since last check:
  - Formats `HH:MM` into `timeSprite`, then pushes the sprite to the screen
    at (125, 25) — this is what avoids flicker/redraw of the full screen for
    the clock.
  - Formats the date (`dd Mon`) and weekday (`Abbrev`) with `strftime`,
    clears the region behind them, and draws both directly on `tft`.

**Weather, every 5 minutes:**
- If `millis() - lastWeatherUpdate >= weatherInterval`, it resets the timer,
  calls `getWeather()` to pull fresh data from the API, then
  `updateWeatherUI()` to redraw the affected part of the screen.

Because everything is driven by `millis()`/minute comparisons rather than
`delay()`, the loop stays responsive.

## 5. `drawStaticUI()`

Draws the parts of the screen that never change: the city name (top-left)
and the "Weather Info" title (top-right), using the custom `arialFont`. The
font is loaded just for this call and unloaded right after, to free memory.

## 6. `updateWeatherUI()`

Redraws the weather panel using whatever is currently stored in the state
variables:

1. Clears the icon area and the lower info area (`fillRect` in black).
2. Picks a weather icon based on `weatherMain` (the OpenWeatherMap "main"
   category):
   - `"Clear"` → `clearsky`
   - `"Clouds"` → `cloudy`
   - `"Rain"`, `"Drizzle"`, `"Thunderstorm"` → `rain`
   - anything else (mist/haze/fog/snow/etc.) → `haze` (fallback icon)
3. Draws the human-readable condition text (`weatherCondition`, e.g. "Light
   rain") centered below the icon.
4. Draws four info rows, each pairing a small icon with a value:
   - thermometer icon + `temperature` (°C)
   - humidity icon + `humidity` (%)
   - sunset icon + `sunsetTime` (HH:MM)
   - wind icon + `windSpeed` (m/s + compass direction)
   - cloud icon + `cloudPercentage` (%)

## 7. `getWeather()`

Fetches and parses live data from the OpenWeatherMap "current weather" REST
endpoint:

1. Bails out immediately if Wi-Fi isn't connected.
2. Builds the request URL:
   `http://api.openweathermap.org/data/2.5/weather?q=<city>&appid=<apiKey>&units=metric`
   (metric units, so temperature comes back in °C and wind speed in m/s).
3. Performs a `GET` request; if the HTTP status is 200 OK, deserializes the
   JSON body into a `StaticJsonDocument<1024>`.
4. Extracts and reformats the fields the UI needs:
   - `wind.speed` + `wind.deg` → `windSpeed` string, with the degree turned
     into a compass label ("N", "NE", "E", ... ) by `getDirection()`.
   - `sys.sunset` (a UTC epoch) → adjusted by `timeZone` and formatted as
     `HH:MM` local time → `sunsetTime`.
   - `main.temp`, `main.humidity` → `temperature` ("23C"), `humidity`
     ("57%").
   - `weather[0].main` / `weather[0].description` → `weatherMain` (used for
     icon selection) and `weatherCondition` (capitalized description text
     shown on screen).
   - `clouds.all` → `cloudPercentage` ("40% Clouds").
5. Closes the HTTP connection (`http.end()`).

If the request fails or the JSON can't be parsed, the function silently
leaves the previous values in place — the display keeps showing the last
known-good weather until the next successful update.

## 8. `getDirection(int deg)`

Small helper that converts a wind bearing in degrees (0–360) into one of the
8 compass points (N, NE, E, SE, S, SW, W, NW) using 45°-wide buckets centered
on each direction.

## Data/control flow summary

```
setup()
 ├─ connect Wi-Fi
 ├─ sync time (NTP)
 ├─ drawStaticUI()          -> city + title (drawn once)
 └─ getWeather() + updateWeatherUI()  -> first weather draw

loop()  (runs forever, non-blocking)
 ├─ every new minute:  redraw clock (sprite) + date/day
 └─ every 5 minutes:   getWeather() -> updateWeatherUI()
```
