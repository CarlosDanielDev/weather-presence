#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------- Config ----------
// WiFi creds, API key and city live in secrets.h (gitignored).
// Copy secrets.h.example to secrets.h and fill in your values.
#include "secrets.h"

// Pins
const int PIN_PIR  = 23;  // presence sensor (PIR)
const int OLED_SDA = 21;
const int OLED_SCL = 22;

// OLED
#define OLED_W 128
#define OLED_H 64
#define OLED_ADDR 0x3C    // some modules use 0x3D
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);

// Cache: don't hit the API more than once every N ms
const unsigned long CACHE_MS = 5UL * 60UL * 1000UL; // 5 min
unsigned long lastFetch = 0;
bool haveData = false;

// Idle: blank the OLED after this long with no presence (saves panel/burn-in)
const unsigned long IDLE_MS = 60UL * 1000UL; // 1 min
unsigned long lastSeen = 0;
bool screenOn = true;

// Weather data
String weatherDesc;
float  temp = 0, feelsLike = 0;
int    humidity = 0;
int    lastHttpCode = 0; // shown on OLED if a fetch fails

// ---------- Cyberpunk UI ----------
// Draw corner brackets framing the whole screen.
void drawFrame() {
  const int c = 4; // bracket arm length
  // top-left
  display.drawFastHLine(0, 0, c, SSD1306_WHITE);
  display.drawFastVLine(0, 0, c, SSD1306_WHITE);
  // top-right
  display.drawFastHLine(OLED_W - c, 0, c, SSD1306_WHITE);
  display.drawFastVLine(OLED_W - 1, 0, c, SSD1306_WHITE);
  // bottom-left
  display.drawFastHLine(0, OLED_H - 1, c, SSD1306_WHITE);
  display.drawFastVLine(0, OLED_H - c, c, SSD1306_WHITE);
  // bottom-right
  display.drawFastHLine(OLED_W - c, OLED_H - 1, c, SSD1306_WHITE);
  display.drawFastVLine(OLED_W - 1, OLED_H - c, c, SSD1306_WHITE);
}

// Inverted title bar: black text on a white block, cyberpunk console style.
// Presence dot on the right: filled = PIR active, hollow ring = idle.
void drawTitleBar(const String& title) {
  display.fillRect(4, 2, OLED_W - 8, 11, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setCursor(7, 4);
  display.print("// ");
  display.print(title);
  display.setTextColor(SSD1306_WHITE);

  int cx = OLED_W - 11, cy = 7;
  if (digitalRead(PIN_PIR) == HIGH) display.fillCircle(cx, cy, 3, SSD1306_BLACK);
  else                              display.drawCircle(cx, cy, 3, SSD1306_BLACK);
}

// A line of body text prefixed with a ">" prompt.
void drawLine(int y, const String& s) {
  display.setCursor(6, y);
  display.print("> ");
  display.print(s);
}

// Shared screen header: clear + frame + title bar.
void beginScreen(const String& title) {
  display.clearDisplay();
  display.setTextSize(1);
  drawFrame();
  drawTitleBar(title);
}

void showScreen(const String& title, const String& l1,
                const String& l2 = "", const String& l3 = "",
                const String& l4 = "", const String& footer = "") {
  beginScreen(title);
  if (l1.length()) drawLine(17, l1);
  if (l2.length()) drawLine(27, l2);
  if (l3.length()) drawLine(37, l3);
  if (l4.length()) drawLine(47, l4);
  if (footer.length()) {
    display.drawFastHLine(4, 54, OLED_W - 8, SSD1306_WHITE);
    display.setCursor(6, 56);
    display.print(footer);
  }
  display.display();
}

// Spinner braille: GFX has no braille glyphs, so draw the 8 dots by hand.
// Each frame is a byte whose bits are Unicode dots (bit0=dot1..bit7=dot8).
// Layout 2 cols x 4 rows: col0=1,2,3,7  col1=4,5,6,8
const uint8_t BRAILLE_FRAMES[] = {
  0x0B, 0x19, 0x39, 0x38, 0x3C, 0x34, 0x26, 0x27, 0x07, 0x0F // ⠋⠙⠹⠸⠼⠴⠦⠧⠇⠏
};
const int BRAILLE_N = sizeof(BRAILLE_FRAMES);

void drawBraille(int x, int y, uint8_t pat, int dot = 3, int gap = 5) {
  static const uint8_t bitToCol[8] = {0,0,0,1,1,1,0,1}; // dots 1,2,3,7 / 4,5,6,8
  static const uint8_t bitToRow[8] = {0,1,2,0,1,2,3,3};
  for (int b = 0; b < 8; b++) {
    if (pat & (1 << b)) {
      display.fillRect(x + bitToCol[b] * gap, y + bitToRow[b] * gap,
                       dot, dot, SSD1306_WHITE);
    }
  }
}

// Loading screen with animated braille spinner. frame advances per call.
void showLoading(const String& title, const String& msg, int frame) {
  beginScreen(title);
  drawLine(30, msg);
  drawBraille(OLED_W - 16, 26, BRAILLE_FRAMES[frame % BRAILLE_N]);
  display.display();
}

// ---------- Weather ----------
bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) return false;

  HTTPClient http;
  String cityEnc = CITY;
  cityEnc.replace(" ", "%20"); // encode the space in "Sao Paulo" or it's a 400 Bad Request
  String url = String("http://api.openweathermap.org/data/2.5/weather?q=") +
               cityEnc + "&appid=" + OWM_API_KEY +
               "&units=metric&lang=en";
  http.begin(url);
  lastHttpCode = http.GET();

  if (lastHttpCode != HTTP_CODE_OK) {
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, payload)) return false;

  temp        = doc["main"]["temp"]       | 0.0f;
  feelsLike   = doc["main"]["feels_like"] | 0.0f;
  humidity    = doc["main"]["humidity"]   | 0;
  weatherDesc = (const char*)(doc["weather"][0]["description"] | "");

  haveData = true;
  lastFetch = millis();
  return true;
}

void showWeather() {
  String l1 = "TEMP " + String(temp, 1) + "C";
  String l2 = "FEEL " + String(feelsLike, 1) + "C";
  String l3 = "HUM  " + String(humidity) + "%";
  String l4 = weatherDesc;
  l4.toUpperCase();

  // No RTC: age since fetch via millis()
  unsigned long age = (millis() - lastFetch) / 1000; // seconds
  String upd = age < 60 ? "UPD " + String(age) + "s ago"
                        : "UPD " + String(age / 60) + "m ago";
  showScreen(CITY, l1, l2, l3, l4, upd);
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_PIR, INPUT);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    while (true) delay(1000); // no OLED, nothing to show
  }

  lastSeen = millis(); // 1 min grace after boot before idling

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  // 20s timeout: never hang forever if WiFi fails
  unsigned long start = millis();
  int frame = 0;
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    showLoading("BOOT", "LINKING NET", frame++);
    delay(100); // smooth spinner
  }

  if (WiFi.status() != WL_CONNECTED) {
    showScreen("NET FAIL", "NO LINK",
               "STATUS " + String(WiFi.status()));
    // keep going anyway; loop retries on presence
  } else {
    showScreen("ONLINE", "STANDBY", "AWAIT PRESENCE");
  }
}

// ---------- Loop ----------
void loop() {
  bool present = digitalRead(PIN_PIR) == HIGH;
  if (present) lastSeen = millis();

  // Idle: blank the panel after IDLE_MS with nobody around
  if (millis() - lastSeen > IDLE_MS) {
    if (screenOn) { display.ssd1306_command(SSD1306_DISPLAYOFF); screenOn = false; }
    delay(300);
    return;
  }
  if (!screenOn) { display.ssd1306_command(SSD1306_DISPLAYON); screenOn = true; }

  // Fetch on presence, only if cache expired (or never fetched)
  if (present && (!haveData || millis() - lastFetch > CACHE_MS)) {
    // ponytail: http.GET blocks, so the spinner is one static frame; animating = async HTTP, not worth it
    showLoading("DETECT", "FETCHING", millis() / 100);
    if (!fetchWeather()) {
      showScreen("API FAIL", "HTTP " + String(lastHttpCode),
                 "401=KEY 404=CITY");
      delay(3000);
      return;
    }
  }

  // Always redraw so the presence dot tracks the PIR live
  if (haveData) showWeather();
  else          showScreen("ONLINE", "STANDBY", "AWAIT PRESENCE");

  delay(300); // responsive dot; cache still throttles the API
}
