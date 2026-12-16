#include <assert.h>
#include <string.h>
#include "minishell_services.h"
#define main miniiv_main
#include "../apps/miniiv/miniiv.c"
#undef main

typedef struct {
    const char *input;
    uint64_t now;
    int serial_open, pwm_open, adc_open[2];
    unsigned serial_opens, serial_closes, pwm_opens, pwm_closes, adc_opens[2], adc_closes[2];
    uint32_t duty, pins, levels, opens, closes;
    char output[4096], logs[8192]; size_t output_len, logs_len;
} fake_t;
static void console(void *ctx,const char *s)
{ fake_t *f=ctx; size_t n=strlen(s); assert(f->logs_len+n<sizeof(f->logs)); memcpy(f->logs+f->logs_len,s,n+1); f->logs_len+=n; }
static uint64_t mono(void *ctx) { fake_t *f=ctx; return f->now+=1000; }
static mini_result_t sleep_ms(void *ctx,uint32_t ms) { fake_t *f=ctx; f->now+=(uint64_t)ms*1000u; return MINI_OK; }
static mini_result_t serial_open(void *ctx,const char *ep,minishell_backend_serial_t *out)
{ fake_t *f=ctx; assert(!strcmp(ep,"usb:jtag")); if(f->serial_open) return MINI_ERR_TOO_MANY_OPEN; f->serial_open=1; ++f->serial_opens; *out=1; return MINI_OK; }
static mini_result_t serial_read(void *ctx,minishell_backend_serial_t h,void *buf,uint32_t size,uint32_t *out,uint32_t timeout)
{ fake_t *f=ctx; assert(h==1 && f->serial_open && size==1 && timeout==25); if(!*f->input) {f->now+=25000;*out=0;return MINI_ERR_TIMEOUT;} *(char *)buf=*f->input++; *out=1; return MINI_OK; }
static mini_result_t serial_write(void *ctx,minishell_backend_serial_t h,const void *buf,uint32_t size,uint32_t *out,uint32_t timeout)
{ fake_t *f=ctx; assert(h==1 && f->serial_open && timeout==25); assert(f->output_len+size<sizeof(f->output)); memcpy(f->output+f->output_len,buf,size); f->output_len+=size; f->output[f->output_len]=0; *out=size; return MINI_OK; }
static mini_result_t serial_close(void *ctx,minishell_backend_serial_t h)
{ fake_t *f=ctx; assert(h==1 && f->serial_open); f->serial_open=0; ++f->serial_closes; return MINI_OK; }
static mini_result_t pwm_open(void *ctx,uint32_t pin,uint32_t hz,uint32_t bits,uint32_t *actual)
{ fake_t *f=ctx; assert(pin==4 && hz==10000 && bits==12 && !f->pwm_open); f->pwm_open=1; ++f->pwm_opens; f->duty=0; *actual=hz; return MINI_OK; }
static mini_result_t pwm_set(void *ctx,uint32_t duty)
{ fake_t *f=ctx; assert(f->pwm_open && duty<=4095); f->duty=duty; return MINI_OK; }
static mini_result_t pwm_close(void *ctx)
{ fake_t *f=ctx; assert(f->pwm_open && f->duty==0); f->pwm_open=0; ++f->pwm_closes; return MINI_OK; }
static unsigned adc_index(uint32_t pin) { assert(pin==5 || pin==6); return pin==6?0u:1u; }
static mini_result_t adc_open(void *ctx,uint32_t pin)
{ fake_t *f=ctx; unsigned i=adc_index(pin); assert(!f->adc_open[i]); f->adc_open[i]=1; ++f->adc_opens[i]; return MINI_OK; }
static mini_result_t adc_read(void *ctx,uint32_t pin,uint32_t *raw,uint32_t *mv,uint32_t *valid)
{ fake_t *f=ctx; unsigned i=adc_index(pin); assert(f->adc_open[i]); *raw=i?600:1000; *mv=i?700:1200; *valid=1; return MINI_OK; }
static mini_result_t adc_close(void *ctx,uint32_t pin)
{ fake_t *f=ctx; unsigned i=adc_index(pin); assert(f->adc_open[i]); f->adc_open[i]=0; ++f->adc_closes[i]; return MINI_OK; }
static mini_result_t pin_open(void *ctx,uint32_t id,uint32_t mode,uint32_t initial,minishell_backend_digital_t *h)
{
    fake_t *f=ctx;
    assert((id==13 || id==15) && mode==MINI_DIGITAL_IO_MODE_OUTPUT && !initial);
    assert(!(f->pins & (1u<<id)));
    f->pins |= 1u<<id; ++f->opens; *h=id; return MINI_OK;
}
static mini_result_t pin_read(void *ctx,minishell_backend_digital_t h,uint32_t *v)
{ (void)ctx; (void)h; (void)v; return MINI_ERR_UNSUPPORTED; }
static mini_result_t pin_write(void *ctx,minishell_backend_digital_t h,uint32_t v)
{
    fake_t *f=ctx;
    assert(f->pins & (1u<<h));
    f->levels=(f->levels & ~(1u<<h)) | (v<<h); return MINI_OK;
}
static mini_result_t pin_close(void *ctx,minishell_backend_digital_t h)
{
    fake_t *f=ctx;
    assert(!f->levels && !f->duty && (f->pins & (1u<<h)));
    f->pins &= ~(1u<<h); ++f->closes; return MINI_OK;
}
int main(void)
{
    fake_t f={0};
    minishell_services_port_t p={.ctx=&f,.console_write=console,.monotonic_us=mono,.sleep_ms=sleep_ms,
        .digital_io_capabilities=MINI_DIGITAL_IO_CAP_OUTPUT,.digital_io_open=pin_open,
        .digital_io_read=pin_read,.digital_io_write=pin_write,.digital_io_close=pin_close,
        .serial_capabilities=MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE,.serial_open=serial_open,.serial_read=serial_read,.serial_write=serial_write,.serial_close=serial_close,
        .pwm_open=pwm_open,.pwm_set_duty=pwm_set,.pwm_close=pwm_close,.adc_open=adc_open,.adc_read=adc_read,.adc_close=adc_close};
    minishell_services_configure(&p);
    const char *scripts[]={"1 HELLO\n2 SET 512\n3 READ\n4 STOP\n5 QUIT\n",
                           "\nresidual\n6 HELLO\n7 EXTEND\n8 SET 3584\n9 READ\n10 SET 3616\n11 READ\n12 STOP\n13 QUIT\n"};
    for (unsigned i=0;i<2;i++) {
        f.input=scripts[i]; f.output_len=f.logs_len=0; f.output[0]=f.logs[0]=0;
        minishell_services_app_begin(); assert(miniiv_main(0,NULL)==0); minishell_services_app_end();
        assert(!f.serial_open && !f.pwm_open && !f.adc_open[0] && !f.adc_open[1] && f.duty==0 && !*f.input);
        assert(strstr(f.output,i==0 ? "MIV1 5 OK 0" : "MIV1 13 OK 0"));
        assert(strstr(f.output,i==0 ? "MIV1 1 OK 1" : "MIV1 6 OK 1"));
        assert(strstr(f.logs,"cleanup PWM zero = 0") && strstr(f.logs,"cleanup ADC5 = 0") &&
               strstr(f.logs,"cleanup ADC6 = 0") && strstr(f.logs,"cleanup PWM = 0") &&
               strstr(f.logs,"cleanup USB Serial = 0"));
    }
    assert(f.serial_opens==2 && f.serial_closes==2 && f.pwm_opens==2 && f.pwm_closes==2);
    assert(f.adc_opens[0]==2 && f.adc_opens[1]==2 && f.adc_closes[0]==2 && f.adc_closes[1]==2);
    assert(!f.opens && !f.closes);
    for (unsigned i=1;i<=2;i++) {
        f.input=i==1 ? "1 HELLO\n2 BIAS P\n3 QUIT\n" : "1 HELLO\n2 BIAS N\n3 SET 1\n4 QUIT\n";
        f.output_len=f.logs_len=0;
        minishell_services_app_begin();
        assert(miniiv_main(0,NULL)==0 && !*f.input);
        assert(!f.pins && !f.levels && f.opens==2*i && f.closes==2*i);
        assert(strstr(f.output,i==1 ? "MIV1 2 OK 2" : "MIV1 2 OK 1"));
        minishell_services_app_end();
    }
    minishell_services_configure(NULL);
    return 0;
}
