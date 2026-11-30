/* cb909.h - cowbell from shared metal taps */
#ifndef CB909_H
#define CB909_H
#include "metal909.h"
typedef struct {
    MetalBank *bank;
    float fs;
    float tune, decay, tone, level;
    float env, a_dec;
    float bp_lo, a_lo;
    float accent;
} CB909;
void cb909_init(CB909 *b, MetalBank *bank, float fs);
void cb909_set(CB909 *b, float tune, float decay, float tone, float level);
void cb909_trigger(CB909 *b, float accent);
float cb909_tick(CB909 *b);
#endif
