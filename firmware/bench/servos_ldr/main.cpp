// ============================================================
//  SEHIN — bench/servos_ldr
//  Stage 1: LDR live reading + tracker step + servo supply test.
//  Flash with:  pio run -e bench_servos -t upload
//  Serial monitor at 115200. Commands:
//    'p' — park,  'h' — home,  'r' — read LDRs,
//    '+'/'-' — nudge AZ,  'u'/'d' — nudge EL
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <ESP32Servo.h>
#include "../../include/pins.h"
#include "../../include/config.h"

static Servo g_az, g_el;
static float g_az_pos = 90, g_el_pos = 90;

void railOn()  {
    #if PIN_SERVO_SW >= 0
    pinMode(PIN_SERVO_SW, OUTPUT);
    digitalWrite(PIN_SERVO_SW, HIGH);
    #endif
    delay(20);
}

void railOff() {
    if (g_az.attached()) g_az.detach();
    if (g_el.attached()) g_el.detach();
    pinMode(PIN_SERVO_AZ, INPUT);
    pinMode(PIN_SERVO_EL, INPUT);
    #if PIN_SERVO_SW >= 0
    digitalWrite(PIN_SERVO_SW, LOW);
    #endif
}

void moveTo(float az, float el) {
    az = constrain(az, AZ_MIN_DEG, AZ_MAX_DEG);
    el = constrain(el, EL_MIN_DEG, EL_MAX_DEG);
    railOn();
    g_az.attach(PIN_SERVO_AZ); g_az.write((int)az); delay(SERVO_SETTLE_MS);
    g_az.detach(); pinMode(PIN_SERVO_AZ, INPUT);
    #if ENABLE_DUAL_AXIS
    g_el.attach(PIN_SERVO_EL); g_el.write((int)el); delay(SERVO_SETTLE_MS);
    g_el.detach(); pinMode(PIN_SERVO_EL, INPUT);
    #endif
    railOff();
    g_az_pos = az; g_el_pos = el;
    Serial.printf("Moved to AZ=%.0f EL=%.0f\n", az, el);
}

void readLdrs() {
    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, HIGH);
    #endif
    delay(SENSOR_SETTLE_MS);
    int N=0, S=0, E=0, W=0;
    for (int i=0; i<8; i++) {
        N += analogRead(PIN_LDR_NORTH);
        S += analogRead(PIN_LDR_SOUTH);
        #if ENABLE_DUAL_AXIS
        E += analogRead(PIN_LDR_EAST);
        W += analogRead(PIN_LDR_WEST);
        #endif
        delayMicroseconds(500);
    }
    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, LOW);
    #endif
    int avgN = N / 8, avgS = S / 8, avgE = E / 8, avgW = W / 8;
    #if LDR_ACTIVE_LOW
    avgN = 4095 - avgN;
    avgS = 4095 - avgS;
    #if ENABLE_DUAL_AXIS
    avgE = 4095 - avgE;
    avgW = 4095 - avgW;
    #endif
    #endif
    #if ENABLE_DUAL_AXIS
    int err_az = AZ_SIGN * (avgE - avgW);
    int err_el = EL_SIGN * (avgN - avgS);
    #else
    int err_az = AZ_SIGN * (avgN - avgS);
    int err_el = 0;
    #endif
    Serial.printf("LDR N=%d S=%d E=%d W=%d | err_az=%d err_el=%d\n",
                  avgN, avgS, avgE, avgW, err_az, err_el);
}

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("=== SEHIN Servo+LDR bench ===");
    Serial.println("Commands: p=park  h=home  r=read  +/-=AZ  u/d=EL");

    #if PIN_SERVO_SW >= 0
    pinMode(PIN_SERVO_SW,  OUTPUT);
    #endif
    #if PIN_SENS_PWR >= 0
    pinMode(PIN_SENS_PWR,  OUTPUT);
    #endif
    #if PIN_SERVO_SW >= 0
    digitalWrite(PIN_SERVO_SW, LOW);
    #endif
    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, LOW);
    #endif

    analogSetAttenuation(ADC_11db);
    Serial.println("Ready.");
}

void loop() {
    if (!Serial.available()) return;
    char c = Serial.read();

    switch (c) {
        case 'p': moveTo(PARK_AZ_DEG, PARK_EL_DEG); break;
        case 'h': moveTo(HOME_AZ_DEG, HOME_EL_DEG); break;
        case 'r': readLdrs(); break;
        case '+': moveTo(g_az_pos + TRACK_STEP_DEG, g_el_pos); break;
        case '-': moveTo(g_az_pos - TRACK_STEP_DEG, g_el_pos); break;
        case 'u': moveTo(g_az_pos, g_el_pos + TRACK_STEP_DEG); break;
        case 'd': moveTo(g_az_pos, g_el_pos - TRACK_STEP_DEG); break;
        default: break;
    }
}
