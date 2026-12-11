# SEHIN — Stage 2 Hardware Integration & Implementation Guide

**Project:** Energy-Harvesting IoT Node with Intelligent Battery Management (`BUE586`, VTU / Sir MVIT)

**Target Expected Outcomes:**

1. Continuous off-grid dual-source (Solar + Stationary VAWT) operation eliminating manual battery swaps.

2. `20–40%` higher solar capture via energy-positive dual-axis tracking (`4 × LDR` + `2 × MG90S` + `BH1750` lux gate + rain park).

3. Protected hybrid storage (`18650` + Supercapacitor buffer + `DS18B20` thermal guard + `FR120N` load cutoff) with `5-tier` adaptive sleep and live cloud telemetry (`sehin.vercel.app`).

## 1. Exact Inventory Audit (What You Already Own vs. Status)

| Component (From Your Purchases) | Qty Owned | Current Stage | Integration Notes | 
| ----- | ----- | ----- | ----- | 
| `ESP32-WROOM-32` (`30-Pin`) + USB Cable | 1 | ✅ Stage 1 Done | Move from USB `5 V` to `MP1584` regulated supply in Phase 2A. | 
| `2 × 5 V` Solar Panels (Parallel) | 2 | ✅ Stage 1 Done | Tested `~190–215 mW` (`655 mWh` in 3 h). Keep parallel with `TP4056`, **or** wire in **series (`10 V`)** only if switching to `CN3791 12 V MPPT`. | 
| `DIY Mini VAWT` (`0.55 W` DC Kit) | 1 | ✅ Stage 1 Done | Stationary `360°` omnidirectional mount; no yaw motor needed. | 
| `TP4056` (6-pad, `DW01A` Protected) + `18650` Cell | 1 set | ✅ Stage 1 Done | Verified charging `3.520 V → 3.904 V` (`~88–90%` transfer). | 
| `INA3221` 3-Ch Monitor (`0x40`) | 1 | ✅ Stage 1 Done | `Ch1` Solar, `Ch2` Wind, `Ch3` Battery on `GPIO 21/22`. | 
| `MT3608` Boost + `1N5819` (`×5`) + `ZM4733A` `5.1 V` Zener (`×6`) + `470 µF` (`×2`) | 1 set | ✅ Stage 1 Done | Wind conditioning (`23.4 mW` fan peak); 2 spare `1N5819` & 1 spare `470 µF` left. | 
| `Mini MP1584` 3A Adjustable Buck | 1 | 🔜 Phase 2A | **Pre-trim to `3.30 V` (or `5.00 V` for `VIN`) with multimeter BEFORE wiring ESP32!** | 
| `Supercapacitor 15 F, 2.7 V` | 2 | 🔜 Phase 2A | **Must wire in SERIES** (`7.5 F @ 5.4 V max`) with `2 × 10 kΩ` equalizing resistors. | 
| `FR120N` MOSFET Control Module | 1 | 🔜 Phase 2A | Low-side (`GND`) switch on `GPIO 25`. **ONLY put servos on it—never I2C sensors!** | 
| `4 × LM393` LDR Modules + `2 × MG90S` Servos + `Pan-Tilt Setup` | 1 set | 🔜 Phase 2B | Check if your `LM393` modules have an **`AO` analog pin** (see Phase 2B note below). | 
| `A3144` Hall Effect Sensor Module | 1 | 🔜 Phase 2B | Needs a tiny **`5 × 2 mm` Neodymium magnet** glued to VAWT hub (`GPIO 27` ISR). | 
| `GY-302 BH1750` Light Sensor (`0x23`) | 1 | 🔜 Phase 2B | Shares `GPIO 21/22` I2C bus with `INA3221`. | 
| `DS18B20` Temp Sensor Module | 1 | 🔜 Phase 2B | Tape probe against `18650` cell casing (`GPIO 4`, `4.7 kΩ` pull-up). | 
| `Raindrop` Detection Sensor Module | 1 | 🔜 Phase 2B | `GPIO 26` (`DO`, active-LOW when wet) triggers flat rain park. | 
| `Elejoy CN3791 12 V MPPT` | 1 | Optional | Requires `>= 9.5 V` input — only swap in if wiring `2 × 5 V` panels in **series**. | 

## 2. Complete Stage 2 Wiring Reference (`firmware/include/pins.h`)

| ESP32 Pin | Module & Pin | Rail / Pull-Up | Critical Wiring Rule | 
| ----- | ----- | ----- | ----- | 
| `GPIO 21` (`SDA`) | `INA3221` (`0x40`), `BH1750` (`0x23`), opt. `OLED` (`0x3C`) | Always-on `3.3 V` | Never connect I2C `GND` through `FR120N` MOSFET. | 
| `GPIO 22` (`SCL`) | Same I2C bus | Always-on `3.3 V` | `100 kHz` default clock. | 
| `GPIO 32–35` (`ADC1`) | `LDR` North (`32`), South (`33`), East (`34`), West (`35`) | `ADC1` only | **Never move to `ADC2`** (Wi-Fi disables `ADC2`). | 
| `GPIO 35` (`ADC1_7`) | Wind node `W` via `3:1` resistor divider | Input-only | Measures raw turbine voltage (`0–9.9 V` range, `× 3.0` in firmware). | 
| `GPIO 18` / `GPIO 19` | `MG90S` Azimuth (`18`) & Elevation (`19`) signal | `FR120N` switched `5 V` | Move one servo at a time; detach PWM after `350 ms`. | 
| `GPIO 25` | `FR120N` MOSFET `PWM/IN` gate | `100 kΩ` pull-down to `GND` | `HIGH` = Servos ON; `LOW` = Load Shed / Deep Sleep. | 
| `GPIO 27` | `A3144` Hall Sensor `DO` | `3.3 V` (`GPIO 17` or `3V3`) | `FALLING` edge ISR (`2 ms` software debounce). | 
| `GPIO 4` | `DS18B20` `DQ` | `4.7 kΩ` pull-up to `3.3 V` | Bond sensor tightly to `18650` body with kapton/electrical tape. | 
| `GPIO 26` | `Raindrop` module `DO` | `3.3 V` (`GPIO 16` or `3V3`) | Active-LOW when water droplets bridge the pad. | 

## 3. Step-by-Step Hardware Integration Phases

### Phase 2A — Standalone Battery Power, Supercapacitor Buffer & Load Switch

1. **Trim `MP1584` Buck Converter (OFF-BOARD FIRST):**

   * Connect a `5 V` supply (or `18650` + `MT3608` `5 V` rail) to `MP1584 IN+/IN−`.

   * Turn the brass trimmer screw while watching a multimeter until `OUT+` reads **`3.30 V`** (for ESP32 `3V3` pin) or **`5.00 V`** (for ESP32 `VIN` pin). *Never connect the ESP32 before trimming!*

2. **Assemble the `15 F` Supercapacitor Surge Buffer:**

   * Connect the two `15 F, 2.7 V` supercapacitors **in SERIES** (`Cap1 (−)` to `Cap2 (+)`). This gives **`7.5 F` rated to `5.4 V`**.

   * Solder one **`10 kΩ` balancing resistor** across `Cap1` and one **`10 kΩ` resistor** across `Cap2` so neither capacitor exceeds `2.7 V`.

   * Place a `10 Ω` current-limiting resistor in series when first charging, then connect the bank across the `TP4056 OUT+ / OUT−` (or `5 V` servo rail) to absorb `250 mA` Wi-Fi and servo startup spikes.

3. **Wire `FR120N` MOSFET Load Switch:**

   * Connect `GPIO 25` → `FR120N PWM/TRIG` (add a `100 kΩ` resistor from `GPIO 25` to `GND` so servos don't twitch at boot).

   * Connect Servo `GND` leads to `FR120N OUT−` (switched low-side) and Servo `VCC` to `5 V` (from `MT3608` / `OUT+`).

   * **Verify:** Disconnect USB cable. Power ESP32 from `18650` → `MP1584`. Confirm Wi-Fi connects cleanly without brownout reset.

### Phase 2B — Dual-Axis Solar Tracker, VAWT RPM & Environmental Sensors

1. **Check Your `LM393` LDR Modules (`AO` Pin Verification):**

   * If your `LM393` boards have **4 pins (`VCC, GND, DO, AO`)**, wire `AO` to `GPIO 32–35`.

   * If they only have **3 pins (`VCC, GND, DO`)**, they cannot measure light gradients—desolder the 4 bare LDR photoresistors (or buy 4 bare `5 mm` LDRs for `₹20`) and wire each with a `10 kΩ` resistor as a `3.3 V` voltage divider into `GPIO 32–35`.

   * Build a small `2 cm` tall cross-shaped cardboard/plastic shade baffle between the 4 LDRs on the solar panel rim so off-axis light casts a sharp shadow.

2. **Assemble Pan-Tilt Gimbal & Calibrate Servos:**

   * Mount the two `MG90S` servos into the 2-axis pan-tilt bracket, attach your lightweight `2 × 5 V` parallel solar panels on top, and flash:

     ```
     pio run -d firmware -e bench_servos -t upload
     
     ```

   * Open Serial Monitor (`115200`), press `r` under uniform indoor light, and copy the difference offsets into `LDR_OFFSET_N/S/E/W` in `firmware/include/config.h`. Test `p` (park) and `h` (home) to confirm zero mechanical binding.

3. **Mount `A3144` Hall Sensor & Hub Magnet on Stationary VAWT:**

   * Power `A3144` at `3.3 V` and test which face of your `5 × 2 mm` Neodymium magnet turns the sensor LED **ON** (`A3144` is unipolar).

   * Glue the magnet onto the VAWT rotor hub with the **triggering face pointing outward** (`3–5 mm` clearance from the stationary `A3144` chip).

   * Flash and spin with a table fan:

     ```
     pio run -d firmware -e bench_hall -t upload
     
     ```

4. **Add `BH1750`, `DS18B20` & `Raindrop` Sensor:**

   * Wire `BH1750` (`0x23`) onto `GPIO 21/22` and run `pio run -d firmware -e bench_i2c -t upload` — confirm **both `0x40` and `0x23`** appear.

   * Wire `DS18B20` (`GPIO 4` + `4.7 kΩ` pull-up) taped to the `18650` cell, and `Raindrop DO` to `GPIO 26`.

### Phase 2C — Wind Start-Up Optimization & Optional `CN3791` Upgrade

* **Wind Cut-In (`< 2 V` issue from Stage 1):** Because `MT3608` requires `~2.0 V` at node `W` to start, verify `D2` (`1N5819`) has `< 0.25 V` drop, keep fan/airflow aligned `15–20 cm` from the VAWT blades, and keep `C2 = 470 µF` directly before `MT3608 VIN+` to hold voltage steady through blade pulses.

* **Optional `CN3791 12 V MPPT` Swap:** Only switch to the `CN3791` if you rewire your two `5 V` solar panels **in SERIES (`~9–10 V` open-circuit)** and confirm `V_mp` under sun matches the `CN3791` divider resistor (`R8/R9`). If keeping the panels in parallel (`4.5 V` open-circuit), **stay on your proven Stage 1 `TP4056` path**.

### Phase 2D — Full Modular Firmware Cutover & 24-Hour Soak Test

1. Create `firmware/include/secrets.h` from `secrets.example.h` (never commit `secrets.h`).

2. Run native unit tests (`pio test -d firmware -e native`) and flash demo firmware:

   ```
   pio run -d firmware -e esp32dev_demo -t upload
   
   ```

3. Verify end-to-end on **`sehin.vercel.app` (Live Firebase mode)**:

   * Flashlight on LDR quadrants → servos step smoothly and detach (`0 mA` holding current).

   * Table fan on VAWT → live `mA`, `V`, `mW`, and `RPM` update on dashboard.

   * Wet finger on Raindrop pad → `RAIN ALERT` appears and solar gimbal parks flat (`90°/90°`).

   * Measure deep-sleep current with a multimeter (`GPIO 25 = LOW`), update `I_SLEEP_UA` in `config.h`, and complete a 24-hour soak test before switching back to `esp32dev_demo` for your final VTU viva.