# SEHIN Telegram Monitoring & Alert Bot

A zero-dependency Python 3 companion bot that connects your **Firebase RTDB** telemetry to **Telegram** for 24/7 monitoring, charging milestone tracking, remote commands, and instant safety alerts—even while the ESP32 is in deep sleep.

## Features

- **Live Snapshots & Commands (with Inline Buttons):**
  - `/status` — Full Solar, Wind, Battery, Climate, Tracker, and Fault snapshot
  - `/battery` — Battery voltage, current, SOC bar, cell temperature, autonomy, sleep tier
  - `/charging` — Charging milestone tracker (`25% → 50% → 75% → 100%`) with exact duration per stage
  - `/env` — BH1750 lux, DHT22 temperature & humidity, DS18B20 temperature, rain sensor & tilt
  - `/alerts` — Latest alert history from Firebase `/alerts.json`
  - `/park`, `/track`, `/demo_on`, `/demo_off`, `/reboot` — Remote commands queued via Firebase `/config.json`
- **Proactive Push Alerts:**
  - Charging milestones (`25%`, `50%`, `75%`, `100%`) + time elapsed between milestones
  - Rain detected (`RAIN`) & rain cleared
  - Extreme temperature (`OVER_TEMP` / `COLD_CHARGE`) & extreme humidity (`EXTREME_HUMIDITY`)
  - Tampering / unexpected disconnection (`TAMPER`, `SENSOR_FAULT`)
  - Battery removed (`BATT_REMOVED`) & low/dead battery (`LOW_SOC`, `HIBERNATE`)
  - Sleep tier transitions (`T1`–`T6`) & node offline watchdog

## 5-Minute Setup

1. **Create a Bot in Telegram:**
   - Message **`@BotFather`** on Telegram → send `/newbot` → pick a name (e.g. `SEHIN Monitor`) and username (e.g. `sehin_node01_bot`).
   - Copy the **HTTP API Token** BotFather gives you.
2. **Get Your Chat ID:**
   - Message **`@userinfobot`** on Telegram (it replies with your numeric `Id`), **or** message your new bot once and open `https://api.telegram.org/bot<YOUR_TOKEN>/getUpdates`.
3. **Create Local Config (`gitignored`):**
   ```powershell
   Copy-Item cloud\telegram_bot\bot_config.example.json cloud\telegram_bot\bot_config.json
   ```
   Paste your `bot_token` and `chat_id` into `cloud/telegram_bot/bot_config.json`.
4. **Run the Bot:**
   ```powershell
   python cloud\telegram_bot\sehin_bot.py
   ```
   Send `/start` to your bot in Telegram!
