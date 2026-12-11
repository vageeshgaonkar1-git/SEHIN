#pragma once
// ============================================================
//  SEHIN — secrets.example.h
//  TEMPLATE: copy this file to secrets.h and fill in real values.
//  secrets.h is gitignored — NEVER commit it.
// ============================================================

// ── Node identity ────────────────────────────────────────────
#define NODE_ID       "node01"

// ── Wi-Fi credentials ────────────────────────────────────────
#define WIFI_SSID     "Your_Hotspot_SSID"
#define WIFI_PASSWORD "Your_Hotspot_Password"

// ── Firebase RTDB (Primary Stage 1 & Stage 2 Cloud) ──────────
#define FIREBASE_HOST "sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FIREBASE_AUTH ""   // optional RTDB secret/token if auth rules enabled

// ── HiveMQ Cloud MQTT (optional, when ENABLE_MQTT=1) ─────────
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
