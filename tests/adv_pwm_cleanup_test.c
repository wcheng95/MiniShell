#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "minishell/api.h"
typedef int esp_err_t;
typedef int gpio_num_t;
typedef struct { int speed_mode, timer_num; bool deconfigure; } ledc_timer_config_t;
#define ESP_OK 0
#define GPIO_MODE_OUTPUT 1
#define SIG_GPIO_OUT_IDX 128
#define PWM_MODE 0
#define PWM_CHANNEL 0
#define PWM_TIMER 0
static int fail_step, step, logged, running;
static const char *last_log, *first_log;
static unsigned last_code;
static esp_err_t check(int expected) { assert(++step==expected); return step==fail_step ? 0x103 : ESP_OK; }
static esp_err_t ledc_stop(int mode, int ch, int idle) { assert(mode==0 && ch==0 && idle==0); return check(1); }
static esp_err_t gpio_set_level(gpio_num_t pin, int level) { assert(pin==4 && level==0); return check(2); }
static void esp_rom_gpio_connect_out_signal(uint32_t pin, int signal, bool invert, bool oen)
{ assert(pin==4 && signal==128 && !invert && !oen); assert(++step==3); }
static esp_err_t gpio_set_direction(gpio_num_t pin, int mode) { assert(pin==4 && mode==GPIO_MODE_OUTPUT); return check(4); }
static esp_err_t ledc_timer_pause(int mode, int timer)
{ assert(mode==0 && timer==0); esp_err_t r=check(5); if (!r) running=0; return r; }
static esp_err_t ledc_timer_config(const ledc_timer_config_t *c)
{ assert(c->speed_mode==0 && c->timer_num==0 && c->deconfigure); esp_err_t r=check(6); return r ? r : running ? 0x103 : ESP_OK; }
static const char *esp_err_to_name(esp_err_t e) { assert(e==0x103); return "ESP_ERR_INVALID_STATE"; }
static void log_error(const char *tag, const char *format, unsigned code, const char *name)
{ assert(!strcmp(tag, "adv_pwm") && !strcmp(name, "ESP_ERR_INVALID_STATE")); if (!logged) first_log=format; last_log=format; last_code=code; ++logged; }
#define ESP_LOGE(tag, fmt, ...) log_error(tag, fmt, __VA_ARGS__)
#include "../platform/adv/adv_pwm_cleanup.h"
int main(void)
{
    running=1; assert(adv_pwm_cleanup(4)==MINI_OK && step==6 && !running && !logged);
    step=0; running=1; assert(adv_pwm_cleanup(4)==MINI_OK && step==6 && !running);
    for (int failure=1; failure<=6; ++failure) {
        if (failure==3) continue;
        const char *names[] = {"", "ledc_stop", "gpio_set_level", "", "gpio_set_direction",
                               "ledc_timer_pause", "ledc_timer_config"};
        fail_step=failure; step=0; logged=0; last_log=NULL; first_log=NULL; running=1;
        assert(adv_pwm_cleanup(4)==MINI_ERR_IO && step==6 && logged>=1 && first_log && strstr(first_log, names[failure]) && last_code==0x103);
        if (failure==5) assert(logged==2 && strstr(last_log,"ledc_timer_config"));
        if (failure==6) assert(strstr(last_log,"ledc_timer_config"));
    }
    return 0;
}
