// ============================================================
//  SEHIN — Smart Energy Harvesting IoT Node (Arduino IDE Edition)
//  Aligned with: "Full Connections with ESP32 on USB" (Stages 1–3)
//  Stage 4 (MQ-135 & FR120N) intentionally skipped.
//
//  ── HARDWARE PIN MAP ────────────────────────────────────────
//    GPIO 21 : I2C SDA  -> INA3221 (0x40), BH1750 (0x23), OLED (0x3C)
//    GPIO 22 : I2C SCL  -> (shared I2C bus)
//    GPIO 39 : Wind raw voltage via 1:2 equal-resistor divider (Node W)
//    GPIO 4  : DS18B20 DATA (4.7 kOhm pull-up to 3V3) — battery temp
//    GPIO 16 : DHT22 DATA (10 kOhm pull-up to 3V3 if bare 4-pin)
//    GPIO 17 : Raindrop board DO (active-LOW when wet; AO unconnected)
//    GPIO 32 : LDR Module 1 AO (Left edge of panel; VCC -> 3V3)
//    GPIO 33 : LDR Module 2 AO (Right edge of panel; VCC -> 3V3)
//    GPIO 18 : MG90S Servo signal (red -> ESP32 VIN, brown -> GND, 470uF cap)
//    GPIO 27 : Optional A3144 Hall sensor DO (set ENABLE_HALL_RPM 1 if wired)
//
//  ── LIBRARIES TO INSTALL (Arduino IDE Library Manager) ──────
//    1. ArduinoJson            by Benoit Blanchon (v7.x)
//    2. BH1750                 by Christopher Laws
//    3. OneWire                by Paul Stoffregen
//    4. DallasTemperature      by Miles Burton
//    5. DHT sensor library     by Adafruit (+ Adafruit Unified Sensor)
//    6. Adafruit SSD1306       by Adafruit (+ Adafruit GFX Library)
//    7. ESP32Servo             by Kevin Harrington / John K. Bennett
//
//  ── BOARD SETTING ───────────────────────────────────────────
//    Tools -> Board -> ESP32 Arduino -> ESP32 Dev Module
//    Serial Monitor -> 115200 baud
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <BH1750.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include <math.h>

// ╔══════════════════════════════════════════════════════════╗
// ║  EDIT ONLY THESE TWO LINES BEFORE UPLOADING              ║
// ╚══════════════════════════════════════════════════════════╝
#define WIFI_SSID           "YOUR_HOTSPOT_SSID"
#define WIFI_PASSWORD       "YOUR_HOTSPOT_PASSWORD"

// ── Feature toggles ──────────────────────────────────────────
#define ENABLE_OLED         1   // 0.96" SSD1306 OLED at 0x3C
#define ENABLE_BH1750       1   // BH1750 Lux sensor at 0x23
#define ENABLE_DS18B20      1   // DS18B20 battery temp on GPIO 4
#define ENABLE_DHT22        1   // DHT22 ambient temp/humidity on GPIO 16
#define ENABLE_RAIN         1   // Raindrop DO on GPIO 17
#define ENABLE_TRACKER      1   // 1-axis solar tracker (GPIO 32/33 -> GPIO 18)
#define ENABLE_HALL_RPM     0   // Set to 1 if A3144 Hall sensor is wired to GPIO 27

// ── Pin definitions ──────────────────────────────────────────
#define PIN_I2C_SDA         21
#define PIN_I2C_SCL         22
#define PIN_WIND_RAW        39  // 1:2 equal-resistor divider from Node W
#define PIN_DS18B20         4
#define PIN_DHT22           16
#define PIN_RAIN_DO         17
#define PIN_LDR_LEFT        32
#define PIN_LDR_RIGHT       33
#define PIN_SERVO_AZ        18
#define PIN_HALL_DO         27

// ── I2C addresses ────────────────────────────────────────────
#define I2C_ADDR_INA3221    0x40
#define I2C_ADDR_BH1750     0x23
#define I2C_ADDR_OLED       0x3C

// ── Calibration & tracker tuning ─────────────────────────────
#define WIND_DIVIDER_MULT   2.0f    // 1:2 equal resistors on GPIO 39
#define BATT_CURRENT_SIGN   -1.0f   // -1 matches INA3221 Ch3 (+IN3=Batt+, -IN3=TP4056 B+)
#define BATT_CAPACITY_MAH   2200.0f
#define BATT_TEMP_MAX_C     45.0f

#define LDR_ACTIVE_LOW      1       // 1 = LM393 modules (lower ADC = brighter)
#define AZ_SIGN             1       // Flip to -1 if servo turns away from light
#define LDR_DEADBAND        150     // ADC counts deadband
#define TRACK_STEP_DEG      3       // Degrees per tracking step
#define AZ_MIN_DEG          15
#define AZ_MAX_DEG          165
#define PARK_AZ_DEG         90
#define LUX_MIN_TRACK       50.0f   // Lowered for indoor/bench torch demo
#define RAIN_CLEAR_CYCLES   3

// ── Firebase RTDB ────────────────────────────────────────────
#define FB_HOST             "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#define NODE_ID             "node01"
#define FW_VERSION          "0.4.0-ard"
#define PUSH_DEFAULT_S      10
#define PUSH_MIN_S          2
#define PUSH_MAX_S          120

// ── Sensor objects ───────────────────────────────────────────
BH1750            g_bh1750(I2C_ADDR_BH1750);
OneWire           g_oneWire(PIN_DS18B20);
DallasTemperature g_ds18b20(&g_oneWire);
DHT               g_dht(PIN_DHT22, DHT22);
Adafruit_SSD1306  g_oled(128, 64, &Wire, -1);
Servo             g_servoAz;

// ── Runtime state ────────────────────────────────────────────
bool     g_inaOk       = false;
bool     g_bhOk        = false;
bool     g_oledOk      = false;
bool     g_dsOk        = false;

float    g_solarV = 0, g_solarMa = 0, g_solarMw = 0;
float    g_windV  = 0, g_windMa  = 0, g_windMw  = 0, g_windRawV = 0;
float    g_battV  = 0, g_battMa  = 0, g_battSoc = 50.0f, g_battTempC = 25.0f;
float    g_lux    = 0, g_ambTempC = 25.0f, g_ambHum = 0.0f;
bool     g_raining = false;
uint8_t  g_dryCount = 0;
float    g_azDeg  = 90.0f;
uint32_t g_vawtRpm = 0;

float    g_solarMwh = 0.0f;
float    g_windMwh  = 0.0f;
uint32_t g_seq      = 0;
uint32_t g_cycleCnt = 0;
uint32_t g_pushEveryS = PUSH_DEFAULT_S;
uint32_t g_lastCmdId  = 0;
unsigned long g_lastMs = 0;

// ── Optional Hall RPM ISR ────────────────────────────────────
#if ENABLE_HALL_RPM
static volatile uint32_t s_hallPulses = 0;
static volatile uint32_t s_lastHallUs = 0;
void IRAM_ATTR onHallPulse() {
    uint32_t now = micros();
    if (now - s_lastHallUs > 2000) {
        s_hallPulses++;
        s_lastHallUs = now;
    }
}
#endif

// ═════════════════════════════════════════════════════════════
//  INA3221 low-level helpers (no external INA3221 library needed)
// ═════════════════════════════════════════════════════════════
uint16_t inaReadReg(uint8_t reg) {
    Wire.beginTransmission(I2C_ADDR_INA3221);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)I2C_ADDR_INA3221, (uint8_t)2);
    if (Wire.available() < 2) return 0;
    return ((uint16_t)Wire.read() << 8) | Wire.read();
}

void inaWriteReg(uint8_t reg, uint16_t val) {
    Wire.beginTransmission(I2C_ADDR_INA3221);
    Wire.write(reg);
    Wire.write((uint8_t)(val >> 8));
    Wire.write((uint8_t)(val & 0xFF));
    Wire.endTransmission();
}

float inaBusV(int ch) {
    int16_t raw = (int16_t)inaReadReg(0x02 + (ch - 1) * 2) >> 3;
    return raw * 0.008f;
}

float inaCurrentMa(int ch) {
    int16_t raw = (int16_t)inaReadReg(0x01 + (ch - 1) * 2) >> 3;
    return raw * 0.4f;  // 0.1 Ohm shunt -> 40 uV LSB = 0.4 mA
}

float readWindRawV() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(PIN_WIND_RAW);
    return (sum / 16.0f) * WIND_DIVIDER_MULT / 1000.0f;
}

// Simple 18650 OCV -> SOC lookup
float estimateSocPct(float v) {
    if (v <= 3.20f) return 0.0f;
    if (v >= 4.18f) return 100.0f;
    static const float V_PTS[] = {3.20f, 3.45f, 3.60f, 3.70f, 3.80f, 3.92f, 4.05f, 4.18f};
    static const float S_PTS[] = {  0.0f,  10.0f,  25.0f,  45.0f,  65.0f,  80.0f,  92.0f, 100.0f};
    for (int i = 0; i < 7; i++) {
        if (v <= V_PTS[i + 1]) {
            float t = (v - V_PTS[i]) / (V_PTS[i + 1] - V_PTS[i]);
            return S_PTS[i] + t * (S_PTS[i + 1] - S_PTS[i]);
        }
    }
    return 100.0f;
}

int sleepTierForSoc(float soc) {
    if (soc >= 80.0f) return 1;
    if (soc >= 50.0f) return 2;
    if (soc >= 30.0f) return 3;
    if (soc >= 15.0f) return 4;
    return 5;
}

const char* tierName(int t) {
    switch (t) {
        case 1: return "FULL";
        case 2: return "NORMAL";
        case 3: return "ECO";
        case 4: return "LOW_POWER";
        default: return "CRITICAL";
    }
}

// ═════════════════════════════════════════════════════════════
//  1-Axis Solar Tracker (GPIO 32/33 LDRs -> GPIO 18 MG90S)
// ═════════════════════════════════════════════════════════════
void moveServoAz(float targetDeg) {
#if ENABLE_TRACKER
    targetDeg = constrain(targetDeg, (float)AZ_MIN_DEG, (float)AZ_MAX_DEG);
    if (fabsf(targetDeg - g_azDeg) < 0.5f) return;
    g_servoAz.attach(PIN_SERVO_AZ);
    g_servoAz.write((int)roundf(targetDeg));
    delay(320);
    g_servoAz.detach();
    pinMode(PIN_SERVO_AZ, INPUT);
    g_azDeg = targetDeg;
#endif
}

void updateSolarTracker(bool forceTrack) {
#if ENABLE_TRACKER
    if (g_raining) {
        moveServoAz(PARK_AZ_DEG);
        return;
    }
    if (!forceTrack && g_bhOk && g_lux < LUX_MIN_TRACK) return;

    int sumL = 0, sumR = 0;
    for (int i = 0; i < 8; i++) {
        sumL += analogRead(PIN_LDR_LEFT);
        sumR += analogRead(PIN_LDR_RIGHT);
        delayMicroseconds(500);
    }
    int ldrL = sumL / 8;
    int ldrR = sumR / 8;
#if LDR_ACTIVE_LOW
    ldrL = 4095 - ldrL;
    ldrR = 4095 - ldrR;
#endif
    int err = AZ_SIGN * (ldrL - ldrR);
    if (abs(err) > LDR_DEADBAND) {
        float nextAz = g_azDeg + (err > 0 ? TRACK_STEP_DEG : -TRACK_STEP_DEG);
        moveServoAz(nextAz);
        Serial.printf("[TRACK] L=%d R=%d err=%d -> az=%.0f deg\n", ldrL, ldrR, err, g_azDeg);
    }
#endif
}

// ═════════════════════════════════════════════════════════════
//  OLED Update (0x3C)
// ═════════════════════════════════════════════════════════════
void updateOled() {
#if ENABLE_OLED
    if (!g_oledOk) return;
    int tier = sleepTierForSoc(g_battSoc);
    g_oled.clearDisplay();
    g_oled.setCursor(0, 0);
    g_oled.printf("SEHIN T%d %s\n", tier, tierName(tier));
    g_oled.printf("BAT:%.2fV %.0f%% %.1fC\n", g_battV, g_battSoc, g_battTempC);
    g_oled.printf("SOL:%4.0fmW WND:%3.0fmW\n", g_solarMw, g_windMw);
    g_oled.printf("AMB:%.1fC  RH:%.0f%%\n", g_ambTempC, g_ambHum);
    g_oled.printf("LUX:%5.0f  AZ:%3.0f\n", g_lux, g_azDeg);
    g_oled.printf("RAIN:%-3s  WIFI:%s\n",
                  g_raining ? "WET" : "DRY",
                  WiFi.status() == WL_CONNECTED ? "OK" : "--");
    g_oled.display();
#endif
}

// ═════════════════════════════════════════════════════════════
//  Wi-Fi & Firebase RTDB
// ═════════════════════════════════════════════════════════════
void ensureWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.printf("[WIFI] Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) {
        delay(250);
        Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED)
        Serial.printf(" OK (%s)\n", WiFi.localIP().toString().c_str());
    else
        Serial.println(" TIMEOUT");
}

bool fbGet(const char* path, String& out) {
    if (WiFi.status() != WL_CONNECTED) return false;
    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "https://%s/sehin/%s%s", FB_HOST, NODE_ID, path);
    http.setTimeout(6000);
    if (!http.begin(url)) return false;
    int code = http.GET();
    if (code == 200) {
        out = http.getString();
        http.end();
        return true;
    }
    http.end();
    return false;
}

bool fbPut(const char* path, const char* body) {
    if (WiFi.status() != WL_CONNECTED) return false;
    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "https://%s/sehin/%s%s", FB_HOST, NODE_ID, path);
    http.setTimeout(6000);
    if (!http.begin(url)) return false;
    http.addHeader("Content-Type", "application/json");
    int code = http.PUT(body);
    http.end();
    Serial.printf("[FB] PUT %s -> %d\n", path, code);
    return (code >= 200 && code < 300);
}

void pollRemoteConfigAndCommands() {
    String body;
    // 1. Push interval config
    if (fbGet("/config.json", body)) {
        JsonDocument doc;
        if (deserializeJson(doc, body) == DeserializationError::Ok) {
            int s = doc["push_interval_s"] | (int)g_pushEveryS;
            g_pushEveryS = (uint32_t)constrain(s, PUSH_MIN_S, PUSH_MAX_S);
        }
    }
    // 2. Energy reset flag
    if (fbGet("/reset_energy.json", body)) {
        body.trim();
        if (body == "true") {
            g_solarMwh = 0.0f;
            g_windMwh  = 0.0f;
            g_seq      = 0;
            fbPut("/reset_energy.json", "null");
            Serial.println("[FB] Energy accumulators cleared");
        }
    }
    // 3. Dashboard commands (PARK / FORCE_TRACK / REBOOT)
    if (fbGet("/commands.json", body)) {
        JsonDocument doc;
        if (deserializeJson(doc, body) == DeserializationError::Ok) {
            uint32_t cid = doc["cmd_id"] | 0UL;
            const char* action = doc["action"] | "";
            if (cid > 0 && cid != g_lastCmdId) {
                g_lastCmdId = cid;
                Serial.printf("[CMD] Executing %s (id=%lu)\n", action, (unsigned long)cid);
                if (strcmp(action, "PARK") == 0) {
                    moveServoAz(PARK_AZ_DEG);
                } else if (strcmp(action, "FORCE_TRACK") == 0) {
                    updateSolarTracker(true);
                } else if (strcmp(action, "REBOOT") == 0) {
                    ESP.restart();
                }
            }
        }
    }
}

void pushTelemetry(uint32_t uptimeS) {
    ensureWifi();
    if (WiFi.status() != WL_CONNECTED) return;

    int tier = sleepTierForSoc(g_battSoc);
    const char* bState = (g_battMa > 5.0f) ? "charging" : (g_battMa < -5.0f ? "discharging" : "idle");
    float totalMw = g_solarMw + g_windMw;
    float sShare  = (totalMw > 0.1f) ? (100.0f * g_solarMw / totalMw) : 0.0f;
    float wShare  = (totalMw > 0.1f) ? (100.0f - sShare) : 0.0f;
    float loadMw  = max(0.0f, 0.85f * g_solarMw + g_windMw - fabsf(g_battMa * g_battV));

    JsonDocument doc;
    doc["v"]           = 2;
    doc["node_id"]     = NODE_ID;
    doc["fw"]          = FW_VERSION;
    doc["wake"]        = "USB_CONT";
    doc["boot_count"]  = 1;
    doc["seq"]         = g_seq;
    doc["uptime_s"]    = uptimeS;
    doc["next_wake_s"] = g_pushEveryS;

    JsonObject solar = doc["solar"].to<JsonObject>();
    solar["v"]  = roundf(g_solarV  * 100.0f) / 100.0f;
    solar["ma"] = roundf(g_solarMa * 10.0f)  / 10.0f;
    solar["mw"] = roundf(g_solarMw * 10.0f)  / 10.0f;

    JsonObject wind = doc["wind"].to<JsonObject>();
    wind["v"]     = roundf(g_windV    * 100.0f)  / 100.0f;
    wind["ma"]    = roundf(g_windMa   * 10.0f)   / 10.0f;
    wind["mw"]    = roundf(g_windMw   * 10.0f)   / 10.0f;
    wind["raw_v"] = roundf(g_windRawV * 1000.0f) / 1000.0f;

    doc["solar_share_pct"] = roundf(sShare * 10.0f) / 10.0f;
    doc["wind_share_pct"]  = roundf(wShare * 10.0f) / 10.0f;
    doc["solar_mwh"]       = roundf(g_solarMwh * 10000.0f) / 10000.0f;
    doc["wind_mwh"]        = roundf(g_windMwh  * 10000.0f) / 10000.0f;
    doc["load_mw"]         = roundf(loadMw * 10.0f) / 10.0f;

    JsonObject batt = doc["battery"].to<JsonObject>();
    batt["v"]          = roundf(g_battV * 1000.0f) / 1000.0f;
    batt["ma"]         = roundf(g_battMa * 10.0f)  / 10.0f;
    batt["state"]      = bState;
    batt["soc_pct"]    = roundf(g_battSoc * 10.0f) / 10.0f;
    batt["soc_src"]    = "OCV";
    batt["temp_c"]     = roundf(g_battTempC * 10.0f) / 10.0f;
    batt["sleep_tier"] = tier;
    batt["mode"]       = tierName(tier);

    JsonObject harv = doc["harvesting"].to<JsonObject>();
    harv["azimuth_deg"]   = roundf(g_azDeg);
    harv["elevation_deg"] = 45;
    harv["vawt_rpm"]      = g_vawtRpm;

    JsonObject env = doc["environment"].to<JsonObject>();
    env["lux"]          = roundf(g_lux * 10.0f) / 10.0f;
    env["raining"]      = g_raining;
    env["temp_c"]       = roundf(g_ambTempC * 10.0f) / 10.0f;
    env["humidity_pct"] = roundf(g_ambHum * 10.0f)   / 10.0f;

    JsonArray faults = doc["faults"].to<JsonArray>();
    if (g_battTempC > BATT_TEMP_MAX_C && g_battTempC < 84.0f) faults.add("OVER_TEMP");
    if (g_battSoc < 15.0f) faults.add("LOW_SOC");

    char jsonBuf[1024];
    serializeJson(doc, jsonBuf, sizeof(jsonBuf));

    fbPut("/live.json", jsonBuf);
    char logPath[64];
    snprintf(logPath, sizeof(logPath), "/log/%lu.json", (unsigned long)millis());
    fbPut(logPath, jsonBuf);
}

// ═════════════════════════════════════════════════════════════
//  setup()
// ═════════════════════════════════════════════════════════════
void setup() {
    Serial.begin(115200);
    delay(400);
    Serial.println("\n=== SEHIN Arduino IDE Edition (Stages 1-3, USB Power) ===");

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(100000);

    // 1. INA3221 (0x40)
    if (inaReadReg(0xFE) == 0x5449) {
        inaWriteReg(0x00, 0x8000);
        delay(5);
        inaWriteReg(0x00, 0x7127);
        g_inaOk = true;
        Serial.println("[INA3221] Ready (0x40)");
    } else {
        Serial.println("[INA3221] Not found");
    }

    // 2. OLED (0x3C)
#if ENABLE_OLED
    if (g_oled.begin(SSD1306_SWITCHCAPVCC, I2C_ADDR_OLED)) {
        g_oledOk = true;
        g_oled.setTextSize(1);
        g_oled.setTextColor(SSD1306_WHITE);
        g_oled.clearDisplay();
        g_oled.setCursor(0, 0);
        g_oled.println("SEHIN Booting...");
        g_oled.display();
        Serial.println("[OLED] Ready (0x3C)");
    } else {
        Serial.println("[OLED] Not found");
    }
#endif

    // 3. BH1750 (0x23)
#if ENABLE_BH1750
    if (g_bh1750.begin(BH1750::CONTINUOUS_HIGH_RES_MODE)) {
        g_bhOk = true;
        Serial.println("[BH1750] Ready (0x23)");
    } else {
        Serial.println("[BH1750] Not found");
    }
#endif

    // 4. DS18B20 (GPIO 4)
#if ENABLE_DS18B20
    g_ds18b20.begin();
    g_dsOk = (g_ds18b20.getDeviceCount() > 0);
    Serial.printf("[DS18B20] %s\n", g_dsOk ? "Ready (GPIO 4)" : "Not found");
#endif

    // 5. DHT22 (GPIO 16)
#if ENABLE_DHT22
    g_dht.begin();
    Serial.println("[DHT22] Ready (GPIO 16)");
#endif

    // 6. Rain DO (GPIO 17)
#if ENABLE_RAIN
    pinMode(PIN_RAIN_DO, INPUT);
    Serial.println("[RAIN] Ready (GPIO 17)");
#endif

    // 7. ADC attenuation (Wind GPIO 39 + LDRs GPIO 32/33)
    analogSetAttenuation(ADC_11db);
    analogSetPinAttenuation(PIN_WIND_RAW, ADC_11db);

    // 8. Optional Hall RPM (GPIO 27)
#if ENABLE_HALL_RPM
    pinMode(PIN_HALL_DO, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_HALL_DO), onHallPulse, FALLING);
    Serial.println("[HALL] Ready (GPIO 27)");
#endif

    // 9. Center servo safely on boot
#if ENABLE_TRACKER
    moveServoAz(90.0f);
#endif

    ensureWifi();
    g_lastMs = millis();
}

// ═════════════════════════════════════════════════════════════
//  loop() — 1 s local read/OLED/tracker, Firebase every g_pushEveryS
// ═════════════════════════════════════════════════════════════
void loop() {
    unsigned long t0 = millis();

    // 1. Power & Wind ADC
    if (g_inaOk) {
        g_solarV  = inaBusV(1);
        g_solarMa = max(0.0f, inaCurrentMa(1));
        g_solarMw = g_solarV * g_solarMa;

        g_windV   = inaBusV(2);
        g_windMa  = max(0.0f, inaCurrentMa(2));
        g_windMw  = g_windV * g_windMa;

        g_battV   = inaBusV(3);
        g_battMa  = BATT_CURRENT_SIGN * inaCurrentMa(3);
        g_battSoc = estimateSocPct(g_battV);
    }
    g_windRawV = readWindRawV();

    // Accumulate energy (mWh)
    unsigned long now = millis();
    float dtH = (now - g_lastMs) / 3600000.0f;
    g_lastMs = now;
    if (g_solarMw > 0.0f) g_solarMwh += g_solarMw * dtH;
    if (g_windMw  > 0.0f) g_windMwh  += g_windMw  * dtH;

    // 2. BH1750 Lux
#if ENABLE_BH1750
    if (g_bhOk) g_lux = g_bh1750.readLightLevel();
#endif

    // 3. Rain DO (debounced)
#if ENABLE_RAIN
    bool wet = (digitalRead(PIN_RAIN_DO) == LOW);
    if (wet) {
        g_raining = true;
        g_dryCount = 0;
    } else if (g_raining) {
        if (++g_dryCount >= RAIN_CLEAR_CYCLES) {
            g_raining = false;
            g_dryCount = 0;
        }
    }
#endif

    // 4. DS18B20 + DHT22 (read every 2 s to respect DHT22 min sampling period)
    if (g_cycleCnt % 2 == 0) {
#if ENABLE_DS18B20
        if (g_dsOk) {
            g_ds18b20.requestTemperatures();
            float t = g_ds18b20.getTempCByIndex(0);
            if (t > -50.0f && t < 84.0f) g_battTempC = t;
        }
#endif
#if ENABLE_DHT22
        float at = g_dht.readTemperature();
        float ah = g_dht.readHumidity();
        if (!isnan(at)) g_ambTempC = at;
        if (!isnan(ah)) g_ambHum   = ah;
#endif
    }

    // 5. Optional Hall RPM
#if ENABLE_HALL_RPM
    noInterrupts();
    uint32_t pulses = s_hallPulses;
    s_hallPulses = 0;
    interrupts();
    g_vawtRpm = pulses * 60UL;
#endif

    // 6. 1-Axis Solar Tracker
    updateSolarTracker(false);

    // 7. OLED & Serial Monitor
    updateOled();
    Serial.printf("SOL %.2fV %.1fmA %.1fmW | WND %.2fV %.1fmW (raw %.2fV) | BAT %.3fV %.1fmA %.0f%% %.1fC | AMB %.1fC %.0f%% | LUX %.0f | RAIN %d | AZ %.0f\n",
                  g_solarV, g_solarMa, g_solarMw,
                  g_windV, g_windMw, g_windRawV,
                  g_battV, g_battMa, g_battSoc, g_battTempC,
                  g_ambTempC, g_ambHum, g_lux, (int)g_raining, g_azDeg);

    // 8. Firebase push every g_pushEveryS seconds
    g_cycleCnt++;
    if (g_cycleCnt >= g_pushEveryS) {
        g_cycleCnt = 0;
        pollRemoteConfigAndCommands();
        pushTelemetry(now / 1000UL);
        g_seq++;
    }

    uint32_t elapsed = millis() - t0;
    if (elapsed < 1000) delay(1000 - elapsed);
}
