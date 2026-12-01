// ============================================================
//  SEHIN — firebase_logger.ino
//
//  Hardware (as wired by teammate):
//    INA3221  I2C 0x40  SDA=21  SCL=22
//      Ch1 → Solar   (CN3791 input side)
//      Ch2 → Wind    (TP4056 input side)
//      Ch3 → Battery (shunt in-line, + = charging)
//    GPIO 39 → wind turbine raw voltage via 1:2 resistor divider
//
//  What this sketch does every second:
//    1. Read INA3221 Ch1/Ch2/Ch3 (bus voltage + shunt current)
//    2. Read GPIO 39 ADC (16-sample avg, × 2 for actual turbine V)
//    3. Accumulate mWh totals for solar & wind
//    4. Connect to Wi-Fi (AlanWifi) if not connected
//    5. HTTP PUT the full JSON payload to Firebase RTDB
//
//  Firebase path:
//    sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app
//    /sehin/node01/live.json   ← always-latest snapshot
//    /sehin/node01/log/<ms>.json  ← append-style history (optional)
//
//  Required Arduino libraries (install via Library Manager):
//    - ArduinoJson  ≥ 7.x   (bblanchon/ArduinoJson)
//
//  Board: ESP32 Dev Module
//  Upload speed: 115200
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// ── Wi-Fi ────────────────────────────────────────────────────
#define WIFI_SSID     "AlanWifi"
#define WIFI_PASSWORD "alanjoy252005"

// ── Firebase RTDB ────────────────────────────────────────────
#define FB_HOST   "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FB_LIVE   "/sehin/node01/live.json"
#define FB_LOG    "/sehin/node01/log"       // log/<timestamp_ms>.json

// ── Hardware pins (match teammate's wiring exactly) ──────────
#define PIN_SDA       21
#define PIN_SCL       22
#define INA_ADDR      0x40
#define WIND_ADC_PIN  39   // GPIO39, ADC1_3 — turbine W node via 1:2 divider

// ── INA3221 register helpers ─────────────────────────────────
uint16_t inaReadReg(uint8_t reg) {
    Wire.beginTransmission(INA_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)INA_ADDR, (uint8_t)2);
    uint16_t v = (uint16_t)Wire.read() << 8;
    v |= Wire.read();
    return v;
}

// Bus voltage (V) for channel 1-3
// Bus-voltage register bits 15:3, LSB = 8 mV
float busV(int ch) {
    int16_t raw = (int16_t)inaReadReg(0x02 + (ch - 1) * 2) >> 3;
    return raw * 0.008f;
}

// Shunt current (mA) for channel 1-3
// Shunt-voltage register bits 15:3, LSB = 40 µV
// Shunt resistor = 0.1 Ω  → I(mA) = V_shunt(µV) / (R × 1000)
//                           = raw × 40µV / (0.1 × 1000) = raw × 0.4 mA
float shuntMa(int ch) {
    int16_t raw = (int16_t)inaReadReg(0x01 + (ch - 1) * 2) >> 3;
    return raw * 0.4f;
}

// Wind turbine raw voltage at the divider node
// 16-sample average of ADC millivolts, then × 2 to undo the 1:2 divider
float windRawV() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(WIND_ADC_PIN);
    return (sum / 16.0f) * 2.0f / 1000.0f;   // → volts
}

// ── Accumulators ─────────────────────────────────────────────
float g_solar_mWh = 0.0f;
float g_wind_mWh  = 0.0f;
unsigned long g_lastMs = 0;
uint32_t g_logSeq = 0;

// ── Wi-Fi connect (non-blocking retry) ───────────────────────
void ensureWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.print("[WiFi] Connecting to " WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t < 10000) {
        delay(250);
        Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf(" OK  IP=%s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println(" TIMEOUT — will retry next cycle");
    }
}

// ── Build JSON payload ────────────────────────────────────────
size_t buildJson(char* buf, size_t len,
                 float sV, float sI, float sP,
                 float wV, float wI, float wP,
                 float wRaw,
                 float bV, float bI,
                 const char* bState,
                 float sMwh, float wMwh,
                 uint32_t uptimeS) {
    StaticJsonDocument<512> doc;

    // Timestamps
    doc["uptime_s"]   = uptimeS;
    doc["seq"]        = g_logSeq;

    // Solar channel
    JsonObject solar = doc.createNestedObject("solar");
    solar["v"]  = serialized(String(sV, 2));
    solar["ma"] = serialized(String(sI, 1));
    solar["mw"] = serialized(String(sP, 1));

    // Wind channel (INA3221)
    JsonObject wind = doc.createNestedObject("wind");
    wind["v"]     = serialized(String(wV, 2));
    wind["ma"]    = serialized(String(wI, 1));
    wind["mw"]    = serialized(String(wP, 1));
    wind["raw_v"] = serialized(String(wRaw, 3));  // ADC-measured turbine voltage

    // Battery channel
    JsonObject batt = doc.createNestedObject("battery");
    batt["v"]     = serialized(String(bV, 3));
    batt["ma"]    = serialized(String(bI, 1));   // + charging, – discharging
    batt["state"] = bState;

    // Source shares (guard divide-by-zero)
    float total_mw = sP + wP;
    doc["solar_share_pct"] = (total_mw > 0.1f)
        ? serialized(String(100.0f * sP / total_mw, 1))
        : serialized(String(0.0f, 1));
    doc["wind_share_pct"]  = (total_mw > 0.1f)
        ? serialized(String(100.0f * wP / total_mw, 1))
        : serialized(String(0.0f, 1));

    // Energy accumulators
    doc["solar_mwh"] = serialized(String(sMwh, 4));
    doc["wind_mwh"]  = serialized(String(wMwh, 4));

    // Load estimate: η_solar × solar + wind - |batt_power|
    float load = 0.85f * sP + wP - fabsf(bI * bV);
    doc["load_mw"] = serialized(String(load > 0 ? load : 0.0f, 1));

    return serializeJson(doc, buf, len);
}

// ── POST to Firebase ─────────────────────────────────────────
// PUT /live.json  → overwrites the live snapshot
// PUT /log/<ms>.json → appends a timestamped entry
void firebasePost(const char* jsonBuf, size_t jsonLen) {
    if (WiFi.status() != WL_CONNECTED) return;

    HTTPClient http;
    char url[256];

    // ── 1. Update live snapshot (PUT) ────────────────────────
    snprintf(url, sizeof(url), "https://%s%s", FB_HOST, FB_LIVE);
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    int code = http.PUT(String(jsonBuf));
    if (code > 0) {
        Serial.printf("[FB] live PUT %d  (%d B)\n", code, (int)jsonLen);
    } else {
        Serial.printf("[FB] live PUT error: %s\n", http.errorToString(code).c_str());
    }
    http.end();

    // ── 2. Append to history log (PUT with timestamp key) ────
    // Using millis() as the key gives a cheap monotonic ordering.
    // Replace with NTP epoch if real-time ordering matters.
    snprintf(url, sizeof(url), "https://%s%s/%lu.json",
             FB_HOST, FB_LOG, (unsigned long)millis());
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    code = http.PUT(String(jsonBuf));
    if (code > 0) {
        Serial.printf("[FB] log  PUT %d\n", code);
    } else {
        Serial.printf("[FB] log  PUT error: %s\n", http.errorToString(code).c_str());
    }
    http.end();
}

// ─────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== SEHIN Firebase Logger ===");

    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(100000);

    // INA3221: reset then configure
    // Config: all 3 channels on, 4× averaging, 1.1 ms conv time, continuous
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x80); Wire.write(0x00); // reset
    Wire.endTransmission();
    delay(5);
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x71); Wire.write(0x27); // config
    Wire.endTransmission();
    Serial.println("[INA3221] Configured");

    // ADC for wind turbine pin
    analogSetPinAttenuation(WIND_ADC_PIN, ADC_11db);
    Serial.printf("[ADC] GPIO%d set to 11dB\n", WIND_ADC_PIN);

    ensureWifi();

    g_lastMs = millis();
    Serial.println("[SEHIN] Logging every 1 s to Firebase...\n");
    Serial.println("SOL(V/mA/mW) | WIND(V/mA/mW/rawV) | BAT(V/mA/state) | E(sol/wind mWh)");
}

void loop() {
    // ── Read INA3221 ──────────────────────────────────────────
    float sV = busV(1),   sI = shuntMa(1),  sP = sV * sI;
    float wV = busV(2),   wI = shuntMa(2),  wP = wV * wI;
    float bV = busV(3),   bI = -shuntMa(3); // flip sign: + = charging

    // ── Read wind ADC ─────────────────────────────────────────
    float wRaw = windRawV();

    // ── Clamp noise on source channels ───────────────────────
    if (sI < 0) sI = 0;
    if (sP < 0) sP = 0;
    if (wI < 0) wI = 0;
    if (wP < 0) wP = 0;

    // ── Accumulate energy ─────────────────────────────────────
    unsigned long now = millis();
    float dtH = (now - g_lastMs) / 3600000.0f;
    g_lastMs = now;
    if (sP > 0) g_solar_mWh += sP * dtH;
    if (wP > 0) g_wind_mWh  += wP * dtH;

    // ── Determine battery state ───────────────────────────────
    const char* bState = "idle";
    if      (bI >  5.0f) bState = "charging";
    else if (bI < -5.0f) bState = "discharging";

    uint32_t uptimeS = now / 1000;

    // ── Serial log (same format as teammate's sketch) ─────────
    Serial.printf(
        "SOL %.2fV %.1fmA %.1fmW | "
        "WIND %.2fV %.1fmA %.1fmW (raw %.3fV) | "
        "BAT %.3fV %.1fmA %s | "
        "E: sol=%.4f wind=%.4f mWh\n",
        sV, sI, sP,
        wV, wI, wP, wRaw,
        bV, bI, bState,
        g_solar_mWh, g_wind_mWh
    );

    // ── Build JSON ────────────────────────────────────────────
    char jsonBuf[512];
    size_t jsonLen = buildJson(jsonBuf, sizeof(jsonBuf),
                               sV, sI, sP,
                               wV, wI, wP, wRaw,
                               bV, bI, bState,
                               g_solar_mWh, g_wind_mWh,
                               uptimeS);

    // ── Ensure Wi-Fi alive then push ──────────────────────────
    ensureWifi();
    firebasePost(jsonBuf, jsonLen);

    g_logSeq++;

    // ── Wait remainder of 1 s ─────────────────────────────────
    uint32_t elapsed = millis() - now;
    if (elapsed < 1000) delay(1000 - elapsed);
}
