#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "minishell/api.h"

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
/* 137 us avoids deliberately sampling the same 10 kHz phase each time.
 * The scheduler and ADC conversion time can add jitter; this is not a filter. */
static mini_result_t sample_adc(const mini_api_t *api, mini_adc_t adc)
{
    uint32_t sum = 0, mv_sum = 0, min = 4095, max = 0;
    int calibrated = 1;
    uint64_t previous = 0; uint32_t spacing_min = UINT32_MAX, spacing_max = 0;
    for (unsigned i = 0; i < 100; ++i) {
        mini_adc_sample_t sample = {.struct_size = sizeof(sample)};
        uint64_t start = api->time_location->monotonic_us();
        if (i) {
            uint64_t delta = start - previous;
            uint32_t spacing = delta > UINT32_MAX ? UINT32_MAX : (uint32_t)delta;
            if (spacing < spacing_min) spacing_min = spacing;
            if (spacing > spacing_max) spacing_max = spacing;
        }
        previous = start;
        mini_result_t r = api->adc->read(adc, &sample);
        if (r != MINI_OK) return r;
        sum += sample.raw;
        if (sample.raw < min) min = sample.raw;
        if (sample.raw > max) max = sample.raw;
        if (!sample.millivolts_valid || sample.millivolts > UINT32_MAX - mv_sum) calibrated = 0;
        else mv_sum += sample.millivolts;
        if (i != 99) while (api->time_location->monotonic_us() - start < 137u) { }
    }
    const mini_console_api_t *c = api->console;
    c->write("ADC 100 samples; target start spacing >=137us, observed ");
    number(c, spacing_min); c->write(".."); number(c, spacing_max);
    c->write("us; scheduling may vary\nraw mean ");
    number(c, sum / 100u); c->write(".");
    if (sum % 100u < 10u) c->write("0");
    number(c, sum % 100u); c->write(" min "); number(c, min); c->write(" max "); number(c, max);
    if (calibrated) {
        c->write("; calibrated mean "); number(c, mv_sum / 100u); c->write(".");
        if (mv_sum % 100u < 10u) c->write("0");
        number(c, mv_sum % 100u); c->write(" mV");
    } else c->write("; calibrated mV unavailable");
    c->write("\nAveraging does not remove systematic error.\n");
    return MINI_OK;
}

int main(int argc, char **argv)
{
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
    c->write(loopback ? "Enter duty, read, status, or quit; Esc exits.\n> " :
                        "Enter duty, status, or quit; Esc exits.\n> ");
    char line[32]; size_t length = 0; int overflow = 0, result = 0;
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
            if (!overflow && !strcmp(line, "status")) status(c, hz, cfg.resolution_bits, duty);
            else if (loopback && !overflow && !strcmp(line, "read")) {
                if (sample_adc(api, adc) != MINI_OK) c->write("pwm: ADC read failed\n");
            } else {
                uint32_t next;
                if (overflow || !pwm_parse_uint(line, &next) || (loopback && next > duty_limit) ||
                    api->pwm->set_duty(handle, next) != MINI_OK)
                    c->write("pwm: invalid duty or write failed\n");
                else {
                    duty = next; status(c, hz, cfg.resolution_bits, duty);
                    if (loopback) {
                        uint64_t started = api->time_location->monotonic_us();
                        mini_result_t waited = api->time_location->sleep_ms(200);
                        if (waited == MINI_OK) {
                            while (api->time_location->monotonic_us() - started < 200000u) { }
                        }
                        if (waited != MINI_OK || sample_adc(api, adc) != MINI_OK)
                            c->write("pwm: settle or ADC read failed\n");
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
