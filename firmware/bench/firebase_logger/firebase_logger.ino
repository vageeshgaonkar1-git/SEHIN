// ============================================================
//  SEHIN — firebase_logger.ino
//  Single-file firmware. Flash this, then open:
//  https://sehin.vercel.app  to see live data.
//
//  ── HARDWARE (do NOT change wiring) ─────────────────────────
//    INA3221  SDA=GPIO21  SCL=GPIO22  I2C address 0x40
//      Ch 1 → Solar  (at CN3791 MPPT charger input)
//      Ch 2 → Wind   (at TP4056 charger input)
//      Ch 3 → Battery (shunt in-line; + = charging)
//    GPIO 39 → Wind turbine raw voltage via 1:2 resistor divider
//
//  ── WHAT THIS DOES EVERY SECOND ─────────────────────────────
//    1. Read INA3221 Ch1/Ch2/Ch3 (voltage + current)
//    2. Read GPIO 39 ADC (16-sample avg × 2 → actual turbine V)
//    3. Accumulate solar_mWh and wind_mWh totals
//    4. Push JSON to Firebase RTDB → dashboard reads it live
//
//  ── ONLY CHANGE BEFORE FLASHING ─────────────────────────────
//    Update WIFI_SSID and WIFI_PASSWORD two lines below
//
//  ── LIBRARY TO INSTALL ───────────────────────────────────────
//    VS Code + PlatformIO: already in platformio.ini
//    Arduino IDE: Tools → Manage Libraries → ArduinoJson 7.x
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// ╔══════════════════════════════════════════════════════════╗
// ║  CHANGE THESE TWO LINES TO YOUR HOTSPOT                 ║
// ╚══════════════════════════════════════════════════════════╝
#define WIFI_SSID     "AlanWifi"
#define WIFI_PASSWORD "alanjoy252005"

// ── Firebase (already set up — do not change) ────────────────
#define FB_HOST  "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FB_LIVE  "/sehin/node01/live.json"
#define FB_LOG   "/sehin/node01/log"

// ── Hardware pins (match your team's wiring exactly) ─────────
#define PIN_SDA       21
#define PIN_SCL       22
#define INA_ADDR      0x40
#define WIND_ADC_PIN  39   // turbine voltage via 1:2 divider

// ═════════════════════════════════════════════════════════════
//  INA3221 helpers
// ═════════════════════════════════════════════════════════════
uint16_t inaReg(uint8_t reg) {
    Wire.beginTransmission(INA_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)INA_ADDR, (uint8_t)2);
    uint16_t v = (uint16_t)Wire.read() << 8;
    v |= Wire.read();
    return v;
}

// Bus voltage in V  (register bits 15:3, LSB = 8 mV)
float busV(int ch) {
    int16_t raw = (int16_t)inaReg(0x02 + (ch - 1) * 2) >> 3;
    return raw * 0.008f;
}

// Shunt current in mA  (0.1 Ω shunt, LSB = 40 µV → 0.4 mA)
float shuntMa(int ch) {
    int16_t raw = (int16_t)inaReg(0x01 + (ch - 1) * 2) >> 3;
    return raw * 0.4f;
}

// Wind turbine raw voltage:  16-sample ADC avg × 2 (undo 1:2 divider)
float windRawV() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(WIND_ADC_PIN);
    return (sum / 16.0f) * 2.0f / 1000.0f;
}

// ═════════════════════════════════════════════════════════════
//  State
// ═════════════════════════════════════════════════════════════
float         g_solar_mWh = 0, g_wind_mWh = 0;
unsigned long g_lastMs    = 0;
uint32_t      g_seq       = 0;

// ═════════════════════════════════════════════════════════════
//  Wi-Fi — connects once, reconnects silently if dropped
// ═════════════════════════════════════════════════════════════
void ensureWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.printf("\n[WiFi] Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) {
        delay(300); Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED)
        Serial.printf(" connected  IP=%s\n", WiFi.localIP().toString().c_str());
    else
        Serial.println(" TIMEOUT — will retry next second");
}

// ═════════════════════════════════════════════════════════════
//  JSON builder  → fills a 512-byte buffer, returns used length
// ═════════════════════════════════════════════════════════════
size_t buildJson(char* buf, size_t bufLen,
                 float sV, float sI, float sP,
                 float wV, float wI, float wP, float wRaw,
                 float bV, float bI, const char* bState,
                 float sMwh, float wMwh, uint32_t uptime) {

    StaticJsonDocument<512> doc;
    doc["uptime_s"] = uptime;
    doc["seq"]      = g_seq;

    JsonObject solar = doc.createNestedObject("solar");
    solar["v"]  = serialized(String(sV, 2));
    solar["ma"] = serialized(String(sI, 1));
    solar["mw"] = serialized(String(sP, 1));

    JsonObject wind = doc.createNestedObject("wind");
    wind["v"]     = serialized(String(wV, 2));
    wind["ma"]    = serialized(String(wI, 1));
    wind["mw"]    = serialized(String(wP, 1));
    wind["raw_v"] = serialized(String(wRaw, 3));

    JsonObject batt = doc.createNestedObject("battery");
    batt["v"]     = serialized(String(bV, 3));
    batt["ma"]    = serialized(String(bI, 1));
    batt["state"] = bState;

    float total = sP + wP;
    doc["solar_share_pct"] = serialized(String(total > 0.1f ? 100.f*sP/total : 0.f, 1));
    doc["wind_share_pct"]  = serialized(String(total > 0.1f ? 100.f*wP/total : 0.f, 1));

    doc["solar_mwh"] = serialized(String(sMwh, 4));
    doc["wind_mwh"]  = serialized(String(wMwh, 4));

    float load = 0.85f * sP + wP - fabsf(bI * bV);
    doc["load_mw"] = serialized(String(load > 0 ? load : 0.f, 1));

    return serializeJson(doc, buf, bufLen);
}

// ═════════════════════════════════════════════════════════════
//  Firebase PUT  (live snapshot + history entry)
// ═════════════════════════════════════════════════════════════
void fbPut(const char* json, size_t len) {
    if (WiFi.status() != WL_CONNECTED) return;

    HTTPClient http;
    char url[256];

    // 1. Overwrite live snapshot
    snprintf(url, sizeof(url), "https://%s%s", FB_HOST, FB_LIVE);
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    int code = http.PUT(String(json));
    Serial.printf("[FB] live PUT %d  (%d B)\n", code, (int)len);
    http.end();

    // 2. Append timestamped history entry
    snprintf(url, sizeof(url), "https://%s%s/%lu.json",
             FB_HOST, FB_LOG, (unsigned long)millis());
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    code = http.PUT(String(json));
    Serial.printf("[FB] log  PUT %d\n", code);
    http.end();
}

// ═════════════════════════════════════════════════════════════
//  setup
// ═════════════════════════════════════════════════════════════
void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n╔════════════════════════════════╗");
    Serial.println("║   SEHIN  Firebase Logger       ║");
    Serial.println("╚════════════════════════════════╝");

    // I2C
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(100000);

    // INA3221 — reset then configure (all 3 ch, 4× avg, continuous)
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x80); Wire.write(0x00);  // soft reset
    Wire.endTransmission();
    delay(5);
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x71); Wire.write(0x27);  // config
    Wire.endTransmission();
    Serial.println("[INA3221] configured");

    // ADC
    analogSetPinAttenuation(WIND_ADC_PIN, ADC_11db);
    Serial.printf("[ADC] GPIO%d → 11 dB attenuation\n", WIND_ADC_PIN);

    // Wi-Fi
    ensureWifi();

    g_lastMs = millis();
    Serial.println("\n[SEHIN] Logging every 1 s …");
    Serial.println("─────────────────────────────────────────────────────────────────");
    Serial.println("SOL(V / mA / mW)   WIND(V / mA / mW / rawV)   BAT(V / mA / state)");
    Serial.println("─────────────────────────────────────────────────────────────────");
}

// ═════════════════════════════════════════════════════════════
//  loop  — runs every ~1 s
// ═════════════════════════════════════════════════════════════
void loop() {
    unsigned long loopStart = millis();

    // ── Read INA3221 ──────────────────────────────────────────
    float sV = busV(1),  sI = shuntMa(1),  sP = sV * sI;
    float wV = busV(2),  wI = shuntMa(2),  wP = wV * wI;
    float bV = busV(3),  bI = -shuntMa(3); // negative of raw → + = charging

    // ── Read wind ADC ─────────────────────────────────────────
    float wRaw = windRawV();

    // ── Clamp noise on harvest channels ──────────────────────
    if (sI < 0) { sI = 0; sP = 0; }
    if (wI < 0) { wI = 0; wP = 0; }

    // ── Accumulate mWh ───────────────────────────────────────
    unsigned long now = millis();
    float dtH = (now - g_lastMs) / 3600000.0f;
    g_lastMs  = now;
    if (sP > 0) g_solar_mWh += sP * dtH;
    if (wP > 0) g_wind_mWh  += wP * dtH;

    // ── Battery state ─────────────────────────────────────────
    const char* bState = "idle";
    if      (bI >  5.0f) bState = "charging";
    else if (bI < -5.0f) bState = "discharging";

    uint32_t uptimeS = now / 1000;

    // ── Serial output (identical format to teammate's sketch) ─
    Serial.printf(
        "SOL %5.2fV %6.1fmA %6.1fmW | "
        "WIND %5.2fV %5.1fmA %5.1fmW raw=%5.3fV | "
        "BAT %6.3fV %7.1fmA %-12s | "
        "E sol=%7.4f wind=%7.4f mWh\n",
        sV, sI, sP,
        wV, wI, wP, wRaw,
        bV, bI, bState,
        g_solar_mWh, g_wind_mWh);

    // ── Build JSON & push to Firebase ────────────────────────
    char jsonBuf[512];
    size_t jsonLen = buildJson(jsonBuf, sizeof(jsonBuf),
                               sV, sI, sP,
                               wV, wI, wP, wRaw,
                               bV, bI, bState,
                               g_solar_mWh, g_wind_mWh,
                               uptimeS);
    ensureWifi();
    fbPut(jsonBuf, jsonLen);

    g_seq++;

    // ── Keep the loop period to exactly 1 s ──────────────────
    uint32_t elapsed = millis() - loopStart;
    if (elapsed < 1000) delay(1000 - elapsed);
}
