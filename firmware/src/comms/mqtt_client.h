#pragma once
// ============================================================
//  SEHIN — mqtt_client.h
//  Wi-Fi (fast reconnect) + TLS + MQTT publish + cmd handler.
//  Owner: Member 3 — Cloud, MQTT & UI
// ============================================================

#include "../../include/types.h"
#include <stdint.h>
#include <stddef.h>

class SehinMqttClient {
public:
    // Run one full comms cycle:
    // connect Wi-Fi → MQTT → publish → poll cmd 500 ms → disconnect.
    // Returns true on success.
    bool publishCycle(TelemetryPacket& pkt, uint32_t& last_cmd_id,
                      uint32_t* last_alert_ts, uint8_t& demo_override);

private:
    bool connectWifi();
    bool connectMqtt();
    void publishTelemetry(const TelemetryPacket& pkt);
    void publishAlerts(const TelemetryPacket& pkt, uint32_t* last_alert_ts,
                       uint32_t now_s);
    void pollCommands(uint32_t& last_cmd_id, uint8_t& demo_override);
    void disconnect();

    // JSON serialiser (fills a static buffer, returns size)
    size_t buildJson(const TelemetryPacket& pkt, char* buf, size_t buf_len);
};
