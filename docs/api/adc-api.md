# ADC service

ADC is an optional tail pointer in `mini_api_t`. Check the top-level and service
`struct_size`, pointer and `MINI_ADC_CAP_READ` before use. `open` claims an
application-facing numeric line; at least two handles can be open concurrently.
The claim is exclusive with Digital I/O and PWM. `read` returns raw 12-bit
(0–4095) and a millivolt value only when `millivolts_valid` is set. Calibration
is optional, and calibrated values remain measurements with error, not a
voltage safety guarantee. `close` consumes the handle even on cleanup error;
app exit closes remaining handles. Linux does not expose physical ADC.

ADV exposes GPIO6 / ADC1 channel 5 (EXT pin 5) and GPIO5 / ADC1 channel 4
(EXT pin 13), using 12-bit, 12 dB attenuation, ESP-IDF oneshot and per-channel
curve fitting when available. ADC1 is shared with the resident battery reader
(GPIO10/channel 9), which keeps its own channel and calibration. Check external
attachments (including a Cap module), wiring and actual voltage before use;
software cannot discover attached loads or provide overvoltage protection.
