#include "adv_internal.h"

#include <string.h>

#include <M5Unified.h>

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_check.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"

namespace {
constexpr adc_unit_t kAdcUnit = ADC_UNIT_1;
constexpr adc_channel_t kBatteryChannel = ADC_CHANNEL_9;  // GPIO10
constexpr float kBatteryDivider = 2.0f;

adc_oneshot_unit_handle_t s_adc = nullptr;
adc_cali_handle_t s_cali = nullptr;
bool s_initialized = false;
bool s_cali_ok = false;
struct app_adc_t { bool open; adc_cali_handle_t cali; };
app_adc_t s_app_adc[2] = {};

esp_err_t prepare_adc_unit()
{
    if (s_adc) return ESP_OK;
    adc_oneshot_unit_init_cfg_t cfg = {};
    cfg.unit_id = kAdcUnit;
    return adc_oneshot_new_unit(&cfg, &s_adc);
}
esp_err_t release_unused_adc_unit()
{
    if (!s_initialized && !s_app_adc[0].open && !s_app_adc[1].open && s_adc) {
        esp_err_t result = adc_oneshot_del_unit(s_adc);
        if (result != ESP_OK) return result;
        s_adc = nullptr;
    }
    return ESP_OK;
}
int app_adc_index(uint32_t line) { return line == 6 ? 0 : line == 5 ? 1 : -1; }
adc_channel_t app_adc_channel(int index) { return index == 0 ? ADC_CHANNEL_5 : ADC_CHANNEL_4; }


int voltage_to_percent(int mv)
{
    if (mv >= 4200) return 100;
    if (mv >= 4100) return 90;
    if (mv >= 4000) return 80;
    if (mv >= 3900) return 65;
    if (mv >= 3800) return 50;
    if (mv >= 3700) return 35;
    if (mv >= 3600) return 20;
    if (mv >= 3500) return 10;
    if (mv >= 3400) return 5;
    return 0;
}

esp_err_t prepare_battery_adc()
{
    if (s_initialized) return ESP_OK;

    ESP_RETURN_ON_ERROR(prepare_adc_unit(), "adv_power", "adc unit");

    adc_oneshot_chan_cfg_t chan_cfg = {};
    chan_cfg.atten = ADC_ATTEN_DB_12;
    chan_cfg.bitwidth = ADC_BITWIDTH_12;
    esp_err_t channel_result = adc_oneshot_config_channel(s_adc, kBatteryChannel, &chan_cfg);
    if (channel_result != ESP_OK) { release_unused_adc_unit(); return channel_result; }

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = kAdcUnit;
    cali_cfg.chan = kBatteryChannel;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali) == ESP_OK)
        s_cali_ok = true;
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = kAdcUnit;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali) == ESP_OK)
        s_cali_ok = true;
#endif

    s_initialized = true;
    return ESP_OK;
}
}

static mini_result_t app_adc_open(void *, uint32_t line)
{
    int index = app_adc_index(line);
    if (index < 0) return MINI_ERR_ACCESS;
    if (s_app_adc[index].open) return MINI_ERR_EXISTS;
    if (prepare_adc_unit() != ESP_OK) return MINI_ERR_IO;
    adc_oneshot_chan_cfg_t cfg = {};
    cfg.atten = ADC_ATTEN_DB_12;
    cfg.bitwidth = ADC_BITWIDTH_12;
    if (adc_oneshot_config_channel(s_adc, app_adc_channel(index), &cfg) != ESP_OK) {
        release_unused_adc_unit(); return MINI_ERR_IO;
    }
    adc_cali_handle_t cali = nullptr;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = kAdcUnit;
    cali_cfg.chan = app_adc_channel(index);
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    esp_err_t cal_result = adc_cali_create_scheme_curve_fitting(&cali_cfg, &cali);
    if (cal_result != ESP_OK && cal_result != ESP_ERR_NOT_SUPPORTED) {
        release_unused_adc_unit();
        return cal_result == ESP_ERR_NO_MEM ? MINI_ERR_NO_MEMORY : MINI_ERR_IO;
    }
#endif
    s_app_adc[index].cali = cali;
    s_app_adc[index].open = true;
    return MINI_OK;
}
static mini_result_t app_adc_read(void *, uint32_t line, uint32_t *raw,
                                  uint32_t *mv, uint32_t *valid)
{
    int index = app_adc_index(line);
    if (index < 0 || !s_app_adc[index].open) return MINI_ERR_BAD_HANDLE;
    int sample = 0;
    if (adc_oneshot_read(s_adc, app_adc_channel(index), &sample) != ESP_OK ||
        sample < 0 || sample > 4095) return MINI_ERR_IO;
    *raw = static_cast<uint32_t>(sample); *mv = 0; *valid = 0;
    if (s_app_adc[index].cali) {
        int voltage = 0;
        if (adc_cali_raw_to_voltage(s_app_adc[index].cali, sample, &voltage) == ESP_OK && voltage >= 0) {
            *mv = static_cast<uint32_t>(voltage); *valid = 1;
        }
    }
    return MINI_OK;
}
static mini_result_t app_adc_close(void *, uint32_t line)
{
    int index = app_adc_index(line);
    if (index < 0 || !s_app_adc[index].open) return MINI_ERR_BAD_HANDLE;
    esp_err_t result = ESP_OK;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    if (s_app_adc[index].cali)
        result = adc_cali_delete_scheme_curve_fitting(s_app_adc[index].cali);
#endif
    s_app_adc[index] = {};
    esp_err_t release_result = release_unused_adc_unit();
    return result == ESP_OK && release_result == ESP_OK ? MINI_OK : MINI_ERR_IO;
}
extern "C" void adv_adc_configure(minishell_services_port_t *port)
{
    if (!port) return;
    port->adc_open = app_adc_open; port->adc_read = app_adc_read; port->adc_close = app_adc_close;
}

extern "C" mini_result_t adv_battery_read(int *out_voltage_mv, int *out_percent)
{
    if (out_voltage_mv == nullptr || out_percent == nullptr)
        return MINI_ERR_INVALID;
    *out_voltage_mv = -1;
    *out_percent = -1;

    if (prepare_battery_adc() != ESP_OK)
        return MINI_ERR_IO;

    int raw = 0;
    if (adc_oneshot_read(s_adc, kBatteryChannel, &raw) != ESP_OK)
        return MINI_ERR_IO;

    int adc_mv = raw;
    if (s_cali_ok && s_cali != nullptr) {
        if (adc_cali_raw_to_voltage(s_cali, raw, &adc_mv) != ESP_OK)
            return MINI_ERR_IO;
    }

    const int battery_mv = static_cast<int>(adc_mv * kBatteryDivider + 0.5f);
    *out_voltage_mv = battery_mv;
    *out_percent = voltage_to_percent(battery_mv);
    return MINI_OK;
}

extern "C" mini_result_t adv_enter_deep_sleep(void)
{
    if (adv_display_ready())
        M5.Display.sleep();

    vTaskDelay(pdMS_TO_TICKS(100));

    if (esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0) != ESP_OK)
        return MINI_ERR_IO;

    esp_deep_sleep_start();
    return MINI_ERR_IO;
}
