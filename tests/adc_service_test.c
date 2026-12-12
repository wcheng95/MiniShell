#include <assert.h>
#include "minishell_services.h"
static unsigned opens, closes;
static uint32_t raw_value = 2048, valid_value;
static mini_result_t open_result;
static mini_result_t adc_open_fake(void *c, uint32_t line)
{ (void)c; ++opens; if (line != 5 && line != 6) return MINI_ERR_ACCESS; return open_result; }
static mini_result_t adc_read_fake(void *c, uint32_t line, uint32_t *raw, uint32_t *mv, uint32_t *valid)
{ (void)c; (void)line; *raw=raw_value; *mv=1234; *valid=valid_value; return MINI_OK; }
static mini_result_t adc_close_fake(void *c, uint32_t line)
{ (void)c; (void)line; ++closes; return MINI_OK; }
static mini_result_t pwm_open_fake(void *c, uint32_t l, uint32_t f, uint32_t b, uint32_t *a)
{ (void)c; (void)l; (void)b; *a=f; return MINI_OK; }
static mini_result_t pwm_duty_fake(void *c, uint32_t d) { (void)c; (void)d; return MINI_OK; }
static mini_result_t pwm_close_fake(void *c) { (void)c; return MINI_OK; }
static mini_result_t dio_open_fake(void *c, uint32_t l, uint32_t m, uint32_t v, minishell_backend_digital_t *h)
{ (void)c; (void)m; (void)v; *h=l+1; return MINI_OK; }
static mini_result_t dio_read_fake(void *c, minishell_backend_digital_t h, uint32_t *v)
{ (void)c; (void)h; *v=0; return MINI_OK; }
static mini_result_t dio_write_fake(void *c, minishell_backend_digital_t h, uint32_t v)
{ (void)c; (void)h; (void)v; return MINI_OK; }
static mini_result_t dio_close_fake(void *c, minishell_backend_digital_t h)
{ (void)c; (void)h; return MINI_OK; }
int main(void)
{
    minishell_services_configure(NULL); assert(!mini_api_get()->adc);
    minishell_services_port_t incomplete = {.adc_open=adc_open_fake};
    minishell_services_configure(&incomplete); assert(!mini_api_get()->adc);
    minishell_services_port_t port = {.adc_open=adc_open_fake,.adc_read=adc_read_fake,.adc_close=adc_close_fake,
        .pwm_open=pwm_open_fake,.pwm_set_duty=pwm_duty_fake,.pwm_close=pwm_close_fake,
        .digital_io_capabilities=MINI_DIGITAL_IO_CAP_OUTPUT,.digital_io_open=dio_open_fake,
        .digital_io_read=dio_read_fake,.digital_io_write=dio_write_fake,.digital_io_close=dio_close_fake};
    minishell_services_configure(&port); const mini_api_t *api=mini_api_get();
    assert(api->struct_size >= offsetof(mini_api_t,adc)+sizeof(api->adc));
    const mini_adc_api_t *a=api->adc; assert(a && a->capabilities & MINI_ADC_CAP_READ);
    mini_adc_config_t c={sizeof(c),6}; mini_adc_t h=0,h2=0,h3=0;
    c.struct_size--; assert(a->open(&c,&h)==MINI_ERR_INVALID && !h); c.struct_size=sizeof(c);
    open_result=MINI_ERR_IO; assert(a->open(&c,&h)==MINI_ERR_IO && !h); open_result=MINI_OK;
    assert(a->open(&c,&h)==MINI_OK); assert(a->open(&c,&h2)==MINI_ERR_EXISTS);
    c.line_id=5; assert(a->open(&c,&h2)==MINI_OK && h != h2);
    c.line_id=4; assert(a->open(&c,&h3)==MINI_ERR_TOO_MANY_OPEN);
    mini_adc_sample_t sample={.struct_size=sizeof(sample)-1};
    assert(a->read(h,&sample)==MINI_ERR_INVALID); sample.struct_size=sizeof(sample);
    assert(a->read(h,&sample)==MINI_OK && sample.raw==2048 && !sample.millivolts_valid && sample.millivolts==0);
    valid_value=1; assert(a->read(h2,&sample)==MINI_OK && sample.millivolts==1234 && sample.millivolts_valid);
    raw_value=4096; assert(a->read(h,&sample)==MINI_ERR_IO); raw_value=0; valid_value=2;
    assert(a->read(h,&sample)==MINI_ERR_IO); valid_value=1;
    mini_pwm_config_t pc={sizeof(pc),6,10000,12}; mini_pwm_t ph; uint32_t hz;
    mini_digital_io_config_t dc={sizeof(dc),5,MINI_DIGITAL_IO_MODE_OUTPUT,0}; mini_digital_io_t dh;
    assert(api->pwm->open(&pc,&ph,&hz)==MINI_ERR_EXISTS);
    assert(api->digital_io->open(&dc,&dh)==MINI_ERR_EXISTS);
    assert(a->close(h)==MINI_OK && a->close(h)==MINI_ERR_BAD_HANDLE);
    assert(api->pwm->open(&pc,&ph,&hz)==MINI_OK); c.line_id=6;
    assert(a->open(&c,&h)==MINI_ERR_EXISTS); assert(api->pwm->close(ph)==MINI_OK);
    assert(a->close(h2)==MINI_OK); assert(api->digital_io->open(&dc,&dh)==MINI_OK);
    c.line_id=5; assert(a->open(&c,&h)==MINI_ERR_EXISTS);
    assert(api->digital_io->close(dh)==MINI_OK); assert(a->open(&c,&h)==MINI_OK);
    c.line_id=6; assert(a->open(&c,&h2)==MINI_OK);
    minishell_services_app_end(); assert(closes==4);
    assert(a->read(h,&sample)==MINI_ERR_BAD_HANDLE);
    assert(opens==5);
    return 0;
}
