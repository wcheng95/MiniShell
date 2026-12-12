#pragma once
#include <stdint.h>

#define PWM_CAL_POINTS 29u
#define PWM_CAL_SAMPLES 100u
#define PWM_CAL_CLIPPED_LOW 1u
#define PWM_CAL_CLIPPED_HIGH 2u
#define PWM_CAL_MAX_SUM (4095u * PWM_CAL_SAMPLES)
typedef struct {
    uint32_t raw_sum[PWM_CAL_POINTS];
    uint32_t first, last;
    int valid;
} pwm_cal_table_t;

int32_t pwm_cal_reference_uv(uint32_t code);
int pwm_cal_build(pwm_cal_table_t *table, const uint32_t *sums, const uint8_t *clipped);
int pwm_cal_interpolate(const pwm_cal_table_t *table, uint32_t raw_sum, uint32_t *uv);
