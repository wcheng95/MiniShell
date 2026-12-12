#pragma once

/* The channel must be driven low before its timer is paused and released. */
static mini_result_t adv_pwm_cleanup(uint32_t gpio)
{
    bool failed = false;
#define PWM_CLEANUP_CHECK(operation) do { \
    esp_err_t cleanup_error = (operation); \
    if (cleanup_error != ESP_OK) { \
        ESP_LOGE("adv_pwm", #operation " failed: 0x%x (%s)", \
                 (unsigned)cleanup_error, esp_err_to_name(cleanup_error)); \
        failed = true; \
    } \
} while (0)

    PWM_CLEANUP_CHECK(ledc_stop(PWM_MODE, PWM_CHANNEL, 0));
    PWM_CLEANUP_CHECK(gpio_set_level((gpio_num_t)gpio, 0));
    esp_rom_gpio_connect_out_signal(gpio, SIG_GPIO_OUT_IDX, false, false);
    PWM_CLEANUP_CHECK(gpio_set_direction((gpio_num_t)gpio, GPIO_MODE_OUTPUT));
    PWM_CLEANUP_CHECK(ledc_timer_pause(PWM_MODE, PWM_TIMER));
    ledc_timer_config_t timer = {.speed_mode = PWM_MODE, .timer_num = PWM_TIMER,
                                 .deconfigure = true};
    PWM_CLEANUP_CHECK(ledc_timer_config(&timer));
#undef PWM_CLEANUP_CHECK
    return failed ? MINI_ERR_IO : MINI_OK;
}
