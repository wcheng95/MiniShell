# T101 — ADC service and PWM loopback

Status: READY. Mini-IV S02. Follow AGENTS.md. T100 PWM implementation is on main; its analog stimulus has been exercised successfully, but remaining hardware acceptance checks are not yet reported.

## Scope
Add optional tail ADC API preserving all existing field offsets and version. Generic app-owned ADC handles, at least two simultaneous ADC1 channel handles (GPIO6 and GPIO5), with open/read/close, raw 12-bit results and optional calibrated millivolts with explicit validity. ADV uses ESP-IDF 5.5 oneshot and curve-fitting calibration; verify existing ADC unit ownership (including board/battery drivers) before allocating or sharing unit. Do not disrupt resident peripherals. Expose only verified application-facing ADC pins, initially GPIO6 (ADC1_CH5, EXT pin 5) and GPIO5 (ADC1_CH4, EXT pin 13); verify no attached Cap module or conflicting peripheral ownership. Coordinate exclusive physical pin claims with PWM and Digital I/O in all directions. Release resources on close/app exit, handle partial failure, no ADC2 or continuous DMA in scope. Linux unsupported or deterministic fake. No radio changes.

## Utility
Extend existing external pwm utility; preserve old invocation and behavior. Optional fourth argument ADC GPIO, e.g. pwm 4 10000 12 6. In loopback mode start PWM at zero; restrict duty to <= floor(7*2^bits/8) (and valid max); for S02 use 12 bits and code <=3584 only, after verifying actual input voltage and wiring. This is a test guard, not physical overvoltage protection. After duty change wait 200 ms using MiniShell time service, then sample ADC; command read repeats without changing duty. Report sample count, raw mean (retain fractional precision), min/max and calibrated mean mV if valid; 100 samples default spaced roughly 1 ms apart or otherwise demonstrably avoid coherent sampling of the 10 kHz ripple (e.g. 137 us spacing using suitable provider timing, or jittered millisecond intervals with measured timing caveat). Report actual sampling method; avoid pretending averaging removes systematic error. Use bounded integer accumulators and existing public APIs only. No automatic fitting, divider compensation, UI graph or DUT stage. On missing ADC service, reject optional loopback mode cleanly while preserving PWM-only behavior. Close both handles on all exits. Build resident and pwm.app.elf for WebFS.

## Tests
Host tests: API optional tail, unsupported calibration, bounds, two channels, pin conflicts both ways, failure/cleanup, parser, duty guard, legacy PWM invocation. Linux CTest, ADV firmware and external ELF build/inspection, old offsets. Check ESP-IDF ADC unit compatibility and report unresolved hardware issues. Architect compares BM869s measured voltage to ADC raw and calibrated results at codes 0,512,1024,1536,2048,2560,3072,3584, with actual ADC pin voltage checked and no full-scale PWM. Existing 10k/1uF RC unchanged. Document exact tests and commands in this packet, push one reviewable commit on codex/T101-adc-loopback. No hardware acceptance claims until reported.

## T100 cleanup follow-up (2026-12-12)
Hardware report: PWM quit returns to shell but prints `pwm: close failed`; architect confirms GPIO4 goes low and PWM can be reopened normally. Identify the failing cleanup operation with diagnostic error codes, verify ESP-IDF timer pause/deconfigure requirements, and fix cleanup without masking errors or affecting backlight. Add regression coverage where feasible and repeat quit/reopen on hardware. T100 remains pending full hardware acceptance.

## Codex implementation handoff

Status: REVIEW. Commit reference: the commit containing this handoff on
`codex/T101-adc-loopback`; the SHA is supplied in the push handoff.

### Implementation summary and files changed

Added a size-checked optional ADC tail service with two app-owned handles,
12-bit raw results, per-sample calibrated-mV validity, and mutual GPIO exclusion
with Digital I/O and PWM. ADV permits only GPIO6 / ADC1_CH5 and GPIO5 /
ADC1_CH4. The existing `pwm` external app supports optional ADC loopback,
a 7/8 duty guard, settling, repeated reads and 100-sample summaries. Linux
continues to report the optional service unavailable.

Changes are in `include/minishell/api.h`, `core/minishell_services/`,
`platform/adv/adv_power.cpp`, `platform/adv/adv_backend.c`,
`platform/adv/adv_internal.h`, `apps/pwm/`, `tests/adc_service_test.c`,
`tests/pwm_utility_test.c`, `CMakeLists.txt`, `docs/api/adc-api.md`, and
`docs/README.md`.

### Behavior and invariants preserved

Existing public fields and API version retain their offsets. The old three-
argument PWM command does not require ADC. No radio application, persisted
format, ADC2, continuous DMA, divider compensation or analog design changed.
Output remains PWM-owned until close and ADC handles are closed on exit.
The ADV LEDC backlight timer/channel remain unchanged.

The ESP-IDF 5.5 oneshot driver rejects a second claim of the same ADC unit;
`adv_power.cpp` already lazily owns ADC1 channel 9 for GPIO10 battery reading.
Both users now share that resident unit handle, with separate channel settings
and curve-fitting handles. The battery's prior lazy lifetime is retained; when
the battery has not initialized, the unit is released after the last ADC app
handle. ESP-IDF's ESP32-S3 `soc/adc_channel.h` confirms GPIO6/channel 5 and
GPIO5/channel 4. MiniShell initializes `M5.Display.begin()`, not `M5.begin()`;
no other active ADC1 oneshot owner was found in the resident backend. The
connector locations are as specified in the task; the physical configuration
and absence of an attached Cap module cannot be verified from software.

### Tests and results

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed.
- `ctest --test-dir build-linux --output-on-failure` — 134/134 passed,
  including MiniFT8, Mini-CW, PWM and ADC tests. Following final utility test
  and size-check edits, `cmake --build build-linux -j4` and
  `ctest --test-dir build-linux -R '^(adc_service|pwm_service|pwm_utility)$' --output-on-failure`
  passed 3/3.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv build`
  — passed after final resident changes.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv/elf_apps/pwm elf`
  — passed after final utility changes; `python3 tests/minicw_elf_inspect.py
  platform/adv/elf_apps/pwm/build/pwm.app.elf` passed with only `mini_api_get`
  imported and loader section/relocation alignment verified.
- Compared host C `offsetof` values for every existing `mini_api_t` field
  including PWM against `git show main:include/minishell/api.h`; identical.
  No existing ELF was run on the modified firmware on hardware.

### Hardware/manual validation and risks

Flash the resident firmware and install the built `pwm.app.elf` through WebFS
as `/flash/apps/pwm.elf`. Verify the EXT connector wiring, no Cap module or
other conflicting attachment, and actual voltage at the ADC pin before use.
The 3584-code ceiling for 12 bits is a test guard, not overvoltage protection.
Use the unchanged 10 kΩ/1 µF RC, and compare BM869s voltage with raw and
calibrated results at 0, 512, 1024, 1536, 2048, 2560, 3072 and 3584.
Confirm battery reading before and after application use, both channel claims,
cleanup and no backlight regression. No hardware acceptance is claimed.

Sample starts target at least 137 µs apart using the MiniShell monotonic clock;
the utility reports observed minimum/maximum start spacing. ADV uses
`esp_timer_get_time()`; scheduler and ADC conversion jitter can change timing,
so physical timing and residual ripple must be measured. Averaging does not
remove systematic errors. Calibration may be unavailable or inaccurate near
range limits, and measured mV must not be treated as a safety limit.

## T100 PWM close follow-up implementation

The T101 branch was rebased onto main `ca1b274`, retaining the ADC work and
this packet's hardware report. The pre-fix ADV cleanup called `ledc_stop()`
for channel 0, then asked `ledc_timer_config()` to deconfigure timer 0 without
pausing that timer. In ESP-IDF 5.5, `ledc_stop()` stops the channel output but
does not pause its timer; `ledc_timer_del()` returns
`ESP_ERR_INVALID_STATE` (0x103) when the configured timer is still running.
That identifies timer deconfiguration as the failure predicted by the driver
contract and is consistent with the reported low pin and successful reopen.
The original hardware report did not include an operation-specific error code,
so physical confirmation of the diagnosis remains outstanding.

Cleanup now stops the channel low, restores GPIO low, pauses timer 0, and then
deconfigures it. Each fallible operation logs its name, hexadecimal ESP-IDF
error code and error name to the ADV diagnostic log; cleanup still attempts the
remaining steps and returns an error if any operation fails. Backlight timer 3
and channel 7 are untouched. Added `platform/adv/adv_pwm_cleanup.h` and
`tests/adv_pwm_cleanup_test.c`; the test checks order, two successive cleanup
sequences, per-operation failures, diagnostic identification, and propagation
of a timer deconfigure error after a failed pause.

Revalidation after rebase and fix:

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed.
- `ctest --test-dir build-linux --output-on-failure` — 135/135 passed. After
  strengthening the cleanup diagnostic assertion, `cmake --build build-linux
  -j4 && ctest --test-dir build-linux -R '^adv_pwm_cleanup$' --output-on-failure`
  passed 1/1.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv build`
  — passed; `idf.py -C platform/adv/elf_apps/pwm elf` passed and
  `python3 tests/minicw_elf_inspect.py platform/adv/elf_apps/pwm/build/pwm.app.elf`
  passed with the sole `mini_api_get` import and valid loader alignment.
- Compared all prior `mini_api_t` field offsets including PWM against
  `git show origin/main:include/minishell/api.h` with the host C compiler;
  all matched. Remote `main` was verified at `ca1b274` before push.

Hardware still needs to repeat PWM quit and reopen, verify GPIO4 low and no
close error, and check backlight behavior. Capture ADV diagnostic logs if any
cleanup operation reports an error. The ADC loopback and other hardware checks
listed above also remain outstanding; no new hardware acceptance is claimed.
