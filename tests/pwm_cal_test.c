#include <assert.h>
#include <stdint.h>
#include "pwm_cal.h"
int main(void)
{
    pwm_cal_table_t t; uint32_t sums[PWM_CAL_POINTS], uv; uint8_t clipped[PWM_CAL_POINTS]={0};
    assert(pwm_cal_reference_uv(0)==-700);
    assert(pwm_cal_reference_uv(3584)==(int32_t)(-700 + ((3361600ull*3584+2047)/4095)));
    assert(pwm_cal_reference_uv(3585)==-1);
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) {
        uint32_t code=i*128u;
        assert(pwm_cal_reference_uv(code)==(int32_t)(-700 + ((3361600ull*code+2047)/4095)));
    }
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) sums[i]=10+i*10000;
    assert(pwm_cal_build(&t,sums,clipped));
    assert(pwm_cal_interpolate(&t,sums[0],&uv) && uv==0);
    for (uint32_t i=1;i<PWM_CAL_POINTS;i++) {
        assert(pwm_cal_interpolate(&t,sums[i],&uv));
        assert(uv==(uint32_t)pwm_cal_reference_uv(i*128));
    }
    assert(pwm_cal_interpolate(&t,sums[4]+5000,&uv));
    assert(uv==(uint32_t)(pwm_cal_reference_uv(4*128)+(pwm_cal_reference_uv(5*128)-pwm_cal_reference_uv(4*128)+1)/2));
    assert(!pwm_cal_interpolate(&t,sums[0]-1,&uv) && !pwm_cal_interpolate(&t,sums[28]+1,&uv));
    clipped[5]=PWM_CAL_CLIPPED_LOW; assert(!pwm_cal_build(&t,sums,clipped)); clipped[5]=0;
    clipped[0]=PWM_CAL_CLIPPED_LOW | PWM_CAL_CLIPPED_HIGH;
    assert(!pwm_cal_build(&t,sums,clipped)); clipped[0]=0;
    sums[5]=sums[4]; assert(!pwm_cal_build(&t,sums,clipped) && !t.valid);
    sums[5]=sums[4]-1; assert(!pwm_cal_build(&t,sums,clipped));
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) sums[i]=i*14000;
    clipped[0]=PWM_CAL_CLIPPED_LOW; clipped[28]=PWM_CAL_CLIPPED_HIGH;
    sums[28]=PWM_CAL_MAX_SUM; assert(pwm_cal_build(&t,sums,clipped) && t.first==1 && t.last==27);
    assert(!pwm_cal_interpolate(&t,0,&uv) && !pwm_cal_interpolate(&t,PWM_CAL_MAX_SUM,&uv));
    sums[10]=PWM_CAL_MAX_SUM+1; assert(!pwm_cal_build(&t,sums,clipped));
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) sums[i]=0;
    assert(!pwm_cal_build(&t,sums,clipped));
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) sums[i]=PWM_CAL_MAX_SUM;
    assert(!pwm_cal_build(&t,sums,clipped));
    clipped[0]=0; clipped[28]=0;
    for (uint32_t i=0;i<PWM_CAL_POINTS;i++) sums[i]=1+i;
    sums[28]=PWM_CAL_MAX_SUM-1; assert(pwm_cal_build(&t,sums,clipped));
    assert(pwm_cal_interpolate(&t,(sums[27]+sums[28])/2,&uv));
    assert(uv>(uint32_t)pwm_cal_reference_uv(27*128) && uv<(uint32_t)pwm_cal_reference_uv(28*128));
    return 0;
}
