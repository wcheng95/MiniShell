# T104 — Mini-IV guarded full-duty diode sweep
Status: READY. Follow AGENTS.md. Architect requests extending the successful passive 1N4148 sweep beyond 3584. Existing T103 ELF supports SET 0..3584. At 3584 measured V1=1.25978 V, VDUT=0.69949 V, I=5.6074 mA with measured Rsense=99.92 ohm, nominal Rcharge=270 ohm, C=100 uF. No resident/API changes.

## Scope
- Preserve default SET guard 3584. Add explicit post-HELLO command EXTEND to allow up to 4095 for supervised connected forward diode only. Acknowledge MIV1 <id> OK 4095. Reset on each app launch. Do not enable for dry run or calibration. Preserve HELLO/SET/READ/STOP/QUIT and DATA format, watchdog, pre-HELLO handling, cleanup. Host owns current threshold and normal sweep termination. 
- In extended mode require monotonic bounded upward changes above 3584 (max increment 32 codes; no leap from zero to full scale), with settled dual ADC readback after each step. Reject advancing if preceding readback absent/invalid or V1 or VDUT >= 2.9 V or measured differential voltage >= 0.79936 V (8 mA at 99.92 ohm). Allow STOP/QUIT at any time. On limit/error immediately request duty zero, report explicit protocol error, cleanup. For a terminal READ at limit, preserve DATA with actual sampled code and values and shut output down before returning, prevent further upward SET; document behavior and coordinate host. Do not introduce an independent hardware safety claim. Consider checking raw saturation and invalid calibration as errors rather than trusting a clipped calibrated value. Software cannot guarantee protection on open DUT, especially between samples; keep supervised, physically verify connected diode and ADC voltage, do not disconnect while energized, discharge capacitor before rewiring. 
- Host normal termination: first of code 4095, measured current >=8 mA, V1 or VDUT >=2.9 V. Host uses existing measured Rsense; device threshold is conservative fixed nominal for this prototype, no generalized resistance changes. Existing watchdog, GPIO ownership and calibration mode remain unchanged.
- Tests: legacy ceiling, explicit enable after HELLO only, 4095 accepted with valid preceding progression, invalid/over-limit/large step rejection, safe zero on faults, terminal DATA and STOP/QUIT, timeout and cleanup; Linux CTest and ELF build/inspection. Existing linux_serial_unit PTY failure may recur; report separately. No resident flash required. Commit on codex/T104-mini-iv-sweep-limits, push review SHA. Hardware verification outstanding.

## Repeated-sweep lifecycle follow-up
Architect reports that another sweep requires rebooting ADV after a completed sweep. No second-run log yet; root cause unknown. Investigate normal STOP/QUIT, serial RX/TX handoff to resident shell, PWM/ADC release, and subsequent launch/HELLO. Preserve existing resource ownership and watchdog. Add regression coverage for two consecutive sessions without reinitializing resident services, including cleanup status and reopening all handles. Capture second-launch diagnostics on hardware; do not claim a fix solely from host tests. If a resident change is required, identify evidence and explain before expanding scope. Hardware acceptance requires at least three consecutive host sweeps without reboot, with GPIO4 low on each exit.

## Codex implementation handoff

Status: REVIEW. Commit reference: the commit containing this handoff on
`codex/T104-mini-iv-sweep-limits`; the SHA is supplied with the push.

### Implementation and preserved behavior

The default SET ceiling remains 3584. After HELLO, explicit `EXTEND` returns
`MIV1 <id> OK 4095` and enables the guarded range for this session only. A SET
above 3584 must increase the current code by 1–32 and requires a fresh valid
READ after the previous SET; SET, STOP, EXTEND and a repeated HELLO invalidate
that readback. STOP and QUIT remain available throughout an active session.
No resident API, firmware, ADC provider, PWM provider or calibration utility
was changed. Pre-HELLO handling and the watchdog remain in place.

Extended READ rejects immediately on invalid calibrated samples, mV-sum
overflow, a full-scale raw ADC sample, or a zero raw sample at duty 3584 or
above. A completed 100-pair READ compares the two channel means to 2.9 V and
the V1-minus-VDUT mean to 0.79936 V; reaching either limit or code 4095 causes
an immediate zero request. Once zero is requested, the app sends the original
`DATA` line with the sampled duty and values, then `MIV1 <same id> ERR limit`,
closes its resources and returns to the shell. **The host must consume both
lines and send no further sweep commands after terminal DATA.** If zero fails,
the app immediately attempts PWM close and reports `ERR shutdown` after DATA
when transport permits. Other invalid steps, missing readbacks and errors also
request zero, report an explicit error and clean up. A failed zero in general
cleanup triggers an immediate close attempt before the error response.

This guard uses calibrated readback means and is not hardware protection; it
cannot detect changes between reads or guarantee safe operation with an open
DUT, incorrect wiring or ADC errors. EXTEND is for a supervised verified
connected forward diode only, not dry runs or calibration. Discharge the
capacitor before rewiring. The host retains the specified normal limits and
measured 99.92 Ω resistance.

### Repeated-sweep investigation

Normal STOP requests PWM zero; QUIT requests zero again, sends its reply, then
closes ADC5, ADC6, PWM and Serial. The resident app manager subsequently runs
app-end cleanup; the public service clears each consumed handle, the ADV PWM
provider stops/pauses/releases its resource, the ADC provider releases each
channel and shared unit when unused, and USB Serial close restores the shell's
VFS newline setting and releases its claim. The shell and app share unbuffered
stdin; the provider close does not drain queued RX or guarantee TX delivery.
A host that sends bytes while the shell owns input, or stops consuming output,
can therefore affect handoff, but there is no second-run log to establish the
reported cause. No resident change was made or claimed necessary.

`tests/miniiv_sessions_test.c` runs two consecutive app sessions through the
real resident service layer without reconfiguration, using fake backend I/O.
It checks HELLO, SET/READ/STOP/QUIT, both ADC handles, zero output, cleanup
status and reopening/closing every handle. This cannot reproduce physical USB,
LEDC or ADC behavior and does not prove the ADV reboot issue fixed.

### Verification

- `cmake -S . -B build-linux && cmake --build build-linux -j4` passed.
- `ctest --test-dir build-linux --output-on-failure` passed 140/140 on the
  final full run. After the final app and test refinements,
  `ctest --test-dir build-linux -R '^miniiv' --output-on-failure` passed 3/3.
  An earlier full run had the documented baseline Linux serial PTY timeout
  failure at `tests/linux_serial_test.c:67`; it was not modified.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C
  platform/adv/elf_apps/miniiv elf` passed after the final app change.
  `python3 tests/minicw_elf_inspect.py
  platform/adv/elf_apps/miniiv/build/miniiv.app.elf` passed with the sole
  resident import `mini_api_get` and valid loader alignment. ELF SHA-256:
  `609e1b59a6830770ba28d57d24ca8304f626be95433f00d66eebfd2281e4fafe`.
- Host tests cover the default ceiling, pre-HELLO EXTEND rejection, full 4095
  progression with 32-code/readback guards, invalid calibration and ADC
  saturation, exact differential boundary, voltage limits, terminal DATA and
  error ordering, STOP/QUIT, watchdog, cleanup failure and two sessions.

No resident flash is required for this change. Upload the new `miniiv.app.elf`
for supervised hardware validation and update the host to consume terminal DATA
and ERR as described. Capture the second-launch diagnostics and verify at least
three consecutive host sweeps without reboot, GPIO4 low at each exit, and the
physical diode, wiring and actual ADC voltages. Hardware acceptance is pending.
