#pragma once
// ============================================================
//  SEHIN — live_tracker.h
//  One-axis (front/back tilt) light tracker.
//  Two LDR modules (AO) at the front and back edges of the panel,
//  one MG90S servo tilting the panel.
//
//  Geometry:
//    servo = ANGLE_BEHIND                      -> panel at max-behind
//    servo = ANGLE_BEHIND +/- BEHIND_TO_HORIZ  -> panel horizontal
//    horizontal + FORWARD_TRAVEL               -> max forward
// ============================================================
#include <Arduino.h>
#include "../../include/pins.h"

#ifndef LIVE_TRACKER
#define LIVE_TRACKER 1          // 1 = use this tracker, 0 = leave it out of the build
#endif

// ── Pins (mirrored from pins.h) ──────────────────────────────
#define TRK_PIN_LDR_FRONT   PIN_LDR_NORTH   // GPIO 32: LDR module 1 AO
#define TRK_PIN_LDR_BACK    PIN_LDR_SOUTH   // GPIO 33: LDR module 2 AO
#define TRK_PIN_SERVO       PIN_SERVO_AZ    // GPIO 18: MG90S signal (orange)

// ── Panel geometry ───────────────────────────────────────────
#define TRK_ANGLE_BEHIND    90.0f   // servo angle at the max-behind position
#define TRK_BEHIND_TO_HORIZ 47.0f   // panel travel from max-behind to horizontal (45-50)
#define TRK_FORWARD_TRAVEL  45.0f   // how far forward of horizontal the panel may tilt
#define TRK_FWD_SIGN        (+1)    // +1: servo angle rises as the panel tilts forward; -1: falls

// ── Tracking behaviour ───────────────────────────────────────
#define TRK_DEADBAND        0.065f  // |diff| above this starts tracking (rejects room bias)
#define TRK_DEADBAND_STOP   0.035f  // |diff| below this stops & settles servo (hysteresis)
#define TRK_GAIN            18.0f   // responsive degrees per update when lit
#define TRK_MAX_STEP        5.0f    // max degrees per update
#define TRK_MIN_TOTAL       300     // combined brightness below this (very dark) -> hold
#define TRK_UPDATE_MS       40
#define TRK_BURST_MS        6000    // sleep-mode builds: how long to track after each wake

#if LIVE_TRACKER

class LiveTracker {
public:
    // coldStart = true : assume panel is at max-behind, calibrate sensors, ramp to horizontal
    //                    (unless allowServoMove is false due to low battery / brownout)
    // coldStart = false: continue from savedTiltDeg / savedGain (after deep sleep)
    void  begin(bool coldStart, float savedTiltDeg, float savedGain, bool allowServoMove = true);
    void  startTask();                 // always-awake builds: track in the background
    void  trackFor(uint32_t ms);       // sleep builds: track for a short burst
    void  parkHorizontal();            // ramp panel flat (0 deg tilt) and lock remote park
    void  forceTrack();                // clear remote/rain park & resume tracking
    void  setParkedState(bool p) { remoteParked_ = p; }
    void  setRaining(bool raining);    // parks flat while wet; resumes when dry
    void  detach();                    // stop servo pulses (before deep sleep)
    void  step();                      // one sensor read + one servo update
    void  handleSerial();              // test commands over the serial monitor
    void  setEnabled(bool en);

    float tiltDeg()    const;          // panel tilt vs horizontal, + = forward
    float servoAngle() const { return angle_; }
    float gain()       const { return gainF_; }
    float diff()       const { return diff_; }
    float frontLight() const { return bF_; }
    float backLight()  const { return bB_; }
    bool  holding()    const;
    bool  isParked()   const { return remoteParked_ || rainParked_; }
    bool  isRemoteParked() const { return remoteParked_; }

private:
    void  computeGeometry();
    void  calibrate();
    void  attachServo();
    void  moveTo(float a);
    void  rampTo(float target);
    float brightness(int raw) const { return brightIsHigh_ ? (float)raw : 4095.0f - raw; }

    int     fwdSign_      = TRK_FWD_SIGN;
    int     direction_    = +1;        // -1 if the front/back sensors are swapped
    bool    brightIsHigh_ = false;     // true if AO voltage rises with more light
    bool    enabled_      = true;      // battery / safety permission
    bool    tracking_     = true;      // user pause (serial 'p')
    bool    remoteParked_ = false;     // remote web / Telegram park lock
    bool    rainParked_   = false;     // rain sensor park lock
    bool    moving_       = false;     // hysteresis state
    bool    attached_     = false;
    volatile bool busy_   = false;     // prevents dual-core step() during rampTo()
    int     lastWritten_  = -1;
    uint8_t idleTicks_    = 0;         // ticks held inside deadband before detaching
    float   angle_        = TRK_ANGLE_BEHIND;
    float   angleHome_    = TRK_ANGLE_BEHIND + TRK_FWD_SIGN * TRK_BEHIND_TO_HORIZ;
    float   angleLo_      = TRK_ANGLE_BEHIND, angleHi_ = 175.0f;
    float   emaF_ = 0, emaB_ = 0, bF_ = 0, bB_ = 0, diff_ = 0;
    float   gainF_        = 1.0f;
};

#endif  // LIVE_TRACKER
