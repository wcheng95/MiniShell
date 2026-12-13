#include <assert.h>
#include <string.h>
#include "minishell_services.h"
#define main miniiv_main
#include "../apps/miniiv/miniiv.c"
#undef main
static char logs[8192]; static size_t used;
static void output(void *ctx, const char *s) { (void)ctx; size_t n=strlen(s); assert(used+n<sizeof(logs)); memcpy(logs+used,s,n+1); used+=n; }
static uint64_t mono(void *ctx) { (void)ctx; return 0; }
static mini_result_t sleep_ms(void *ctx,uint32_t n) { (void)ctx;(void)n;return MINI_OK; }
static mini_result_t s_open(void *ctx,const char *ep,minishell_backend_serial_t *h) { (void)ctx;(void)ep;*h=1;return MINI_OK; }
static mini_result_t s_read(void *ctx,minishell_backend_serial_t h,void *b,uint32_t n,uint32_t *out,uint32_t t) { (void)ctx;(void)h;(void)b;(void)n;(void)t;*out=0;return MINI_ERR_TIMEOUT; }
static mini_result_t s_write(void *ctx,minishell_backend_serial_t h,const void *b,uint32_t n,uint32_t *out,uint32_t t) { (void)ctx;(void)h;(void)b;(void)t;*out=n;return MINI_OK; }
static mini_result_t s_close(void *ctx,minishell_backend_serial_t h) { (void)ctx;(void)h;return MINI_OK; }
static mini_result_t p_open(void *ctx,uint32_t pin,uint32_t f,uint32_t bits,uint32_t *actual) { (void)ctx;(void)pin;(void)bits;*actual=f;return MINI_OK; }
static mini_result_t p_set(void *ctx,uint32_t d) { (void)ctx;(void)d;return MINI_OK; }
static mini_result_t p_close(void *ctx) { (void)ctx;return MINI_OK; }
static mini_result_t a_open(void *ctx,uint32_t pin) { (void)ctx;(void)pin;return MINI_OK; }
static mini_result_t a_read(void *ctx,uint32_t pin,uint32_t *raw,uint32_t *mv,uint32_t *valid) { (void)ctx;(void)pin;*raw=*mv=*valid=0;return MINI_OK; }
static mini_result_t a_close(void *ctx,uint32_t pin) { (void)ctx;(void)pin;return MINI_OK; }
int main(void)
{
    minishell_services_port_t p={.console_write=output,.monotonic_us=mono,.sleep_ms=sleep_ms,
        .serial_capabilities=MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE,.serial_open=s_open,.serial_read=s_read,.serial_write=s_write,.serial_close=s_close,
        .pwm_open=p_open,.pwm_set_duty=p_set,.pwm_close=p_close,.adc_open=a_open,.adc_read=a_read,.adc_close=a_close};
    minishell_services_configure(&p);
    assert(has_services(mini_api_get()));
    assert(strstr(logs,"API version actual = 3") && strstr(logs,"Serial caps low = 0x00000003"));
    assert(strstr(logs,"PWM caps low = 0x00000001") && strstr(logs,"ADC caps low = 0x00000001"));
    assert(strstr(logs,"Time monotonic_us = 1") && strstr(logs,"Time sleep_ms = 1"));
    return 0;
}
