#pragma once
// ============================================================
//  SEHIN — firebase_client.h
//  Wi-Fi (fast reconnect) + Firebase RTDB HTTPS client.
//  Connects Stage 2 modular firmware to the same Firebase RTDB
//  backend as Stage 1 (sehin.vercel.app).
// ============================================================

#include "../../include/types.h"
#include <stdint.h>
#include <Arduino.h>
#include <stddef.h>

enum class RemoteCmd : uint8_t {
    NONE        = 0,
    PARK        = 1,
    FORCE_TRACK = 2,
    REBOOT      = 3,
};

class FirebaseClient {
public:
    // Run one full comms cycle:
    // connect Wi-Fi -> PUT live -> POST log -> POST alerts ->
    // check reset_energy & config/commands -> disconnect Wi-Fi.
    // Returns true if live telemetry PUT succeeded.
    bool publishCycle(TelemetryPacket& pkt,
                      uint32_t& last_cmd_id,
                      uint32_t* last_alert_ts,
                      uint8_t& demo_override,
                      uint16_t& demo_interval_s,
                      uint8_t& force_soc_policy,
                      bool& reset_energy_out,
                      RemoteCmd& pending_cmd_out,
                      bool low_power_wifi = false);

    void disconnectWifi();

    // JSON serialiser (public for diagnostics/testing)
    size_t buildJson(const TelemetryPacket& pkt, char* buf, size_t buf_len);

private:
    bool connectWifi(bool low_power_wifi = false);
    void syncNtpIfNeeded();

    void makeUrl(char* out, size_t out_len, const char* path) const;
    bool putJson(const char* path, const char* payload);
    bool postJson(const char* path, const char* payload);
    bool getString(const char* path, String& out);

    void publishAlerts(const TelemetryPacket& pkt,
                       uint32_t* last_alert_ts,
                       uint32_t now_uptime_s);
    void publishChargingMilestone(const TelemetryPacket& pkt);
    void checkResetFlag(bool& reset_energy_out);
    void fetchConfigAndCommands(uint32_t& last_cmd_id,
                                uint8_t& demo_override,
                                uint16_t& demo_interval_s,
                                uint8_t& force_soc_policy,
                                RemoteCmd& pending_cmd_out);
};
