// FILE: aqpths/aqpths.ino
// AQPATHS ESP32 — sensors + OLED/LEDs/buzzer + on-device ML + Firebase live push
// Libraries: ArduinoJson, DHT sensor library, Adafruit Unified Sensor,
//            Adafruit GFX Library, Adafruit SSD1306
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ========== USER SETTINGS ==========
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* FIREBASE_HOST = "https://YOUR_PROJECT_ID-default-rtdb.YOUR_REGION.firebasedatabase.app";
const bool TEST_PUSH_WITHOUT_DHT = false;   // true = push placeholder 25 C / 50 % while the DHT is unwired (testing only)

// ========== ALERT SETTINGS (TELEGRAM / WHATSAPP) ==========
// 1) TELEGRAM:
// NOTE: Telegram Bots require a CHAT ID (numeric), NOT your phone number!
// Step A: Search @userinfobot on Telegram and tap Start to get your numerical ID.
// Step B: Search your bot username and tap START so it has permission to message you.
const bool  ENABLE_TELEGRAM        = false;
const char* TELEGRAM_BOT_TOKEN     = "YOUR_TELEGRAM_BOT_TOKEN"; // e.g. "7123456789:ABCdefGhI..."
const char* TELEGRAM_CHAT_ID       = "YOUR_TELEGRAM_CHAT_ID";   // e.g. "123456789" (NOT phone number)

// 2) WHATSAPP (Via CallMeBot API - uses Phone Number):
// Get your API key: open https://www.callmebot.com/blog/free-api-whatsapp-messages/ ,
// save the bot number shown there, and send it the exact text shown on that page.
const bool  ENABLE_WHATSAPP        = false;
const char* WHATSAPP_PHONE         = "YOUR_PHONE_NUMBER";       // With country code (e.g. +1234567890)
const char* CALLMEBOT_API_KEY      = "YOUR_CALLMEBOT_API_KEY";  // Key received from CallMeBot

// Intervals (in milliseconds) for periodic status reports and alert cooldown
const unsigned long STATUS_REPORT_INTERVAL = 300000;  // 5 min (CallMeBot may throttle very frequent messages)
const unsigned long ALERT_COOLDOWN         = 600000;  // 10 min between critical alerts

// ========== PINS ==========
#define MQ135_PIN   34
#define DHT_PIN     4
#define DHT_TYPE    DHT22
#define RED_LED     26
#define YELLOW_LED  27
#define GREEN_LED   14
#define BUZZER_PIN  25
#define OLED_SDA    21
#define OLED_SCL    22

// ========== TIMING ==========
const unsigned long READ_INTERVAL = 2000;   // sensors + OLED + ML
const unsigned long PUSH_INTERVAL = 5000;   // Firebase upload
const unsigned long WIFI_RETRY    = 30000;  // gentle retries (hotspots limit connections)

// ========== OBJECTS ==========
DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
bool oledOk = false;

// ========== STATE ==========
float temperature = NAN, humidity = NAN;
int   mqRaw = 0;
float aqIndex = 0;                 // 0-100 "project scale" = ADC % of range (same as dashboard)
float meanAQ = 0, stdDevAQ = 0, slopeAQ = 0, predictedAQ = 0;
bool  anomaly = false, sensorError = false, cloudOk = false;
String airStatus = "STARTING";

const int WINDOW_SIZE = 12;        // same window as the dashboard
float readings[WINDOW_SIZE];
int readingCount = 0, readingIndex = 0;

unsigned long lastRead = 0, lastPush = 0, lastWifiTry = 0;
unsigned long lastAlertTime = 0, lastStatusReport = 0;
String lastAlertStatus = "";

void checkAndTriggerAlert();   // forward declaration (defined further down)

// ========== LEDS ==========
void setLEDs(bool r, bool y, bool g) {
  digitalWrite(RED_LED, r);
  digitalWrite(YELLOW_LED, y);
  digitalWrite(GREEN_LED, g);
}

// ========== MQ135 (averaged) ==========
int readMQ() {
  long sum = 0;
  for (int i = 0; i < 16; i++) { sum += analogRead(MQ135_PIN); delay(2); }
  return (int)(sum / 16);
}

// ========== STATISTICAL ML (chronological window) ==========
void calculateML() {
  if (readingCount < 8) return;                       // need a baseline first

  int start = (readingCount < WINDOW_SIZE) ? 0 : readingIndex;   // oldest sample
  float sum = 0;
  for (int i = 0; i < readingCount; i++) sum += readings[(start + i) % WINDOW_SIZE];
  meanAQ = sum / readingCount;

  float variance = 0;
  for (int i = 0; i < readingCount; i++) {
    float d = readings[(start + i) % WINDOW_SIZE] - meanAQ;
    variance += d * d;
  }
  stdDevAQ = sqrt(variance / readingCount);

  anomaly = fabs(aqIndex - meanAQ) > fmaxf(2.0f * stdDevAQ, 1.0f);   // min 1.0 avoids noise alarms

  float sumX = 0, sumY = 0, sumXY = 0, sumX2 = 0;
  for (int i = 0; i < readingCount; i++) {
    float x = i, y = readings[(start + i) % WINDOW_SIZE];
    sumX += x; sumY += y; sumXY += x * y; sumX2 += x * x;
  }
  float den = readingCount * sumX2 - sumX * sumX;
  if (den != 0) {
    slopeAQ = (readingCount * sumXY - sumX * sumY) / den;
    float last = readings[(start + readingCount - 1) % WINDOW_SIZE];
    predictedAQ = last + slopeAQ;
  }
}

// ========== STATUS (same 30 / 60 cut-offs as the dashboard) ==========
void updateStatus() {
  if (anomaly)              airStatus = "ANOMALY";
  else if (aqIndex >= 60)   airStatus = "POOR";
  else if (aqIndex >= 30)   airStatus = "MODERATE";
  else                      airStatus = "GOOD";

  if (airStatus == "POOR" || airStatus == "ANOMALY") {
    setLEDs(true, false, false);
    digitalWrite(BUZZER_PIN, HIGH);
  } else if (airStatus == "MODERATE") {
    setLEDs(false, true, false);
    digitalWrite(BUZZER_PIN, LOW);
  } else {
    setLEDs(false, false, true);
    digitalWrite(BUZZER_PIN, LOW);
  }
}

// ========== OLED ==========
void updateOLED() {
  if (!oledOk) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("AQPATHS MONITOR");
  display.print("AQ: ");   display.print(aqIndex, 1);
  display.print(" (");     display.print(mqRaw); display.println(")");
  display.print("Temp: ");
  if (isnan(temperature)) display.println("ERROR"); else { display.print(temperature, 1); display.println(" C"); }
  display.print("Hum: ");
  if (isnan(humidity)) display.println("ERROR"); else { display.print(humidity, 1); display.println(" %"); }
  display.print("Status: "); display.println(airStatus);
  display.print("Pred AQ: "); display.println(predictedAQ, 0);
  display.print("WiFi: ");
  display.println(WiFi.status() == WL_CONNECTED ? "OK" : "OFF");
  display.print("Cloud: ");
  display.println(cloudOk ? "OK" : "WAIT");
  display.display();
}

// ========== SENSORS ==========
void readSensors() {
  mqRaw = readMQ();
  aqIndex = (mqRaw / 4095.0f) * 100.0f;

  float t = dht.readTemperature();
  float h = dht.readHumidity();
  sensorError = isnan(t) || isnan(h);
  if (!sensorError) { temperature = t; humidity = h; }

  readings[readingIndex] = aqIndex;
  readingIndex = (readingIndex + 1) % WINDOW_SIZE;
  if (readingCount < WINDOW_SIZE) readingCount++;
  calculateML();

  updateStatus();
  checkAndTriggerAlert();
  updateOLED();

  Serial.printf("[Sensors] raw=%d AQ=%.1f T=%.1f H=%.1f status=%s pred=%.1f%s\n",
                mqRaw, aqIndex, temperature, humidity, airStatus.c_str(), predictedAQ,
                sensorError ? "  (DHT ERROR)" : "");
}

// ========== FIREBASE PUSH ==========
bool pushToFirebase() {
  WiFiClientSecure client;
  client.setInsecure();                       // no certificate check (fine for a demo)
  HTTPClient https;
  String url = String(FIREBASE_HOST) + "/readings/live.json";
  if (!https.begin(client, url)) { Serial.println("[Firebase] begin() failed"); return false; }
  https.setTimeout(8000);
  https.addHeader("Content-Type", "application/json");

  float t = isnan(temperature) ? 25.0f : temperature;   // placeholder if DHT fails
  float h = isnan(humidity)    ? 50.0f : humidity;
  const char* src = sensorError ? "ESP32-TEST-DHT-ERROR" : "ESP32-Hardware";

  char body[220];
  snprintf(body, sizeof(body),
           "{\"aq\":%.1f,\"temperature\":%.1f,\"humidity\":%.1f,"
           "\"source\":\"%s\",\"ts\":{\".sv\":\"timestamp\"}}",
           aqIndex, t, h, src);

  int code = https.PUT((uint8_t*)body, strlen(body));
  if (code == 200) Serial.println("[Firebase] pushed OK");
  else Serial.printf("[Firebase] HTTP %d %s\n", code, https.errorToString(code).c_str());
  https.end();
  return code == 200;
}

// ========== NOTIFICATIONS (TELEGRAM & WHATSAPP) ==========
String urlEncode(const String& str) {
  String encoded = "";
  for (unsigned int i = 0; i < str.length(); i++) {
    char c = str.charAt(i);
    if (isalnum((unsigned char)c)) {
      encoded += c;
    } else if (c == ' ') {
      encoded += "%20";
    } else if (c == '\n') {
      encoded += "%0A";
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", (unsigned char)c);
      encoded += buf;
    }
  }
  return encoded;
}

bool sendTelegramAlert(const String& message) {
  if (strlen(TELEGRAM_BOT_TOKEN) == 0 || strlen(TELEGRAM_CHAT_ID) == 0 ||
      strcmp(TELEGRAM_BOT_TOKEN, "YOUR_TELEGRAM_BOT_TOKEN") == 0 ||
      strcmp(TELEGRAM_CHAT_ID, "YOUR_TELEGRAM_CHAT_ID") == 0) {
    Serial.println("[Telegram] Bot token or Chat ID not configured.");
    return false;
  }
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient https;
  String url = "https://api.telegram.org/bot" + String(TELEGRAM_BOT_TOKEN) +
               "/sendMessage?chat_id=" + String(TELEGRAM_CHAT_ID) +
               "&text=" + urlEncode(message);

  if (!https.begin(client, url)) {
    Serial.println("[Telegram] Connection failed");
    return false;
  }
  https.setTimeout(8000);
  int code = https.GET();
  if (code == 200) {
    Serial.println("[Telegram] Alert sent successfully!");
  } else {
    Serial.printf("[Telegram] HTTP %d %s\n", code, https.errorToString(code).c_str());
  }
  https.end();
  return (code == 200);
}

bool sendWhatsAppAlert(const String& message) {
  if (strlen(WHATSAPP_PHONE) == 0 || strlen(CALLMEBOT_API_KEY) == 0 ||
      strcmp(WHATSAPP_PHONE, "YOUR_PHONE_NUMBER") == 0 ||
      strcmp(CALLMEBOT_API_KEY, "YOUR_CALLMEBOT_API_KEY") == 0) {
    Serial.println("[WhatsApp] Phone or CallMeBot API key not configured.");
    return false;
  }
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient https;
  String url = "https://api.callmebot.com/whatsapp.php?phone=" + String(WHATSAPP_PHONE) +
               "&text=" + urlEncode(message) +
               "&apikey=" + String(CALLMEBOT_API_KEY);

  if (!https.begin(client, url)) {
    Serial.println("[WhatsApp] Connection failed");
    return false;
  }
  https.setTimeout(8000);
  int code = https.GET();
  if (code == 200) {
    Serial.println("[WhatsApp] Alert sent successfully!");
  } else {
    Serial.printf("[WhatsApp] HTTP %d %s\n", code, https.errorToString(code).c_str());
  }
  https.end();
  return (code == 200);
}

void sendStatusReport() {
  if (WiFi.status() != WL_CONNECTED || readingCount == 0) return;

  String msg = "[AQPATHS Status Update]\n"
               "Air Status: " + airStatus + "\n"
               "Air Quality Index: " + String(aqIndex, 1) + "\n"
               "Temperature: " + (isnan(temperature) ? String("N/A") : String(temperature, 1) + " C") + "\n"
               "Humidity: " + (isnan(humidity) ? String("N/A") : String(humidity, 1) + " %") + "\n"
               "Predicted AQ: " + String(predictedAQ, 1);

  Serial.println("[Status Report] Sending indoor status update...");
  if (ENABLE_TELEGRAM) sendTelegramAlert(msg);
  if (ENABLE_WHATSAPP) sendWhatsAppAlert(msg);
}

void checkAndTriggerAlert() {
  if (WiFi.status() != WL_CONNECTED) return;

  bool isAlertCondition = (airStatus == "POOR" || airStatus == "ANOMALY");

  if (!isAlertCondition) {
    lastAlertStatus = airStatus;                 // air is normal again: re-arm
    return;
  }
  if (lastAlertStatus == "POOR" || lastAlertStatus == "ANOMALY") return;   // already alerted this episode
  if (lastAlertTime != 0 && millis() - lastAlertTime < ALERT_COOLDOWN) return;

  lastAlertStatus = airStatus;
  lastAlertTime = millis();

  String msg = "[AQPATHS CRITICAL ALERT] " + airStatus + " Air Quality!\n"
               "AQ Index: " + String(aqIndex, 1) + "\n"
               "Temp: " + (isnan(temperature) ? String("N/A") : String(temperature, 1) + " C") + "\n"
               "Humidity: " + (isnan(humidity) ? String("N/A") : String(humidity, 1) + " %") + "\n"
               "Prediction: " + String(predictedAQ, 1);

  Serial.println("[Alert] Triggering critical alert...");
  if (ENABLE_TELEGRAM) sendTelegramAlert(msg);
  if (ENABLE_WHATSAPP) sendWhatsAppAlert(msg);
}

// ========== LOCAL API (/api/data, /data) ==========
void sendCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "*");
  server.sendHeader("Access-Control-Allow-Private-Network", "true");
  server.sendHeader("Cache-Control", "no-store");
}

void handleCors() { sendCors(); server.send(204); }

void handleData() {
  sendCors();
  if (readingCount == 0 || isnan(temperature) || isnan(humidity)) {
    server.send(503, "application/json", "{\"error\":\"sensor not ready\"}");
    return;
  }
  StaticJsonDocument<512> doc;
  doc["device"] = "AQPATHS-ESP32";
  doc["source"] = "ESP32-Hardware";
  doc["aq"] = aqIndex;
  doc["temperature"] = temperature;
  doc["humidity"] = humidity;
  doc["mq135_raw"] = mqRaw;
  doc["mean"] = meanAQ;
  doc["std_dev"] = stdDevAQ;
  doc["slope"] = slopeAQ;
  doc["prediction"] = predictedAQ;
  doc["anomaly"] = anomaly;
  doc["status"] = airStatus;
  doc["sensor_error"] = sensorError;
  doc["uptime"] = millis() / 1000;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// ========== WIFI ==========
void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    Serial.printf("\n>> disconnect reason: %d\n", info.wifi_sta_disconnected.reason);
  }
}

void connectWiFi() {
  WiFi.persistent(false);
  WiFi.onEvent(onWiFiEvent);
  WiFi.mode(WIFI_STA);
  Serial.printf("Using SSID: [%s]\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) { delay(500); Serial.print("."); }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected!");
    Serial.print("ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi connection failed (will retry).");
  }
}

// ========== SETUP ==========
void setup() {
  Serial.begin(115200);
  pinMode(RED_LED, OUTPUT); pinMode(YELLOW_LED, OUTPUT); pinMode(GREEN_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  setLEDs(false, false, false);
  digitalWrite(BUZZER_PIN, LOW);

  analogReadResolution(12);
  dht.begin();

  Wire.begin(OLED_SDA, OLED_SCL);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oledOk) Serial.println("OLED initialization failed (continuing without it)");
  else {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("AQPATHS STARTING...");
    display.display();
  }

  connectWiFi();

  server.on("/api/data", HTTP_GET, handleData);
  server.on("/api/data", HTTP_OPTIONS, handleCors);
  server.on("/data", HTTP_GET, handleData);
  server.on("/", HTTP_GET, []() { server.send(200, "text/plain", "AQPATHS ESP32 ONLINE"); });
  server.begin();
  Serial.println("Local server started: http://<ESP32-IP>/api/data");
}

// ========== LOOP ==========
void loop() {
  server.handleClient();

  if (WiFi.status() != WL_CONNECTED) {
    cloudOk = false;
    if (millis() - lastWifiTry > WIFI_RETRY) {
      lastWifiTry = millis();
      Serial.println("[WiFi] retrying...");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  }

  if (millis() - lastRead >= READ_INTERVAL) {
    lastRead = millis();
    readSensors();
  }

  if (WiFi.status() == WL_CONNECTED && (!sensorError || TEST_PUSH_WITHOUT_DHT) && readingCount > 0 &&
      millis() - lastPush >= PUSH_INTERVAL) {
    lastPush = millis();
    cloudOk = pushToFirebase();
  }

  // Send periodic indoor status report regardless of condition
  if (WiFi.status() == WL_CONNECTED && readingCount > 0 &&
      millis() - lastStatusReport >= STATUS_REPORT_INTERVAL) {
    lastStatusReport = millis();
    sendStatusReport();
  }
}