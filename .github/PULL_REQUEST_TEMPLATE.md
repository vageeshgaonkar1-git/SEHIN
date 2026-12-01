## Summary
<!-- Describe what this PR does in 2–3 sentences. -->

## Changes
- [ ] Firmware module(s) modified:
- [ ] Tests added/updated:
- [ ] Dashboard changes:

## Checklist
- [ ] Pinout matches `firmware/include/pins.h` (no hardcoded GPIOs)
- [ ] All new constants go through `config.h` with `#ifndef` guard
- [ ] Builds without warnings: `pio run -d firmware -e esp32dev`
- [ ] Demo build passes: `pio run -d firmware -e esp32dev_demo`
- [ ] Native tests pass: `pio test -d firmware -e native`
- [ ] Bench-tested on hardware (or note why not applicable)
- [ ] No `secrets.h` or `config.js` committed
- [ ] Reviewed by a different team member (see §8.2 cross-review rule)

## Stage verification
<!-- Tick which bring-up stages were re-run after this change -->
- [ ] Stage 0 — I2C scan passes
- [ ] Stage 1 — module under test behaves per pass criteria
- [ ] Stage 2 — sleep current not regressed (if power path touched)
- [ ] Stage 3 — demo cycle completes end-to-end (if comms touched)

## Notes for reviewer
<!-- Anything non-obvious, trade-offs made, known issues -->
