#include <TFT_eSPI.h>
#include <WiFi.h>
#include <NTPClient.h> 
#include <WiFiUdp.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#include "rain.h"
#include "haze.h"
#include "cloudy.h"
#include "cloud.h"
#include "clearsky.h"
#include "tempIcon.h"
#include "windIcon.h"
#include "humidIcon.h"
#include "sunsetIcon.h"
#include "arialFont.h"
#include "timeFont.h" // you must keep all the .h file in the same folder
                      // with esp32weather.ino file after extracting the zip file.
#include "config.h"   // Wi-Fi + API credentials; copy config.h.example to config.h and fill it in

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite timeSprite = TFT_eSprite(&tft);

// ssid, password and apiKey now live in config.h (gitignored, not committed)
const long timeZone = 2 * 3600; // enter your timezone i.e. GMT+6
const String city = "Paris"; // enter city name

// Latest values fetched/formatted by getWeather(), read by updateWeatherUI()
String weatherMain = "";       // OpenWeatherMap "main" category, used to pick the icon
String weatherCondition = "";  // human-readable description shown on screen
String windSpeed;
String temperature;
String humidity;
String cloudPercentage;
String sunsetTime = "";

// Converts a wind bearing in degrees into an 8-point compass label
String getDirection(int deg)
                             {
                  if (deg >= 337.5 || deg < 22.5)   return "N";
                  if (deg < 67.5)   return "NE";
                  if (deg < 112.5)  return "E";
                  if (deg < 157.5)  return "SE";
                  if (deg < 202.5)  return "S";
                  if (deg < 247.5)  return "SW";
                  if (deg < 292.5)  return "W";
                  return "NW";
}
unsigned long lastWeatherUpdate = 0;
String currentDate = "";
String currentDay = "";
const unsigned long weatherInterval = 300000UL;   // 5 minutes

WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org",timeZone);

int lastMinute = -1;
void drawStaticUI();
void updateWeatherUI();
void getWeather();

void setup() {
  Serial.begin(115200);
  delay(1000); // -------------- AJOUT ------
  WiFi.setSleep(false);
  tft.init();
  tft.setRotation(0);
  tft.setSwapBytes(true);
  tft.fillScreen(TFT_BLACK); // MODIFIE -----------------------
  // Off-screen sprite for the clock, so redrawing it every minute doesn't flicker/redraw the full screen
  timeSprite.createSprite(110,48);
  timeSprite.loadFont(timeFont);
  timeSprite.setTextColor(TFT_YELLOW, TFT_BLACK);
  timeSprite.setTextDatum(TR_DATUM);
  //---------------------------------------- MODIF -----------------
  WiFi.mode(WIFI_STA); //Optional
  WiFi.begin(ssid, password);
  Serial.println("\nConnecting");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(300);
  }
  Serial.println("\nConnected to the WiFi network");
  Serial.print("Local ESP32 IP: ");
  Serial.println(WiFi.localIP());
  //--------------------------------------- FIN MOFIF ---------------
  timeClient.begin();
  timeClient.update();
  drawStaticUI();       // city name + title, drawn once
  getWeather();         // first fetch
  updateWeatherUI();    // first draw of the weather panel
  lastWeatherUpdate = millis(); // baseline for the 5-minute refresh timer below
}
void loop() {
timeClient.update();
unsigned long epoch = timeClient.getEpochTime();
int currentMinute = (epoch / 60) % 60;
// Redraw the clock/date only when the minute actually changes (not every loop iteration)
if (currentMinute != lastMinute) {
  lastMinute = currentMinute;
  time_t rawTime = epoch;
  struct tm timeinfo;
  gmtime_r(&rawTime, &timeinfo);
  char timeBuffer[6];
  sprintf(timeBuffer, "%02d:%02d",
          timeinfo.tm_hour,
          timeinfo.tm_min);
  timeSprite.fillSprite(TFT_BLACK);
  timeSprite.drawString(timeBuffer, 104, 5);
  timeSprite.pushSprite(125, 25);
  char dateBuffer[12];
  strftime(dateBuffer, sizeof(dateBuffer), "%d %b", &timeinfo);
  currentDate = dateBuffer;
  char dayBuffer[4];
  strftime(dayBuffer, sizeof(dayBuffer), "%a", &timeinfo);
  currentDay = dayBuffer;
  tft.fillRect(130, 75, 120, 55, TFT_BLACK);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString(currentDate, 230, 76, 4);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(currentDay, 230, 105, 4);
  }

  // Non-blocking timer: re-fetch weather every weatherInterval (5 min) instead of using delay()
  if (millis() - lastWeatherUpdate >= weatherInterval) {
    lastWeatherUpdate = millis();
    getWeather();
    updateWeatherUI();
  }
}
void drawStaticUI() {
  tft.loadFont(arialFont);
  tft.setTextColor(0xfe85, TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.drawString(city, 5, 2);
  tft.setTextColor(0x6ff7, TFT_BLACK);
  tft.setTextDatum(TR_DATUM);
  tft.drawString("Weather Info", 234, 2);
  tft.unloadFont();
}
void updateWeatherUI() {
  tft.fillRect(0,135, 240, 110, TFT_BLACK);
  tft.fillRect(5,25, 120, 110, TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  // Pick the weather icon from the OpenWeatherMap "main" category (fallback: haze)
  if (weatherMain == "Clear") {
    tft.pushImage(20,30, 100, 100, clearsky);
  }
  else if (weatherMain == "Clouds") {
    tft.pushImage(20, 30, 100, 100, cloudy);
  }
  else if (
      weatherMain == "Rain" ||
      weatherMain == "Drizzle" ||
      weatherMain == "Thunderstorm") {
    tft.pushImage(20, 30, 100, 100, rain);
  }
  else {
    tft.pushImage(20, 30, 100, 100, haze);
  }

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString(weatherCondition, 120, 140, 4);

  tft.pushImage(0, 170, 34, 34, tempIcon);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString(temperature,35,178, 2);

  tft.pushImage(70, 170, 34, 34, humidIcon);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString(humidity, 115, 178, 2);

  tft.pushImage(155, 170, 32, 32, sunset);
  tft.setTextColor(TFT_ORANGE, TFT_BLACK);
  tft.drawString(sunsetTime, 195, 178, 2);
  
  tft.pushImage(0, 210, 32, 32, windIcon);
  tft.setTextColor(0xfb5f, TFT_BLACK);
  tft.drawString(windSpeed, 40, 218, 2);
  
  tft.pushImage(120, 210, 32, 32, cloud);
  tft.setTextColor(0xdfe0, TFT_BLACK);
  tft.drawString(cloudPercentage, 160, 218, 2);
}
// Fetches current weather for `city` from OpenWeatherMap and updates the
// global state variables. On any failure, previous values are left as-is,
// so the UI keeps showing the last known-good data.
void getWeather() {
  if (WiFi.status() != WL_CONNECTED) return;
  WiFiClient client;
  HTTPClient http;
  String url =
      "http://api.openweathermap.org/data/2.5/weather?q=" +
      city +
      "&appid=" +
      apiKey +
      "&units=metric"; // metric -> temp in C, wind speed in m/s
  http.begin(client, url);
  int httpCode = http.GET();
  if (httpCode == HTTP_CODE_OK) {
    StaticJsonDocument<1024> doc;
    DeserializationError error =
        deserializeJson(doc, http.getString());
    if (!error) {
      float wind = doc["wind"]["speed"] | 0.0;
      int windDeg = doc["wind"]["deg"] | 0;
      windSpeed = String(wind, 1) + " m/s " + getDirection(windDeg);
      long sunset = doc["sys"]["sunset"] | 0;
      time_t sunsetEpoch = sunset + timeZone;
        struct tm *sunsetTm = gmtime(&sunsetEpoch);
        char sunsetBuffer[6];
        strftime(sunsetBuffer, sizeof(sunsetBuffer), "%H:%M", sunsetTm);
        sunsetTime = sunsetBuffer;
      float temp = doc["main"]["temp"] | 0.0;
      int hum = doc["main"]["humidity"] | 0;
      String cond = doc["weather"][0]["main"] | "";
      String desc = doc["weather"][0]["description"] | "";
      int clouds = doc["clouds"]["all"] | 0;
      cloudPercentage = String(clouds) + "% Clouds";
      weatherMain = cond;
      weatherCondition = desc;
            if (weatherCondition.length() > 0)
                      {
                weatherCondition[0] = toupper(weatherCondition[0]);
                        }
      temperature = String(temp, 0) + "C";
      humidity = String(hum) + "%";
    }
  }
  http.end();
}
