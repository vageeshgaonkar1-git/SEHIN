// ============================================================
//  SEHIN Dashboard — config.example.js
//  TEMPLATE: copy this file to config.js and fill in real values.
//  config.js is gitignored — NEVER commit it.
// ============================================================

const SEHIN_CONFIG = {
    // HiveMQ Cloud WebSocket endpoint (wss:// port 8884)
    brokerUrl:  "wss://your-cluster.s1.eu.hivemq.cloud:8884/mqtt",

    // READ-ONLY dashboard user (subscribe only)
    username:   "dashboard_ro",
    password:   "ChangeMe!",

    // Node identifier (matches firmware node_id)
    nodeId:     "node01",
};
