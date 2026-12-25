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
//  ── CYCLE BEHAVIOUR ──────────────────────────────────────────
//    Every second  : read all sensors, accumulate mWh, serial log
//    Every 10 s    : push JSON snapshot to Firebase (live + log)
//    On reset flag : clear accumulators when dashboard button pressed
//
//  ── ONLY CHANGE BEFORE FLASHING ─────────────────────────────
//    Update WIFI_SSID and WIFI_PASSWORD two lines below
//
//  ── LIBRARY TO INSTALL ───────────────────────────────────────
//    ArduinoJson 7.x (bblanchon/ArduinoJson)
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// ╔══════════════════════════════════════════════════════════╗
// ║  CHANGE THESE TWO LINES TO YOUR HOTSPOT                 ║
// ╚══════════════════════════════════════════════════════════╝
#define WIFI_SSID     "YOUR_HOTSPOT_SSID"
#define WIFI_PASSWORD "YOUR_HOTSPOT_PASSWORD"

// ── Firebase (do not change) ─────────────────────────────────
#define FB_HOST        "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FB_LIVE        "/sehin/node01/live.json"
#define FB_LOG         "/sehin/node01/log"
#define FB_RESET_FLAG  "/sehin/node01/reset_energy.json"
#define FB_CONFIG      "/sehin/node01/config.json"

// ── Timing ───────────────────────────────────────────────────
// Push interval is adjustable from the dashboard (1–120 s).
// Default 10 s; dashboard writes config/push_interval_s to Firebase.
#define PUSH_DEFAULT_S       10
#define PUSH_MIN_S            1
#define PUSH_MAX_S          120
#define WIND_CHARGES_BATTERY  0   // 0 = isolated Ch2 path; 1 = wind summed into load_mw

// ── Hardware pins ────────────────────────────────────────────
#define PIN_SDA       21
#define PIN_SCL       22
#define INA_ADDR      0x40
#define WIND_ADC_PIN      39    // turbine raw voltage via 1:2 resistor divider
#define WIND_DIVIDER_MULT 2.0f  // 1:2 equal-resistor divider multiplier

// ═════════════════════════════════════════════════════════════
//  INA3221 helpers
// ═════════════════════════════════════════════════════════════
uint16_t inaReg(uint8_t reg) {
    Wire.beginTransmission(INA_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)INA_ADDR, (uint8_t)2);
    if (Wire.available() < 2) return 0;
    uint16_t v = (uint16_t)Wire.read() << 8;
    v |= Wire.read();
    return v;
}

// Bus voltage in V — register bits 15:3, LSB = 8 mV
float busV(int ch) {
    int16_t raw = (int16_t)inaReg(0x02 + (ch - 1) * 2) >> 3;
    return raw * 0.008f;
}

// Shunt current in mA — 0.1 Ω shunt, LSB = 40 µV → 0.4 mA
float shuntMa(int ch) {
    int16_t raw = (int16_t)inaReg(0x01 + (ch - 1) * 2) >> 3;
    return raw * 0.4f;
}

// Wind turbine voltage: 16-sample ADC avg × 2 (undo 1:2 divider)
float windRawV() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(WIND_ADC_PIN);
    return (sum / 16.0f) * WIND_DIVIDER_MULT / 1000.0f;
}

// ═════════════════════════════════════════════════════════════
//  State
// ═════════════════════════════════════════════════════════════
float         g_solar_mWh = 0.0f;
float         g_wind_mWh  = 0.0f;
unsigned long g_lastMs    = 0;
uint32_t      g_seq       = 0;
uint32_t      g_cycleCount = 0;   // counts 1-s cycles; push every g_pushEveryS
uint32_t      g_pushEveryS = PUSH_DEFAULT_S;  // updated from Firebase config

// Latest averaged readings (updated each cycle, pushed every PUSH_EVERY_S)
float g_sV = 0, g_sI = 0, g_sP = 0;
float g_wV = 0, g_wI = 0, g_wP = 0, g_wRaw = 0;
float g_bV = 0, g_bI = 0;
const char* g_bState = "idle";

// ═════════════════════════════════════════════════════════════
//  Wi-Fi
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
        Serial.println(" TIMEOUT — will retry next push");
}

// ═════════════════════════════════════════════════════════════
//  Reset flag: dashboard button writes true → firmware clears
// ═════════════════════════════════════════════════════════════
bool checkAndClearResetFlag() {
    if (WiFi.status() != WL_CONNECTED) return false;
    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "https://%s%s", FB_HOST, FB_RESET_FLAG);
    http.begin(url);
    int code = http.GET();
    bool reset = false;
    if (code == 200) {
        String body = http.getString();
        body.trim();
        if (body == "true") reset = true;
    }
    http.end();
    if (reset) {
        http.begin(url);
        http.addHeader("Content-Type", "application/json");
        http.PUT("null");
        http.end();
    }
    return reset;
}

// ═════════════════════════════════════════════════════════════
//  Read config from Firebase (push_interval_s set by dashboard)
// ═════════════════════════════════════════════════════════════
void fetchConfig() {
    if (WiFi.status() != WL_CONNECTED) return;
    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "https://%s%s", FB_HOST, FB_CONFIG);
    http.begin(url);
    int code = http.GET();
    if (code == 200) {
        String body = http.getString();
        JsonDocument doc;
        if (deserializeJson(doc, body) == DeserializationError::Ok) {
            int s = doc["push_interval_s"] | (int)g_pushEveryS;
            s = constrain(s, PUSH_MIN_S, PUSH_MAX_S);
            if ((uint32_t)s != g_pushEveryS) {
                g_pushEveryS = s;
                Serial.printf("[CFG] Push interval updated → %lu s\n",
                              (unsigned long)g_pushEveryS);
            }
        }
    }
    http.end();
}

// ═════════════════════════════════════════════════════════════
//  JSON builder (ArduinoJson 7)
// ═════════════════════════════════════════════════════════════
size_t buildJson(char* buf, size_t bufLen, uint32_t uptime) {
    JsonDocument doc;
    doc["uptime_s"] = uptime;
    doc["seq"]      = g_seq;

    JsonObject solar = doc["solar"].to<JsonObject>();
    solar["v"]  = roundf(g_sV  * 100.0f) / 100.0f;
    solar["ma"] = roundf(g_sI  * 10.0f)  / 10.0f;
    solar["mw"] = roundf(g_sP  * 10.0f)  / 10.0f;

    JsonObject wind = doc["wind"].to<JsonObject>();
    wind["v"]     = roundf(g_wV    * 100.0f) / 100.0f;
    wind["ma"]    = roundf(g_wI    * 10.0f)  / 10.0f;
    wind["mw"]    = roundf(g_wP    * 10.0f)  / 10.0f;
    wind["raw_v"] = roundf(g_wRaw  * 1000.0f)/ 1000.0f;

    JsonObject batt = doc["battery"].to<JsonObject>();
    batt["v"]     = roundf(g_bV * 1000.0f) / 1000.0f;
    batt["ma"]    = roundf(g_bI * 10.0f)   / 10.0f;
    batt["state"] = g_bState;

    float total = g_sP + g_wP;
    doc["solar_share_pct"] = (total > 0.1f)
        ? roundf(100.0f * g_sP / total * 10.0f) / 10.0f : 0.0f;
    doc["wind_share_pct"]  = (total > 0.1f)
        ? roundf(100.0f * g_wP / total * 10.0f) / 10.0f : 0.0f;

    doc["solar_mwh"] = roundf(g_solar_mWh * 10000.0f) / 10000.0f;
    doc["wind_mwh"]  = roundf(g_wind_mWh  * 10000.0f) / 10000.0f;

    float windForLoad = WIND_CHARGES_BATTERY ? g_wP : 0.0f;
    float load = 0.85f * g_sP + windForLoad - (g_bI * g_bV);
    doc["load_mw"] = roundf((load > 0 ? load : 0.0f) * 10.0f) / 10.0f;

    return serializeJson(doc, buf, bufLen);
}

// ═════════════════════════════════════════════════════════════
//  Firebase PUT — live snapshot + one log entry
// ═════════════════════════════════════════════════════════════
void fbPush(uint32_t uptimeS) {
    ensureWifi();
    if (WiFi.status() != WL_CONNECTED) return;

    char jsonBuf[512];
    size_t jsonLen = buildJson(jsonBuf, sizeof(jsonBuf), uptimeS);

    HTTPClient http;
    char url[256];

    // Live snapshot (overwrite)
    snprintf(url, sizeof(url), "https://%s%s", FB_HOST, FB_LIVE);
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    int code = http.PUT(String(jsonBuf));
    Serial.printf("[FB] live PUT %d  (%d B)\n", code, (int)jsonLen);
    http.end();

    // Log entry (append by millis key)
    snprintf(url, sizeof(url), "https://%s%s/%lu.json",
             FB_HOST, FB_LOG, (unsigned long)millis());
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    code = http.PUT(String(jsonBuf));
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
    Serial.printf("[CFG] Default push every %d s (adjustable from dashboard)\n", PUSH_DEFAULT_S);

    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(100000);

    // INA3221 — soft reset then configure
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x80); Wire.write(0x00);
    Wire.endTransmission();
    delay(5);
    Wire.beginTransmission(INA_ADDR);
    Wire.write(0x00); Wire.write(0x71); Wire.write(0x27);
    Wire.endTransmission();

    uint16_t manuf = inaReg(0xFE);
    if (manuf == 0x5449)
        Serial.println("[INA3221] found ✓");
    else
        Serial.printf("[INA3221] WARNING: manuf ID 0x%04X — check wiring\n", manuf);

    analogSetPinAttenuation(WIND_ADC_PIN, ADC_11db);
    Serial.printf("[ADC] GPIO%d → 11 dB\n", WIND_ADC_PIN);

    ensureWifi();

    g_lastMs = millis();
    Serial.println("\n[SEHIN] Running…");
    Serial.println("────────────────────────────────────────────────────────────────");
    Serial.println("SOL(V/mA/mW) | WIND(V/mA/mW) | BAT(V/mA/state) | E(mWh)");
    Serial.println("────────────────────────────────────────────────────────────────");
}

// ═════════════════════════════════════════════════════════════
//  loop — 1 s sensor cycle, Firebase every PUSH_EVERY_S
// ═════════════════════════════════════════════════════════════
void loop() {
    unsigned long loopStart = millis();

    // ── Read sensors ─────────────────────────────────────────
    g_sV = busV(1);  g_sI = shuntMa(1);  g_sP = g_sV * g_sI;
    g_wV = busV(2);  g_wI = shuntMa(2);  g_wP = g_wV * g_wI;
    g_bV = busV(3);  g_bI = -shuntMa(3);
    g_wRaw = windRawV();

    // Clamp noise
    if (g_sI < 0.0f) { g_sI = 0.0f; g_sP = 0.0f; }
    if (g_wI < 0.0f) { g_wI = 0.0f; g_wP = 0.0f; }

    // Battery state
    g_bState = "idle";
    if      (g_bI >  5.0f) g_bState = "charging";
    else if (g_bI < -5.0f) g_bState = "discharging";

    // ── Accumulate energy ────────────────────────────────────
    unsigned long now = millis();
    float dtH = (now - g_lastMs) / 3600000.0f;
    g_lastMs  = now;
    if (g_sP > 0.0f) g_solar_mWh += g_sP * dtH;
    if (g_wP > 0.0f) g_wind_mWh  += g_wP * dtH;

    uint32_t uptimeS = now / 1000;

    // ── Serial log every cycle ───────────────────────────────
    Serial.printf(
        "SOL %5.2fV %6.1fmA %6.1fmW | "
        "WIND %5.2fV %5.1fmA %5.1fmW | "
        "BAT %6.3fV %7.1fmA %-12s | "
        "E sol=%.4f wind=%.4f mWh\n",
        g_sV, g_sI, g_sP,
        g_wV, g_wI, g_wP,
        g_bV, g_bI, g_bState,
        g_solar_mWh, g_wind_mWh);

    g_cycleCount++;

    // ── Push to Firebase every g_pushEveryS cycles ───────────
    if (g_cycleCount >= g_pushEveryS) {
        g_cycleCount = 0;

        // Read config (may update g_pushEveryS for next window)
        fetchConfig();

        // Check reset flag
        if (checkAndClearResetFlag()) {
            g_solar_mWh = 0.0f;
            g_wind_mWh  = 0.0f;
            g_seq       = 0;
            Serial.println("[RESET] Energy accumulators cleared ✓");
        }

        fbPush(uptimeS);
        g_seq++;
    }

    // ── Pace to exactly 1 s per cycle ────────────────────────
    uint32_t elapsed = millis() - loopStart;
    if (elapsed < 1000) delay(1000 - elapsed);
}
