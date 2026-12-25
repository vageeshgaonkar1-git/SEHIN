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

bool LiveTracker::holding() const { return fabsf(diff_) <= TRK_DEADBAND; }

// Average many samples so 50/100 Hz lamp flicker does not matter
static int readAvg(int pin) {
    uint32_t sum = 0;
    for (int i = 0; i < 32; i++) { sum += analogRead(pin); delayMicroseconds(300); }
    return (int)(sum / 32);
}

void LiveTracker::moveTo(float a) {
    angle_ = constrain(a, angleLo_, angleHi_);
    if (attached_) s_servo.write((int)lroundf(angle_));
}

// Move slowly (about 1 degree per 15 ms) so the panel does not jerk
void LiveTracker::rampTo(float target) {
    target = constrain(target, angleLo_, angleHi_);
    while (fabsf(target - angle_) > 0.5f) {
        moveTo(angle_ + (target > angle_ ? 1.0f : -1.0f));
        delay(15);
    }
    moveTo(target);
}

// Measure both sensors under uniform light (torch off) and work out a gain that
// makes them read the same. After this only a real light difference moves the panel.
void LiveTracker::calibrate() {
    float sf = 0, sb = 0;
    for (int i = 0; i < 20; i++) {
        sf += brightness(readAvg(TRK_PIN_LDR_FRONT));
        sb += brightness(readAvg(TRK_PIN_LDR_BACK));
        delay(10);
    }
    float bf = sf / 20, bb = sb / 20;
    gainF_ = (bf > 50.0f && bb > 50.0f) ? (bb / bf) : 1.0f;
    emaF_ = bf; emaB_ = bb;
    Serial.printf("[TRK] calibrated: front=%.0f back=%.0f -> front gain=%.2f\n", bf, bb, gainF_);
}

// ── lifecycle ────────────────────────────────────────────────
void LiveTracker::begin(bool coldStart, float savedTiltDeg, float savedGain) {
    analogSetPinAttenuation(TRK_PIN_LDR_FRONT, ADC_11db);
    analogSetPinAttenuation(TRK_PIN_LDR_BACK,  ADC_11db);
    pinMode(TRK_PIN_LDR_FRONT, INPUT);
    pinMode(TRK_PIN_LDR_BACK,  INPUT);

    computeGeometry();

    s_servo.setPeriodHertz(50);
    s_servo.attach(TRK_PIN_SERVO, 500, 2400);
    attached_ = true;

    if (coldStart) {
        angle_ = TRK_ANGLE_BEHIND;             // assume panel starts at max-behind
        s_servo.write((int)lroundf(angle_));
        delay(600);
        rampTo(angleHome_);                    // then tilt up to horizontal, slowly
        delay(300);
        Serial.println("[TRK] calibrating - keep any torch OFF for 1 second...");
        calibrate();
    } else {
        gainF_ = (savedGain > 0.2f && savedGain < 5.0f) ? savedGain : 1.0f;
        angle_ = constrain(angleHome_ + fwdSign_ * savedTiltDeg, angleLo_, angleHi_);
        s_servo.write((int)lroundf(angle_));   // go straight back to where it was
        delay(200);
        emaF_ = brightness(readAvg(TRK_PIN_LDR_FRONT));
        emaB_ = brightness(readAvg(TRK_PIN_LDR_BACK));
    }
}

void LiveTracker::detach() {
    if (!attached_) return;
    s_servo.detach();
    pinMode(TRK_PIN_SERVO, INPUT);             // high-Z during deep sleep
    attached_ = false;
}

void LiveTracker::parkHorizontal() {
    parked_ = true;
    if (attached_) {
        rampTo(angleHome_);
    }
    Serial.println("[TRK] Parked horizontal (0 deg tilt)");
}

void LiveTracker::setRaining(bool raining) {
    if (raining && !parked_) {
        parkHorizontal();
    } else if (!raining && parked_) {
        parked_ = false;
        Serial.println("[TRK] Rain cleared — tracking resumed");
    }
}

// ── one control step ─────────────────────────────────────────
void LiveTracker::step() {
    int rawF = readAvg(TRK_PIN_LDR_FRONT);
    int rawB = readAvg(TRK_PIN_LDR_BACK);
    emaF_ = 0.6f * emaF_ + 0.4f * brightness(rawF);     // light smoothing
    emaB_ = 0.6f * emaB_ + 0.4f * brightness(rawB);

    // Compare the sensors AFTER matching their gain under uniform light:
    // tube light / daylight lights both the same -> diff ~ 0 -> panel stays still.
    bF_ = emaF_ * gainF_;
    bB_ = emaB_;
    float total = bF_ + bB_;
    diff_ = (total > 1.0f) ? (bF_ - bB_) / total : 0.0f;    // -1..+1, + = front brighter

    if (enabled_ && tracking_ && !parked_ && attached_ && total > TRK_MIN_TOTAL && fabsf(diff_) > TRK_DEADBAND) {
        float stepDeg = constrain(TRK_GAIN * diff_, -TRK_MAX_STEP, TRK_MAX_STEP);  // + = tilt forward
        moveTo(angle_ + fwdSign_ * direction_ * stepDeg);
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
