/* hh909.h - simplified component-model 909-style open/closed hi-hat.
 * Shared MetalBank + RC envelopes + high-pass. Exclusive group: CH <-> OH choke each other (GM alt group).
 */
#ifndef HH909_H
#define HH909_H
#include "metal909.h"

typedef struct {
    MetalBank *bank;          /* shared, not owned */
    float fs;
    /* params 0..1 */
    float tune, decay, tone, level;
    /* state */
    float env_ch, env_oh;     /* closed / open envelopes */
    float a_ch, a_oh;         /* exp decay coeffs */
    float hp_x, hp_y;         /* 1-pole HP state */
    float a_hp;
    int   open;               /* 1 = open hat currently sounding */
    float accent;
} HH909;

void hh909_init(HH909 *h, MetalBank *bank, float fs);
void hh909_set(HH909 *h, float tune, float decay, float tone, float level);
void hh909_trigger_closed(HH909 *h, float accent);
void hh909_trigger_open(HH909 *h, float accent);
float hh909_tick(HH909 *h);

#endif
