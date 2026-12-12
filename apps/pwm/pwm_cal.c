#include "pwm_cal.h"
#include <stddef.h>

int32_t pwm_cal_reference_uv(uint32_t code)
{
    if (code > 3584u) return -1;
    /* Split the quotient to keep the endpoint calculation within 32 bits. */
    uint32_t uv = (3361600u / 4095u) * code +
        (((3361600u % 4095u) * code + 2047u) / 4095u);
    return (int32_t)uv - 700;
}

int pwm_cal_build(pwm_cal_table_t *table, const uint32_t *sums, const uint8_t *clipped)
{
    if (!table) return 0;
    table->valid = 0;
    if (!sums || !clipped) return 0;
    for (uint32_t i = 0; i < PWM_CAL_POINTS; ++i) {
        if (sums[i] > PWM_CAL_MAX_SUM || clipped[i] >= 3u ||
            (i && sums[i] < sums[i - 1u])) return 0;
        table->raw_sum[i] = sums[i];
    }
    /* Exclude even partially clipped endpoint samples. */
    uint32_t first = 0, last = PWM_CAL_POINTS - 1u;
    while (first < PWM_CAL_POINTS && ((clipped[first] & PWM_CAL_CLIPPED_LOW) || sums[first] == 0u)) ++first;
    while (last > first && ((clipped[last] & PWM_CAL_CLIPPED_HIGH) || sums[last] == PWM_CAL_MAX_SUM)) --last;
    if (first >= PWM_CAL_POINTS || last <= first || sums[last] == PWM_CAL_MAX_SUM) return 0;
    for (uint32_t i = first; i <= last; ++i)
        if (clipped[i] || (i > first && sums[i] <= sums[i - 1u])) return 0;
    table->first = first; table->last = last; table->valid = 1;
    return 1;
}

int pwm_cal_interpolate(const pwm_cal_table_t *table, uint32_t raw_sum, uint32_t *uv)
{
    if (!table || !table->valid || !uv || table->first >= table->last ||
        table->last >= PWM_CAL_POINTS || raw_sum < table->raw_sum[table->first] ||
        raw_sum > table->raw_sum[table->last]) return 0;
    uint32_t i = table->first;
    while (i < table->last && raw_sum > table->raw_sum[i + 1u]) ++i;
    if (i == table->last) --i;
    uint32_t lo = table->raw_sum[i], hi = table->raw_sum[i + 1u];
    if (hi <= lo) return 0;
    int32_t v0 = pwm_cal_reference_uv(i * 128u);
    int32_t v1 = pwm_cal_reference_uv((i + 1u) * 128u);
    uint64_t product = (uint64_t)(uint32_t)(v1 - v0) * (raw_sum - lo);
    int32_t corrected = v0 + (int32_t)((product + (hi - lo) / 2u) / (hi - lo));
    *uv = corrected < 0 ? 0u : (uint32_t)corrected;
    return 1;
}
