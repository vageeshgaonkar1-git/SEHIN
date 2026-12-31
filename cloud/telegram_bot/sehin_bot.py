#!/usr/bin/env python3
"""
SEHIN — Telegram Monitoring, Charging Milestones & Alert Bot
Zero external dependencies (pure Python 3 standard library).

Features:
  - Interactive Inline Keyboard & slash commands:
    /start, /menu, /status, /battery, /charging, /env, /alerts,
    /park, /track, /demo_on, /demo_off, /reboot, /help
  - Proactive push notifications from Firebase RTDB:
    * Charging milestones (25%, 50%, 75%, 100%) with transition durations
    * Rain detected (gimbal parked)
    * Extreme temperature & extreme humidity (DS18B20 + DHT22)
    * Tamper & sensor fault detection
    * Battery removed / dead battery / hibernate
    * Sleep tier transitions & node offline/online watchdog
"""

import argparse
import html
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_CONFIG = os.path.join(HERE, "bot_config.json")
STATE_FILE = os.path.join(HERE, "bot_state.json")

MILESTONES = (25, 50, 75, 100)


def fmt_duration(seconds: int) -> str:
    seconds = max(0, int(seconds))
    hrs, rem = divmod(seconds, 3600)
    mins, secs = divmod(rem, 60)
    if hrs > 0:
        return f"{hrs}h {mins:02d}m {secs:02d}s"
    if mins > 0:
        return f"{mins}m {secs:02d}s"
    return f"{secs}s"


def progress_bar(pct: float, width: int = 10) -> str:
    pct = max(0.0, min(100.0, float(pct)))
    filled = int(round((pct / 100.0) * width))
    return "█" * filled + "░" * (width - filled)


def ocv_to_soc(v: float) -> float:
    tbl = [(4.20, 100.0), (3.95, 75.0), (3.75, 50.0), (3.60, 25.0), (3.30, 0.0)]
    if v >= 4.20:
        return 100.0
    if v <= 3.30:
        return 0.0
    for i in range(len(tbl) - 1):
        vh, sh = tbl[i]
        vl, sl = tbl[i + 1]
        if vl <= v <= vh:
            return sl + ((v - vl) / (vh - vl)) * (sh - sl)
    return 50.0


def fmt_ts(pkt: dict) -> str:
    ts = pkt.get("ts") or 0
    srv = pkt.get("server_ts")
    if isinstance(srv, (int, float)) and srv > 1e12:
        ts = int(srv / 1000)
    if isinstance(ts, (int, float)) and ts > 1700000000:
        return datetime.fromtimestamp(ts).strftime("%d %b %Y, %I:%M:%S %p")
    return datetime.now().strftime("%d %b %Y, %I:%M:%S %p")


def http_json(url: str, method: str = "GET", payload: dict | None = None, timeout: int = 10):
    data = None
    headers = {}
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, method=method, headers=headers)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        raw = resp.read().decode("utf-8").strip()
        return json.loads(raw) if raw else None


class SehinTelegramBot:
    def __init__(self, cfg: dict):
        tok = cfg["bot_token"].strip()
        if tok.startswith("bot") and ":" in tok[3:]:
            tok = tok[3:]
        self.token = tok
        # Support both multi-user "chat_ids": ["...", "..."] and legacy single "chat_id": "..."
        raw_ids = cfg.get("chat_ids")
        ids: list[str] = []
        if isinstance(raw_ids, list):
            for x in raw_ids:
                sx = str(x).strip()
                if sx and "YOUR_TELEGRAM_CHAT_ID" not in sx and sx not in ids:
                    ids.append(sx)
        legacy_id = str(cfg.get("chat_id", "")).strip()
        if legacy_id and "YOUR_TELEGRAM_CHAT_ID" not in legacy_id and legacy_id not in ids:
            ids.insert(0, legacy_id)
        self.chat_ids: list[str] = ids
        self.chat_id = ids[0] if ids else ""
        self.fb_base = cfg["firebase_url"].rstrip("/")
        self.node_id = cfg.get("node_id", "node01")
        self.poll_s = float(cfg.get("poll_interval_s", 5))
        self.stale_s = float(cfg.get("stale_timeout_s", 180))
        self.tg_offset = 0
        self.state = self._load_state()

    def verify_telegram_token(self) -> None:
        if (
            not self.token
            or "YOUR_TELEGRAM_BOT_TOKEN" in self.token
            or ":" not in self.token
        ):
            print(
                "[ERROR] Invalid or placeholder 'bot_token' in bot_config.json.\n"
                "Open @BotFather on Telegram -> /newbot (or /mybots -> API Token) and paste the token (e.g. 123456789:AAH...).",
                file=sys.stderr,
            )
            sys.exit(1)
        try:
            me = http_json(self._tg_url("getMe"), timeout=8)
            if not me or not me.get("ok"):
                print(f"[ERROR] Telegram getMe failed: {me}", file=sys.stderr)
                sys.exit(1)
            uname = me["result"].get("username", "unknown")
            print(f"[SEHIN BOT] Authenticated with Telegram as @{uname}")
        except urllib.error.HTTPError as e:
            print(
                f"[ERROR] Telegram rejected bot_token (HTTP {e.code} {e.reason}).\n"
                "Check bot_config.json: ensure there are no spaces/newlines, and do not add 'bot' in front of the numeric ID.",
                file=sys.stderr,
            )
            sys.exit(1)
        except Exception as e:
            print(f"[ERROR] Could not reach api.telegram.org: {e}", file=sys.stderr)
            sys.exit(1)

        if not self.chat_ids:
            print(
                "[WARN] No 'chat_ids' (or 'chat_id') configured yet in bot_config.json.\n"
                "Have each teammate send /myid to your bot on Telegram — their Chat ID will be printed here!",
                file=sys.stderr,
            )
        else:
            print(f"[SEHIN BOT] Authorized teammate chat IDs ({len(self.chat_ids)}): {', '.join(self.chat_ids)}")

    def _fb_url(self, path: str) -> str:
        return f"{self.fb_base}/sehin/{self.node_id}{path}"

    def _tg_url(self, method: str) -> str:
        return f"https://api.telegram.org/bot{self.token}/{method}"

    def _load_state(self) -> dict:
        if os.path.exists(STATE_FILE):
            try:
                with open(STATE_FILE, "r", encoding="utf-8") as f:
                    return json.load(f)
            except Exception:
                pass
        return {
            "last_sig": "",
            "last_fresh_ts": time.time(),
            "offline_alerted": False,
            "last_tier": None,
            "last_faults": [],
            "last_rain": False,
            "last_milestone_pct": 0,
            "last_milestone_ts": 0,
            "milestone_durations": {},
            "seen_alert_keys": [],
            "seen_milestone_keys": [],
        }

    def _save_state(self) -> None:
        try:
            with open(STATE_FILE, "w", encoding="utf-8") as f:
                json.dump(self.state, f, indent=2)
        except Exception as e:
            print(f"[WARN] Could not save state: {e}", file=sys.stderr)

    def send_message(self, text: str, chat_id: str | None = None, with_menu: bool = False) -> None:
        # If chat_id is given, reply only to that user; otherwise broadcast to all authorized teammates.
        targets = [chat_id] if chat_id is not None else self.chat_ids
        if not targets:
            return
        reply_markup = None
        if with_menu:
            reply_markup = {
                "inline_keyboard": [
                    [
                        {"text": "📊 Status", "callback_data": "/status"},
                        {"text": "🔋 Battery", "callback_data": "/battery"},
                        {"text": "⚡ Charging", "callback_data": "/charging"},
                    ],
                    [
                        {"text": "🌤 Climate", "callback_data": "/env"},
                        {"text": "🚨 Alerts", "callback_data": "/alerts"},
                    ],
                    [
                        {"text": "🧭 Track", "callback_data": "/track"},
                        {"text": "🌧 Park Flat", "callback_data": "/park"},
                    ],
                ]
            }
        for target in targets:
            body = {
                "chat_id": target,
                "text": text,
                "parse_mode": "HTML",
                "disable_web_page_preview": True,
            }
            if reply_markup is not None:
                body["reply_markup"] = reply_markup
            try:
                http_json(self._tg_url("sendMessage"), method="POST", payload=body, timeout=10)
            except Exception as e:
                print(f"[TG ERROR] sendMessage to {target}: {e}", file=sys.stderr)

    def fetch_live(self) -> dict | None:
        return http_json(self._fb_url("/live.json"))

    def queue_command(self, cmd: str, cmd_val: int = 0) -> int:
        cmd_id = int(time.time())
        http_json(
            self._fb_url("/config.json"),
            method="PATCH",
            payload={"cmd_id": cmd_id, "cmd": cmd, "cmd_val": cmd_val},
        )
        return cmd_id

    # ── Message Formatters ──────────────────────────────────
    def format_status(self, d: dict) -> str:
        sol = d.get("solar", {})
        wnd = d.get("wind", {})
        bat = d.get("battery", {})
        hrv = d.get("harvesting", {})
        env = d.get("environment", {})
        faults = d.get("faults") or []

        b_v = float(bat.get("v", 0))
        b_vmin = float(bat.get("v_min", b_v))
        b_sag = float(bat.get("sag_v", max(0.0, b_v - b_vmin)))
        b_ma = float(bat.get("ma", 0))
        soc = float(bat.get("soc_pct", ocv_to_soc(b_v)))
        coulomb_mah = float(bat.get("coulomb_mah", 2200.0 * soc / 100.0))
        mode = bat.get("mode", "NORMAL")
        tier = bat.get("sleep_tier", "?")
        state = bat.get("state", "idle")
        pwr_src = d.get("power_source", "USB" if b_ma > -35 else "BATTERY")
        wf_stride = d.get("wifi_stride", 1)
        b_temp = float(bat.get("temp_c", -127))
        env_temp = float(env.get("temp_c", 0))
        b_temp_str = f"{b_temp:.1f} °C" if b_temp > -100 else f"N/A (DHT22 {env_temp:.1f} °C)"
        rain = bool(env.get("raining", False))
        fault_str = ", ".join(faults) if faults else "None ✅"
        sag_note = f" (min <code>{b_vmin:.3f}V</code>)" if b_sag >= 0.1 else ""

        return (
            f"⚡ <b>SEHIN Node Snapshot ({html.escape(str(d.get('node_id', self.node_id)))})</b>\n"
            f"🕒 <code>{fmt_ts(d)}</code> · Power: <b>{html.escape(str(pwr_src))}</b> · Wi-Fi <code>1/{wf_stride}</code>\n\n"
            f"☀️ <b>Solar:</b> <code>{float(sol.get('v', 0)):.2f} V</code> · "
            f"<code>{float(sol.get('ma', 0)):.1f} mA</code> · <b>{float(sol.get('mw', 0)):.1f} mW</b>\n"
            f"💨 <b>Wind:</b> <code>{float(wnd.get('v', 0)):.2f} V</code> · "
            f"<code>{float(wnd.get('ma', 0)):.1f} mA</code> · Raw <code>{float(wnd.get('raw_v', 0)):.2f} V</code>\n\n"
            f"🔋 <b>Battery:</b> <code>[{progress_bar(soc)}] {soc:.1f}%</code> (<code>{coulomb_mah:.0f} mAh</code>, {html.escape(str(bat.get('soc_src', 'OCV')))})\n"
            f"    <code>{b_v:.3f} V</code>{sag_note} · <code>{b_ma:+.1f} mA</code> ({html.escape(state)}) · "
            f"Tier <b>T{tier} {html.escape(str(mode))}</b>\n"
            f"    Temp: <code>{b_temp_str}</code> · "
            f"Autonomy: <code>{float(bat.get('autonomy_hrs', 0)):.1f} h</code>\n\n"
            f"🌤 <b>Climate:</b> Lux <code>{float(env.get('lux', 0)):.0f} lx</code> · "
            f"Temp <code>{float(env.get('temp_c', 0)):.1f} °C</code> · "
            f"RH <code>{float(env.get('humidity_pct', 0)):.0f}%</code> · "
            f"{'🌧 <b>RAINING</b>' if rain else '☀️ Dry'}\n"
            f"🧭 <b>Tracker:</b> Tilt <code>{float(hrv.get('elevation_deg', 0)):+.0f}°</code> · "
            f"Az <code>{float(hrv.get('azimuth_deg', 0)):.0f}°</code>\n"
            f"🩺 <b>Faults:</b> <code>{html.escape(fault_str)}</code>"
        )

    def format_battery(self, d: dict) -> str:
        bat = d.get("battery", {})
        env = d.get("environment", {})
        chg = d.get("charging", {})
        b_v = float(bat.get("v", 0))
        b_vmin = float(bat.get("v_min", b_v))
        b_sag = float(bat.get("sag_v", max(0.0, b_v - b_vmin)))
        b_pk = float(bat.get("peak_dis_ma", 0))
        b_ma = float(bat.get("ma", 0))
        soc = float(bat.get("soc_pct", ocv_to_soc(b_v)))
        coulomb_mah = float(bat.get("coulomb_mah", 2200.0 * soc / 100.0))
        b_temp = float(bat.get("temp_c", -127))
        b_temp_str = f"{b_temp:.1f} °C" if b_temp > -100 else f"N/A (DHT22 {float(env.get('temp_c', 0)):.1f} °C)"
        pwr_src = d.get("power_source", "USB" if b_ma > -35 else "BATTERY")
        last_m = chg.get("last_milestone_pct", self.state.get("last_milestone_pct", 0))
        return (
            f"🔋 <b>SEHIN Battery &amp; BMS Diagnostics</b>\n"
            f"<code>[{progress_bar(soc, 14)}] {soc:.1f}%</code> · <code>{coulomb_mah:.0f} mAh</code> ({html.escape(str(bat.get('soc_src', 'OCV')))})\n\n"
            f"• Power Source: <b>{html.escape(str(pwr_src))}</b> (Wi-Fi duty <code>1/{d.get('wifi_stride', 1)}</code>)\n"
            f"• Resting / Terminal V: <code>{b_v:.3f} V</code>\n"
            f"• Loaded Min V: <code>{b_vmin:.3f} V</code> (drop <code>{b_sag:.2f} V</code>)\n"
            f"• Current / Peak Dis: <code>{b_ma:+.1f} mA</code> ({html.escape(str(bat.get('state', 'idle')))}) · peak <code>{b_pk:.0f} mA</code>\n"
            f"• Cell Temp (DS18B20): <code>{b_temp_str}</code>\n"
            f"• Sleep Tier: <b>T{bat.get('sleep_tier', '?')} {html.escape(str(bat.get('mode', 'NORMAL')))}</b>\n"
            f"• Autonomy Est.: <code>{float(bat.get('autonomy_hrs', 0)):.1f} hours</code>\n"
            f"• Active Milestone: <b>{last_m}%</b>"
        )

    def format_charging(self, d: dict) -> str:
        bat = d.get("battery", {})
        chg = d.get("charging", {})
        b_v = float(bat.get("v", 0))
        b_ma = float(bat.get("ma", 0))
        soc = float(bat.get("soc_pct", ocv_to_soc(b_v)))

        d25_50 = chg.get("dur_25_50_s") or self.state["milestone_durations"].get("25_50", 0)
        d50_75 = chg.get("dur_50_75_s") or self.state["milestone_durations"].get("50_75", 0)
        d75_100 = chg.get("dur_75_100_s") or self.state["milestone_durations"].get("75_100", 0)

        def row(pct: int, label: str, dur: int) -> str:
            done = "✅" if soc >= pct else "⏳"
            dur_str = fmt_duration(dur) if dur else "pending"
            return f"{done} <b>{label}</b> → <code>{dur_str}</code>"

        return (
            f"⚡ <b>SEHIN Charging Milestone Tracker</b>\n"
            f"Current SOC: <code>[{progress_bar(soc, 12)}] {soc:.1f}%</code> (<code>{b_v:.3f} V</code>, <code>{b_ma:+.1f} mA</code>)\n"
            f"Solar Harvested: <code>{float(d.get('solar_mwh', 0)):.2f} mWh</code>\n\n"
            f"{'✅' if soc >= 25 else '⏳'} <b>25% Milestone</b> ({'reached' if soc >= 25 else 'pending'})\n"
            f"{row(50, '25% → 50%', d25_50)}\n"
            f"{row(75, '50% → 75%', d50_75)}\n"
            f"{row(100, '75% → 100%', d75_100)}"
        )

    def format_env(self, d: dict) -> str:
        env = d.get("environment", {})
        bat = d.get("battery", {})
        hrv = d.get("harvesting", {})
        rain = bool(env.get("raining", False))
        b_temp = float(bat.get("temp_c", -127))
        b_temp_str = f"{b_temp:.1f} °C" if b_temp > -100 else "N/A (not detected)"
        return (
            f"🌤 <b>SEHIN Environment &amp; Tracker</b>\n"
            f"• Illuminance (BH1750): <code>{float(env.get('lux', 0)):.1f} lx</code>\n"
            f"• Ambient Temp (DHT22): <code>{float(env.get('temp_c', 0)):.1f} °C</code>\n"
            f"• Humidity (DHT22): <code>{float(env.get('humidity_pct', 0)):.1f}%</code>\n"
            f"• Cell Temp (DS18B20): <code>{b_temp_str}</code>\n"
            f"• Rain Sensor (GPIO 17): {'🌧 <b>RAIN DETECTED</b>' if rain else '☀️ Dry'}\n"
            f"• Panel Tilt / Azimuth: <code>{float(hrv.get('elevation_deg', 0)):+.0f}°</code> / <code>{float(hrv.get('azimuth_deg', 0)):.0f}°</code>"
        )

    def format_alerts_history(self) -> str:
        raw = http_json(self._fb_url('/alerts.json?orderBy="$key"&limitToLast=6'))
        if not raw or not isinstance(raw, dict):
            return "🚨 <b>Recent Alerts</b>\nNo alerts recorded in Firebase yet."
        lines = ["🚨 <b>Latest Node Alerts</b>"]
        for _, a in reversed(list(raw.items())):
            if not isinstance(a, dict):
                continue
            name = html.escape(str(a.get("alert", "UNKNOWN")))
            ts_str = fmt_ts(a)
            lines.append(
                f"• <b>{name}</b> @ <code>{ts_str}</code> "
                f"(<code>{float(a.get('batt_v', 0)):.2f}V</code>, "
                f"<code>{float(a.get('soc_pct', 0)):.0f}%</code>)"
            )
        return "\n".join(lines)

    # ── Command Handler ─────────────────────────────────────
    def handle_command(self, cmd: str, chat_id: str, sender_name: str = "") -> None:
        raw_cmd = cmd.strip().split()[0].split("@")[0].lower() if cmd.strip() else ""

        # Allow any teammate to discover their own Chat ID with /myid (or when unconfigured)
        if raw_cmd == "/myid" or not self.chat_ids:
            who = f" ({sender_name})" if sender_name else ""
            print(f"[INFO] Chat ID request{who}: chat_id={chat_id} — add to 'chat_ids' in bot_config.json")
            self.send_message(
                f"🆔 Your Telegram Chat ID is: <code>{html.escape(chat_id)}</code>\n"
                "Share this ID with your team lead to add under <code>\"chat_ids\"</code> in "
                "<code>cloud/telegram_bot/bot_config.json</code>, then restart the bot.",
                chat_id=chat_id,
            )
            return

        if chat_id not in self.chat_ids:
            who = f" ({sender_name})" if sender_name else ""
            print(f"[INFO] Unauthorized message{who}: chat_id={chat_id} — add to 'chat_ids' if teammate")
            self.send_message(
                f"⛔ Unauthorized chat ID (<code>{html.escape(chat_id)}</code>).\n"
                "If you are a SEHIN teammate, send this ID to the bot host to add to <code>\"chat_ids\"</code>.",
                chat_id=chat_id,
            )
            return

        cmd = raw_cmd
        if cmd in ("/start", "/menu", "/help"):
            self.send_message(
                "⚡ <b>SEHIN Smart Energy Harvesting Bot</b>\n"
                "Choose a view or remote command below, or type:\n"
                "<code>/status</code> · <code>/battery</code> · <code>/charging</code> · "
                "<code>/env</code> · <code>/alerts</code> · <code>/park</code> · <code>/track</code> · <code>/myid</code>",
                chat_id=chat_id,
                with_menu=True,
            )
            return

        if cmd == "/alerts":
            self.send_message(self.format_alerts_history(), chat_id=chat_id, with_menu=True)
            return

        if cmd in ("/soc_on", "/soc_off"):
            val = 1 if cmd == "/soc_on" else 0
            http_json(self._fb_url("/config.json"), method="PATCH", payload={"force_soc_policy": val})
            txt = (
                "🔋 <b>SOC Policy Mode ENABLED</b> — node now enforces Tier Wi-Fi/OLED/servo gating even on USB power."
                if val else
                "🔌 <b>Auto USB/Battery Mode ENABLED</b> — full operation when USB powered; SOC policy on battery."
            )
            self.send_message(txt, chat_id=chat_id, with_menu=True)
            return

        if cmd in ("/park", "/track", "/demo_on", "/demo_off", "/reboot"):
            mapping = {
                "/park": ("park", 1, "🌧 Queued <b>PARK</b> — panel will ramp flat on next cycle."),
                "/track": ("force_track", 1, "🧭 Queued <b>FORCE_TRACK</b> — tracker active on next cycle."),
                "/demo_on": ("set_demo", 1, "⚡ Queued <b>DEMO MODE ON</b> (fast wake intervals)."),
                "/demo_off": ("set_demo", 0, "🔋 Queued <b>FIELD SLEEP MODE</b>."),
                "/reboot": ("reboot", 1, "↻ Queued <b>ESP32 REBOOT</b>."),
            }
            fb_cmd, val, msg = mapping[cmd]
            cid = self.queue_command(fb_cmd, val)
            self.send_message(f"{msg}\nCommand ID: <code>{cid}</code>", chat_id=chat_id)
            return

        d = self.fetch_live()
        if not d:
            self.send_message("⚠️ No live telemetry found on Firebase yet.", chat_id=chat_id)
            return

        if cmd in ("/status", "/snapshot"):
            self.send_message(self.format_status(d), chat_id=chat_id, with_menu=True)
        elif cmd == "/battery":
            self.send_message(self.format_battery(d), chat_id=chat_id, with_menu=True)
        elif cmd == "/charging":
            self.send_message(self.format_charging(d), chat_id=chat_id, with_menu=True)
        elif cmd == "/env":
            self.send_message(self.format_env(d), chat_id=chat_id, with_menu=True)
        else:
            self.send_message("Unknown command. Tap /menu to see options.", chat_id=chat_id, with_menu=True)

    def poll_telegram_updates(self) -> None:
        url = self._tg_url(f"getUpdates?timeout=1&offset={self.tg_offset}")
        try:
            res = http_json(url, timeout=8)
        except Exception as e:
            print(f"[TG WARN] getUpdates: {e}", file=sys.stderr)
            return
        if not res or not res.get("ok"):
            return
        for upd in res.get("result", []):
            self.tg_offset = max(self.tg_offset, upd["update_id"] + 1)
            if "callback_query" in upd:
                cq = upd["callback_query"]
                cid = str(cq["message"]["chat"]["id"])
                sender = cq.get("from", {}).get("first_name", "")
                try:
                    http_json(self._tg_url("answerCallbackQuery"), method="POST", payload={"callback_query_id": cq["id"]})
                except Exception:
                    pass
                self.handle_command(cq.get("data", "/status"), cid, sender)
            elif "message" in upd and "text" in upd["message"]:
                msg = upd["message"]
                sender = msg.get("from", {}).get("first_name", "")
                self.handle_command(msg["text"], str(msg["chat"]["id"]), sender)

    # ── Proactive Firebase Watchers ─────────────────────────
    def check_firebase_events(self) -> None:
        try:
            d = self.fetch_live()
        except Exception as e:
            print(f"[FB WARN] fetch_live: {e}", file=sys.stderr)
            return
        if not d:
            return

        now = time.time()
        bat = d.get("battery", {})
        env = d.get("environment", {})
        sol = d.get("solar", {})
        b_v = float(bat.get("v", 0))
        b_ma = float(bat.get("ma", 0))
        soc = float(bat.get("soc_pct", ocv_to_soc(b_v)))
        tier = bat.get("sleep_tier")
        mode = bat.get("mode", "NORMAL")
        faults = list(d.get("faults") or [])
        rain = bool(env.get("raining", False))

        # 1. Node freshness & offline/online watchdog
        sig = f"{d.get('boot_count', d.get('seq'))}|{d.get('uptime_s')}|{b_v:.3f}|{sol.get('mw')}|{d.get('server_ts')}"
        if sig != self.state["last_sig"]:
            self.state["last_sig"] = sig
            self.state["last_fresh_ts"] = now
            if self.state["offline_alerted"]:
                self.state["offline_alerted"] = False
                self.send_message(f"🟢 <b>SEHIN Node Back Online</b>\nSOC: <code>{soc:.1f}%</code> · <code>{b_v:.3f} V</code>")
        elif (now - self.state["last_fresh_ts"]) > self.stale_s and not self.state["offline_alerted"]:
            self.state["offline_alerted"] = True
            self.send_message(
                f"📡 <b>SEHIN Node Offline / Sleeping</b>\n"
                f"No new packet in <code>{fmt_duration(int(now - self.state['last_fresh_ts']))}</code>.\n"
                f"Last tier: <b>T{tier} {html.escape(str(mode))}</b> (SOC <code>{soc:.1f}%</code>)"
            )

        # 2. Charging milestone tracking (25%, 50%, 75%, 100%)
        if b_v >= 2.5 and b_ma > 5.0:
            cur_band = max([m for m in MILESTONES if soc >= (99.5 if m == 100 else m)], default=0)
            prev_m = int(self.state.get("last_milestone_pct", 0))
            if cur_band > prev_m:
                next_m = next((m for m in MILESTONES if m > prev_m and cur_band >= m), cur_band)
                prev_ts = float(self.state.get("last_milestone_ts", 0))
                dur_s = int(now - prev_ts) if (prev_m > 0 and prev_ts > 0) else int(d.get("charging", {}).get("last_duration_s", 0))
                if prev_m > 0 and dur_s > 0:
                    self.state["milestone_durations"][f"{prev_m}_{next_m}"] = dur_s
                self.state["last_milestone_pct"] = next_m
                self.state["last_milestone_ts"] = now

                dur_note = f"\n⏱ Time from <b>{prev_m}% → {next_m}%</b>: <code>{fmt_duration(dur_s)}</code>" if prev_m > 0 and dur_s > 0 else ""
                self.send_message(
                    f"🔋 <b>Charging Milestone Reached: {next_m}%!</b>\n"
                    f"<code>[{progress_bar(soc, 12)}] {soc:.1f}%</code>\n"
                    f"• Battery: <code>{b_v:.3f} V</code> @ <code>{b_ma:+.1f} mA</code>\n"
                    f"• Solar Input: <code>{float(sol.get('mw', 0)):.1f} mW</code>"
                    f"{dur_note}"
                )
        elif b_v >= 2.5 and soc < (float(self.state.get("last_milestone_pct", 0)) - 5.0):
            # Re-arm downward if battery discharged below previous band
            self.state["last_milestone_pct"] = max([m for m in MILESTONES if soc >= m], default=0)
            self.state["last_milestone_ts"] = now

        # 3. Sleep tier transition notification
        if tier is not None and self.state["last_tier"] is not None and tier != self.state["last_tier"]:
            self.send_message(
                f"😴 <b>Sleep Tier Changed: T{self.state['last_tier']} → T{tier} ({html.escape(str(mode))})</b>\n"
                f"SOC: <code>{soc:.1f}%</code> · Voltage: <code>{b_v:.3f} V</code>\n"
                f"Next wake interval: <code>{d.get('next_wake_s', '?')} s</code>"
            )
        self.state["last_tier"] = tier

        # 4. Rain transition
        if rain and not self.state["last_rain"]:
            self.send_message("🌧 <b>RAIN DETECTED (GPIO 17)!</b>\nSolar tracker parked flat to protect panel.")
        elif not rain and self.state["last_rain"]:
            self.send_message("☀️ <b>Rain Cleared</b>\nSolar tracker resumed normal operation.")
        self.state["last_rain"] = rain

        # 5. Fault transitions (Battery Removed, Tamper, Over-Temp, Extreme Humidity, Low SOC)
        prev_faults = set(self.state.get("last_faults", []))
        new_faults = [f for f in faults if f not in prev_faults]
        fault_titles = {
            "BATT_REMOVED": "🪫 <b>CRITICAL: Battery Removed / Disconnected!</b>\nCh3 voltage dropped below 1.50 V.",
            "TAMPER": "🚨 <b>TAMPER ALERT!</b>\nUnexpected hardware/battery/sensor disconnection detected.",
            "OVER_TEMP": f"🔥 <b>EXTREME TEMPERATURE ALERT!</b>\nCell: <code>{float(bat.get('temp_c', 0)):.1f} °C</code> · Ambient: <code>{float(env.get('temp_c', 0)):.1f} °C</code>",
            "EXTREME_HUMIDITY": f"💧 <b>EXTREME HUMIDITY ALERT!</b>\nAmbient RH: <code>{float(env.get('humidity_pct', 0)):.1f}%</code>",
            "COLD_CHARGE": f"❄️ <b>COLD CLIMATE / CHARGE ALERT!</b>\nTemp below safe threshold.",
            "LOW_SOC": f"⚠️ <b>LOW BATTERY (Tier {tier} {html.escape(str(mode))})</b>\nSOC at <code>{soc:.1f}%</code> (<code>{b_v:.3f} V</code>).",
            "SENSOR_FAULT": "🩺 <b>SENSOR FAULT</b>\nCheck DS18B20 / I2C sensor wiring.",
            "BROWNOUT": f"⚡ <b>BROWNOUT RESET DETECTED</b>\nSupply dipped below ESP32 brownout threshold (V_min <code>{float(bat.get('v_min', b_v)):.3f} V</code>).",
            "VOLT_SAG": f"📉 <b>VOLTAGE SAG WARNING</b>\nLoaded voltage dropped from <code>{b_v:.3f} V</code> to <code>{float(bat.get('v_min', b_v)):.3f} V</code> — check 18650 charge / holder joints.",
        }
        for nf in new_faults:
            msg = fault_titles.get(nf, f"⚠️ <b>Fault Triggered: {html.escape(nf)}</b>")
            self.send_message(msg)
        self.state["last_faults"] = faults
        self._save_state()

    def run(self) -> None:
        self.verify_telegram_token()
        print(f"[SEHIN BOT] Running for node '{self.node_id}' (poll every {self.poll_s}s). Press Ctrl+C to stop.")
        last_fb_check = 0.0
        try:
            while True:
                self.poll_telegram_updates()
                now = time.time()
                if (now - last_fb_check) >= self.poll_s:
                    if self.chat_ids:
                        self.check_firebase_events()
                    last_fb_check = now
                time.sleep(1.0)
        except KeyboardInterrupt:
            print("\n[SEHIN BOT] Stopped.")


def load_config(path: str) -> dict:
    if not os.path.exists(path):
        print(f"ERROR: Config file not found: {path}", file=sys.stderr)
        print("Copy bot_config.example.json to bot_config.json and add your BotFather token & chat_id.", file=sys.stderr)
        sys.exit(1)
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def main() -> None:
    parser = argparse.ArgumentParser(description="SEHIN Telegram Monitoring Bot")
    parser.add_argument("--config", default=DEFAULT_CONFIG, help="Path to bot_config.json")
    parser.add_argument("--check", action="store_true", help="Verify Firebase read & message formatting, then exit")
    args = parser.parse_args()

    if args.check:
        sample = {
            "node_id": "node01", "boot_count": 1, "uptime_s": 120, "next_wake_s": 60,
            "solar": {"v": 4.02, "ma": 54.0, "mw": 217.1},
            "wind": {"v": 4.18, "ma": 5.6, "mw": 23.4, "raw_v": 4.51},
            "solar_mwh": 655.0,
            "battery": {"v": 3.904, "ma": 48.4, "state": "charging", "soc_pct": 75.0, "soc_src": "FUSED", "temp_c": 29.4, "autonomy_hrs": 52.0, "sleep_tier": 2, "mode": "NORMAL"},
            "harvesting": {"azimuth_deg": 0, "elevation_deg": 12, "vawt_rpm": 0},
            "environment": {"lux": 24500, "raining": False, "temp_c": 28.6, "humidity_pct": 48.0},
            "charging": {"last_milestone_pct": 75, "dur_25_50_s": 1458, "dur_50_75_s": 2380},
            "faults": [],
        }
        bot = SehinTelegramBot({
            "bot_token": "DUMMY", "chat_id": "0",
            "firebase_url": "https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app",
        })
        print(bot.format_status(sample))
        print("\n---\n")
        print(bot.format_charging(sample))
        return

    cfg = load_config(args.config)
    SehinTelegramBot(cfg).run()


if __name__ == "__main__":
    main()
