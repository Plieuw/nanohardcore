/* ADSR > F relative to the FREQ setting: envdepth -> fc at full envelope */
#include <stdio.h>
#include <math.h>
#include "../dsp/sherman.h"
int main(void)
{
    static Sherman s; sherman_init(&s, 48000.f); s.fmax = 8000.f; sherman_update(&s);
    float lo = log2f(200.f / 2.f) / 12.6f, hi = log2f(3000.f / 2.f) / 12.6f;   /* FREQ 200 Hz / 3 kHz */
    printf("up_full_lo %.1f up_full_hi %.1f half_lo %.1f zero %.1f down_full_lo %.2f env0 %.1f\n",
           sherman_mod_fc(&s, lo, 1.f, 1.f), sherman_mod_fc(&s, hi, 1.f, 1.f),
           sherman_mod_fc(&s, lo, .5f, 1.f), sherman_mod_fc(&s, lo, 0.f, 1.f),
           sherman_mod_fc(&s, lo, -1.f, 1.f), sherman_mod_fc(&s, lo, 1.f, 0.f));
    return 0;
}
