#include <assert.h>
#include <stddef.h>
#include "minishell_services.h"

static unsigned opens, closes, writes;
static mini_result_t open_result, close_result;
static mini_result_t fake_open(void *ctx, uint32_t line, uint32_t hz, uint32_t bits, uint32_t *actual)
{ (void)ctx; (void)line; (void)bits; ++opens; *actual = hz; return open_result; }
static mini_result_t fake_duty(void *ctx, uint32_t duty)
{ (void)ctx; (void)duty; ++writes; return MINI_OK; }
static mini_result_t fake_close(void *ctx)
{ (void)ctx; ++closes; return close_result; }
static mini_result_t dio_open(void *ctx, uint32_t line, uint32_t mode, uint32_t level, minishell_backend_digital_t *out)
{ (void)ctx; (void)mode; (void)level; *out = line + 1; return MINI_OK; }
static mini_result_t dio_read(void *ctx, minishell_backend_digital_t h, uint32_t *v)
{ (void)ctx; (void)h; *v = 0; return MINI_OK; }
static mini_result_t dio_write(void *ctx, minishell_backend_digital_t h, uint32_t v)
{ (void)ctx; (void)h; (void)v; return MINI_OK; }
static mini_result_t dio_close(void *ctx, minishell_backend_digital_t h)
{ (void)ctx; (void)h; return MINI_OK; }
int main(void)
{
    minishell_services_configure(NULL);
    assert(mini_api_get()->pwm == NULL);
    minishell_services_port_t incomplete = {.pwm_open = fake_open, .pwm_set_duty = fake_duty};
    minishell_services_configure(&incomplete);
    assert(mini_api_get()->pwm == NULL);
    minishell_services_port_t port = {.pwm_open = fake_open, .pwm_set_duty = fake_duty,
        .pwm_close = fake_close, .digital_io_capabilities = MINI_DIGITAL_IO_CAP_OUTPUT,
        .digital_io_open = dio_open, .digital_io_read = dio_read,
        .digital_io_write = dio_write, .digital_io_close = dio_close};
    minishell_services_configure(&port);
    const mini_api_t *api = mini_api_get();
    assert(api->struct_size >= offsetof(mini_api_t, pwm) + sizeof(api->pwm));
    const mini_pwm_api_t *p = api->pwm;
    assert(p && p->struct_size == sizeof(*p) && (p->capabilities & MINI_PWM_CAP_OUTPUT));
    mini_pwm_config_t cfg = {sizeof(cfg), 4, 10000, 12}; mini_pwm_t h, h2; uint32_t hz;
    cfg.struct_size--; assert(p->open(&cfg, &h, &hz) == MINI_ERR_INVALID && !h);
    cfg.struct_size = sizeof(cfg); cfg.resolution_bits = 32;
    assert(p->open(&cfg, &h, &hz) == MINI_ERR_INVALID);
    cfg.resolution_bits = 12; open_result = MINI_ERR_IO;
    assert(p->open(&cfg, &h, &hz) == MINI_ERR_IO && h == MINI_PWM_INVALID);
    open_result = MINI_OK; assert(p->open(&cfg, &h, &hz) == MINI_OK && hz == 10000);
    assert(p->open(&cfg, &h2, &hz) == MINI_ERR_TOO_MANY_OPEN);
    mini_digital_io_config_t dc = {sizeof(dc), 4, MINI_DIGITAL_IO_MODE_OUTPUT, 0};
    mini_digital_io_t d;
    assert(api->digital_io->open(&dc, &d) == MINI_ERR_EXISTS);
    assert(p->set_duty(h, 4095) == MINI_OK && writes == 1);
    assert(p->set_duty(h, 4096) == MINI_ERR_INVALID && writes == 1);
    assert(p->close(h) == MINI_OK && closes == 1);
    assert(p->close(h) == MINI_ERR_BAD_HANDLE);
    assert(api->digital_io->open(&dc, &d) == MINI_OK);
    assert(p->open(&cfg, &h2, &hz) == MINI_ERR_EXISTS);
    assert(api->digital_io->close(d) == MINI_OK);
    assert(p->open(&cfg, &h2, &hz) == MINI_OK && h2 != h);
    close_result = MINI_ERR_IO; minishell_services_app_end(); assert(closes == 2);
    assert(p->set_duty(h2, 0) == MINI_ERR_BAD_HANDLE);
    assert(opens == 3);
    return 0;
}
