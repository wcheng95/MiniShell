# T100 — Hardware PWM service and external utility for Mini-IV S01

Status: READY (2026-12-12). Follow AGENTS.md and docs/README.md. Architect requested PWM characterization under MiniShell and WebFS deployment. No ADC implementation in this task.

## Scope
Add a generic optional hardware PWM service through the public API and an external ADV utility named pwm. Keep hardware LEDC mechanics in the ADV provider, not external ELF. Extend API structs by optional tail fields with struct_size checks; preserve existing offsets and existing app compatibility. Linux reports unsupported or provides a deterministic test double, never claims physical PWM.

## Ownership
Use one foreground-app-owned PWM handle initially. Coordinate pin ownership with Digital I/O; reject unavailable/shared/resident GPIOs and concurrent claims. Use existing exposed pin policy, initially test GPIO4 (verify physical connector and availability). Reserve LEDC timer/channel without disturbing existing peripherals. Use low-speed mode, verify clock and supported frequency/resolution; reject invalid combinations cleanly. Default duty zero; enforce 0..(2^bits-1). Stop/close/app exit drives low then releases resources safely. Handle partial initialization errors and repeated open/close. No changes to radio apps, configuration files, ADC or Mini-IV analog design.

## Utility
Because app resources are cleaned up on return, keep a foreground interactive session rather than persisting PWM between shell invocations. Proposed command:
    pwm 4 10000 12
Within utility: enter decimal duty code (0..4095), status, quit (or Esc); use existing Console/Input APIs. Show actual configured frequency, resolution and duty; distinguish reported setting from physical measurement. Allow duty to remain stable during bench measurements. No periodic updates, software PWM, or ADC loopback yet. Package pwm.elf with existing external-app build conventions. Install via WebFS at /flash/apps/pwm.elf after resident firmware with new service has been flashed once. Existing firmware must reject unsupported API cleanly.

## Verification
Add host tests for validation, optional capability/size checks, resource conflicts, cleanup and parser behavior; run Linux CTest and ADV build plus external ELF build. Record exact commands and results. Verify existing ELF compatibility and no MiniFT8/Mini-CW regressions. Architect measures GPIO4 at 10 kHz, 12 bits, codes 0/512/1024/2048/4095 and checks exit output safe; see AnaLab projects/Mini-IV/S01/README.md. No claim of hardware success until reported.

## Handoff
Codex implements on codex/T100-hardware-pwm, records files, tests, limitations and commit SHA here. Supervisor reviews before merge. ADC loopback is a separate future task. The proposed CLI and single-handle implementation are bounded initial design choices, not a permanent ABI guarantee.

## Codex implementation handoff

Status: REVIEW. Commit reference: the commit containing this handoff on
`codex/T100-hardware-pwm` (the commit SHA is supplied in the push handoff).

### Implementation summary and files changed

Added an optional tail PWM API and one app-owned service handle, sharing pin
claims with Digital I/O. ADV implements low-speed hardware PWM using APB,
LEDC timer 0 and channel 0; M5GFX's timer 3/channel 7 remains reserved for
backlight. `apps/pwm` provides an interactive external utility. Linux exposes
no PWM provider. The utility holds its setting until exit, reports the
configured frequency, and attempts to drive low during close and app cleanup.

Changes cover `include/minishell/api.h`, `core/minishell_services/`,
`platform/adv/adv_digital_io.c`, `apps/pwm/`, the
`platform/adv/elf_apps/pwm/` build, `tests/pwm_*`, `CMakeLists.txt`,
`docs/api/pwm-api.md`, and `docs/README.md`.

### Behavior and invariants preserved

Existing API fields and version remain in place; the new pointer is an optional
tail. PWM uses the existing ADV exposed-pin policy, including GPIO4 on the EXT
2.54 mm connector. Pin conflicts are rejected in both directions, duty is
bounded by resolution, and app exit closes an outstanding handle. No radio app,
configuration format, ADC or analog design was changed. Existing firmware is
checked by the utility for the API tail before accessing it.

### Local tests and results

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed.
- `ctest --test-dir build-linux --output-on-failure` — 133/133 passed,
  including MiniFT8 and Mini-CW tests and PWM service/utility tests. After
  final test and utility edits, `cmake --build build-linux -j4` and
  `ctest --test-dir build-linux -R '^pwm_(service|utility)$' --output-on-failure`
  passed 2/2.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv build`
  — passed with the final provider changes.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv/elf_apps/pwm elf`
  — passed. `python3 tests/minicw_elf_inspect.py platform/adv/elf_apps/pwm/build/pwm.app.elf`
  passed: `mini_api_get` is the sole import and loader sections/relocations are
  aligned. The first build needed registry access to download the pinned loader.
- Compared `offsetof` for all pre-existing `mini_api_t` fields against
  `git show main:include/minishell/api.h` using host C compiler: identical.
  Existing compiled ADV ELF execution has not been tested on hardware.

### Hardware/manual validation and risks

Flash the new resident firmware first, then upload the built
`pwm.app.elf` as `/flash/apps/pwm.elf` via WebFS. Architect must verify GPIO4
connector wiring and measure 10 kHz/12-bit codes 0, 512, 1024, 2048 and 4095,
confirm stable output, backlight behavior and low output on exit. This change
has no hardware acceptance evidence; reported frequency is not a measurement.
Provider cleanup reports errors but cannot guarantee a physical low level if
hardware/driver operations fail. An existing external ELF still requires an
on-device compatibility check; host layout and regression tests are not a
substitute. ADC loopback remains outside this task.
