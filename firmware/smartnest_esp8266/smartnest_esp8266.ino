/*
  SmartNest - ESP8266 firmware (NodeMCU / Wemos D1 mini)

  Same dashboard, same Supabase tables, same commands as the ESP32 build, with a smaller feature set:
    - 4 room outputs go through a PCF8574 I2C expander (the ESP8266 has too few pins)
    - bedroom output = fan with a speed slider (PWM), kitchen fan switches with the kitchen
    - front-door servo, timed gate (no limit switches), DHT11, 16x2 LCD
    - no OLED screen

  Board settings (Arduino IDE): "NodeMCU 1.0 (ESP-12E)" or "LOLIN(WEMOS) D1 R2 & mini", CPU Frequency 160 MHz.
  Run ONE board at a time (ESP32 or ESP8266). Both would drive the same outputs.
  See docs/ESP8266.md for wiring.
*/
#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <Adafruit_Sensor.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Servo.h>
#include <time.h>
#include "secrets.h"

// ---------- PINS (NodeMCU labels) ----------
const uint8_t I2C_SDA_PIN     = D2;   // GPIO4  - LCD (0x27) and PCF8574 expander (0x20)
const uint8_t I2C_SCL_PIN     = D1;   // GPIO5
#define DHTPIN  D4                    // GPIO2
#define DHTTYPE DHT11
const uint8_t BEDROOM_FAN_PIN = D6;   // GPIO12 - bedroom output, PWM fan speed, through a transistor
const uint8_t GATE_IN1        = D5;   // GPIO14 - L298N IN1
const uint8_t GATE_IN2        = D7;   // GPIO13 - L298N IN2
const uint8_t GATE_ENA        = D8;   // GPIO15 - L298N ENA (PWM). Remove the ENA jumper on the L298N.
const uint8_t DOOR_SERVO_PIN  = D3;   // GPIO0  - servo signal
// D0 (GPIO16) is spare.

// ---------- PCF8574 EXPANDER: four room outputs ----------
// The expander sinks current well but sources almost none, so outputs are ACTIVE LOW:
// bit = 0 turns the output ON. Use an active-low relay module, or wire an LED from +V through a resistor to the pin.
const uint8_t EXPANDER_ADDR = 0x20;
const uint8_t EXP_BATHROOM = 0, EXP_DINING = 1, EXP_KITCHEN = 2, EXP_LIVING = 3;
uint8_t expState = 0xFF;              // all off

const char* DEVICE_ID = "smartnest_esp8266";   // shown as the "ESP8266" pill on the dashboard

DHT dht(DHTPIN, DHTTYPE);
LiquidCrystal_I2C lcd(0x27, 16, 2);
Servo doorServo;
WiFiClientSecure secureClient;        // one TLS connection, reused for every request (a new handshake is slow on the ESP8266)

// ---------- TIMING ----------
const unsigned long STATE_INTERVAL_MS     = 3000;
const unsigned long GATE_INTERVAL_MS      = 2000;
const unsigned long HEARTBEAT_INTERVAL_MS = 20000;
const unsigned long SENSOR_INTERVAL_MS    = 30000;
unsigned long lastStateCheck = 0, lastHeartbeat = 0, lastSensorRead = 0, lastGateCheck = 0;
String accessToken;
float lastTemp = NAN, lastHum = NAN;
int activeRooms = 0;

// ---------- FAN (bedroom) ----------
int fanSpeedPct = 100;
const int FAN_MIN_DUTY = 130, FAN_MAX_DUTY = 255;   // about 51%..100%; a small DC motor stalls below ~50%
const int FAN_KICK_MS = 300;                          // full power for 0.3 s at start so it spins up
int lastFanDuty = 0;

// ---------- DOOR (servo) ----------
const int DOOR_CLOSED_ANGLE = 0, DOOR_OPEN_ANGLE = 90;   // adjust to your door
int doorTarget = DOOR_CLOSED_ANGLE, doorAngle = DOOR_CLOSED_ANGLE;

// ---------- GATE (timed, no limit switches) ----------
const float GATE_GAP_CM     = 15.0;   // distance between closed and open
const float GATE_CM_PER_SEC = 5.0;    // CALIBRATE: measured gate speed in cm/s at GATE_REF_PWM
const int   GATE_REF_PWM    = 153;    // PWM value (0-255) the speed above was measured at (60% slider = 153)
String gateState = "closed";
int gateSpeed = 150;                  // PWM 0-255, from the website slider
int gateCmd = 0;                      // 0 = stop, 1 = open, 2 = close
int gateDone = 0;                     // 1 = arrived open, 2 = arrived closed (reported to the website)
float gatePosCm = 0;                  // 0 = closed, GATE_GAP_CM = open (assumes the gate starts closed)
bool gateRunning = false, gateSynced = false;
unsigned long gateLast = 0;

// ================= LCD =================
void lcdLine(uint8_t row, const String& text) {
  String padded = text;
  while (padded.length() < 16) padded += " ";
  if (padded.length() > 16) padded = padded.substring(0, 16);
  lcd.setCursor(0, row);
  lcd.print(padded);
}

void updateLcd() {
  char line1[17], line2[17];
  if (isnan(lastTemp)) snprintf(line1, sizeof(line1), "Temp: --.- C");
  else                 snprintf(line1, sizeof(line1), "Temp: %.1f C", lastTemp);
  if (isnan(lastHum))  snprintf(line2, sizeof(line2), "Hum:  --   %%");
  else                 snprintf(line2, sizeof(line2), "Hum:  %.0f %%", lastHum);
  lcdLine(0, line1);
  lcdLine(1, line2);
}

// ================= EXPANDER =================
void expanderSet(uint8_t bit, bool on) {
  if (on) expState &= (uint8_t)~(1 << bit);   // active low: 0 = ON
  else    expState |= (uint8_t)(1 << bit);
}
void expanderFlush() {
  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(expState);
  Wire.endTransmission();
}

// ================= HTTP / SUPABASE =================
bool beginRequest(HTTPClient& http, const String& url) {
  http.setReuse(true);
  http.setTimeout(5000);
  return http.begin(secureClient, url);
}
void endRequest(HTTPClient& http, int code) {
  http.end();
  if (code < 0) secureClient.stop();   // broken connection: start a fresh one next time
}
void authorizedRequest(HTTPClient& http) {
  http.addHeader("apikey", SUPABASE_KEY);
  http.addHeader("Authorization", "Bearer " + accessToken);
}

bool loginSupabase() {
  if (WiFi.status() != WL_CONNECTED) return false;
  HTTPClient http;
  String url = String(SUPABASE_URL) + "/auth/v1/token?grant_type=password";
  if (!beginRequest(http, url)) return false;
  http.addHeader("apikey", SUPABASE_KEY);
  http.addHeader("Content-Type", "application/json");
  JsonDocument req; req["email"] = DEVICE_EMAIL; req["password"] = DEVICE_PASSWORD;
  String body; serializeJson(req, body);
  int code = http.POST(body);
  String response = http.getString();
  endRequest(http, code);
  if (code != 200) { accessToken = ""; return false; }
  JsonDocument res; deserializeJson(res, response);
  accessToken = res["access_token"].as<String>();
  return accessToken.length() > 0;
}

void sendHeartbeat() {
  if (accessToken.length() == 0 && !loginSupabase()) return;
  time_t now = time(nullptr); if (now < 1700000000) return;   // wait for the clock
  HTTPClient http;
  String url = String(SUPABASE_URL) + "/rest/v1/device_heartbeat?on_conflict=device_id";
  if (!beginRequest(http, url)) return;
  authorizedRequest(http);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Prefer", "resolution=merge-duplicates,return=minimal");

  char stamp[25]; struct tm* t = gmtime(&now); strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", t);
  JsonDocument doc;
  doc["device_id"] = DEVICE_ID;
  doc["last_seen"] = stamp;
  doc["uptime"] = (unsigned long)(millis() / 1000);
  doc["free_ram"] = (unsigned long)ESP.getFreeHeap();
  String body; serializeJson(doc, body);
  int code = http.POST(body);
  endRequest(http, code);
  if (code == 401) accessToken = "";
}

void sendSensorReading() {
  if (accessToken.length() == 0 && !loginSupabase()) return;
  float t = dht.readTemperature(); float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) return;
  lastTemp = t; lastHum = h;
  updateLcd();

  HTTPClient http;
  String url = String(SUPABASE_URL) + "/rest/v1/sensor_readings";
  if (!beginRequest(http, url)) return;
  authorizedRequest(http);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Prefer", "return=minimal");
  JsonDocument doc; doc["temperature"] = serialized(String(t, 1)); doc["humidity"] = serialized(String(h, 0));
  String body; serializeJson(doc, body);
  int code = http.POST(body);
  endRequest(http, code);
  if (code == 401) accessToken = "";
}

// ================= DEVICE STATES =================
void applyDeviceStates(const JsonArray& rows) {
  bool bL=false, bedL=false, bedF=false, k1=false, k2=false, kF=false, din=false, liv=false;
  bool sBL=false, sBedL=false, sBedF=false, sK1=false, sK2=false, sKF=false;
  for (JsonObject row : rows) {
    String id = row["device_id"] | ""; bool on = row["is_on"] | false;
    if (id == "bathroom_light")  { bL = on; sBL = true; }
    if (id == "bedroom_light")   { bedL = on; sBedL = true; }
    if (id == "bedroom_fan")     { bedF = on; sBedF = true; fanSpeedPct = constrain((int)(row["speed"] | 100), 20, 100); }
    if (id == "dining_light")    { din = on; }
    if (id == "kitchen_light_1") { k1 = on; sK1 = true; }
    if (id == "kitchen_light_2") { k2 = on; sK2 = true; }
    if (id == "kitchen_fan")     { kF = on; sKF = true; }
    if (id == "living_light")    { liv = on; }
    if (id == "main_door")       { doorTarget = on ? DOOR_OPEN_ANGLE : DOOR_CLOSED_ANGLE; }
  }

  bool bath = sBL && bL;
  bool bed  = sBedL && sBedF && bedL && bedF;
  bool kit  = sK1 && sK2 && k1 && k2 && (!sKF || kF);

  expanderSet(EXP_BATHROOM, bath); expanderSet(EXP_DINING, din);
  expanderSet(EXP_KITCHEN, kit);   expanderSet(EXP_LIVING, liv);
  expanderFlush();

  int fanDuty = bed ? map(fanSpeedPct, 20, 100, FAN_MIN_DUTY, FAN_MAX_DUTY) : 0;
  if (fanDuty > 0 && lastFanDuty == 0) { analogWrite(BEDROOM_FAN_PIN, 255); delay(FAN_KICK_MS); }   // kick-start
  if (fanDuty != lastFanDuty) { Serial.printf("Bedroom fan duty: %d/255\n", fanDuty); lastFanDuty = fanDuty; }
  analogWrite(BEDROOM_FAN_PIN, fanDuty);

  activeRooms = (bath?1:0) + (bed?1:0) + (din?1:0) + (kit?1:0) + (liv?1:0);
}

void readDeviceStates() {
  if (accessToken.length() == 0 && !loginSupabase()) return;
  HTTPClient http;
  String url = String(SUPABASE_URL) + "/rest/v1/device_states?select=*";
  if (!beginRequest(http, url)) return;
  authorizedRequest(http);
  int code = http.GET();
  String response = http.getString();
  endRequest(http, code);
  if (code == 401) accessToken = "";
  if (code != 200) return;
  JsonDocument doc; DeserializationError err = deserializeJson(doc, response);
  if (!err) applyDeviceStates(doc.as<JsonArray>());
}

// ================= DOOR (servo) =================
void updateDoor() {
  if (doorAngle == doorTarget) return;
  if (!doorServo.attached()) doorServo.attach(DOOR_SERVO_PIN, 500, 2400);
  while (doorAngle != doorTarget) {            // a few degrees at a time
    if (doorAngle < doorTarget) doorAngle = min(doorAngle + 5, doorTarget);
    else                        doorAngle = max(doorAngle - 5, doorTarget);
    doorServo.write(doorAngle);
    delay(15);
  }
  delay(300);
  doorServo.detach();                          // stop the servo buzzing and getting warm
  Serial.println(doorAngle == DOOR_OPEN_ANGLE ? "Door: open" : "Door: closed");
}

// ================= GATE =================
void updateGateState(const String& state) {
  if (accessToken.length() == 0 && !loginSupabase()) return;
  HTTPClient http;
  String url = String(SUPABASE_URL) + "/rest/v1/gate_state?id=eq.1";
  if (!beginRequest(http, url)) return;
  authorizedRequest(http);
  http.addHeader("Content-Type", "application/json");
  JsonDocument doc; doc["state"] = state;
  String body; serializeJson(doc, body);
  int code = http.PATCH(body);
  endRequest(http, code);
  Serial.println("Gate state updated in DB: " + state);
}

void readGateState() {
  if (accessToken.length() == 0 && !loginSupabase()) return;
  HTTPClient http;
  String url = String(SUPABASE_URL) + "/rest/v1/gate_state?id=eq.1&select=state,speed";
  if (!beginRequest(http, url)) return;
  authorizedRequest(http);
  int code = http.GET();
  String response = http.getString();
  endRequest(http, code);
  if (code == 401) accessToken = "";
  if (code != 200) return;
  JsonDocument doc;
  if (!deserializeJson(doc, response) && doc.is<JsonArray>() && doc.size() > 0) {
    int pct = doc[0]["speed"] | 60; pct = constrain(pct, 30, 100);
    gateSpeed = map(pct, 0, 100, 0, 255);
    String newState = doc[0]["state"].as<String>();

    if (!gateSynced) {                        // first read after boot or after Wi-Fi came back
      gateSynced = true;
      if (newState == "open") gatePosCm = GATE_GAP_CM;
      else if (newState == "closed") gatePosCm = 0;
      if (newState == "moving_open" || newState == "moving_close") {
        newState = "stopped";                 // an old command: cancel it instead of moving the gate by surprise
        updateGateState("stopped");
      }
    }
    if (newState != gateState) { gateState = newState; Serial.println("Gate command: " + gateState); }
    gateCmd = (gateState == "moving_open") ? 1 : (gateState == "moving_close") ? 2 : 0;
  }
}

void motorStop() {
  digitalWrite(GATE_IN1, LOW); digitalWrite(GATE_IN2, LOW); analogWrite(GATE_ENA, 0);
}

float gateRemainingCm() { return gateCmd == 1 ? GATE_GAP_CM - gatePosCm : gatePosCm; }

// Runs on every pass of loop(). The motor runs for the time needed to cover the gap.
void gateService() {
  unsigned long now = millis();
  if (gateCmd == 0) { if (gateRunning) { motorStop(); gateRunning = false; } return; }
  if (!gateRunning) { gateRunning = true; gateLast = now; }
  float dt = (now - gateLast) / 1000.0f; gateLast = now;
  if (dt > 0.5f) dt = 0.5f;
  float step = dt * GATE_CM_PER_SEC * ((float)gateSpeed / GATE_REF_PWM);

  if (gateCmd == 1) {                               // opening
    if (gatePosCm >= GATE_GAP_CM) {
      motorStop(); gatePosCm = GATE_GAP_CM; gateCmd = 0; gateDone = 1; gateRunning = false;
    } else {
      digitalWrite(GATE_IN1, HIGH); digitalWrite(GATE_IN2, LOW); analogWrite(GATE_ENA, gateSpeed);
      gatePosCm += step;
    }
  } else {                                          // closing
    if (gatePosCm <= 0) {
      motorStop(); gatePosCm = 0; gateCmd = 0; gateDone = 2; gateRunning = false;
    } else {
      digitalWrite(GATE_IN1, LOW); digitalWrite(GATE_IN2, HIGH); analogWrite(GATE_ENA, gateSpeed);
      gatePosCm -= step;
    }
  }
}

void gateReport() {                                 // tell the website once the gate has arrived
  if (gateDone && gateCmd == 0) {
    int d = gateDone; gateDone = 0;
    gateState = (d == 1) ? "open" : "closed";
    updateGateState(gateState);
  }
}

// ================= SETUP & LOOP =================
void setup() {
  Serial.begin(115200);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  expanderFlush();                                  // all outputs off

  lcd.init(); lcd.backlight();
  lcdLine(0, "SmartNest 8266");
  lcdLine(1, "Connecting WiFi");

  dht.begin();

  analogWriteRange(255);                            // 0-255, like the ESP32 build
  analogWriteFreq(1000);
  pinMode(BEDROOM_FAN_PIN, OUTPUT); analogWrite(BEDROOM_FAN_PIN, 0);
  pinMode(GATE_IN1, OUTPUT); pinMode(GATE_IN2, OUTPUT); pinMode(GATE_ENA, OUTPUT);
  motorStop();

  doorServo.attach(DOOR_SERVO_PIN, 500, 2400);      // start closed
  doorServo.write(DOOR_CLOSED_ANGLE); delay(500); doorServo.detach();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println(WiFi.localIP());
  configTime(19800, 0, "pool.ntp.org", "time.nist.gov");   // India time; change 19800 for your zone
  secureClient.setInsecure();                       // skips certificate checks (fine for a prototype)
  loginSupabase();

  updateLcd();
}

void loop() {
  gateService();                                    // keep the gate timing first
  gateReport();
  updateDoor();

  if (WiFi.status() == WL_CONNECTED) {
    if (gateCmd != 0) {
      // Gate is moving: skip slow HTTPS work so the stop time stays accurate.
      // A quick Stop check is allowed only while the TLS connection is still open and the gate is not about to arrive.
      if (millis() - lastGateCheck >= 1000 && secureClient.connected() && gateRemainingCm() > GATE_CM_PER_SEC * 0.8f) {
        lastGateCheck = millis(); readGateState();
      }
    } else {
      if (accessToken.length() == 0) loginSupabase();
      if (millis() - lastStateCheck >= STATE_INTERVAL_MS)     { lastStateCheck = millis();  readDeviceStates(); }
      if (millis() - lastGateCheck  >= GATE_INTERVAL_MS)      { lastGateCheck = millis();   readGateState(); }
      if (millis() - lastHeartbeat  >= HEARTBEAT_INTERVAL_MS) { lastHeartbeat = millis();   sendHeartbeat(); }
      if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS)    { lastSensorRead = millis();  sendSensorReading(); }
    }
  } else {
    gateSynced = false;                             // after Wi-Fi returns, cancel any old gate command
  }
  delay(5);
}
