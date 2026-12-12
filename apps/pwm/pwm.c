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
    if (argc != 4 || !pwm_parse_uint(argv[1], &cfg.line_id) ||
        !pwm_parse_uint(argv[2], &cfg.frequency_hz) ||
        !pwm_parse_uint(argv[3], &cfg.resolution_bits)) {
        c->write("usage: pwm GPIO frequency_hz resolution_bits\n"); return 2;
    }
    mini_pwm_t handle = MINI_PWM_INVALID; uint32_t hz = 0, duty = 0;
    mini_result_t r = api->pwm->open(&cfg, &handle, &hz);
    if (r != MINI_OK) { c->write("pwm: open failed\n"); return 3; }
    status(c, hz, cfg.resolution_bits, duty);
    c->write("Enter duty, status, or quit; Esc exits.\n> ");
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
            else {
                uint32_t next;
                if (overflow || !pwm_parse_uint(line, &next) || api->pwm->set_duty(handle, next) != MINI_OK)
                    c->write("pwm: invalid duty or write failed\n");
                else { duty = next; status(c, hz, cfg.resolution_bits, duty); }
            }
            length = 0; overflow = 0; c->write("> ");
        }
    }
    if (api->pwm->close(handle) != MINI_OK) { c->write("pwm: close failed\n"); result = 5; }
    return result;
}
