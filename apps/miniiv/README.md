# Mini-IV USB measurement app

On ADV with the existing USB Serial/JTAG, PWM, ADC and Digital I/O services,
build the external app from the repository root.

```sh
source /home/wei/projects/esp-idf/export.sh
idf.py -C platform/adv/elf_apps/miniiv elf
python3 tests/minicw_elf_inspect.py platform/adv/elf_apps/miniiv/build/miniiv.app.elf
```

Upload `platform/adv/elf_apps/miniiv/build/miniiv.app.elf` through WebFS as
`/flash/apps/iv.elf` and launch `iv`. No resident reflash is needed.
A host sends ASCII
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

## Bias GPIO bring-up

**Disconnect the DUT before changing modes. Never connect a DUT in P mode.**
With PWM at zero, send these lines from miniterm, starting after READY.

```text
1 HELLO       -> MIV1 1 OK 1
2 BIAS OFF    -> MIV1 2 OK 0
3 BIAS N      -> MIV1 3 OK 1
4 BIAS P      -> MIV1 4 OK 2
5 BIAS OFF    -> MIV1 5 OK 0
6 QUIT        -> MIV1 6 OK 0
```

| Mode | G15 VEE (PES) | G13 VBIAS | SET range |
| --- | --- | --- | --- |
| OFF | LOW | LOW | 0–3584 by default |
| N | LOW | HIGH | 0–3584 |
| P | HIGH | LOW | 0 only |

Sessions start logically OFF. Only the first valid BIAS command opens both
outputs, initially LOW. Legacy sessions leave these pins unclaimed. BIAS
requires HELLO, zero duty and no EXTEND. EXTEND requires OFF and stays active
until exit. Invalid combinations end the session with `ERR state`. Missing
Digital I/O or a failed selection returns `ERR bias` when transport permits.
STOP needs no READ and restores zero duty and OFF while retaining open pins.

Keep commands less than five seconds apart. Insert numbered READ commands at
zero duty while measuring and renumber subsequent lines. After timeout,
relaunch iv before sending more commands. Check G13 and G15 against ground
with the BM869s, then check divider output relative to PES at AB=77 and AB=43.
Verify zero PWM, cleanup and a fresh launch. Only after acceptance may a
supervised BS170 test proceed in N mode. P sweeps remain disabled.

Before switching rails the app drives G13 to the current G15 level. Writes
are sequential and provide no physical protection. On exit, including Esc,
timeout or error, the app attempts to drive both claimed pins LOW and zero
PWM before release. Check cleanup diagnostics. Closed pins may float.
Verify electrical state before connecting or rewiring a DUT.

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
