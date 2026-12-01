# SEHIN — Energy Budget

Fill this table from Stage 2 measurements. See §5.5 of SOFTWARE_SPEC.md.

## Board Sleep Current (H4 steps)

| H4 Step | Description | I_sleep measured |
|---------|-------------|-----------------|
| Baseline | Stock DevKit, power LED on, AMS1117 | — mA |
| A | Power LED removed | — mA |
| B | External AP2112K LDO, AMS1117 removed | — µA |
| C (if needed) | USB-UART chip removed | — µA |

**Final I_SLEEP_UA used in config.h:** _______ µA

---

## Active-Phase Currents (measure at battery terminal)

| Phase | Current | Duration |
|-------|---------|----------|
| Boot + I2C init | — mA | ~200 ms |
| Sensor reading (all on) | — mA | ~1 s |
| Servo move (one servo) | — mA peak | ~350 ms |
| Wi-Fi association | — mA | ~1–2 s |
| TLS handshake | — mA | ~1–2 s |
| MQTT publish | — mA | ~200 ms |
| Total typical wake | ≈ — mAh | ~3–5 s |

---

## Per-Tier Comms Energy (illustrative, replace with measured)

| Tier | Interval | Wakes/h | Comms mAh/wake | Comms mA avg |
|------|----------|---------|----------------|--------------|
| 1 | 60 s | 60 | — | — |
| 2 | 300 s | 12 | — | — |
| 3 | 900 s | 4 | — | — |
| 4 | 1800 s | 2 | — | — |
| 5 | 3600 s | 1 | — | — |

---

## Harvest Measurements (record under real conditions)

| Source | V_oc | V_mp | I_mp | P_mp |
|--------|------|------|------|------|
| Solar (2 × 5V series) | — V | — V | — mA | — mW |
| Wind (VAWT → MT3608 output) | — V | — V | — mA | — mW |
