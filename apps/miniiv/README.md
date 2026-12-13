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
