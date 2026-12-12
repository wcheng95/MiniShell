#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "minishell/api.h"
#include "pwm_cal.h"

#define FIELD_END(t, f) (offsetof(t, f) + sizeof(((t *)0)->f))

int pwm_parse_uint(const char *s, uint32_t *out)
{
    uint32_t value = 0;
    if (!s || !*s || !out) return 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9' || value > (UINT32_MAX - (uint32_t)(*s - '0')) / 10u) return 0;
        value = value * 10u + (uint32_t)(*s - '0');
    }
    *out = value;
    return 1;
}
static void number(const mini_console_api_t *console, uint32_t n)
{
    char text[11]; unsigned i = sizeof(text) - 1u;
    text[i] = 0;
    do { text[--i] = (char)('0' + n % 10u); n /= 10u; } while (n);
    console->write(text + i);
}
static void status(const mini_console_api_t *c, uint32_t hz, uint32_t bits, uint32_t duty)
{
    c->write("Reported setting: "); number(c, hz); c->write(" Hz, ");
    number(c, bits); c->write(" bits, duty "); number(c, duty);
    c->write(" (not a physical measurement)\n");
}
typedef struct {
    uint32_t sum, mv_sum, min, max, spacing_min, spacing_max;
    int calibrated;
} adc_stats_t;
static pwm_cal_table_t calibration, candidate;
static uint32_t sweep_sums[PWM_CAL_POINTS];
static uint8_t sweep_clipped[PWM_CAL_POINTS];

/* 137 us avoids deliberately sampling the same 10 kHz phase each time.
 * The scheduler and ADC conversion time can add jitter; this is not a filter. */
static mini_result_t sample_adc(const mini_api_t *api, mini_adc_t adc, adc_stats_t *stats)
{
    adc_stats_t st = {.min = 4095, .spacing_min = UINT32_MAX, .calibrated = 1};
    uint64_t previous = 0;
    for (unsigned i = 0; i < PWM_CAL_SAMPLES; ++i) {
        mini_adc_sample_t sample = {.struct_size = sizeof(sample)};
        uint64_t start = api->time_location->monotonic_us();
        if (i) {
            uint64_t delta = start - previous;
            uint32_t spacing = delta > UINT32_MAX ? UINT32_MAX : (uint32_t)delta;
            if (spacing < st.spacing_min) st.spacing_min = spacing;
            if (spacing > st.spacing_max) st.spacing_max = spacing;
        }
        previous = start;
        mini_result_t r = api->adc->read(adc, &sample);
        if (r != MINI_OK || sample.raw > 4095u) return r == MINI_OK ? MINI_ERR_IO : r;
        st.sum += sample.raw;
        if (sample.raw < st.min) st.min = sample.raw;
        if (sample.raw > st.max) st.max = sample.raw;
        if (!sample.millivolts_valid || sample.millivolts > UINT32_MAX - st.mv_sum) st.calibrated = 0;
        else st.mv_sum += sample.millivolts;
        if (i != PWM_CAL_SAMPLES - 1u)
            while (api->time_location->monotonic_us() - start < 137u) { }
    }
    *stats = st;
    return MINI_OK;
}
static void show_sample(const mini_console_api_t *c, const adc_stats_t *st)
{
    c->write("ADC 100 samples; target start spacing >=137us, observed ");
    number(c, st->spacing_min); c->write(".."); number(c, st->spacing_max);
    c->write("us; scheduling may vary\nraw mean ");
    number(c, st->sum / 100u); c->write(".");
    if (st->sum % 100u < 10u) c->write("0");
    number(c, st->sum % 100u); c->write(" min "); number(c, st->min); c->write(" max "); number(c, st->max);
    if (st->calibrated) {
        c->write("; calibrated mean "); number(c, st->mv_sum / 100u); c->write(".");
        if (st->mv_sum % 100u < 10u) c->write("0");
        number(c, st->mv_sum % 100u); c->write(" mV");
    } else c->write("; calibrated mV unavailable");
    if (calibration.valid) {
        uint32_t uv;
        if (pwm_cal_interpolate(&calibration, st->sum, &uv)) {
            c->write("; relative corrected "); number(c, uv); c->write(" uV");
        } else c->write("; relative correction unavailable (outside calibrated range)");
    }
    c->write("\nAveraging does not remove systematic error.\n");
}
static mini_result_t settle(const mini_api_t *api)
{
    uint64_t started = api->time_location->monotonic_us();
    mini_result_t r = api->time_location->sleep_ms(200);
    if (r == MINI_OK)
        while (api->time_location->monotonic_us() - started < 200000u) { }
    return r;
}
static int run_calibration(const mini_api_t *api, mini_pwm_t pwm, mini_adc_t adc, uint32_t *duty)
{
    const mini_console_api_t *c = api->console;
    adc_stats_t st;
    calibration.valid = 0;
    c->write("Relative calibration sweep: 29 points, please wait.\n");
    for (uint32_t i = 0; i < PWM_CAL_POINTS; ++i) {
        uint32_t code = i * 128u;
        if (api->pwm->set_duty(pwm, code) != MINI_OK || settle(api) != MINI_OK ||
            sample_adc(api, adc, &st) != MINI_OK) goto failure;
        sweep_sums[i] = st.sum;
        sweep_clipped[i] = (uint8_t)((st.min == 0u ? PWM_CAL_CLIPPED_LOW : 0u) |
                                     (st.max == 4095u ? PWM_CAL_CLIPPED_HIGH : 0u));
    }
    if (!pwm_cal_build(&candidate, sweep_sums, sweep_clipped)) goto failure;
    if (api->pwm->set_duty(pwm, *duty) != MINI_OK || settle(api) != MINI_OK ||
        sample_adc(api, adc, &st) != MINI_OK) goto failure;
    calibration = candidate;
    c->write("Relative calibration ready; restored prior duty.\n");
    c->write("Supported raw mean: ");
    uint32_t low = calibration.raw_sum[calibration.first], high = calibration.raw_sum[calibration.last];
    number(c, low / 100u); c->write(".");
    if (low % 100u < 10u) c->write("0");
    number(c, low % 100u);
    c->write(".."); number(c, high / 100u); c->write(".");
    if (high % 100u < 10u) c->write("0");
    number(c, high % 100u); c->write("\n");
    if (calibration.first || calibration.last != PWM_CAL_POINTS - 1u)
        c->write("Saturated endpoint range excluded; no extrapolation.\n");
    show_sample(c, &st);
    return 1;
failure:
    c->write("Relative calibration failed; new table discarded.\n");
    if (api->pwm->set_duty(pwm, 0) != MINI_OK) {
        c->write("pwm: unable to drive duty zero; closing output.\n"); return -1;
    }
    *duty = 0;
    c->write("PWM duty set to zero.\n");
    return 0;
}

int main(int argc, char **argv)
{
    calibration.valid = 0; candidate.valid = 0;
    const mini_api_t *api = mini_api_get();
    if (!api || api->api_version != MINISHELL_API_VERSION || !api->console || !api->console->write) return 2;
    const mini_console_api_t *c = api->console;
    if (api->struct_size < FIELD_END(mini_api_t, pwm) || !api->pwm ||
        api->pwm->struct_size < FIELD_END(mini_pwm_api_t, close) ||
        !(api->pwm->capabilities & MINI_PWM_CAP_OUTPUT) || !api->pwm->open ||
        !api->pwm->set_duty || !api->pwm->close) {
        c->write("pwm: hardware PWM unsupported by this firmware\n"); return 2;
    }
    if (!api->input || !(api->input->capabilities & MINI_INPUT_CAP_KEY) ||
        !api->input->key || !api->input->key->read) {
        c->write("pwm: keyboard unavailable\n"); return 2;
    }
    mini_pwm_config_t cfg = {.struct_size = sizeof(cfg)};
    uint32_t adc_line = 0; int loopback = argc == 5;
    if ((argc != 4 && !loopback) || !pwm_parse_uint(argv[1], &cfg.line_id) ||
        !pwm_parse_uint(argv[2], &cfg.frequency_hz) ||
        !pwm_parse_uint(argv[3], &cfg.resolution_bits) ||
        (loopback && !pwm_parse_uint(argv[4], &adc_line))) {
        c->write("usage: pwm GPIO frequency_hz resolution_bits [adc_gpio]\n"); return 2;
    }
    if (loopback && (api->struct_size < FIELD_END(mini_api_t, adc) || !api->adc ||
        api->adc->struct_size < FIELD_END(mini_adc_api_t, close) ||
        !(api->adc->capabilities & MINI_ADC_CAP_READ) || !api->adc->open || !api->adc->read ||
        !api->adc->close || !api->time_location ||
        api->time_location->struct_size < FIELD_END(mini_time_location_api_t, sleep_ms) ||
        !api->time_location->monotonic_us ||
        !api->time_location->sleep_ms || !cfg.resolution_bits || cfg.resolution_bits > 31u)) {
        c->write("pwm: ADC loopback or timing unsupported\n"); return 2;
    }
    uint32_t duty_limit = 0;
    if (loopback) {
        uint32_t range = 1u << cfg.resolution_bits;
        duty_limit = cfg.resolution_bits < 3u ? range - 1u : range - (range >> 3);
    }
    mini_pwm_t handle = MINI_PWM_INVALID; mini_adc_t adc = MINI_ADC_INVALID;
    uint32_t hz = 0, duty = 0;
    mini_result_t r = api->pwm->open(&cfg, &handle, &hz);
    if (r != MINI_OK) { c->write("pwm: open failed\n"); return 3; }
    if (loopback) {
        mini_adc_config_t ac = {.struct_size = sizeof(ac), .line_id = adc_line};
        if (api->adc->open(&ac, &adc) != MINI_OK) {
            c->write("pwm: ADC open failed\n"); (void)api->pwm->close(handle); return 3;
        }
        c->write("Loopback guard maximum duty: "); number(c, duty_limit);
        c->write("; verify actual ADC voltage and wiring.\n");
    }
    status(c, hz, cfg.resolution_bits, duty);
    c->write(loopback ? "Enter duty, read, cal, status, or quit; Esc exits.\n> " :
                        "Enter duty, status, or quit; Esc exits.\n> ");
    char line[32]; size_t length = 0; int overflow = 0, result = 0, cal_pending = 0;
    for (;;) {
        mini_key_event_t ev = {.struct_size = sizeof(ev)};
        if (api->input->key->read(&ev, MINI_WAIT_FOREVER) != MINI_OK) { result = 4; break; }
        if (ev.type == MINI_KEY_EVENT_SPECIAL && ev.key == MINI_KEY_ESCAPE) break;
        if (ev.type == MINI_KEY_EVENT_SPECIAL && ev.key == MINI_KEY_BACKSPACE) {
            if (length) { --length; c->write("\b \b"); }
        } else if (ev.type == MINI_KEY_EVENT_CHAR && ev.codepoint >= 32u && ev.codepoint <= 126u) {
            if (length + 1u < sizeof(line)) { char ch[2] = {(char)ev.codepoint, 0}; line[length++] = ch[0]; c->write(ch); }
            else overflow = 1;
        } else if (ev.type == MINI_KEY_EVENT_SPECIAL && ev.key == MINI_KEY_ENTER) {
            line[length] = 0; c->write("\n");
            if (!overflow && !strcmp(line, "quit")) break;
            if (cal_pending) {
                cal_pending = 0;
                if (!overflow && !strcmp(line, "yes")) {
                    if (run_calibration(api, handle, adc, &duty) < 0) { result = 5; break; }
                } else c->write("Relative calibration cancelled.\n");
            } else if (loopback && !overflow && !strcmp(line, "cal")) {
                if (cfg.line_id != 4u || cfg.frequency_hz != 10000u || cfg.resolution_bits != 12u ||
                    (adc_line != 5u && adc_line != 6u))
                    c->write("pwm: calibration requires GPIO4 10000 Hz 12 bits and ADC GPIO5 or GPIO6.\n");
                else {
                    c->write("Confirm ADC input voltage and wiring are safe; type yes to sweep 0..3584: ");
                    cal_pending = 1;
                }
            } else if (!overflow && !strcmp(line, "status")) status(c, hz, cfg.resolution_bits, duty);
            else if (loopback && !overflow && !strcmp(line, "read")) {
                adc_stats_t st;
                if (sample_adc(api, adc, &st) != MINI_OK) c->write("pwm: ADC read failed\n");
                else show_sample(c, &st);
            } else {
                uint32_t next;
                if (overflow || !pwm_parse_uint(line, &next) || (loopback && next > duty_limit) ||
                    api->pwm->set_duty(handle, next) != MINI_OK)
                    c->write("pwm: invalid duty or write failed\n");
                else {
                    duty = next; status(c, hz, cfg.resolution_bits, duty);
                    if (loopback) {
                        adc_stats_t st;
                        if (settle(api) != MINI_OK || sample_adc(api, adc, &st) != MINI_OK)
                            c->write("pwm: settle or ADC read failed\n");
                        else show_sample(c, &st);
                    }
                }
            }
            length = 0; overflow = 0; c->write("> ");
        }
    }
    if (adc && api->adc->close(adc) != MINI_OK) { c->write("pwm: ADC close failed\n"); result = 5; }
    if (api->pwm->close(handle) != MINI_OK) { c->write("pwm: close failed\n"); result = 5; }
    return result;
}
