#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <ArduinoJson.h>

// --- KONFIGURASI JARINGAN & API ---
const char* ssid = "Wokwi-GUEST";
const char* password = "";
const char* serverUrl = "http://unlighted-exalted-bullhorn.ngrok-free.dev/api/ingest";
const char* machineId = "MC-01";
const char* deviceKey = "key-mc01-secret-2026";

// --- KONFIGURASI PIN ---
#define PIN_COUNT   19
#define PIN_REJECT  21
#define PIN_FAULT   22
#define PIN_DHT     4
#define PIN_LED_G   25
#define PIN_LED_Y   26
#define PIN_LED_R   27
#define PIN_BUZZER  13

#define DHTTYPE DHT22
DHT dht(PIN_DHT, DHTTYPE);

// --- VARIABEL STATE & TELEMETRY ---
String bootId = "";
unsigned long seqNumber = 0;

String currentState = "IDLE";
String currentReason = "";
bool manualFault = false;

int outputDelta = 0;
int rejectDelta = 0;

// --- DEBOUNCE TOMBOL ---
bool lastCountState = HIGH;
bool lastRejectState = HIGH;
bool lastFaultState = HIGH;
unsigned long lastDebounceCount = 0;
unsigned long lastDebounceReject = 0;
unsigned long lastDebounceFault = 0;
const unsigned long debounceDelay = 50;

// --- TIMER PENGIRIMAN ---
unsigned long lastTelemetryTime = 0;
const unsigned long telemetryInterval = 5000; // Kirim tiap 5 detik

// --- BUZZER ---
bool buzzerActive = false;
unsigned long buzzerEndTime = 0;

void triggerBuzzer(int durationMs) {
  digitalWrite(PIN_BUZZER, HIGH);
  buzzerActive = true;
  buzzerEndTime = millis() + durationMs;
}

void updateOutputs(String state) {
  digitalWrite(PIN_LED_G, state == "RUNNING" ? HIGH : LOW);
  digitalWrite(PIN_LED_Y, state == "IDLE" ? HIGH : LOW);
  digitalWrite(PIN_LED_R, state == "DOWN" ? HIGH : LOW);
}

String generateBootId() {
  char buf[9];
  sprintf(buf, "%08x", (uint32_t)esp_random());
  return String(buf);
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_COUNT, INPUT_PULLUP);
  pinMode(PIN_REJECT, INPUT_PULLUP);
  pinMode(PIN_FAULT, INPUT_PULLUP);

  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_Y, OUTPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);

  dht.begin();
  bootId = generateBootId();
  Serial.println("Boot ID: " + bootId);

  updateOutputs(currentState);

  WiFi.begin(ssid, password);
  Serial.print("[WIFI] Menghubungkan");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n[WIFI] Terhubung! IP: " + WiFi.localIP().toString());
}

bool sendTelemetry() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[HTTP] WiFi offline, tunda kirim seq=" + String(seqNumber + 1));
    return false;
  }

  // Baca sensor DHT22
  float temp = dht.readTemperature();
  float hum = dht.readHumidity();
  bool sensorOk = !isnan(temp) && !isnan(hum);

  // Evaluasi status mesin (Prioritas: Manual Fault -> Overheat -> Running/Idle)
  if (manualFault) {
    currentState = "DOWN";
    currentReason = "MANUAL_FAULT";
  } else if (sensorOk && temp >= 70.0) {
    currentState = "DOWN";
    currentReason = "OVERHEAT";
    triggerBuzzer(1000);
  } else if (outputDelta > 0 || rejectDelta > 0) {
    currentState = "RUNNING";
    currentReason = "";
  } else {
    currentState = "IDLE";
    currentReason = "";
  }

  updateOutputs(currentState);

  seqNumber++;

  // Susun payload JSON
  StaticJsonDocument<256> doc;
  doc["machine_id"] = machineId;
  doc["boot_id"] = bootId;
  doc["seq"] = seqNumber;
  doc["state"] = currentState;

  if (currentState == "DOWN" && currentReason.length() > 0) {
    doc["reason"] = currentReason;
  } else {
    doc["reason"] = nullptr;
  }

  doc["output_delta"] = outputDelta;
  doc["reject_delta"] = rejectDelta;

  if (sensorOk) {
    doc["temp_c"] = round(temp * 10.0) / 10.0;
    doc["rh_pct"] = round(hum * 10.0) / 10.0;
  } else {
    doc["temp_c"] = nullptr;
    doc["rh_pct"] = nullptr;
  }

  String payload;
  serializeJson(doc, payload);

  // Kirim via HTTPS (ngrok)
WiFiClientSecure client;
client.setInsecure();

  HTTPClient http;
 http.begin(serverUrl);
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Key", deviceKey);
  http.addHeader("ngrok-skip-browser-warning", "true");

  int httpCode = http.POST(payload);

  if (httpCode == 200 || httpCode == 201) {
    Serial.println("[HTTP] Sukses (" + String(httpCode) + ") | seq=" + String(seqNumber) + " | " + payload);
    // Reset delta hanya jika berhasil terkirim ke server
    outputDelta = 0;
    rejectDelta = 0;
    http.end();
    return true;
  } else {
    Serial.println("[HTTP] Gagal kirim (code=" + String(httpCode) + "), retry seq=" + String(seqNumber));
    seqNumber--; // Kembalikan seq agar diulang pada pengiriman berikutnya
    http.end();
    return false;
  }
}

void loop() {
  unsigned long now = millis();

  // Matikan buzzer jika durasi selesai
  if (buzzerActive && now >= buzzerEndTime) {
    digitalWrite(PIN_BUZZER, LOW);
    buzzerActive = false;
  }

  // Baca tombol COUNT (Pin 19)
  bool readingCount = digitalRead(PIN_COUNT);
  if (readingCount == LOW && lastCountState == HIGH && (now - lastDebounceCount > debounceDelay)) {
    outputDelta++;
    lastDebounceCount = now;
    triggerBuzzer(80);
    Serial.println("[BTN] COUNT +1 -> Delta: " + String(outputDelta));
  }
  lastCountState = readingCount;

  // Baca tombol REJECT (Pin 21)
  bool readingReject = digitalRead(PIN_REJECT);
  if (readingReject == LOW && lastRejectState == HIGH && (now - lastDebounceReject > debounceDelay)) {
    rejectDelta++;
    lastDebounceReject = now;
    triggerBuzzer(150);
    Serial.println("[BTN] REJECT +1 -> Delta: " + String(rejectDelta));
  }
  lastRejectState = readingReject;

  // Baca tombol FAULT (Pin 22)
  bool readingFault = digitalRead(PIN_FAULT);
  if (readingFault == LOW && lastFaultState == HIGH && (now - lastDebounceFault > debounceDelay)) {
    manualFault = !manualFault;
    lastDebounceFault = now;
    triggerBuzzer(300);
    Serial.println(String("[BTN] FAULT toggled -> ") + (manualFault ? "ACTIVE" : "CLEARED"));
    sendTelemetry(); // Kirim segera saat status FAULT berubah
    lastTelemetryTime = now;
  }
  lastFaultState = readingFault;

  // Pengiriman berkala setiap 5 detik
  if (now - lastTelemetryTime >= telemetryInterval) {
    lastTelemetryTime = now;
    sendTelemetry();
  }
}
