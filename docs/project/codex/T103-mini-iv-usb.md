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
