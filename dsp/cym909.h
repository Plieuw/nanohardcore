/* cym909.h - crash + ride from shared metal bank.
 * Crash: long wash, wide band. Ride: shorter + light ping partials.
 */
#ifndef CYM909_H
#define CYM909_H
#include "metal909.h"

typedef struct {
    MetalBank *bank;
    float fs;
    float tune, decay, tone, level;
    float env;
    float a_dec;
    float bp_x, bp_y;         /* simple band-ish (HP then soft LP) */
    float a_hp, a_lp;
    float phase_ping1, phase_ping2;
    float inc_ping1, inc_ping2;
    int   is_ride;            /* 0 = crash, 1 = ride */
    float accent;
} CYM909;

void cym909_init(CYM909 *c, MetalBank *bank, float fs);
void cym909_set(CYM909 *c, float tune, float decay, float tone, float level);
void cym909_trigger_crash(CYM909 *c, float accent);
void cym909_trigger_ride(CYM909 *c, float accent);
float cym909_tick(CYM909 *c);

#endif
