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
