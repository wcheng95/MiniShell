#include <assert.h>
#include <stdio.h>
#include <string.h>
#define main miniiv_main
#include "../apps/miniiv/miniiv.c"
#undef main
static mini_api_t api;
static const char *input;
static char output[8192]; static uint32_t out_len;
static uint32_t duty, samples[2], closed_adc, closed_pwm, closed_serial, writes, fail_read, cleanup_fails, opened_adc, nonzero_sets;
static int write_timeouts, fail_second_adc, abort_after, fail_serial_open, fail_pwm_open, fail_adc6_open, fail_serial_read;
static uint32_t raw_values[2], mv_values[2], valid_values[2];
static int check_terminal_zero, check_limit_zero, fail_terminal_write;
static uint32_t mixed_high_count;
static uint64_t delay_input;
static char diagnostics[8192]; static size_t diag_len;
static uint64_t now_us, set_time;
static int check_set_delay;
const mini_api_t *mini_api_get(void) { return &api; }
static mini_result_t serial_open(const char *ep, mini_serial_t *s) { assert(!strcmp(ep,"usb:jtag")); if(fail_serial_open) return MINI_ERR_IO; *s=1; return MINI_OK; }
static mini_result_t serial_read(mini_serial_t s, void *buf, uint32_t size, uint32_t *n, uint32_t t)
{ assert(s==1 && size==1 && t==25); if (fail_serial_read) { *n=0; return MINI_ERR_IO; } if (now_us<delay_input || !*input) { *n=0; now_us+=25000; return MINI_ERR_TIMEOUT; } *(char *)buf=*input++; *n=1; return MINI_OK; }
static mini_result_t serial_write(mini_serial_t s, const void *buf, uint32_t size, uint32_t *n, uint32_t t)
{ assert(s==1 && t==25); if (fail_terminal_write && strstr((const char *)buf,"DATA ")) { *n=0; return MINI_ERR_IO; } if (check_set_delay) { if (strstr((const char *)buf,"OK ")) assert(now_us-set_time>=500000u); check_set_delay=0; } ++writes; if (write_timeouts>0) { --write_timeouts; *n=0; now_us+=25000; return MINI_ERR_TIMEOUT; } *n=size>3 ? 3 : size; assert(out_len+*n<sizeof(output)); memcpy(output+out_len,buf,*n); out_len+=*n; output[out_len]=0; if (strstr(output,"ERR")) assert(duty==0); if (check_terminal_zero && strstr(output,"DATA 4095")) assert(duty==0); if (check_limit_zero && strstr(output,"MIV1 4 DATA 3584")) assert(duty==0); return MINI_OK; }
static mini_result_t serial_close(mini_serial_t s) { assert(s==1); ++closed_serial; return MINI_OK; }
static mini_result_t pwm_open(const mini_pwm_config_t *c, mini_pwm_t *h, uint32_t *f)
{ assert(c->line_id==4 && c->frequency_hz==10000 && c->resolution_bits==12); if(fail_pwm_open) return MINI_ERR_IO; *h=2; *f=10000; duty=0; return MINI_OK; }
static mini_result_t pwm_set(mini_pwm_t h, uint32_t d)
{ assert(h==2 && d<=4095); duty=d; if (d) { ++nonzero_sets; set_time=now_us; check_set_delay=1; } if (cleanup_fails && opened_adc==2 && d==0) return MINI_ERR_IO; return MINI_OK; }
static mini_result_t pwm_close(mini_pwm_t h) { assert(h==2); ++closed_pwm; return MINI_OK; }
static mini_result_t adc_open(const mini_adc_config_t *c, mini_adc_t *h)
{ assert(c->line_id==5 || c->line_id==6); if ((fail_second_adc && c->line_id==5) || (fail_adc6_open && c->line_id==6)) return MINI_ERR_IO; ++opened_adc; *h=c->line_id; return MINI_OK; }
static mini_result_t adc_read(mini_adc_t h, mini_adc_sample_t *s)
{ assert(h==5 || h==6); if (fail_read) return MINI_ERR_IO; unsigned i=h==6?0:1; ++samples[i]; s->raw=raw_values[i]; s->millivolts=(i==0 && mixed_high_count && (samples[i]-1u)%100u<mixed_high_count) ? mv_values[i]+1u : mv_values[i]; s->millivolts_valid=valid_values[i]; return MINI_OK; }
static mini_result_t adc_close(mini_adc_t h) { assert(h==5 || h==6); ++closed_adc; return MINI_OK; }
static void console_write(const char *s) { size_t n=strlen(s); assert(diag_len+n<sizeof(diagnostics)); memcpy(diagnostics+diag_len,s,n+1); diag_len+=n; }
static mini_result_t read_key(mini_key_event_t *ev, uint32_t timeout)
{ assert(timeout==MINI_WAIT_NONE); if (abort_after>0 && --abort_after==0) { ev->type=MINI_KEY_EVENT_SPECIAL; ev->key=MINI_KEY_ESCAPE; return MINI_OK; } return MINI_ERR_TIMEOUT; }
static uint64_t mono(void) { now_us+=1000; return now_us; }
static mini_result_t sleep_ms(uint32_t ms) { now_us+=(uint64_t)ms*1000u; return MINI_OK; }
static void reset(const char *text)
{ input=text; output[0]=0; out_len=0; duty=0; samples[0]=samples[1]=closed_adc=closed_pwm=closed_serial=writes=0; now_us=0; fail_read=cleanup_fails=opened_adc=nonzero_sets=0; write_timeouts=fail_second_adc=check_set_delay=abort_after=0; fail_serial_open=fail_pwm_open=fail_adc6_open=fail_serial_read=0; delay_input=0; diag_len=0; diagnostics[0]=0; raw_values[0]=456; raw_values[1]=123; mv_values[0]=700; mv_values[1]=200; valid_values[0]=1; valid_values[1]=0; check_terminal_zero=check_limit_zero=fail_terminal_write=0; mixed_high_count=0; }
/* A/B open G15/G13, V/v and B/b drive high/low, X/Y close G13/G15. */
static char trace[128];
static unsigned calls, fail_at;
static mini_result_t record(char op)
{
    assert(calls+1<sizeof(trace));
    trace[calls++]=op; trace[calls]=0;
    return calls==fail_at ? MINI_ERR_IO : MINI_OK;
}
static mini_result_t gpio_open(const mini_digital_io_config_t *cfg, mini_digital_io_t *h)
{
    assert(cfg->struct_size==sizeof(*cfg) && cfg->mode==MINI_DIGITAL_IO_MODE_OUTPUT && !cfg->initial_level);
    assert(cfg->line_id==15 || cfg->line_id==13);
    mini_result_t r=record(cfg->line_id==15?'A':'B');
    if (r==MINI_OK) *h=cfg->line_id;
    return r;
}
static mini_result_t gpio_write(mini_digital_io_t h,uint32_t level)
{
    assert((h==13 || h==15) && level<=1);
    return record(h==15 ? (level?'V':'v') : (level?'B':'b'));
}
static mini_result_t gpio_close(mini_digital_io_t h)
{
    assert(h==13 || h==15);
    return record(h==13?'X':'Y');
}
static void run_bias(int result,const char *expected,const char *response)
{
    assert(miniiv_main(0,NULL)==result && !duty && closed_pwm==1 && closed_adc==2 && closed_serial==1);
    assert(!strcmp(trace,expected) && strstr(output,response));
    calls=fail_at=0; trace[0]=0;
}
static void test_bias(void)
{
    mini_digital_io_api_t io={.struct_size=sizeof(io),.capabilities=MINI_DIGITAL_IO_CAP_OUTPUT,
                              .open=gpio_open,.write=gpio_write,.close=gpio_close};
    const char *n="1 HELLO\n2 BIAS N\n";
    reset(n); run_bias(4,"","MIV1 2 ERR bias");
    api.digital_io=&io;
    io.struct_size=offsetof(mini_digital_io_api_t,close);
    reset(n); run_bias(4,"","ERR bias"); io.struct_size=sizeof(io);
    io.capabilities=0; reset(n); run_bias(4,"","ERR bias"); io.capabilities=MINI_DIGITAL_IO_CAP_OUTPUT;
    io.write=NULL; reset(n); run_bias(4,"","ERR bias"); io.write=gpio_write;
    reset("0 BIAS P\n1 HELLO\n2 QUIT\n"); run_bias(0,"","MIV1 2 OK 0");
    reset("1 HELLO\n2 BIAS N x\n"); run_bias(4,"","ERR command");
    reset("1 HELLO\n2 SET 1\n3 BIAS OFF\n"); run_bias(4,"","MIV1 3 ERR state");
    reset("1 HELLO\n2 EXTEND\n3 BIAS N\n"); run_bias(4,"","ERR state");
    reset("1 HELLO\n2 BIAS OFF\n3 BIAS N\n4 BIAS P\n5 BIAS OFF\n6 QUIT\n");
    run_bias(0,"ABbb" "bB" "bVb" "Bvb" "bvbXY","MIV1 6 OK 0");
    assert(strstr(output,"MIV1 2 OK 0\n\nMIV1 3 OK 1\n\nMIV1 4 OK 2\n\nMIV1 5 OK 0\n"));
    reset("1 HELLO\n2 BIAS N\n3 SET 3584\n4 READ\n5 STOP\n6 EXTEND\n7 QUIT\n");
    run_bias(0,"ABbBbvb" "bvbXY","MIV1 4 DATA 3584");
    assert(strstr(output,"MIV1 5 OK 0") && strstr(output,"MIV1 6 OK 4095"));
    reset("1 HELLO\n2 BIAS P\n3 SET 0\n4 STOP\n5 QUIT\n");
    run_bias(0,"ABbVbBvbbvbXY","MIV1 4 OK 0");
    reset("1 HELLO\n2 BIAS P\n3 SET 1\n"); run_bias(4,"ABbVbBvbXY","ERR state"); assert(!nonzero_sets);
    reset("1 HELLO\n2 BIAS P\n3 EXTEND\n"); run_bias(4,"ABbVbBvbXY","ERR state");
    reset("1 HELLO\n2 BIAS N\n3 EXTEND\n"); run_bias(4,"ABbBbvbXY","ERR state");
    reset("1 HELLO\n2 BIAS N\n3 SET 3585\n"); run_bias(4,"ABbBbvbXY","ERR limit");
    reset(n); run_bias(4,"ABbBbvbXY","MIV1 2 OK 1"); assert(strstr(diagnostics,"idle timeout"));
    reset(n); abort_after=(int)strlen(n)+1; run_bias(4,"ABbBbvbXY","OK 1"); assert(strstr(diagnostics,"local Esc"));
    reset("1 HELLO\n2 BIAS N\n3 READ\n"); fail_read=1; run_bias(4,"ABbBbvbXY","ERR read");
    reset("1 HELLO\n2 BIAS N\n3 READ\n"); fail_terminal_write=1; run_bias(4,"ABbBbvbXY","MIV1 2 OK 1");
    assert(strstr(diagnostics,"serial write failure"));
    const char *failed[]={"A","ABvY","ABbbvbXY","ABbVbvbXY","ABbVbBvbXY"};
    for (unsigned i=0;i<5;i++) {
        reset("1 HELLO\n2 BIAS P\n"); fail_at=i+1;
        run_bias(4,failed[i],"MIV1 2 ERR bias"); assert(!strstr(output,"MIV1 2 OK"));
    }
    reset("1 HELLO\n2 BIAS N\n3 STOP\n"); fail_at=5;
    run_bias(4,"ABbBbvbbvbXY","MIV1 3 ERR stop");
    for (unsigned i=5;i<=9;i++) {
        reset("1 HELLO\n2 BIAS N\n3 QUIT\n"); fail_at=i;
        run_bias(5,"ABbBbvbXY","MIV1 3 ERR stop"); assert(!strstr(output,"MIV1 3 OK"));
    }
    api.digital_io=NULL;
}
int main(void)
{
    command_t c=parse_command("42 SET 3584"); assert(c.id==42 && c.code==3584 && c.kind==CMD_SET);
    assert(parse_command("42 SET 3585").kind==CMD_SET);
    assert(parse_command("4294967296 HELLO").id==0);
    assert(parse_command("123 READ x").kind==CMD_BAD && parse_command("123 READ x").id==123);
    assert(parse_command("1 SET -1").kind==CMD_BAD && parse_command("1 SET 1x").kind==CMD_BAD);
    mini_serial_api_t serial={.struct_size=sizeof(serial),.capabilities=MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE,.open=serial_open,.read=serial_read,.write=serial_write,.close=serial_close};
    mini_pwm_api_t pwm={.struct_size=sizeof(pwm),.capabilities=MINI_PWM_CAP_OUTPUT,.open=pwm_open,.set_duty=pwm_set,.close=pwm_close};
    mini_adc_api_t adc={.struct_size=sizeof(adc),.capabilities=MINI_ADC_CAP_READ,.open=adc_open,.read=adc_read,.close=adc_close};
    mini_time_location_api_t time={.struct_size=sizeof(time),.monotonic_us=mono,.sleep_ms=sleep_ms};
    mini_console_api_t console={.struct_size=sizeof(console),.write=console_write};
    mini_key_input_api_t key={.struct_size=sizeof(key),.read=read_key};
    mini_input_api_t in={.struct_size=sizeof(in),.capabilities=MINI_INPUT_CAP_KEY,.key=&key};
    api=(mini_api_t){.api_version=MINISHELL_API_VERSION,.struct_size=sizeof(api),.serial=&serial,.pwm=&pwm,.adc=&adc,.time_location=&time,.input=&in,.console=&console};
    reset(""); assert(has_services(&api));
    assert(strstr(diagnostics,"API version actual = 3") && strstr(diagnostics,"Serial size required") &&
           strstr(diagnostics,"Serial caps low = 0x00000003") && strstr(diagnostics,"ADC read = 1"));
    api.api_version=4; reset(""); assert(!has_services(&api) && strstr(diagnostics,"API version valid = 0")); api.api_version=MINISHELL_API_VERSION;
    api.struct_size=offsetof(mini_api_t,adc); reset(""); assert(!has_services(&api) && strstr(diagnostics,"API size valid = 0")); api.struct_size=sizeof(api);
    serial.struct_size=offsetof(mini_serial_api_t,close); reset(""); assert(!has_services(&api) && strstr(diagnostics,"Serial size valid = 0") && strstr(diagnostics,"Serial close = 0")); serial.struct_size=sizeof(serial);
    serial.capabilities=MINI_SERIAL_CAP_READ; reset(""); assert(!has_services(&api) && strstr(diagnostics,"Serial caps valid = 0")); serial.capabilities=MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE;
    serial.read=NULL; reset(""); assert(!has_services(&api) && strstr(diagnostics,"Serial read = 0")); serial.read=serial_read;
    pwm.struct_size=offsetof(mini_pwm_api_t,close); reset(""); assert(!has_services(&api) && strstr(diagnostics,"PWM size valid = 0")); pwm.struct_size=sizeof(pwm);
    pwm.capabilities=0; reset(""); assert(!has_services(&api) && strstr(diagnostics,"PWM caps valid = 0")); pwm.capabilities=MINI_PWM_CAP_OUTPUT;
    pwm.set_duty=NULL; reset(""); assert(!has_services(&api) && strstr(diagnostics,"PWM set_duty = 0")); pwm.set_duty=pwm_set;
    adc.struct_size=offsetof(mini_adc_api_t,close); reset(""); assert(!has_services(&api) && strstr(diagnostics,"ADC size valid = 0")); adc.struct_size=sizeof(adc);
    adc.capabilities=0; reset(""); assert(!has_services(&api) && strstr(diagnostics,"ADC caps valid = 0")); adc.capabilities=MINI_ADC_CAP_READ;
    adc.read=NULL; reset(""); assert(!has_services(&api) && strstr(diagnostics,"ADC read = 0")); adc.read=adc_read;
    time.struct_size=offsetof(mini_time_location_api_t,sleep_ms); reset(""); assert(!has_services(&api) && strstr(diagnostics,"Time size valid = 0")); time.struct_size=sizeof(time);
    time.sleep_ms=NULL; reset(""); assert(!has_services(&api) && strstr(diagnostics,"Time sleep_ms = 0")); time.sleep_ms=sleep_ms;
#define CHECK_MISSING(table,field,restore,label) do { \
    (table).field=NULL; reset(""); assert(!has_services(&api) && strstr(diagnostics,label " = 0")); \
    (table).field=(restore); \
} while (0)
    CHECK_MISSING(serial,open,serial_open,"Serial open");
    CHECK_MISSING(serial,write,serial_write,"Serial write");
    CHECK_MISSING(serial,close,serial_close,"Serial close");
    CHECK_MISSING(pwm,open,pwm_open,"PWM open");
    CHECK_MISSING(pwm,close,pwm_close,"PWM close");
    CHECK_MISSING(adc,open,adc_open,"ADC open");
    CHECK_MISSING(adc,close,adc_close,"ADC close");
    CHECK_MISSING(time,monotonic_us,mono,"Time monotonic_us");
#undef CHECK_MISSING
    reset("\n1 HELLO\r\n2 SET 2048\n3 READ\n4 STOP\n5 QUIT\n");
    write_timeouts=2; assert(miniiv_main(0,NULL)==0 && duty==0 && closed_adc==2 && closed_pwm==1 && closed_serial==1);
    assert(samples[0]==100 && samples[1]==100 && writes>5);
    assert(strstr(output,"MIV1 1 OK 1\n") && strstr(output,"MIV1 2 OK 2048\n"));
    assert(strstr(output,"MIV1 3 DATA 2048 45600 12300 70000 0 1 0\n"));
    assert(strstr(output,"MIV1 4 OK 0\n") && strstr(output,"MIV1 5 OK 0\n"));
    reset("1 HELLO\n8 SET 3585\n"); assert(miniiv_main(0,NULL)==4 && duty==0 && strstr(output,"MIV1 8 ERR limit\n") && closed_adc==2);
    reset(""); assert(miniiv_main(0,NULL)==4 && duty==0 && closed_adc==2 && closed_serial==1);
    assert(now_us>=60000000u && strstr(diagnostics,"initial HELLO timeout"));
    reset("1 HELLO\n"); assert(miniiv_main(0,NULL)==4 && now_us>=5000000u && now_us<60000000u);
    assert(strstr(diagnostics,"idle timeout"));
    reset("1 HELLO\n2 QUIT\n"); delay_input=10000000u;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 1 OK 1"));
    reset("1 SET 100\n2 HELLO\n3 QUIT\n"); assert(miniiv_main(0,NULL)==0 && duty==0 && nonzero_sets==0);
    assert(!strstr(output,"MIV1 1") && strstr(output,"MIV1 2 OK 1"));
    assert(strstr(diagnostics,"required API availability = 1") && strstr(diagnostics,"READY") && strstr(diagnostics,"cleanup USB Serial = 0"));
    char residual[512];
    strcpy(residual,"\n\r\nnoise from shell\n\033[2K\nmalformed\rX\n");
    size_t residual_len=strlen(residual); memset(residual+residual_len,'Z',120); residual_len+=120;
    strcpy(residual+residual_len,"\n1 HELLO\n2 SET 512\n3 QUIT\n");
    reset(residual); assert(miniiv_main(0,NULL)==0 && nonzero_sets==1 && duty==0);
    assert(strstr(output,"MIV1 1 OK 1") && strstr(output,"MIV1 2 OK 512") && !strstr(output,"ERR"));
    reset("1 HELLO\n\n"); assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 0 ERR command"));
    static char flood[65016];
    for (size_t i=0;i<65000;i++) flood[i]=(i%5u==4u)?'\n':'x';
    strcpy(flood+65000,"1 HELLO\n");
    reset(flood); assert(miniiv_main(0,NULL)==4 && now_us>=60000000u && now_us<60100000u);
    assert(nonzero_sets==0 && !strstr(output,"MIV1") && strstr(diagnostics,"initial HELLO timeout"));
    for (size_t i=0;i<65000;i++) flood[i]="1 SET 123\n"[i%10u];
    reset(flood); assert(miniiv_main(0,NULL)==4 && now_us>=60000000u && now_us<60100000u);
    assert(nonzero_sets==0 && !strstr(output,"MIV1") && strstr(diagnostics,"initial HELLO timeout"));
    reset("1 HELLO\n10 SET 123\n9 READ\n"); fail_read=1; assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 9 ERR read\n") && duty==0);
    char long_line[140]; memset(long_line,'A',sizeof(long_line));
    memcpy(long_line,"1 HELLO\n12 ",11); long_line[sizeof(long_line)-1]=0;
    reset(long_line); assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 12 ERR line\n"));
    reset("1 HELLO\n7 HE\rLLO\n"); assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 7 ERR line\n"));
    reset(""); fail_second_adc=1; assert(miniiv_main(0,NULL)==3 && closed_adc==1 && closed_pwm==1 && closed_serial==1 && strstr(output,"MIV1 0 ERR setup\n"));
    reset("1 HELLO\n2 SET 100\n"); write_timeouts=1000;
    assert(miniiv_main(0,NULL)==4 && duty==0 && closed_adc==2 && closed_pwm==1);
    reset("1 HELLO\n2 SET 100\n"); abort_after=30;
    assert(miniiv_main(0,NULL)==4 && duty==0 && closed_adc==2 && closed_pwm==1);
    reset("1 HELLO\n2 QUIT\n"); cleanup_fails=1; assert(miniiv_main(0,NULL)==5 && closed_adc==2 && closed_pwm==1 && closed_serial==1);
    reset(""); fail_serial_open=1; assert(miniiv_main(0,NULL)==3 && strstr(diagnostics,"USB Serial open = -6"));
    reset(""); fail_pwm_open=1; assert(miniiv_main(0,NULL)==3 && strstr(diagnostics,"PWM open = -6"));
    reset(""); fail_adc6_open=1; assert(miniiv_main(0,NULL)==3 && strstr(diagnostics,"ADC6 open = -6"));
    reset(""); fail_second_adc=1; assert(miniiv_main(0,NULL)==3 && strstr(diagnostics,"ADC5 open = -6"));
    reset(""); fail_serial_read=1; assert(miniiv_main(0,NULL)==4 && strstr(diagnostics,"serial read failure = -6"));
    /* EXTEND is accepted only after HELLO and every upper step needs a read. */
    reset("1 EXTEND\n2 HELLO\n3 SET 3585\n");
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 3 ERR limit") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3616\n");
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 3 ERR step") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 SET 3616\n");
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 2 OK 4095") && strstr(output,"MIV1 4 ERR readback") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 HELLO\n6 SET 3616\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 6 ERR readback") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3617\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 5 ERR step") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n");
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 4 ERR adc_invalid") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n"); valid_values[0]=0; valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 4 ERR adc_invalid") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n"); valid_values[1]=1; raw_values[1]=4095;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 4 ERR adc_invalid") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n"); valid_values[1]=1; raw_values[0]=4095;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 4 ERR adc_invalid") && samples[1]==0 && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n"); valid_values[1]=1; raw_values[1]=0;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 4 ERR adc_invalid") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 READ\n7 SET 3584\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 7 ERR step") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 STOP\n7 QUIT\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 6 OK 0") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 QUIT\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 6 OK 0") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(diagnostics,"idle timeout") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 SET 3648\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"MIV1 6 ERR readback") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 STOP\n6 QUIT\n"); valid_values[1]=1; mv_values[0]=2900; mv_values[1]=2200; check_limit_zero=1;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 4 DATA 3584 ") && strstr(output,"MIV1 4 ERR limit") && !strstr(output,"MIV1 5 OK 0") && duty==0 && closed_serial==1);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n");
    valid_values[1]=1; mv_values[0]=2900; mv_values[1]=2200; cleanup_fails=1;
    assert(miniiv_main(0,NULL)==5 && strstr(output,"MIV1 4 DATA 3584 ") &&
           strstr(output,"MIV1 4 ERR shutdown") && closed_pwm==1 && closed_adc==2);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n");
    valid_values[1]=1; mv_values[0]=2900; mv_values[1]=2200; cleanup_fails=1; fail_terminal_write=1;
    assert(miniiv_main(0,NULL)==5 && strstr(output,"MIV1 4 ERR shutdown") && closed_pwm==1 && closed_adc==2);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n"); valid_values[1]=1; mv_values[0]=2500; mv_values[1]=2900;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 4 DATA 3584 ") && strstr(output,"MIV1 4 ERR limit") && !strstr(output,"MIV1 5 OK 3616") && duty==0 && closed_serial==1);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 READ\n7 QUIT\n"); valid_values[1]=1; mv_values[0]=999; mv_values[1]=200;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 5 OK 3616") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 QUIT\n"); valid_values[1]=1; mv_values[0]=1000; mv_values[1]=200;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 4 DATA 3584 ") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n6 READ\n7 QUIT\n");
    valid_values[1]=1; mv_values[0]=999; mv_values[1]=200; mixed_high_count=35;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 5 OK 3616") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 3584\n4 READ\n5 SET 3616\n");
    valid_values[1]=1; mv_values[0]=999; mv_values[1]=200; mixed_high_count=36;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"MIV1 4 DATA 3584 ") &&
           strstr(output,"MIV1 4 ERR limit") && !strstr(output,"MIV1 5 OK 3616") && duty==0 && closed_serial==1);
    char sweep[2048]; size_t at=0; int id=1;
    at+=(size_t)snprintf(sweep+at,sizeof(sweep)-at,"%d HELLO\n%d EXTEND\n%d SET 3584\n%d READ\n",id,id+1,id+2,id+3); id+=4;
    for (unsigned code=3616;code<4095;code+=32) {
        at+=(size_t)snprintf(sweep+at,sizeof(sweep)-at,"%d SET %u\n%d READ\n",id,code,id+1); id+=2;
    }
    (void)snprintf(sweep+at,sizeof(sweep)-at,"%d SET 4095\n%d READ\n%d STOP\n%d QUIT\n",id,id+1,id+2,id+3);
    reset(sweep); valid_values[1]=1; check_terminal_zero=1;
    assert(miniiv_main(0,NULL)==0 && strstr(output,"DATA 4095 ") && strstr(output,"ERR limit") && duty==0 && closed_adc==2 && closed_pwm==1);
    reset("1 HELLO\n2 SET 4095\n");
    assert(miniiv_main(0,NULL)==4 && strstr(output,"ERR limit") && duty==0);
    reset("1 HELLO\n2 EXTEND\n3 SET 4096\n"); valid_values[1]=1;
    assert(miniiv_main(0,NULL)==4 && strstr(output,"ERR limit") && duty==0);
    test_bias();
    api.struct_size=offsetof(mini_api_t,adc); reset(""); assert(miniiv_main(0,NULL)==2 && strstr(diagnostics,"required API availability = 0"));
    return 0;
}
