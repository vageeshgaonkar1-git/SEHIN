# SEHIN Telegram Monitoring & Alert Bot

**Live Bot:** [@The_SEHIN_bot](https://t.me/The_SEHIN_bot)

A zero-dependency Python 3 companion bot that connects your **Firebase RTDB** telemetry to **Telegram** for 24/7 monitoring, charging milestone tracking, remote commands (`/status`, `/battery`, `/charging`, `/env`, `/alerts`, `/park`, `/track`, `/soc_on`, `/soc_off`), and instant safety alerts—even while the ESP32 is in deep sleep.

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
   Paste your `bot_token` and all teammates' Telegram Chat IDs under `"chat_ids"` into `cloud/telegram_bot/bot_config.json`.
   - Each teammate can open [`@The_SEHIN_bot`](https://t.me/The_SEHIN_bot) and send **`/myid`** to get their numeric Chat ID.
   - Only **one PC** should run `sehin_bot.py` at a time (to avoid Telegram HTTP `409 Conflict`), while all listed teammates receive alerts and can run commands.
4. **Verify & Run the Bot Anytime:**
   ```powershell
   # Optional: pull latest bot code (your bot_config.json & bot_state.json are gitignored and stay safe)
   git pull origin main

   # Verify Firebase reachability & message formatting
   python cloud\telegram_bot\sehin_bot.py --check

   # Start the live Telegram bot
   python cloud\telegram_bot\sehin_bot.py
   ```
   Send `/start` to [`@The_SEHIN_bot`](https://t.me/The_SEHIN_bot) in Telegram! Press `Ctrl+C` in the terminal whenever you want to stop it.
