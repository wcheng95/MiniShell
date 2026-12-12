# Hardware PWM service

PWM is an optional tail pointer in `mini_api_t`; applications must check the
top-level `struct_size`, pointer, service `struct_size`, and capability before
using it. Existing API field offsets and the API version remain unchanged.
The service owns at most one foreground-app handle, initially at duty zero.
Open specifies a numeric line ID, frequency and resolution and returns the
provider-reported configured frequency. Duty codes range from zero through
`(1 << resolution_bits) - 1`; unsupported configurations fail at open.
PWM and Digital I/O cannot claim the same line concurrently. Close consumes the
handle and requests low output; app exit closes any remaining handle. Errors
are reported, but physical output and frequency require hardware measurement.

ADV uses the exposed Digital I/O pin policy and low-speed LEDC timer 0/channel 0
with APB clock, preserving the M5GFX backlight on timer 3/channel 7. Linux does
not expose physical PWM. GPIO4 is on the ADV EXT 2.54 mm connector; hardware
availability and safe operation must be verified in the actual setup.
