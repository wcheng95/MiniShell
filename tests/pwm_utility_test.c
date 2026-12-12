#include <assert.h>
#include <string.h>
#define main pwm_main
#include "../apps/pwm/pwm.c"
#undef main
static mini_api_t api;
static unsigned writes, pwm_closes, adc_closes, reads, sleeps;
static int uncalibrated, fail_open;
static uint64_t time_us;
static const char *input;
static char output_text[8192]; static size_t output_len;
const mini_api_t *mini_api_get(void) { return &api; }
static void output(const char *s) { size_t n=strlen(s); assert(output_len+n<sizeof(output_text)); memcpy(output_text+output_len,s,n+1); output_len+=n; }
static mini_result_t read_key(mini_key_event_t *e, uint32_t wait)
{ (void)wait; assert(*input); char ch=*input++; e->type=ch=='\n' ? MINI_KEY_EVENT_SPECIAL : MINI_KEY_EVENT_CHAR; e->key=ch=='\n' ? MINI_KEY_ENTER : 0; e->codepoint=(uint32_t)ch; return MINI_OK; }
static mini_result_t open_pwm(const mini_pwm_config_t *c, mini_pwm_t *h, uint32_t *hz)
{ assert(c->line_id==4 && c->frequency_hz==10000 && c->resolution_bits==12); *h=1; *hz=10000; return MINI_OK; }
static mini_result_t set_pwm(mini_pwm_t h, uint32_t duty)
{ assert(h==1 && (duty==512 || duty==3584)); ++writes; return MINI_OK; }
static mini_result_t close_pwm(mini_pwm_t h) { assert(h==1); ++pwm_closes; return MINI_OK; }
static mini_result_t open_adc(const mini_adc_config_t *c, mini_adc_t *h)
{ assert(c->line_id==6); if (fail_open) return MINI_ERR_IO; *h=2; return MINI_OK; }
static mini_result_t read_adc(mini_adc_t h, mini_adc_sample_t *s)
{ assert(h==2); s->raw=100+(reads%2); s->millivolts=1234; s->millivolts_valid=uncalibrated ? 0u : 1u; ++reads; return MINI_OK; }
static mini_result_t close_adc(mini_adc_t h) { assert(h==2); ++adc_closes; return MINI_OK; }
static uint64_t monotonic(void) { time_us+=137; return time_us; }
static mini_result_t sleep_ms(uint32_t ms) { assert(ms==200); ++sleeps; return MINI_OK; }
int main(void)
{
    uint32_t v; assert(pwm_parse_uint("0",&v) && v==0); assert(pwm_parse_uint("4294967295",&v) && v==UINT32_MAX);
    assert(!pwm_parse_uint("4294967296",&v) && !pwm_parse_uint("-1",&v) && !pwm_parse_uint("",&v) && !pwm_parse_uint("1x",&v));
    mini_console_api_t c={.struct_size=sizeof(c),.write=output};
    mini_key_input_api_t key={.struct_size=sizeof(key),.read=read_key};
    mini_input_api_t in={.struct_size=sizeof(in),.capabilities=MINI_INPUT_CAP_KEY,.key=&key};
    mini_pwm_api_t pwm={.struct_size=sizeof(pwm),.capabilities=MINI_PWM_CAP_OUTPUT,.open=open_pwm,.set_duty=set_pwm,.close=close_pwm};
    mini_adc_api_t adc={.struct_size=sizeof(adc),.capabilities=MINI_ADC_CAP_READ,.open=open_adc,.read=read_adc,.close=close_adc};
    mini_time_location_api_t time={.struct_size=sizeof(time),.monotonic_us=monotonic,.sleep_ms=sleep_ms};
    api=(mini_api_t){.api_version=MINISHELL_API_VERSION,.struct_size=offsetof(mini_api_t,pwm),.console=&c,.input=&in,.pwm=&pwm,.adc=&adc,.time_location=&time};
    char *legacy[]={"pwm","4","10000","12"}; char *loop[]={"pwm","4","10000","12","6"};
    assert(pwm_main(4,legacy)==2); api.struct_size=sizeof(api); pwm.struct_size=offsetof(mini_pwm_api_t,close);
    assert(pwm_main(4,legacy)==2); pwm.struct_size=sizeof(pwm);
    input="512\nquit\n"; assert(pwm_main(4,legacy)==0 && writes==1 && pwm_closes==1);
    api.struct_size=offsetof(mini_api_t,adc); assert(pwm_main(5,loop)==2 && pwm_closes==1);
    api.struct_size=sizeof(api); adc.struct_size=offsetof(mini_adc_api_t,close); assert(pwm_main(5,loop)==2);
    adc.struct_size=sizeof(adc); output_len=0; output_text[0]=0;
    input="3585\n3584\nread\nquit\n"; assert(pwm_main(5,loop)==0);
    assert(writes==2 && pwm_closes==2 && adc_closes==1 && sleeps==1 && reads==200);
    assert(strstr(output_text,"invalid duty") && strstr(output_text,"raw mean 100.50 min 100 max 101"));
    assert(strstr(output_text,"calibrated mean 1234.00 mV") && strstr(output_text,"137us"));
    output_len=0; output_text[0]=0; uncalibrated=1; input="read\nquit\n";
    assert(pwm_main(5,loop)==0 && strstr(output_text,"calibrated mV unavailable"));
    fail_open=1; assert(pwm_main(5,loop)==3 && pwm_closes==4 && adc_closes==2);
    return 0;
}
