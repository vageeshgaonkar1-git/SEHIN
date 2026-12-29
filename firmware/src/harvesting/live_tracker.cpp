// ============================================================
//  SEHIN — live_tracker.cpp
// ============================================================
#include "live_tracker.h"

#if LIVE_TRACKER

#include <ESP32Servo.h>

static Servo s_servo;

// ── helpers ──────────────────────────────────────────────────
void LiveTracker::computeGeometry() {
    angleHome_ = TRK_ANGLE_BEHIND + fwdSign_ * TRK_BEHIND_TO_HORIZ;
    float fwdLimit = angleHome_ + fwdSign_ * TRK_FORWARD_TRAVEL;
    fwdLimit = constrain(fwdLimit, 5.0f, 175.0f);       // stay off the servo's hard ends
    angleLo_ = min((float)TRK_ANGLE_BEHIND, fwdLimit);
    angleHi_ = max((float)TRK_ANGLE_BEHIND, fwdLimit);
    Serial.printf("[TRK] geometry: fwdSign=%+d behind=%.0f horizontal=%.0f forward limit=%.0f\n",
                  fwdSign_, (float)TRK_ANGLE_BEHIND, angleHome_, fwdLimit);
}

float LiveTracker::tiltDeg() const { return fwdSign_ * (angle_ - angleHome_); }

bool LiveTracker::holding() const { return !moving_ && fabsf(diff_) <= TRK_DEADBAND; }

// Fast 16-sample average (~4 ms) to smooth 50/100 Hz flicker without sluggish lag
static int readAvg(int pin) {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) { sum += analogRead(pin); delayMicroseconds(200); }
    return (int)(sum / 16);
}

void LiveTracker::attachServo() {
    if (attached_) return;
    s_servo.setPeriodHertz(50);
    s_servo.attach(TRK_PIN_SERVO, 500, 2400);
    attached_    = true;
    lastWritten_ = -1;
}

void LiveTracker::moveTo(float a) {
    angle_ = constrain(a, angleLo_, angleHi_);
    attachServo();
    int deg = (int)lroundf(angle_);
    if (deg != lastWritten_) {
        s_servo.write(deg);
        lastWritten_ = deg;
    }
}

// Move slowly (about 1 degree per 15 ms) so the panel does not jerk
void LiveTracker::rampTo(float target) {
    busy_ = true;
    target = constrain(target, angleLo_, angleHi_);
    attachServo();
    while (fabsf(target - angle_) > 0.5f) {
        moveTo(angle_ + (target > angle_ ? 1.0f : -1.0f));
        delay(15);
    }
    moveTo(target);
    delay(200);
    detach();
    busy_ = false;
}

// Measure both sensors under uniform light and clamp gain so boot shadows don't skew it
void LiveTracker::calibrate() {
    float sf = 0, sb = 0;
    for (int i = 0; i < 12; i++) {
        sf += brightness(readAvg(TRK_PIN_LDR_FRONT));
        sb += brightness(readAvg(TRK_PIN_LDR_BACK));
        delay(10);
    }
    float bf = sf / 12.0f, bb = sb / 12.0f;
    float ratio = (bf > 100.0f && bb > 100.0f) ? (bb / bf) : 1.0f;
    gainF_ = constrain(ratio, 0.75f, 1.35f);
    emaF_ = bf; emaB_ = bb;
    Serial.printf("[TRK] calibrated: front=%.0f back=%.0f -> front gain=%.2f\n", bf, bb, gainF_);
}

// ── lifecycle ────────────────────────────────────────────────
void LiveTracker::begin(bool coldStart, float savedTiltDeg, float savedGain, bool allowServoMove) {
    analogSetPinAttenuation(TRK_PIN_LDR_FRONT, ADC_11db);
    analogSetPinAttenuation(TRK_PIN_LDR_BACK,  ADC_11db);
    pinMode(TRK_PIN_LDR_FRONT, INPUT);
    pinMode(TRK_PIN_LDR_BACK,  INPUT);

    computeGeometry();

    if (coldStart) {
        if (allowServoMove) {
            angle_ = TRK_ANGLE_BEHIND;
            attachServo();
            s_servo.write((int)lroundf(angle_));
            delay(450);
            rampTo(angleHome_);                    // tilt smoothly to horizontal, then detach
            delay(150);
        } else {
            angle_ = angleHome_;
            detach();
            Serial.println("[TRK] Low batt/brownout: skipped cold-boot servo sweep");
        }
        Serial.println("[TRK] calibrating - keep any torch OFF...");
        calibrate();
    } else {
        gainF_ = (savedGain >= 0.75f && savedGain <= 1.35f) ? savedGain : 1.0f;
        angle_ = constrain(angleHome_ + fwdSign_ * savedTiltDeg, angleLo_, angleHi_);
        emaF_ = brightness(readAvg(TRK_PIN_LDR_FRONT));
        emaB_ = brightness(readAvg(TRK_PIN_LDR_BACK));
    }
}

void LiveTracker::detach() {
    if (!attached_) return;
    s_servo.detach();
    pinMode(TRK_PIN_SERVO, OUTPUT);
    digitalWrite(TRK_PIN_SERVO, LOW);          // clean LOW idle (never leave servo signal floating)
    attached_    = false;
    lastWritten_ = -1;
}

void LiveTracker::setEnabled(bool en) {
    enabled_ = en;
    if (!en && attached_) {
        moving_ = false;
        detach();
    }
}

void LiveTracker::parkHorizontal() {
    remoteParked_ = true;
    moving_ = false;
    rampTo(angleHome_);
    Serial.println("[TRK] Parked horizontal (0 deg tilt — remote/manual park)");
}

void LiveTracker::forceTrack() {
    remoteParked_ = false;
    rainParked_   = false;
    tracking_     = true;
    enabled_      = true;
    moving_       = true;
    idleTicks_    = 0;
    Serial.println("[TRK] FORCE_TRACK: park cleared, tracking active");
}

void LiveTracker::setRaining(bool raining) {
    if (raining && !rainParked_) {
        rainParked_ = true;
        moving_ = false;
        rampTo(angleHome_);
        Serial.println("[TRK] Rain detected — parked horizontal (0 deg tilt)");
    } else if (!raining && rainParked_) {
        rainParked_ = false;
        Serial.println("[TRK] Rain cleared — tracking resumed");
    }
}

// ── one control step ─────────────────────────────────────────
void LiveTracker::step() {
    if (busy_) return;
    int rawF = readAvg(TRK_PIN_LDR_FRONT);
    int rawB = readAvg(TRK_PIN_LDR_BACK);
    emaF_ = 0.35f * emaF_ + 0.65f * brightness(rawF);   // responsive smoothing
    emaB_ = 0.35f * emaB_ + 0.65f * brightness(rawB);

    bF_ = emaF_ * gainF_;
    bB_ = emaB_;
    float total = bF_ + bB_;
    diff_ = (total > 1.0f) ? (bF_ - bB_) / total : 0.0f;

    if (!enabled_ || !tracking_ || isParked() || total <= TRK_MIN_TOTAL) {
        moving_ = false;
        detach();
        return;
    }

    float absDiff = fabsf(diff_);
    if (!moving_ && absDiff > TRK_DEADBAND) {
        moving_    = true;
        idleTicks_ = 0;
    } else if (moving_ && absDiff <= TRK_DEADBAND_STOP) {
        moving_    = false;
        idleTicks_ = 0;
    }

    if (moving_) {
        float stepDeg = constrain(TRK_GAIN * diff_, -TRK_MAX_STEP, TRK_MAX_STEP);
        float target  = constrain(angle_ + fwdSign_ * direction_ * stepDeg, angleLo_, angleHi_);
        if (fabsf(target - angle_) >= 0.5f) {
            moveTo(target);
            idleTicks_ = 0;
        } else {
            // Reached end-stop — let servo finish travel (~480 ms) then detach
            if (++idleTicks_ >= 12) {
                moving_ = false;
                detach();
            }
        }
    } else {
        if (attached_ && ++idleTicks_ >= 12) {
            detach();
        }
    }
}

// ── background task (always-awake builds) ────────────────────
static void trackerTask(void* arg) {
    LiveTracker* t = static_cast<LiveTracker*>(arg);
    for (;;) {
        t->step();
        vTaskDelay(pdMS_TO_TICKS(TRK_UPDATE_MS));
    }
}

void LiveTracker::startTask() {
    xTaskCreatePinnedToCore(trackerTask, "tracker", 4096, this, 2, nullptr, 1);
}

// ── burst tracking (sleep builds) ────────────────────────────
void LiveTracker::trackFor(uint32_t ms) {
    uint32_t t0 = millis();
    while (millis() - t0 < ms) {
        step();
        delay(TRK_UPDATE_MS);
    }
}

// ── serial test commands ─────────────────────────────────────
void LiveTracker::handleSerial() {
    while (Serial.available()) {
        char c = Serial.read();
        switch (c) {
            case 'd': direction_ = -direction_;
                      Serial.printf("[TRK] direction = %d\n", direction_); break;
            case 'b': tracking_ = false;
                      brightIsHigh_ = !brightIsHigh_;
                      calibrate();
                      tracking_ = true;
                      Serial.printf("[TRK] brightIsHigh = %d (torch OFF - recalibrated)\n", brightIsHigh_); break;
            case 'f': tracking_ = false;
                      fwdSign_ = -fwdSign_;
                      computeGeometry();
                      rampTo(angleHome_);
                      Serial.println("[TRK] forward direction flipped, panel sent to horizontal (paused)"); break;
            case 'c': calibrate();
                      Serial.println("[TRK] recalibrated (torch must be OFF)"); break;
            case 'h': tracking_ = false; rampTo(angleHome_);
                      Serial.println("[TRK] horizontal, tracking paused"); break;
            case 'p': tracking_ = !tracking_;
                      Serial.printf("[TRK] tracking = %d\n", tracking_); break;
            case '+': tracking_ = false; moveTo(angle_ + 5);
                      Serial.printf("[TRK] servo=%.0f tilt=%+.0f (paused)\n", angle_, tiltDeg()); break;
            case '-': tracking_ = false; moveTo(angle_ - 5);
                      Serial.printf("[TRK] servo=%.0f tilt=%+.0f (paused)\n", angle_, tiltDeg()); break;
            default: break;
        }
    }
}

#endif  // LIVE_TRACKER
