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
