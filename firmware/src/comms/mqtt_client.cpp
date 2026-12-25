// ============================================================
//  SEHIN — mqtt_client.cpp
//  256dpi/MQTT library (QoS 1 publish support).
// ============================================================

#include "mqtt_client.h"
#include "../../include/config.h"
#if ENABLE_MQTT
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include "../../include/config.h"
#include "../../include/pins.h"
#include "../../include/root_ca.h"
#include "../../include/secrets.h"   // gitignored — copy from secrets.example.h

// ── MQTT topics ─────────────────────────────────────────────
#define TOPIC_TELEMETRY  "sehin/node01/telemetry"
#define TOPIC_ALERTS     "sehin/node01/alerts"
#define TOPIC_STATUS     "sehin/node01/status"
#define TOPIC_CMD        "sehin/node01/cmd"
#define TOPIC_CMD_ACK    "sehin/node01/cmd_ack"

// ── Singleton transport objects ──────────────────────────────
static WiFiClientSecure g_tls;
static MQTTClient       g_mqtt_lib(MQTT_BUFFER_BYTES);

// ── RTC-cached Wi-Fi fast-reconnect parameters ───────────────
RTC_DATA_ATTR static uint8_t  s_bssid[6];
RTC_DATA_ATTR static int32_t  s_channel;
RTC_DATA_ATTR static uint8_t  s_has_fast = 0;
RTC_DATA_ATTR static uint8_t  s_ip[4], s_gw[4], s_sn[4];

// ── Command dispatch (called from MQTT callback) ──────────────
static uint32_t  s_cmd_id      = 0;
static bool      s_cmd_pending = false;
static char      s_cmd[32]     = {};
static int32_t   s_cmd_val     = 0;

static void onMessageReceived(String& topic, String& payload) {
    if (topic != TOPIC_CMD) return;
    if (payload.length() == 0) return;   // cleared retained message

    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, payload) != DeserializationError::Ok) return;

    s_cmd_id      = doc["id"]  | 0UL;
    strlcpy(s_cmd, doc["cmd"] | "", sizeof(s_cmd));
    s_cmd_val     = doc["val"] | 0;
    s_cmd_pending = true;
}

// ── Wi-Fi connect ─────────────────────────────────────────────
bool SehinMqttClient::connectWifi() {
    uint32_t t0 = millis();

    // Try static IP if configured
    IPAddress ip, gw, sn, dns1, dns2;
    if (ip.fromString(STATIC_IP) && ip != IPAddress(0,0,0,0)) {
        gw.fromString(STATIC_GW);
        sn.fromString(STATIC_SN);
        dns1.fromString(STATIC_DNS1);
        dns2.fromString(STATIC_DNS2);
        WiFi.config(ip, gw, sn, dns1, dns2);
    }

    if (s_has_fast) {
        // Fast reconnect: use cached BSSID + channel
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD,
                   s_channel,
                   s_bssid,
                   true /* connect */);
    } else {
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }

    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - t0 > WIFI_TIMEOUT_MS) {
            Serial.println("[WIFI] Timeout");
            WiFi.disconnect(true);
            return false;
        }
        delay(50);
    }

    // Cache for fast reconnect next wake
    memcpy(s_bssid, WiFi.BSSID(), 6);
    s_channel = WiFi.channel();
    s_has_fast = 1;

    Serial.printf("[WIFI] Connected in %lu ms  RSSI=%d\n",
                  millis() - t0, WiFi.RSSI());
    return true;
}

// ── MQTT connect ─────────────────────────────────────────────
bool SehinMqttClient::connectMqtt() {
    g_tls.setCACert(HIVEMQ_ROOT_CA);
    g_mqtt_lib.begin(MQTT_HOST, MQTT_PORT, g_tls);
    g_mqtt_lib.onMessage(onMessageReceived);

    // Last Will and Testament: "offline" retained on unexpected drop
    // (clean disconnect publishes "sleeping" first → LWT never fires)
    g_mqtt_lib.setWill(TOPIC_STATUS, "offline", true, 1);

    uint32_t t0 = millis();
    while (!g_mqtt_lib.connect(MQTT_CLIENT, MQTT_USER, MQTT_PASS)) {
        if (millis() - t0 > WIFI_TIMEOUT_MS) {
            Serial.println("[MQTT] Connect timeout");
            return false;
        }
        delay(100);
    }

    // Publish "online" with retain
    g_mqtt_lib.publish(TOPIC_STATUS, "online", true, 1);

    // Subscribe to commands
    g_mqtt_lib.subscribe(TOPIC_CMD, 1);

    Serial.println("[MQTT] Connected");
    return true;
}

// ── JSON builder ─────────────────────────────────────────────
size_t SehinMqttClient::buildJson(const TelemetryPacket& p,
                                   char* buf, size_t len) {
    DynamicJsonDocument doc(1024);

    doc["v"]          = p.schema_version;
    doc["node_id"]    = p.node_id;
    doc["fw"]         = p.fw_version;
    doc["wake"]       = p.wake_reason;
    doc["boot_count"] = p.boot_count;
    doc["active_ms"]  = p.active_ms;
    doc["next_wake_s"]= p.next_wake_s;

    JsonObject power = doc.createNestedObject("power");
    power["solar_v"]         = serialized(String(p.power.solar.voltage_v,  2));
    power["solar_ma"]        = serialized(String(p.power.solar.current_ma, 1));
    power["solar_mw"]        = serialized(String(p.power.solar.power_mw,   1));
    power["wind_v"]          = serialized(String(p.power.wind.voltage_v,   2));
    power["wind_ma"]         = serialized(String(p.power.wind.current_ma,  1));
    power["wind_mw"]         = serialized(String(p.power.wind.power_mw,    1));
    power["solar_share_pct"] = serialized(String(p.power.solar_share_pct,  1));
    power["wind_share_pct"]  = serialized(String(p.power.wind_share_pct,   1));
    power["load_mw"]         = serialized(String(p.power.load_mw,          1));

    JsonObject batt = doc.createNestedObject("battery");
    batt["voltage_v"]   = serialized(String(p.battery.voltage_v,    3));
    batt["current_ma"]  = serialized(String(p.battery.current_ma,   1));
    batt["soc_pct"]     = serialized(String(p.battery.soc_pct,      1));
    batt["soc_src"]     = socSrcName(p.battery.soc_src);
    batt["temp_c"]      = serialized(String(p.battery.temp_c,       1));
    batt["autonomy_hrs"]= serialized(String(p.battery.autonomy_hrs, 1));
    batt["sleep_tier"]  = static_cast<int>(p.battery.tier);
    batt["mode"]        = tierModeName(p.battery.tier);

    JsonObject harv = doc.createNestedObject("harvesting");
    harv["azimuth_deg"]   = serialized(String(p.harvesting.azimuth_deg,   0));
    harv["elevation_deg"] = serialized(String(p.harvesting.elevation_deg, 0));
    harv["vawt_rpm"]      = p.harvesting.vawt_rpm;

    JsonObject env = doc.createNestedObject("environment");
    env["lux"]    = serialized(String(p.environment.lux, 1));
    env["raining"]= p.environment.raining;
    #if ENABLE_BME280
    env["temp_c"]        = serialized(String(p.environment.temp_c,       1));
    env["humidity_pct"]  = serialized(String(p.environment.humidity_pct, 1));
    env["pressure_hpa"]  = serialized(String(p.environment.pressure_hpa, 1));
    #endif

    JsonArray faults = doc.createNestedArray("faults");
    if (p.faults.over_temp)     faults.add("OVER_TEMP");
    if (p.faults.sensor_fault)  faults.add("SENSOR_FAULT");
    if (p.faults.brownout)      faults.add("BROWNOUT");
    if (p.faults.cold_charge)   faults.add("COLD_CHARGE");
    if (p.faults.wifi_degraded) faults.add("WIFI_DEGRADED");
    if (p.faults.low_soc)       faults.add("LOW_SOC");

    return serializeJson(doc, buf, len);
}

// ── Publish telemetry (QoS 0) ────────────────────────────────
void SehinMqttClient::publishTelemetry(const TelemetryPacket& pkt) {
    char buf[MQTT_BUFFER_BYTES];
    size_t len = buildJson(pkt, buf, sizeof(buf));
    g_mqtt_lib.publish(TOPIC_TELEMETRY, buf, len, false, 0);
    Serial.printf("[MQTT] Telemetry published (%d bytes)\n", (int)len);
}

// ── Publish alerts (QoS 1, with cooldown) ────────────────────
void SehinMqttClient::publishAlerts(const TelemetryPacket& pkt,
                                     uint32_t* last_alert_ts,
                                     uint32_t now_s) {
    struct AlertDef { bool flag; const char* name; uint8_t idx; };
    AlertDef alerts[] = {
        { pkt.faults.over_temp,     "OVER_TEMP",     0 },
        { pkt.faults.sensor_fault,  "SENSOR_FAULT",  1 },
        { pkt.faults.brownout,      "BROWNOUT",      2 },
        { pkt.faults.cold_charge,   "COLD_CHARGE",   3 },
        { pkt.faults.wifi_degraded, "WIFI_DEGRADED", 4 },
        { pkt.faults.low_soc,       "LOW_SOC",       5 },
    };

    // Rain alert (from raining flag, index 6)
    bool rain_alert = pkt.environment.raining;
    if (rain_alert && (now_s - last_alert_ts[6]) >= ALERT_COOLDOWN_S) {
        StaticJsonDocument<128> doc;
        doc["alert"]    = "RAIN";
        doc["node_id"]  = pkt.node_id;
        doc["ts"]       = now_s;
        char buf[128];
        serializeJson(doc, buf, sizeof(buf));
        g_mqtt_lib.publish(TOPIC_ALERTS, buf, strlen(buf), false, 1);
        last_alert_ts[6] = now_s;
    }

    for (auto& a : alerts) {
        if (!a.flag) continue;
        if ((now_s - last_alert_ts[a.idx]) < ALERT_COOLDOWN_S) continue;

        StaticJsonDocument<128> doc;
        doc["alert"]   = a.name;
        doc["node_id"] = pkt.node_id;
        doc["ts"]      = now_s;
        char buf[128];
        serializeJson(doc, buf, sizeof(buf));
        g_mqtt_lib.publish(TOPIC_ALERTS, buf, strlen(buf), false, 1);
        last_alert_ts[a.idx] = now_s;
        Serial.printf("[MQTT] Alert: %s\n", a.name);
    }
}

// ── Poll commands (500 ms window) ────────────────────────────
void SehinMqttClient::pollCommands(uint32_t& last_cmd_id,
                                    uint8_t& demo_override) {
    uint32_t deadline = millis() + 500;
    s_cmd_pending = false;

    while (millis() < deadline) {
        g_mqtt_lib.loop();
        delay(10);
    }

    if (!s_cmd_pending) return;
    if (s_cmd_id <= last_cmd_id) return;   // already executed

    Serial.printf("[CMD] id=%d  cmd=%s  val=%d\n",
                  s_cmd_id, s_cmd, (int)s_cmd_val);

    // Whitelist
    if (strcmp(s_cmd, "set_demo") == 0) {
        demo_override = (s_cmd_val != 0) ? 1 : 0;
    } else if (strcmp(s_cmd, "reboot") == 0) {
        ESP.restart();
    } else if (strcmp(s_cmd, "park") == 0) {
        // tracker.park() will run next wake — set flag via RTC if needed
    } else if (strcmp(s_cmd, "force_track") == 0) {
        // Execute next wake
    } else {
        Serial.printf("[CMD] Unknown command: %s — ignored\n", s_cmd);
        return;
    }

    last_cmd_id = s_cmd_id;

    // Acknowledge
    StaticJsonDocument<64> ack;
    ack["id"] = s_cmd_id;
    char abuf[64];
    serializeJson(ack, abuf, sizeof(abuf));
    g_mqtt_lib.publish(TOPIC_CMD_ACK, abuf, strlen(abuf), false, 1);

    // Clear the retained command (publish empty retained payload)
    g_mqtt_lib.publish(TOPIC_CMD, "", 0, true, 1);
}

// ── Disconnect ───────────────────────────────────────────────
void SehinMqttClient::disconnect() {
    // Publish "sleeping" before clean disconnect (LWT won't fire)
    g_mqtt_lib.publish(TOPIC_STATUS, "sleeping", true, 1);
    delay(50);
    g_mqtt_lib.disconnect();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
}

// ── Full cycle ───────────────────────────────────────────────
bool SehinMqttClient::publishCycle(TelemetryPacket& pkt,
                                    uint32_t& last_cmd_id,
                                    uint32_t* last_alert_ts,
                                    uint8_t& demo_override) {
    if (!connectWifi())  return false;
    if (!connectMqtt())  { disconnect(); return false; }

    uint32_t now_s = pkt.uptime_s;

    publishTelemetry(pkt);
    publishAlerts(pkt, last_alert_ts, now_s);
    pollCommands(last_cmd_id, demo_override);
    disconnect();
    return true;
}
#endif
