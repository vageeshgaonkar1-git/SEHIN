# SEHIN — Viva Demo Guide

## Pre-viva checklist (day before)
- [ ] Battery fully charged (≥ 90% SOC)
- [ ] Phone hotspot confirmed: SSID and password match `secrets.h`
- [ ] HiveMQ Cloud broker reachable from hotspot (test with MQTT Explorer)
- [ ] Dashboard deployed to Vercel, opens on phone/laptop
- [ ] `esp32dev_demo` firmware flashed (10 s cycles)
- [ ] Serial monitor confirms telemetry publishing

## Demo sequence (5 min)

1. **Boot** — open Serial monitor, point out wake classification and RTC restore
2. **Lux tracking** — shine phone torch at each LDR quadrant; servos step; dashboard updates az/el
3. **Wind RPM** — spin VAWT by hand; RPM appears in dashboard
4. **Rain alert** — wet finger on raindrop pad; RAIN alert arrives in dashboard ≤ 10 s
5. **Tier scheduler** — explain the 5-tier table; show tier badge change by partially discharging
6. **Command** — from HiveMQ Web Client or MQTT Explorer, publish `{"id":1,"cmd":"set_demo","val":0}`; show dashboard confirms, retained message clears
7. **SOC** — explain OCV → Coulomb → Fused and show soc_src field

## Fallback plan
If Wi-Fi is blocked on campus:
- Use phone hotspot (tested in Stage 3 — always use the hotspot for the viva)

If MQTT broker is unreachable:
- Flash with `ENABLE_MQTT=0`; demonstrate Serial output of full telemetry packet

If a sensor fails mid-demo:
- DS18B20: `SENSOR_FAULT` appears — explain the validation logic
- BH1750: `lux=0`, tracker gates off — explain the gating design

## Examiner questions to anticipate
- "Why 5 tiers?" → energy budget table in ENERGY_BUDGET.md; Tier 1 ≈ 8 mA comms-only
- "How accurate is SOC?" → ±10–15%, explain sources of error, mention MAX17048 upgrade path
- "What if both chargers push into one cell?" → Schottky isolation (H10), TP4056 protection (H6)
- "Why not MQ-135?" → 150 mA heater + minutes warm-up kill duty-cycling; removed (H8)
- "Why is the tracker disabled at low SOC?" → Tier-4 recovery step prevents death spiral
