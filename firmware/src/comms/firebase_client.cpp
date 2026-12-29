// ============================================================
//  SEHIN — firebase_client.cpp
//  HTTPS REST transport for Firebase Realtime Database.
// ============================================================

#include "firebase_client.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <math.h>
#include "../../include/config.h"
#include "../../include/secrets.h"
#include "../../include/bench.h"
#include "../power/power_monitor.h"

extern PowerMonitor g_power;

#ifndef NODE_ID
#define NODE_ID "node01"
#endif

#ifndef FIREBASE_HOST
#define FIREBASE_HOST "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#endif

#ifndef FIREBASE_AUTH
#define FIREBASE_AUTH ""
#endif

// ── RTC-cached Wi-Fi fast-reconnect parameters ───────────────
RTC_DATA_ATTR static uint8_t s_fb_bssid[6];
RTC_DATA_ATTR static int32_t s_fb_channel = 0;
RTC_DATA_ATTR static uint8_t s_fb_has_fast = 0;

static float roundTo(float val, float scale) {
    return roundf(val * scale) / scale;
}

static const char* batteryStateName(float batt_ma) {
    if (batt_ma > 5.0f)  return "charging";
    if (batt_ma < -5.0f) return "discharging";
    return "idle";
}

// ── URL builder ──────────────────────────────────────────────
void FirebaseClient::makeUrl(char* out, size_t out_len, const char* path) const {
    if (strlen(FIREBASE_AUTH) > 0) {
        snprintf(out, out_len, "https://%s/sehin/%s%s?auth=%s",
                 FIREBASE_HOST, NODE_ID, path, FIREBASE_AUTH);
    } else {
        snprintf(out, out_len, "https://%s/sehin/%s%s",
                 FIREBASE_HOST, NODE_ID, path);
    }
}

// ── Wi-Fi connect (with RTC BSSID/channel fast-reconnect) ────
bool FirebaseClient::connectWifi(bool low_power_wifi) {
    if (WiFi.status() == WL_CONNECTED) {
        WiFi.setTxPower(low_power_wifi ? WIFI_POWER_11dBm : WIFI_POWER_15dBm);
        return true;
    }

    uint32_t t0 = millis();
    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(low_power_wifi ? WIFI_POWER_11dBm : WIFI_POWER_15dBm);

    IPAddress ip, gw, sn, dns1, dns2;
    if (ip.fromString(STATIC_IP) && ip != IPAddress(0, 0, 0, 0)) {
        gw.fromString(STATIC_GW);
        sn.fromString(STATIC_SN);
        dns1.fromString(STATIC_DNS1);
        dns2.fromString(STATIC_DNS2);
        WiFi.config(ip, gw, sn, dns1, dns2);
    }

    if (s_fb_has_fast && s_fb_channel > 0) {
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD, s_fb_channel, s_fb_bssid, true);
    } else {
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }

    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - t0 > WIFI_TIMEOUT_MS) {
            Serial.println("[WIFI] Timeout");
            s_fb_has_fast = 0;  // invalidate stale BSSID/channel on failure
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
            return false;
        }
        delay(50);
    }

    if (WiFi.BSSID() != nullptr) {
        memcpy(s_fb_bssid, WiFi.BSSID(), 6);
        s_fb_channel  = WiFi.channel();
        s_fb_has_fast = 1;
    }

    Serial.printf("[WIFI] Connected in %lu ms  RSSI=%d\n",
                  (unsigned long)(millis() - t0), WiFi.RSSI());
    return true;
}

void FirebaseClient::disconnectWifi() {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
}

void FirebaseClient::syncNtpIfNeeded() {
    time_t now = time(nullptr);
    if (now >= 1700000000L) return;  // already synced (survives deep sleep in RTC)

    configTime(NTP_GMT_OFFSET_S, 0, NTP_SERVER_1, NTP_SERVER_2);
    uint32_t t0 = millis();
    while (time(nullptr) < 1700000000L && (millis() - t0) < 1500UL) {
        delay(50);
    }
    now = time(nullptr);
    if (now >= 1700000000L) {
        Serial.printf("[NTP] Synced epoch=%ld\n", (long)now);
    }
}

// ── HTTP helpers ─────────────────────────────────────────────
bool FirebaseClient::putJson(const char* path, const char* payload) {
    HTTPClient http;
    char url[320];
    makeUrl(url, sizeof(url), path);
    http.setTimeout(FIREBASE_HTTP_TIMEOUT_MS);
    if (!http.begin(url)) return false;
    http.addHeader("Content-Type", "application/json");
    int code = http.PUT(const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(payload)), strlen(payload));
    http.end();
    Serial.printf("[FB] PUT %s -> %d\n", path, code);
    return (code >= 200 && code < 300);
}

bool FirebaseClient::postJson(const char* path, const char* payload) {
    HTTPClient http;
    char url[320];
    makeUrl(url, sizeof(url), path);
    http.setTimeout(FIREBASE_HTTP_TIMEOUT_MS);
    if (!http.begin(url)) return false;
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(payload)), strlen(payload));
    http.end();
    Serial.printf("[FB] POST %s -> %d\n", path, code);
    return (code >= 200 && code < 300);
}

bool FirebaseClient::getString(const char* path, String& out) {
    HTTPClient http;
    char url[320];
    makeUrl(url, sizeof(url), path);
    http.setTimeout(FIREBASE_HTTP_TIMEOUT_MS);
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

// ── Unified JSON builder (Stage 1 + Stage 2 compatible) ──────
size_t FirebaseClient::buildJson(const TelemetryPacket& p,
                                 char* buf, size_t buf_len) {
    JsonDocument doc;

    doc["v"]           = p.schema_version;
    doc["node_id"]     = p.node_id;
    doc["fw"]          = p.fw_version;
    doc["wake"]        = p.wake_reason;
    doc["boot_count"]  = p.boot_count;
    doc["seq"]         = p.boot_count;
    doc["uptime_s"]           = p.uptime_s;
    doc["active_ms"]          = p.active_ms;
    doc["next_wake_s"]        = p.next_wake_s;
    doc["power_source"]       = p.usb_powered ? "USB" : "BATTERY";
    doc["soc_policy_enforced"] = p.soc_policy_on;
    doc["wifi_stride"]        = p.wifi_stride;
    doc["ts"]          = static_cast<uint64_t>(p.timestamp_s);
    JsonObject srvTs   = doc["server_ts"].to<JsonObject>();
    srvTs[".sv"]       = "timestamp";

    // Stage 1 compatible power groups + shares + energy
    JsonObject solar = doc["solar"].to<JsonObject>();
    solar["v"]  = roundTo(p.power.solar.voltage_v, 100.0f);
    solar["ma"] = roundTo(p.power.solar.current_ma, 10.0f);
    solar["mw"] = roundTo(p.power.solar.power_mw, 10.0f);

    JsonObject wind = doc["wind"].to<JsonObject>();
    wind["v"]     = roundTo(p.power.wind.voltage_v, 100.0f);
    wind["ma"]    = roundTo(p.power.wind.current_ma, 10.0f);
    wind["mw"]    = roundTo(p.power.wind.power_mw, 10.0f);
    wind["raw_v"] = roundTo(p.power.wind_raw_v, 1000.0f);

    doc["solar_share_pct"] = roundTo(p.power.solar_share_pct, 10.0f);
    doc["wind_share_pct"]  = roundTo(p.power.wind_share_pct, 10.0f);
    doc["solar_mwh"]       = roundTo(p.power.solar_mwh, 10000.0f);
    doc["wind_mwh"]        = roundTo(p.power.wind_mwh, 10000.0f);
    doc["load_mw"]         = roundTo(p.power.load_mw, 10.0f);

    // Battery (Stage 1 v/ma/state + Stage 2 SOC/tier/temp/autonomy)
    JsonObject batt = doc["battery"].to<JsonObject>();
    batt["v"]            = roundTo(p.battery.voltage_v, 1000.0f);
    batt["v_min"]        = roundTo(p.battery.voltage_min_v > 0.0f ? p.battery.voltage_min_v : p.battery.voltage_v, 1000.0f);
    batt["sag_v"]        = roundTo(p.battery.voltage_min_v > 0.0f ? fmaxf(0.0f, p.battery.voltage_v - p.battery.voltage_min_v) : 0.0f, 1000.0f);
    batt["ma"]           = roundTo(p.battery.current_ma, 10.0f);
    batt["peak_dis_ma"]  = roundTo(p.battery.peak_dis_ma, 10.0f);
    batt["state"]        = batteryStateName(p.battery.current_ma);
    batt["soc_pct"]      = roundTo(p.battery.soc_pct, 10.0f);
    batt["coulomb_mah"]  = roundTo(p.battery.coulomb_mah, 10.0f);
    batt["soc_src"]      = socSrcName(p.battery.soc_src);
    batt["temp_c"]       = roundTo(p.battery.temp_c, 10.0f);
    batt["autonomy_hrs"] = roundTo(p.battery.autonomy_hrs, 10.0f);
    batt["sleep_tier"]   = static_cast<int>(p.battery.tier);
    batt["mode"]         = tierModeName(p.battery.tier);

    // Harvesting (Stage 2)
    JsonObject harv = doc["harvesting"].to<JsonObject>();
    harv["azimuth_deg"]   = roundf(p.harvesting.azimuth_deg);
    harv["elevation_deg"] = roundf(p.harvesting.elevation_deg);
    harv["vawt_rpm"]      = p.harvesting.vawt_rpm;

    // Environment (Stage 2)
    JsonObject env = doc["environment"].to<JsonObject>();
    env["lux"]     = roundTo(p.environment.lux, 10.0f);
    env["raining"] = p.environment.raining;
    #if ENABLE_BME280 || ENABLE_DHT22
    env["temp_c"]       = roundTo(p.environment.temp_c, 10.0f);
    env["humidity_pct"] = roundTo(p.environment.humidity_pct, 10.0f);
    #endif
    #if ENABLE_BME280
    env["pressure_hpa"] = roundTo(p.environment.pressure_hpa, 10.0f);
    #endif

    // Charging milestones (25 / 50 / 75 / 100%)
    JsonObject chg = doc["charging"].to<JsonObject>();
    chg["last_milestone_pct"] = p.charging.last_milestone_pct;
    chg["last_duration_s"]    = p.charging.last_duration_s;
    chg["dur_25_50_s"]        = p.charging.dur_25_50_s;
    chg["dur_50_75_s"]        = p.charging.dur_50_75_s;
    chg["dur_75_100_s"]       = p.charging.dur_75_100_s;

    // Active faults
    JsonArray faults = doc["faults"].to<JsonArray>();
    if (p.faults.over_temp)        faults.add("OVER_TEMP");
    if (p.faults.sensor_fault)     faults.add("SENSOR_FAULT");
    if (p.faults.brownout)         faults.add("BROWNOUT");
    if (p.faults.cold_charge)      faults.add("COLD_CHARGE");
    if (p.faults.wifi_degraded)    faults.add("WIFI_DEGRADED");
    if (p.faults.low_soc)          faults.add("LOW_SOC");
    if (p.faults.batt_removed)     faults.add("BATT_REMOVED");
    if (p.faults.extreme_humidity) faults.add("EXTREME_HUMIDITY");
    if (p.faults.tamper)           faults.add("TAMPER");
    if (p.faults.volt_sag)         faults.add("VOLT_SAG");

    return serializeJson(doc, buf, buf_len);
}

// ── Charging milestone event logger ──────────────────────────
void FirebaseClient::publishChargingMilestone(const TelemetryPacket& pkt) {
    if (pkt.charging.newly_reached_pct == 0) return;

    JsonDocument doc;
    doc["milestone_pct"] = pkt.charging.newly_reached_pct;
    doc["duration_s"]    = pkt.charging.last_duration_s;
    doc["batt_v"]        = roundTo(pkt.battery.voltage_v, 1000.0f);
    doc["batt_ma"]       = roundTo(pkt.battery.current_ma, 10.0f);
    doc["solar_mw"]      = roundTo(pkt.power.solar.power_mw, 10.0f);
    doc["uptime_s"]      = pkt.uptime_s;
    doc["ts"]            = static_cast<uint64_t>(pkt.timestamp_s);
    JsonObject srvTs     = doc["server_ts"].to<JsonObject>();
    srvTs[".sv"]         = "timestamp";

    char mbuf[256];
    serializeJson(doc, mbuf, sizeof(mbuf));
    postJson("/charging_milestones.json", mbuf);
}

// ── Alerts with monotonic uptime cooldown ────────────────────
void FirebaseClient::publishAlerts(const TelemetryPacket& pkt,
                                   uint32_t* last_alert_ts,
                                   uint32_t now_uptime_s) {
    struct AlertDef {
        bool flag;
        const char* name;
        uint8_t idx;
    };
    const AlertDef alerts[] = {
        { pkt.faults.over_temp,        "OVER_TEMP",        0 },
        { pkt.faults.sensor_fault,     "SENSOR_FAULT",     1 },
        { pkt.faults.brownout,         "BROWNOUT",         2 },
        { pkt.faults.cold_charge,      "COLD_CHARGE",      3 },
        { pkt.faults.wifi_degraded,    "WIFI_DEGRADED",    4 },
        { pkt.faults.low_soc,          "LOW_SOC",          5 },
        { pkt.environment.raining,     "RAIN",             6 },
        { pkt.faults.batt_removed,     "BATT_REMOVED",     7 },
        { pkt.faults.extreme_humidity, "EXTREME_HUMIDITY", 8 },
        { pkt.faults.tamper,           "TAMPER",           9 },
        { pkt.tier_changed,            "SLEEP_TIER",       10 },
        { pkt.faults.volt_sag,         "VOLT_SAG",         11 },
    };

    for (const auto& a : alerts) {
        if (!a.flag) continue;
        bool bypass_cooldown = (a.idx == 10);  // always report sleep tier transitions
        bool never_sent = (last_alert_ts[a.idx] == 0);
        bool cooled     = (now_uptime_s >= last_alert_ts[a.idx]) &&
                          ((now_uptime_s - last_alert_ts[a.idx]) >= ALERT_COOLDOWN_S);
        if (!bypass_cooldown && !never_sent && !cooled) continue;

        JsonDocument doc;
        doc["alert"]      = a.name;
        doc["node_id"]    = pkt.node_id;
        doc["uptime_s"]   = now_uptime_s;
        doc["boot_count"] = pkt.boot_count;
        doc["batt_v"]     = roundTo(pkt.battery.voltage_v, 1000.0f);
        doc["soc_pct"]    = roundTo(pkt.battery.soc_pct, 10.0f);
        doc["mode"]       = tierModeName(pkt.battery.tier);
        doc["ts"]         = static_cast<uint64_t>(pkt.timestamp_s);
        JsonObject srvTs  = doc["server_ts"].to<JsonObject>();
        srvTs[".sv"]      = "timestamp";

        char abuf[256];
        serializeJson(doc, abuf, sizeof(abuf));
        if (postJson("/alerts.json", abuf)) {
            last_alert_ts[a.idx] = (now_uptime_s > 0) ? now_uptime_s : 1;
        }
    }
}

// ── Reset energy flag ────────────────────────────────────────
void FirebaseClient::checkResetFlag(bool& reset_energy_out) {
    reset_energy_out = false;
    String body;
    if (!getString("/reset_energy.json", body)) return;
    body.trim();
    if (body == "true") {
        reset_energy_out = true;
        putJson("/reset_energy.json", "null");
    }
}

// ── Config & remote commands ─────────────────────────────────
void FirebaseClient::fetchConfigAndCommands(uint32_t& last_cmd_id,
                                            uint8_t& demo_override,
                                            uint16_t& demo_interval_s,
                                            uint8_t& force_soc_policy,
                                            RemoteCmd& pending_cmd_out) {
    pending_cmd_out = RemoteCmd::NONE;
    String body;
    if (!getString("/config.json", body)) return;
    body.trim();
    if (body == "null" || body.length() == 0) return;

    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) return;

    if (!doc["demo_override"].isNull()) {
        demo_override = doc["demo_override"].as<int>() ? 1 : 0;
    }
    if (!doc["force_soc_policy"].isNull()) {
        force_soc_policy = doc["force_soc_policy"].as<int>() ? 1 : 0;
    }
    if (!doc["push_interval_s"].isNull()) {
        int s = doc["push_interval_s"].as<int>();
        if (s >= 5 && s <= 120) {
            demo_interval_s = static_cast<uint16_t>(s);
        }
    }

    uint32_t cmd_id = doc["cmd_id"] | 0UL;
    const char* cmd = doc["cmd"] | "";
    if (cmd_id != 0 && cmd_id != last_cmd_id && strlen(cmd) > 0) {
        if (strcmp(cmd, "park") == 0) {
            pending_cmd_out = RemoteCmd::PARK;
        } else if (strcmp(cmd, "force_track") == 0) {
            pending_cmd_out = RemoteCmd::FORCE_TRACK;
        } else if (strcmp(cmd, "reboot") == 0) {
            pending_cmd_out = RemoteCmd::REBOOT;
        } else if (strcmp(cmd, "set_demo") == 0) {
            int val = doc["cmd_val"] | 0;
            demo_override = val ? 1 : 0;
        }
        last_cmd_id = cmd_id;

        // Acknowledge and clear command string while preserving config fields
        doc["cmd"]        = "";
        doc["last_ack_id"] = cmd_id;
        char cbuf[256];
        serializeJson(doc, cbuf, sizeof(cbuf));
        putJson("/config.json", cbuf);
    }
}

// ── Full cycle ───────────────────────────────────────────────
bool FirebaseClient::publishCycle(TelemetryPacket& pkt,
                                  uint32_t& last_cmd_id,
                                  uint32_t* last_alert_ts,
                                  uint8_t& demo_override,
                                  uint16_t& demo_interval_s,
                                  uint8_t& force_soc_policy,
                                  bool& reset_energy_out,
                                  RemoteCmd& pending_cmd_out,
                                  bool low_power_wifi) {
    reset_energy_out = false;
    pending_cmd_out  = RemoteCmd::NONE;

    if (!connectWifi(low_power_wifi)) return false;

    // Sample battery immediately under active Wi-Fi radio draw
    float v_wf = 0.0f, ma_wf = 0.0f;
    if (g_power.readBattQuick(v_wf, ma_wf) && v_wf > 0.5f) {
        if (pkt.battery.voltage_min_v <= 0.0f || v_wf < pkt.battery.voltage_min_v) {
            pkt.battery.voltage_min_v = v_wf;
        }
        if (ma_wf < 0.0f && (-ma_wf) > pkt.battery.peak_dis_ma) {
            pkt.battery.peak_dis_ma = -ma_wf;
        }
    }

    syncNtpIfNeeded();
    time_t now_epoch = time(nullptr);
    if (now_epoch >= 1700000000L) {
        pkt.timestamp_s = static_cast<uint64_t>(now_epoch);
    }

    char buf[1280];
    size_t len = buildJson(pkt, buf, sizeof(buf));
    Serial.printf("[FB] Payload (%u B)\n", (unsigned)len);

    bool ok = putJson("/live.json", buf);
    if (ok) {
        postJson("/log.json", buf);
        publishChargingMilestone(pkt);
        publishAlerts(pkt, last_alert_ts, pkt.uptime_s);
        checkResetFlag(reset_energy_out);
        fetchConfigAndCommands(last_cmd_id, demo_override,
                               demo_interval_s, force_soc_policy, pending_cmd_out);
    }

    if (g_power.readBattQuick(v_wf, ma_wf) && v_wf > 0.5f) {
        if (pkt.battery.voltage_min_v <= 0.0f || v_wf < pkt.battery.voltage_min_v) {
            pkt.battery.voltage_min_v = v_wf;
        }
        if (ma_wf < 0.0f && (-ma_wf) > pkt.battery.peak_dis_ma) {
            pkt.battery.peak_dis_ma = -ma_wf;
        }
    }

    #if !BENCH_CONTINUOUS
    disconnectWifi();               // normal build: Wi-Fi off to save power
    #endif                          // bench build: stay connected
    return ok;
}
