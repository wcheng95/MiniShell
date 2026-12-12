# PWM characterization utility

Build the external ADV artifact with ESP-IDF 5.5 and the existing ELF loader:

```sh
idf.py -C platform/adv/elf_apps/pwm elf
python3 tests/minicw_elf_inspect.py platform/adv/elf_apps/pwm/build/pwm.app.elf
```

After flashing a resident firmware that includes the PWM service, upload
`platform/adv/elf_apps/pwm/build/pwm.app.elf` using WebFS as
`/flash/apps/pwm.elf`. Run `pwm 4 10000 12`, enter a decimal duty code,
`status`, `quit`, or Esc. The session holds the output while waiting for input;
exit stops PWM and drives the output low. The displayed frequency is the
provider's configured frequency, not a physical measurement. Codes range from
0 to 4095 for 12 bits. The ADV EXT connector exposes GPIO4; use only pins
permitted by the resident Digital I/O policy. Existing firmware without the
optional service reports unsupported. Linux has no physical PWM provider.

## ADC loopback (Mini-IV S02)

Use `pwm 4 10000 12 6` for PWM on GPIO4 and ADC on GPIO6 (EXT pin 5),
or use ADC GPIO5 (EXT pin 13) when the connector is free. Verify no Cap
module or other external circuit is attached and measure the actual ADC pin
voltage before applying each setting. The software duty ceiling is a test
guard, not physical overvoltage protection; for 12 bits it is 3584. Do not use
full-scale PWM for S02. Keep the existing 10 kΩ/1 µF RC unchanged.

After a duty change the utility waits at least 200 ms and takes 100 samples;
`read` repeats sampling without changing duty. It reports raw mean, min/max,
and mean calibrated mV only if every sample is calibrated. Sample starts target
at least 137 µs apart using the monotonic clock, and the observed minimum and
maximum spacing are shown; scheduler jitter and conversion time may change
spacing, and averaging does not remove systematic error. `quit` or Esc closes
both handles. PWM-only invocation is unchanged.

## Relative ADC calibration

In a `pwm 4 10000 12 6` session (or ADC GPIO5), type `cal` and confirm with
`yes` only after checking that wiring and the actual ADC input voltage are safe
throughout the sweep. Calibration uses codes 0 through 3584 in steps of 128,
with the same settling and 100-sample timing as `read`. No code 4095 is used.
It restores and settles the previous duty on success. A failed calibration
invalidates the session table and attempts to set duty to zero; failure to do so
is reported and closes the session.

The RAM-only table maps measured ADC raw means to a relative voltage derived
from the previously measured S01 PWM endpoints, not a precision reference.
Saturated endpoints are excluded; duplicate, nonmonotonic or clipped interior
points reject the table. The utility reports the supported raw range and does
not extrapolate. Its reference at code zero is -700 µV, a measurement offset;
corrected physical voltage is clamped to zero when negative. `read` and duty
changes retain the raw and ESP-IDF calibrated measurements and additionally
show relative corrected microvolts when the reading is in range. Each ADC pin
and session needs its own explicit calibration. Supply or ADC loading changes
can invalidate the PWM transfer; recalibrate after setup or power changes.
No accuracy guarantee is made until measured independently.
