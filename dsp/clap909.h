#ifndef CLAP909_H
#define CLAP909_H
#include <stdint.h>
#include "metal909.h"
typedef struct {
    float fs;
    MetalBank *bank;
    uint32_t lfsr;
    float tone, decay, density, level;
    float env_burst, env_tail, a_burst, a_tail;
    int burst_idx, samples_to_next, burst_spacing, n_bursts;
    float bp_lo, bp_hi, a_lo, a_hi, accent;
    int active;
} CLAP909;
void clap909_init(CLAP909 *c, MetalBank *bank, float fs);
void clap909_set(CLAP909 *c, float tone, float decay, float density, float level);
void clap909_trigger(CLAP909 *c, float accent);
float clap909_tick(CLAP909 *c);
#endif
