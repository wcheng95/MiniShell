# T102 — PWM-based ADC relative self-calibration

Status: READY (2026-12-12). Follow AGENTS.md. Base on current main including T101. Mini-IV S02 experiment only; no resident firmware/API changes. Architect reported GPIO6 at PWM 2048: BM869s 1.6808 V, ESP-IDF calibrated mean 1.66745 V. Skip dedicated noise evaluation.

## Design
Extend external pwm utility with explicit cal command in loopback mode, only for characterized configuration GPIO4, 10 kHz requested, 12 bits, ADC GPIO6 or GPIO5 (separate session/table for each; verify wiring before running). Keep existing duty guard (3584 maximum), PWM-only and read behavior. User must confirm actual ADC input is within safe range before running. No 4095 sweep with ADC connected.

Sweep 29 points at codes 0,128,...,3584, wait at least 200 ms per point, average 100 ADC raw readings using existing timing method. Use reference in microvolts derived from S01 BM869s endpoints: Vref_uV = -700 + round(3361600 * code / 4095), with signed/wide intermediates. Label this a relative calibration against previously measured PWM transfer, not a precision reference. Zero reference slightly negative is measurement offset, not a claim that GPIO generates negative voltage; clamp corrected physical voltage to zero if needed and document choice. PWM supply changes and ADC loading may invalidate transfer.

Build a bounded RAM-only lookup table mapping averaged raw ADC code (retain fractional precision, e.g. sum of 100 samples) to reference microvolts. Piecewise linear interpolation; detect duplicate/nonmonotonic raw points, saturation and dead zones; do not divide by zero or claim calibration in ambiguous regions. Reject invalid table or explicitly mark affected ranges unavailable; no extrapolation beyond supported range. Preserve ESP-IDF calibrated mean and raw mean, add corrected voltage clearly labeled. Never use requested PWM code as corrected ADC output: correction must be a function of the actual ADC reading alone. No persistent storage or automatic calibration at startup. Recalibrate explicitly after power/setup changes.

On success restore previous guarded duty and settle before displaying readings; on failure discard new table and drive duty zero (report failure if unable). Do not expose partially built table. Keep current 100 sample min/max diagnostics unchanged; no additional noise analysis. Provide cal status or clear if useful but avoid unnecessary UI. Keep ELF import restrictions and bounded stack/storage; no float printf dependency.

## Acceptance
Host tests for interpolation at knots and between knots, monotonic/duplicate/saturation handling, out-of-range behavior, signed reference and overflow, failure cleanup, restored duty, and legacy behavior. Run Linux CTest and external PWM ELF build and inspection. No resident rebuild required for deployment because API unchanged. Architect uploads pwm.app.elf as /flash/apps/pwm.elf via WebFS, runs pwm 4 10000 12 6 then cal, and compares corrected and original readings against BM869s at non-knot codes e.g. 576, 1088, 2112, 3136, 3520. Check midpoint 2048 again for continuity, but not as independent validation. No fixed accuracy guarantee until measured. Record exact commands/results and push one reviewable commit on codex/T102-adc-self-calibration. Do not claim hardware acceptance.

No ADC service changes, radio changes, op-amp selection, CT-02 changes or noise study.

## Codex implementation handoff

Status: REVIEW, with the Linux Serial test failure below requiring supervisor
attention. Commit reference: the commit containing this handoff on
`codex/T102-adc-self-calibration`; the SHA is supplied with the push.

### Implementation summary and files changed

`apps/pwm/pwm.c` adds a confirmed `cal` command only for the characterized
PWM4/10 kHz/12-bit and ADC5 or ADC6 session. It sweeps 29 guarded points,
settles and samples each, constructs a session-local table from 100-sample raw
sums, restores and settles the prior duty before publishing the result, and
shows corrected microvolts alongside existing raw and ESP-IDF results. A failed
attempt invalidates the table and attempts duty zero; inability to do so is
reported and closes the session. The table is never shared between sessions.

`apps/pwm/pwm_cal.c` and `.h` implement bounded integer reference generation
and interpolation. Clipped endpoint points are excluded and their raw ranges
are not extrapolated; any clipped interior point, duplicate or nonmonotonic raw
mean rejects the table. Negative corrected physical voltage is clamped to zero.
The S01 transfer is a relative reference; supply and loading changes can make
it stale. `apps/pwm/README.md` describes operation and limits. External ELF
build files include the local calibration code, local `memcpy`, and compiler
runtime division support. `tests/pwm_cal_test.c`, `tests/pwm_utility_test.c`
and `CMakeLists.txt` cover interpolation and interactive behavior.

### Behavior and invariants preserved

Existing PWM-only and loopback `read` behavior, the 3584 duty ceiling, raw
mean/min/max, and ESP-IDF calibrated output remain. Corrected voltage is a
function of the actual sampled ADC mean, never the current requested duty.
Calibration requires explicit confirmation; no data is persisted. No resident
firmware or public API, radio code, analog design, or noise study was changed.

### Tests and results

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed after
  correcting an intermediate test-source indentation build error.
- `ctest --test-dir build-linux --output-on-failure` — **135/136 passed**.
  Existing `linux_serial_unit` failed at `tests/linux_serial_test.c:67`: its
  filled-PTY write expected timeout and zero bytes. Repeating the test five
  times without tracing failed at the same assertion, including outside the
  sandbox. `strace -o /tmp/t102-serial-strace.log -e trace=write,poll,ioctl
  build-linux/linux_serial_unit` passed; the traced run observed `EAGAIN`, a
  20 ms poll timeout, then `EAGAIN`. This suggests timing sensitivity, but does
  not establish the untraced failure's cause. No serial code or test changed.
- After final changes, `cmake --build build-linux -j4 && ctest --test-dir
  build-linux -R '^pwm_(utility|cal)$' --output-on-failure` — 2/2 passed.
  Tests include all knots, between-knot interpolation, bounds, signed and
  overflow cases, clipping/duplicates/nonmonotonicity, confirmation, restore,
  failure-to-zero, failed zero, table invalidation and legacy invocation.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C
  platform/adv/elf_apps/pwm elf` — passed. `python3
  tests/minicw_elf_inspect.py platform/adv/elf_apps/pwm/build/pwm.app.elf`
  passed: sole import `mini_api_get`, 71 loader-mapped relocations and aligned
  sections. An intermediate inspection detected compiler-generated `memcpy`;
  adding it to the ELF-local routines resolved the unsupported import.
- No resident build is required for this external-only task.

### Hardware/manual validation and risks

Upload the generated `pwm.app.elf` to `/flash/apps/pwm.elf` via WebFS. Check
ADC input voltage and wiring, run `pwm 4 10000 12 6`, enter `cal` and confirm,
then compare corrected and original values with BM869s at non-knot codes 576,
1088, 2112, 3136 and 3520. Check 2048 for continuity, not independent
validation. Do not use code 4095 with ADC connected. Verify GPIO5 separately
if used. Results, clipping limits, supply/loading dependence, calibration
accuracy and the timing of real samples are unverified on hardware. No accuracy
or hardware acceptance is claimed.
