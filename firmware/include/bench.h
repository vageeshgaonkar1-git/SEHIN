#pragma once
// ============================================================
//  SEHIN — bench.h  (BENCH / CONTINUOUS TESTING OPTIONS)
//  Defaults are 0 so field / demo builds use deep sleep.
//  Use [env:esp32dev_bench] in platformio.ini (or set to 1)
//  to run continuously on USB / 5V bench power without sleep.
// ============================================================

// 1 = ignore the low-battery cutoff and keep OLED / comms awake
#ifndef BENCH_TEST
#define BENCH_TEST          0
#endif

// 1 = never deep-sleep; run the sensor cycle in loop() and keep Wi-Fi connected
#ifndef BENCH_CONTINUOUS
#define BENCH_CONTINUOUS    0
#endif

// Time between sensor readings in continuous mode (milliseconds)
#ifndef BENCH_PERIOD_MS
#define BENCH_PERIOD_MS     3000
#endif

// Upload to Firebase on every Nth reading (each upload takes a few seconds).
// 1 = every reading, 3 = every third reading, etc.
#ifndef BENCH_UPLOAD_EVERY
#define BENCH_UPLOAD_EVERY  3
#endif
