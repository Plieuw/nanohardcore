/* tom909.h - 3 toms, shared kit noise via MetalBank pointer (optional). */
#ifndef TOM909_H
#define TOM909_H
#include <stdint.h>
#include "metal909.h"
#define TOM_N 3
typedef struct {
    float fs, inv_fs;
    MetalBank *bank;          /* shared noise; may be NULL → local fallback */
    uint32_t lfsr;            /* only if bank == NULL */
    float tune[TOM_N], decay[TOM_N], level[TOM_N];
    float phase[TOM_N], env[TOM_N], pitch_env[TOM_N];
    float a_dec[TOM_N], a_pitch[TOM_N], a_noise_lp;
    float noise_lp[TOM_N], base_hz[TOM_N], accent[TOM_N];
} TOM909;
void tom909_init(TOM909 *t, MetalBank *bank, float fs);
void tom909_set(TOM909 *t, int which, float tune, float decay, float level);
void tom909_trigger(TOM909 *t, int which, float accent);
float tom909_tick(TOM909 *t);
#endif
