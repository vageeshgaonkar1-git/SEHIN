// ============================================================
//  SEHIN — solar_tracker.cpp
// ============================================================

#include "solar_tracker.h"
#include <Arduino.h>
#include "../../include/pins.h"
#include "../../include/config.h"

#if ENABLE_SOLAR_TRACKER
#include <ESP32Servo.h>
static Servo g_servo_az;
static Servo g_servo_el;

// ── LDR read (8-sample average, polarity + offset corrected) ─
void SolarTracker::readLdrs(int& N, int& S, int& E, int& W) {
    // SENS_PWR already HIGH at this point (driven in main.cpp)
    int sN=0, sS=0, sE=0, sW=0;
    for (int i = 0; i < 8; i++) {
        sN += analogRead(PIN_LDR_NORTH);
        sS += analogRead(PIN_LDR_SOUTH);
        #if ENABLE_DUAL_AXIS
        sE += analogRead(PIN_LDR_EAST);
        sW += analogRead(PIN_LDR_WEST);
        #endif
        delayMicroseconds(500);
    }
    int avgN = sN / 8;
    int avgS = sS / 8;
    int avgE = sE / 8;
    int avgW = sW / 8;
    #if LDR_ACTIVE_LOW
    // LM393 modules output lower ADC when brighter → invert so higher = brighter
    avgN = 4095 - avgN;
    avgS = 4095 - avgS;
    #if ENABLE_DUAL_AXIS
    avgE = 4095 - avgE;
    avgW = 4095 - avgW;
    #endif
    #endif
    N = avgN - LDR_OFFSET_N;
    S = avgS - LDR_OFFSET_S;
    #if ENABLE_DUAL_AXIS
    E = avgE - LDR_OFFSET_E;
    W = avgW - LDR_OFFSET_W;
    #else
    E = 0;
    W = 0;
    #endif
}

// ── Rail control ─────────────────────────────────────────────
void SolarTracker::railOn() {
    #if PIN_SERVO_SW >= 0
    pinMode(PIN_SERVO_SW, OUTPUT);
    digitalWrite(PIN_SERVO_SW, HIGH);
    delay(20);   // allow high-side switch + cap to settle
    #endif
}

void SolarTracker::railOff() {
    // Detach servos and set signal pins high-Z before switching off
    if (g_servo_az.attached()) g_servo_az.detach();
    #if ENABLE_DUAL_AXIS
    if (g_servo_el.attached()) g_servo_el.detach();
    pinMode(PIN_SERVO_EL, INPUT);
    #endif
    pinMode(PIN_SERVO_AZ, INPUT);
    #if PIN_SERVO_SW >= 0
    digitalWrite(PIN_SERVO_SW, LOW);
    #endif
}

// ── Move one servo ───────────────────────────────────────────
float SolarTracker::moveServo(uint8_t pin, float cur, float target,
                               float mn, float mx) {
    target = constrain(target, mn, mx);
    Servo& sv = (pin == PIN_SERVO_AZ) ? g_servo_az : g_servo_el;
    if (!sv.attached()) sv.attach(pin);
    sv.write(static_cast<int>(target));
    delay(SERVO_SETTLE_MS);
    sv.detach();
    pinMode(pin, INPUT);
    return target;
}

// ── Park ─────────────────────────────────────────────────────
void SolarTracker::park() {
    Serial.println("[TRACKER] Parking panel (rain/storm)");
    railOn();
    moveServo(PIN_SERVO_AZ, 0, PARK_AZ_DEG, AZ_MIN_DEG, AZ_MAX_DEG);
    #if ENABLE_DUAL_AXIS
    moveServo(PIN_SERVO_EL, 0, PARK_EL_DEG, EL_MIN_DEG, EL_MAX_DEG);
    #endif
    railOff();
}

// ── Go home (dusk) ───────────────────────────────────────────
void SolarTracker::goHome() {
    if (_home_done_tonight) return;
    Serial.println("[TRACKER] Dusk-home: moving to east-facing pose");
    railOn();
    moveServo(PIN_SERVO_AZ, 0, HOME_AZ_DEG, AZ_MIN_DEG, AZ_MAX_DEG);
    #if ENABLE_DUAL_AXIS
    moveServo(PIN_SERVO_EL, 0, HOME_EL_DEG, EL_MIN_DEG, EL_MAX_DEG);
    #endif
    railOff();
    _home_done_tonight = true;
}

// ── Main update ──────────────────────────────────────────────
void SolarTracker::update(const EnvSnapshot& env,
                           const PowerSnapshot& power,
                           SleepTier tier,
                           float& az, float& el,
                           bool can_move,
                           uint32_t vawt_rpm) {
    (void)power;
    // ── Dusk-home check ──────────────────────────────────────
    #if ENABLE_DUSK_HOME
    if (env.lux < LUX_NIGHT && !_home_done_tonight) {
        if (can_move) goHome();
        az = HOME_AZ_DEG;
        el = HOME_EL_DEG;
        return;
    }
    if (env.lux >= LUX_NIGHT * 4.0f) {
        _home_done_tonight = false;   // new day
    }
    #endif

    // ── Rain / wind stow ────────────────────────────────────
    if (env.raining) {
        if (can_move) park();
        az = PARK_AZ_DEG;
        el = PARK_EL_DEG;
        return;
    }
    #if WIND_STOW_RPM > 0
    if (vawt_rpm >= WIND_STOW_RPM) {
        Serial.printf("[TRACKER] High wind (%lu RPM >= %d) — stowing\n",
                      (unsigned long)vawt_rpm, (int)WIND_STOW_RPM);
        if (can_move) park();
        az = PARK_AZ_DEG;
        el = PARK_EL_DEG;
        return;
    }
    #else
    (void)vawt_rpm;
    #endif

    // ── Gating ───────────────────────────────────────────────
    bool tier_ok = (tier <= SleepTier::ECO) ||
                   (tier == SleepTier::LOW_POWER);  // recovery step in T4
    if (!can_move || !tier_ok || env.lux < LUX_MIN_TRACK) return;

    // ── Dead-band step algorithm ─────────────────────────────
    int N, S, E, W;
    readLdrs(N, S, E, W);

    #if ENABLE_DUAL_AXIS
    int err_az = AZ_SIGN * (E - W);
    int err_el = EL_SIGN * (N - S);
    #else
    // Single-axis mode: 2 wired LDRs on GPIO 32 (Left) & GPIO 33 (Right) drive Azimuth
    int err_az = AZ_SIGN * (N - S);
    int err_el = 0;
    #endif

    Serial.printf("[TRACKER] LDR N=%d S=%d E=%d W=%d | err_az=%d err_el=%d\n",
                  N, S, E, W, err_az, err_el);

    bool moved = false;
    for (int step = 0; step < MAX_STEPS_PER_WAKE; step++) {
        bool az_move = abs(err_az) > LDR_DEADBAND;
        bool el_move = abs(err_el) > LDR_DEADBAND;
        if (!az_move && !el_move) break;

        if (az_move) {
            railOn();
            float new_az = az + (err_az > 0 ? TRACK_STEP_DEG : -TRACK_STEP_DEG);
            az = moveServo(PIN_SERVO_AZ, az, new_az, AZ_MIN_DEG, AZ_MAX_DEG);
            railOff();
            moved = true;
        }
        if (el_move) {
            railOn();
            float new_el = el + (err_el > 0 ? TRACK_STEP_DEG : -TRACK_STEP_DEG);
            el = moveServo(PIN_SERVO_EL, el, new_el, EL_MIN_DEG, EL_MAX_DEG);
            railOff();
            moved = true;
        }

        // Re-read LDRs after move
        if (step < MAX_STEPS_PER_WAKE - 1) {
            delay(50);
            readLdrs(N, S, E, W);
            #if ENABLE_DUAL_AXIS
            err_az = AZ_SIGN * (E - W);
            err_el = EL_SIGN * (N - S);
            #else
            err_az = AZ_SIGN * (N - S);
            err_el = 0;
            #endif
        }
    }

    if (moved) {
        Serial.printf("[TRACKER] New pose: az=%.1f° el=%.1f°\n", az, el);
    }
}

#else  // ENABLE_SOLAR_TRACKER == 0 (disabled or using LiveTracker)

void SolarTracker::readLdrs(int& N, int& S, int& E, int& W) {
    N = S = E = W = 0;
}

void SolarTracker::railOn()  {}

void SolarTracker::railOff() {
    pinMode(PIN_SERVO_AZ, INPUT);
}

float SolarTracker::moveServo(uint8_t pin, float cur, float target, float mn, float mx) {
    (void)target; (void)mn; (void)mx;
    pinMode(pin, INPUT);
    return cur;
}

void SolarTracker::park() {
    pinMode(PIN_SERVO_AZ, INPUT);
    Serial.println("[TRACKER] Disabled (ENABLE_SOLAR_TRACKER=0) — ignoring park");
}

void SolarTracker::goHome() {
    pinMode(PIN_SERVO_AZ, INPUT);
}

void SolarTracker::update(const EnvSnapshot& env, const PowerSnapshot& power,
                           SleepTier tier, float& az, float& el,
                           bool can_move, uint32_t vawt_rpm) {
    (void)env; (void)power; (void)tier; (void)az; (void)el;
    (void)can_move; (void)vawt_rpm;
    pinMode(PIN_SERVO_AZ, INPUT);
}

#endif
