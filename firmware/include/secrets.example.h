#pragma once
// ============================================================
//  SEHIN — secrets.example.h
//  TEMPLATE: copy this file to secrets.h and fill in real values.
//  secrets.h is gitignored — NEVER commit it.
// ============================================================

// ── Wi-Fi credentials ────────────────────────────────────────
#define WIFI_SSID     "Your_Hotspot_SSID"
#define WIFI_PASSWORD "Your_Hotspot_Password"

// ── HiveMQ Cloud MQTT (node01 user) ─────────────────────────
#define MQTT_HOST     "your-cluster.s1.eu.hivemq.cloud"
#define MQTT_PORT     8883
#define MQTT_USER     "node01"
#define MQTT_PASS     "ChangeMe!"
#define MQTT_CLIENT   "sehin_node01"

// ── Static IP (optional — set all to 0.0.0.0 to use DHCP) ──
#define STATIC_IP     "0.0.0.0"
#define STATIC_GW     "0.0.0.0"
#define STATIC_SN     "0.0.0.0"
#define STATIC_DNS1   "8.8.8.8"
#define STATIC_DNS2   "8.8.4.4"
