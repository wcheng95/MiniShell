# T103 — Mini-IV USB serial measurement transport

Status: READY. Follow AGENTS.md. Architect approved CT-02-style host-driven development, independently of CT-02. Existing ADV resident shell accepts stdin USB characters, but foreground Input reads only keyboard (adv_input.c), and docs/api/serial-api.md says ADV has no public Serial provider. Do not assume console mirroring supplies foreground RX.

## Transport
Add ADV Serial provider for explicit endpoint usb:jtag (existing optional public Serial API; no ABI changes). Reuse resident USB Serial/JTAG driver/console owner; do not reinstall it, use USB host CDC or take TinyUSB MSC ownership. Exclusive foreground claim; reject unavailable/suspended USB path. Verify VFS buffering/read ownership; bounded nonblocking/finite timeout semantics, partial transfers and cleanup per Serial API. Diagnostics/console may share output; use distinctive protocol prefix and complete bounded lines, host ignores unrelated lines. Preserve shell USB input, keyboard, WebFS, QMX and MSC behavior after release. Local Esc abort if practical with bounded polls; no indefinite blocking. No UART0 (debug RX GPIO6 conflicts with ADC). No simultaneous QMX USB host/MSC.

## External app
New miniiv.elf, uses public APIs only, launch manually from shell or USB shell command: miniiv. GPIO4 PWM 10 kHz 12 bits; ADC GPIO6 V1 and GPIO5 VDUT; 0..3584 duty guard; startup duty zero. Both ADC handles live simultaneously. Initial board passive Rcharge 270 ohm, C 100 uF, Rsense 100 ohm, no op-amp, supervised. Verify actual GPIO voltage, polarity and connector before connecting; duty guard is not hardware protection. No unloaded PWM reference used as loaded V1. Use actual two ADC readings.
Protocol newline ASCII, bounded input, request IDs (decimal integer), responses prefixed MIV1:
    <id> HELLO -> MIV1 <id> OK 1
    <id> SET <code> -> MIV1 <id> OK <code>
    <id> READ -> MIV1 <id> DATA <code> <raw6_sum> <raw5_sum> <mv6_sum> <mv5_sum> <valid6> <valid5>
    <id> STOP -> MIV1 <id> OK 0
    <id> QUIT -> MIV1 <id> OK 0 (return shell)
    malformed/failed -> MIV1 <id> ERR <reason> (use id 0 if unavailable)
SET waits >=500 ms before acknowledgement; READ takes 100 samples per channel, sums integer raw and calibrated mV; valid flags require all samples calibrated. Reuse T101 sampling approach, no self-calibration applied in firmware. Host may later apply separate ADC channel LUTs. Do not report invalid voltage as valid. On errors/idle timeout (suggest 5 s between commands, account for bounded measurement time), set duty zero, close handles and return shell; verify local abort and low output, report cleanup failures. Do not treat USB unplug detection as guaranteed. Host controls sweep and computes current; device guard remains independent. No standalone graphical UI yet.

## Tests / handoff
Host unit tests for parsing, bounds, partial I/O, timeout/cleanup, both ADC channels, invalid calibration, error responses; Linux CTest, ADV build, external ELF build and inspect. Known baseline linux_serial_unit PTY test fails 10/10 on both d12e622 and 0f0edfc; do not weaken or change unrelated Linux serial test. Report any new failures separately. Hardware checks: shell input via USB, HELLO/SET/READ/STOP/QUIT, timeout and reopen, low GPIO4, battery/backlight, WebFS and old ELF regression. Commit one reviewable change on codex/T103-mini-iv-usb. AnaLab owns host program and measurement data, separate repo. No CT-02 changes.

## Codex implementation handoff

Status: REVIEW. Commit reference: the commit containing these notes on
`codex/T103-mini-iv-usb`; the SHA is supplied in the push handoff.

### Implementation summary and files changed

Added ADV `usb:jtag` to the existing optional Serial service without public API
or ABI changes. It claims the already-installed USB Serial/JTAG driver for the
foreground app, rejects the suspended/unavailable path and blocks USB host/MSC
handoff while claimed. Transfers use bounded nonblocking attempts and finite
or infinite API deadlines with short reads/writes. The external `miniiv` app
implements the bounded `MIV1` request/response protocol, guarded PWM4 and two
simultaneous ADC channels, paired 100-sample sums, 500 ms SET settling, local
Esc polling, a five-second command deadline and cleanup on errors and exit.
Invalid calibrated sums are zero and their validity flags are clear.

Changes are in `platform/adv/adv_console.c`, `adv_backend.c`, `adv_internal.h`,
`apps/miniiv/`, `platform/adv/elf_apps/miniiv/`, `docs/api/serial-api.md`,
`tests/miniiv_test.c`, `tests/adv_usb_console_boundary.py`, and `CMakeLists.txt`.

### Behavior and invariants preserved

The resident shell sets `stdin` unbuffered and reads it synchronously; ESP-IDF's
USB VFS has a newline-conversion lookahead. The Serial claim continues using
that VFS input so lookahead is not lost, switches it to raw newline mode only
while claimed, and restores the configured shell mode at close. Driver TX is
sent in bounded chunks; each protocol response fits one provider chunk and is
preceded by a newline so a host can discard other output. Diagnostics remain
shared output. Neither USB Host CDC nor UART0 is used by this provider. Existing
host/MSC suspension paths are rejected during the claim. No radio code,
persisted data, ADC self-calibration, analog design, or CT-02 code changed.
The app always attempts duty zero before reporting an operation failure and on
cleanup; a cleanup error is reported through the console when available.

### Tests and results

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed.
- `ctest --test-dir build-linux --output-on-failure` — 136/137 passed on the
  final full run. The only failure was the known baseline `linux_serial_unit`
  PTY timeout assertion at `tests/linux_serial_test.c:67`; prior baseline work
  reproduced it 10/10 on both main and T102. No Linux serial test or provider
  was changed. The first T103 full run also exposed a source-text boundary
  assertion tied to the old USB handoff guard; the existing check was retained
  and extended to verify the new serial claim guard. It passes in the final run.
- Following the final test extension, `cmake --build build-linux -j4 && ctest
  --test-dir build-linux -R '^(miniiv|adv_usb_console_boundary)$' --output-on-failure`
  passed 2/2. Mini-IV host tests exercise parsing/bounds, fragmented reads and
  writes, finite write timeout, idle timeout, both channels, invalid mV flags,
  500 ms settling, malformed/error replies, setup failure, Esc and cleanup.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv build`
  passed. `idf.py -C platform/adv/elf_apps/miniiv elf` passed, and `python3
  tests/minicw_elf_inspect.py platform/adv/elf_apps/miniiv/build/miniiv.app.elf`
  passed: only `mini_api_get` imported; 38 loader-mapped relocations; aligned
  sections. The new ELF project required registry access for the pinned loader.

### Hardware/manual validation and risks

No hardware acceptance is claimed. Flash resident firmware once, upload
`miniiv.app.elf` as `/flash/apps/miniiv.elf`, and verify connector wiring,
polarity and actual ADC voltage before attaching the passive board. Test shell
launch via USB and keyboard, HELLO/SET/READ/STOP/QUIT, local Esc, idle timeout,
reopen and GPIO4 low; also check battery/backlight, WebFS, old ELF, and QMX/MSC
behavior after release. The duty guard is not overvoltage protection. Serial
unplug detection is not guaranteed, and shared diagnostic output or host TX
backpressure can interrupt a transaction; a host must ignore unrelated lines.
If a driver cleanup call itself fails the app reports it but cannot guarantee
physical output state. The five-second deadline includes receipt of a complete
command, not the bounded measurement time.

## Hardware-failure diagnostic follow-up

Architect reported that `miniiv.elf` loads but returns to the shell without an
`MIV1` response; subsequent HELLO reaches the shell. This symptom does not
identify the failing stage. Added console/system diagnostics for required API
availability and individual API presence, Serial/PWM/ADC6/ADC5 opens, initial
PWM zero, READY, non-timeout serial read errors/counts, idle timeout, exit
reason/result and each attempted cleanup operation. If no API table or output
service exists, the application cannot itself print diagnostics.

The app holds PWM at zero while waiting up to 60 seconds for the first HELLO;
commands other than HELLO receive `ERR hello_required` without activating PWM.
After successful HELLO the five-second command watchdog remains. Tests cover
initial and post-HELLO timeouts, delayed HELLO, blocked pre-HELLO SET, each
open failure, read failure, cleanup, and the original protocol behavior.

### Foreground USB read investigation and firmware requirement

The external ELF runs in the `mini-app` FreeRTOS task while the shell waits in
`run_task()`. ESP-IDF 5.5 `esp_reent_init()` points the task's Newlib standard
streams at the global `_GLOBAL_REENT` streams. `adv_console_prepare()` makes
that shared stdin unbuffered and sets the USB VFS nonblocking flag; the VFS
read callback uses the installed USB Serial/JTAG RX ring and may retain a
newline-conversion lookahead. The foreground provider reads that same stdin
and switches its newline conversion only during the claim. This source review
supports the ownership design but does **not** establish that USB input works
on the actual device; a host fake cannot validate the USB hardware path.

The previous provider treated every `fgetc()` EOF as a timeout, hiding hard
errors including ESP-IDF's disconnected path. It now clears `errno` before
reading, treats only `EAGAIN`/`EWOULDBLOCK` as no-data, and returns
`MINI_ERR_IO` for other read failures. This is a resident firmware change:
**flash the newly built resident firmware**, then upload the newly built
`miniiv.app.elf` as `/flash/apps/miniiv.elf`. A host stream test checks no-data,
sequential shared-stream reads, return to shell-style reading, and hard error;
it does not simulate ESP-IDF's USB VFS or hardware connection state.

### Verification and outstanding hardware work

- `cmake -S . -B build-linux && cmake --build build-linux -j4` — passed.
- `ctest --test-dir build-linux --output-on-failure` — 138/138 passed on this
  run, including the previously intermittent baseline Linux serial test.
- After the final diagnostic edit, `cmake --build build-linux -j4 && ctest
  --test-dir build-linux -R '^(miniiv|adv_usb_serial_read|adv_usb_console_boundary)$'
  --output-on-failure` — 3/3 passed.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv build`
  passed. `idf.py -C platform/adv/elf_apps/miniiv elf` passed after the final
  app edit; `python3 tests/minicw_elf_inspect.py
  platform/adv/elf_apps/miniiv/build/miniiv.app.elf` passed with sole resident
  import `mini_api_get` and aligned loader sections.

Retest on ADV with a safe, verified wiring setup: capture the stage diagnostics
and READY, send `<id> HELLO` within 60 seconds, then test the five-second
watchdog, GPIO4 low, exit and reopen. Capture `serial read failure` and its
numeric result if it occurs; verify normal shell USB input after release. The
actual cause of the reported early exit and the foreground USB RX path remain
unconfirmed until this test; no hardware success is claimed.

## API validation investigation (hardware follow-up)

Status: BLOCKED on on-device field-level diagnostics. The reported output says
all four service pointers are non-null, but does not identify the failed
version, size, capability or callback condition. The current resident source
initializes all of them consistently with the checks: Serial sets both READ and
WRITE and all four callbacks; PWM and ADC expose their output/read bits and
callbacks; Time sets `monotonic_us` and `sleep_ms`. A host integration test
using the real resident `minishell_services_configure()` and service tables
passes `has_services()` with the ADV-equivalent provider callbacks. This does
not prove which firmware or values are present on the ADV, and does not justify
removing a required check.

The new external ELF reports the actual and required API version, table sizes,
capability masks (high/low hexadecimal words), each required callback and each
individual pass/fail. Optional table fields are only dereferenced when their
containing `struct_size` covers them. All prior validations remain enforced.
Xtensa compilation of the checked-in public headers gives version 3; top-level
size/required 56/56; Serial 32/32; PWM 32/28; ADC 32/28; and Time 56/24.
The expected required low capability masks are Serial 0x00000003, PWM
0x00000001, ADC 0x00000001, and Time 0. All twelve required callback checks
should report 1. Time's actual optional capability mask varies by platform
readiness and is not used as a requirement. These are build/source expectations,
not a claim about the device's reported actual values.

No failing condition has yet been identified and no product fix is claimed.
The present change is diagnostics and tests only; the new ELF can be installed
without reflashing resident firmware, assuming the resident already contains
T103. Whether the eventual correction needs resident firmware or only the ELF
cannot be determined before the actual field values are available. Capture the
complete diagnostic output on ADV and identify the lines ending in `= 0`, along
with the actual/required sizes, version and capability masks.

Verification: `cmake -S . -B build-linux && cmake --build build-linux -j4`
passed. `ctest --test-dir build-linux --output-on-failure` passed 138/139;
the sole failure was the previously reproduced `linux_serial_unit` PTY timeout
assertion at `tests/linux_serial_test.c:67`. After the final callback test
extension, `ctest --test-dir build-linux -R
'^(miniiv|miniiv_resident_api|adv_usb_serial_read)$' --output-on-failure`
passed 3/3. The ELF build using `idf.py -C platform/adv/elf_apps/miniiv elf`
passed; `python3 tests/minicw_elf_inspect.py
platform/adv/elf_apps/miniiv/build/miniiv.app.elf` passed with sole import
`mini_api_get` and valid loader alignment. No hardware result is claimed.

## Serial capability root cause and provider composition fix

Status: REVIEW; hardware verification remains outstanding. The ADV diagnostic
reported Serial capabilities `0x2`, while all other validation checks passed.
The failure is a deterministic later initialization overwrite, not a missing
READ check in `miniiv`:

1. `configure_services_port()` calls `adv_serial_configure()`, which assigns
   mask `READ|WRITE` (3) and USB open/read/write/close callbacks.
2. `minishell_platform_services_prepare()` copies that port, applies the WAV
   provider, then calls `adv_audio_uac_configure()`. That function saves the
   previous port as `base`, assigns `serial_capabilities = WRITE` (2), and
   replaces open/write/close with QMX callbacks. It previously left the USB read
   callback in place but masked out READ. The later speaker layer sets Audio
   fields only.
3. `minishell_services_configure()` copies the composed port. Its Serial
   configure checks both the read callback and `(port mask & READ)`: although
   the USB callback remained non-null, `2 & 1` is zero. It exposes mask 2 in
   the public table. In addition, the old QMX open callback rejected
   `usb:jtag`, so bypassing validation would not have fixed the transport.

The locally built pre-fix Xtensa UAC object explicitly stored literal 2 at port
capability offset `0x118` after copying the port. The checked-in header compiled
for Xtensa yields port size `0x150` and offsets capabilities `0x118`, open
`0x120`, read `0x124`, write `0x128`, close `0x12c`, consistent with that
object and the backend copy. The code path explains the observed value without
assuming a stale build, layout mismatch, or memory corruption. The actual
flashed image hash was not available, so its identity and the absence of any
additional hardware fault were not independently verified.

The UAC Serial overlay now retains the base provider's READ capability when
its open/read/close callbacks exist, delegates non-QMX opens and non-QMX handle
operations to the base provider, and keeps QMX reads unsupported. The public
Serial service still owns one foreground handle; the existing USB host/MSC
handoff guard remains in place. No validation, PWM, ADC or Mini-IV protocol was
changed. `tests/adv_qmx_serial_test.py` exercises the production UAC composition
through the real Serial service: mask 3, USB open/read/write/close, QMX
write-only routing, stale handles, mutual foreground claims, incomplete base
provider handling and the existing QMX tests. `docs/api/serial-api.md` explains
the endpoint-specific QMX read result.

Verification: `cmake --build build-linux -j4 && ctest --test-dir build-linux
--output-on-failure` passed 139/139 on this run. After the final regression
test extension, `ctest --test-dir build-linux -R '^adv_qmx_serial$'
--output-on-failure` passed. `source /home/wei/projects/esp-idf/export.sh &&
idf.py -C platform/adv build` passed. The built resident
`platform/adv/build/minishell_adv.bin` SHA-256 is
`d8f90deb833daddf93b6adaa7eaed739463cc4bdd8ea61ae487831615cb7e329`.
This fix is in resident firmware: flash the new resident, then retest with the
existing diagnostic `miniiv.elf`. Confirm capability 3, successful USB
HELLO/SET/READ/STOP/QUIT, idle timeout/reopen and GPIO low. Also verify QMX
serial, FT8 audio and USB MSC/WebFS handoff after release. No hardware success
is claimed.

## Pre-HELLO residual USB input follow-up

Architect reports an earlier successful host-driven HELLO and dual ADC session,
followed by a later launch returning `MIV1 0 ERR command` before HELLO. The
resident shell consumes its launch command through the first line terminator;
USB VFS/driver bytes arriving after it can remain queued for the foreground
app. The previous app discarded only one initial LF, then treated an empty or
malformed line as fatal. The actual residual bytes from the reported run were
not captured, so the source analysis identifies a plausible handoff path rather
than proof of their precise contents.

The external app now discards blank, malformed, overlong and other non-HELLO
lines until a valid HELLO. Invalid bytes are discarded through the next newline,
so HELLO must start a fresh line. Pre-HELLO input cannot set PWM, produce
protocol errors, or reset the absolute 60-second initial deadline; the deadline
is also checked after a read before accepting its byte. Once HELLO is accepted,
existing strict parsing, error replies, cleanup and the five-second watchdog
remain. `apps/miniiv/miniiv.c`, its README and `tests/miniiv_test.c` changed;
no resident, ADC or PWM code changed.

`cmake --build build-linux -j4` passed. The full `ctest --test-dir build-linux
--output-on-failure` run passed 138/139; only the previously documented Linux
serial PTY timeout assertion at `tests/linux_serial_test.c:67` failed. After the
final regression extension, `ctest --test-dir build-linux -R
'^(miniiv|miniiv_resident_api|adv_usb_serial_read)$' --output-on-failure`
passed 3/3. Coverage includes multiple blank lines, control characters,
malformed CR, oversized input, a valid HELLO after residual lines, strict
post-HELLO malformed input, and sustained malformed/SET input until the initial
deadline without any nonzero PWM request. `source
/home/wei/projects/esp-idf/export.sh && idf.py -C
platform/adv/elf_apps/miniiv elf` passed; `python3
 tests/minicw_elf_inspect.py platform/adv/elf_apps/miniiv/build/miniiv.app.elf`
passed with only `mini_api_get` imported. The built ELF SHA-256 is
`0ef6fe5c1bf56bc9f1251bfab3f37c0a3423e725b3b462dae0d0cc8f6cb8b746`.

Only the external ELF needs updating; no resident reflash is needed for this
change. On ADV, retest repeated shell launches with host HELLO on a fresh line,
confirm GPIO4 stays low before HELLO, then confirm strict errors, timeout,
cleanup and dual-ADC operation after HELLO. No new hardware result is claimed.
