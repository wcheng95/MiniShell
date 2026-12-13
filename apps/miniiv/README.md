# Mini-IV USB measurement app

Flash resident firmware containing the ADV `usb:jtag` Serial provider, then
upload `platform/adv/elf_apps/miniiv/build/miniiv.app.elf` through WebFS to
`/flash/apps/miniiv.elf`. Launch `miniiv` from the shell. A host sends ASCII
newline-terminated commands with decimal request IDs; ignore blank and unrelated output.
Each reply starts on a fresh line.

```text
1 HELLO       -> MIV1 1 OK 1
2 SET 512     -> MIV1 2 OK 512
3 READ        -> MIV1 3 DATA <duty> <raw6_sum> <raw5_sum> <mv6_sum> <mv5_sum> <valid6> <valid5>
4 STOP        -> MIV1 4 OK 0
5 QUIT        -> MIV1 5 OK 0
```

SET accepts 0–3584 and waits at least 500 ms; READ takes 100 paired readings
of GPIO6 and GPIO5. Raw and millivolt fields are sums, not averages. An invalid
millivolt flag means the corresponding sum is zero and must not be interpreted
as a calibrated measurement. Failures return `MIV1 <id> ERR <reason>` when
possible, set duty zero, close resources, and return to the shell. The first accepted command must be HELLO; the app waits up to 60 seconds for it with
PWM held at zero. Blank, malformed and other non-HELLO input lines are ignored
during that wait and do not extend the deadline. Malformed bytes are discarded
through the next newline, so send HELLO as a fresh line. After HELLO, five seconds without a complete command or
local Esc ends the session. Initialization, read failures, exit reasons and
cleanup results are printed as `miniiv:` diagnostics; hosts should ignore
those lines. The USB driver
cannot guarantee prompt unplug detection. Do not use QMX USB host or USB MSC
simultaneously with this session.

Verify connector wiring, actual GPIO voltages and polarity before connecting the
passive 270 Ω / 100 µF / 100 Ω board. The duty guard does not provide hardware
overvoltage protection. ADC6 measures V1 and ADC5 measures VDUT; no unloaded
PWM reference, ADC self-calibration, current calculation or host-side fitting is
performed on the device. Hardware behavior remains to be validated.

## Supervised forward-diode extension

After HELLO, `EXTEND` enables codes through 4095 for this session and replies
`MIV1 <id> OK 4095`. Use it only with the verified connected forward diode;
do not use it for dry runs or calibration. The default ceiling remains 3584
and is restored on every launch. Above 3584, each SET must increase duty by at
most 32 codes and must be preceded by a successful, valid READ at the current
settled duty. Each SET consumes that readback. STOP and QUIT remain available
without a readback.

Extended READ requires both calibrated mV values for every sample; an invalid
calibration, overflow, any full-scale raw ADC sample, or a zero raw sample at
duty 3584 or above returns `ERR adc_invalid`
and shuts down. The device compares the 100-sample mean of each channel with
2.9 V, and the mean V1-minus-VDUT with 0.79936 V. If either threshold or code
4095 is reached, it requests duty zero **before** returning the original DATA
for the sampled duty, then sends `MIV1 <same id> ERR limit`. The host must
consume both lines; the app then closes its handles and returns to the shell.
Do not send further sweep commands after terminal DATA. STOP and QUIT remain
available throughout an active session. If requesting zero fails,
the app immediately attempts PWM close and reports `ERR shutdown` after DATA
when transport permits. Failed or excessive steps similarly request zero,
report an error and clean up.

The guard is not physical protection: it cannot guarantee safety with an open
DUT, wrong wiring, ADC error or changes between readbacks. Supervise the sweep,
verify the connected diode, polarity and actual ADC voltages, do not disconnect
while energized, and discharge the capacitor before rewiring. The host must
still stop at the first of code 4095, measured current 8 mA, or either voltage
2.9 V using the measured 99.92 Ω sense resistor. No hardware accuracy or
protection guarantee is implied.
