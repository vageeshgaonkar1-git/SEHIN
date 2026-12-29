#pragma once
// ============================================================
//  SEHIN — oled_display.h
//  Optional 0.96" SSD1306 OLED status screen.
//  Owner: Member 3 — Cloud, MQTT & UI
// ============================================================

#include "../../include/types.h"

class OledDisplay {
public:
    bool begin();
    void showBooting(const char* status = "Initializing...");
    void update(const TelemetryPacket& pkt, SleepTier tier);
    void clear();
};
