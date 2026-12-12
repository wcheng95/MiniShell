#include <assert.h>
#include <string.h>
#define main pwm_main
#include "../apps/pwm/pwm.c"
#undef main
static mini_api_t api;
static unsigned calls, index_event, closes;
static const mini_key_event_t events[] = {
    {.type=MINI_KEY_EVENT_CHAR,.codepoint='5'}, {.type=MINI_KEY_EVENT_CHAR,.codepoint='1'},
    {.type=MINI_KEY_EVENT_CHAR,.codepoint='2'}, {.type=MINI_KEY_EVENT_SPECIAL,.key=MINI_KEY_ENTER},
    {.type=MINI_KEY_EVENT_SPECIAL,.key=MINI_KEY_ESCAPE}
};
const mini_api_t *mini_api_get(void) { return &api; }
static void output(const char *s) { (void)s; }
static mini_result_t read_key(mini_key_event_t *e, uint32_t wait)
{ (void)wait; assert(index_event < sizeof(events)/sizeof(events[0])); *e = events[index_event++]; return MINI_OK; }
static mini_result_t open_pwm(const mini_pwm_config_t *c, mini_pwm_t *h, uint32_t *hz)
{ assert(c->line_id == 4 && c->frequency_hz == 10000 && c->resolution_bits == 12); *h=1; *hz=10000; return MINI_OK; }
static mini_result_t set_pwm(mini_pwm_t h, uint32_t duty)
{ assert(h == 1 && duty == 512); ++calls; return MINI_OK; }
static mini_result_t close_pwm(mini_pwm_t h) { assert(h == 1); ++closes; return MINI_OK; }
int main(void)
{
    uint32_t value;
    assert(pwm_parse_uint("0", &value) && value == 0);
    assert(pwm_parse_uint("4294967295", &value) && value == UINT32_MAX);
    assert(!pwm_parse_uint("4294967296", &value));
    assert(!pwm_parse_uint("-1", &value) && !pwm_parse_uint("", &value) && !pwm_parse_uint("1x", &value));
    mini_console_api_t c = {.struct_size=sizeof(c),.write=output};
    mini_key_input_api_t key = {.struct_size=sizeof(key),.read=read_key};
    mini_input_api_t input = {.struct_size=sizeof(input),.capabilities=MINI_INPUT_CAP_KEY,.key=&key};
    mini_pwm_api_t pwm = {.struct_size=sizeof(pwm),.capabilities=MINI_PWM_CAP_OUTPUT,.open=open_pwm,.set_duty=set_pwm,.close=close_pwm};
    api = (mini_api_t){.api_version=MINISHELL_API_VERSION,.struct_size=offsetof(mini_api_t,pwm),.console=&c,.input=&input,.pwm=&pwm};
    char *argv[] = {"pwm", "4", "10000", "12"};
    assert(pwm_main(4, argv) == 2 && calls == 0);
    api.struct_size=sizeof(api); pwm.struct_size=offsetof(mini_pwm_api_t,close);
    assert(pwm_main(4, argv) == 2);
    pwm.struct_size=sizeof(pwm);
    assert(pwm_main(4, argv) == 0 && calls == 1 && closes == 1);
    return 0;
}
