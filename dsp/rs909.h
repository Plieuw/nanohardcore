/* rs909.h - Rimshot from two squares + short gate.
 *
 * Classic 909 rim idea, simplified:
 *   two phase-acc squares at inharmonic ratio, mixed (or XOR for harder edge),
 *   multiplied by a very short exponential gate.
 * Tune moves both frequencies; tone blends sum vs XOR; decay sets gate length.
 */
#ifndef RS909_H
#define RS909_H
#include <stdint.h>

typedef struct {
    float fs;
    float tune, tone, decay, level;
    float phase1, phase2;
    float env;
    float a_env;
    float f1, f2;          /* Hz */
    float accent;
} RS909;

void rs909_init(RS909 *r, float fs);
void rs909_set(RS909 *r, float tune, float tone, float decay, float level);
void rs909_trigger(RS909 *r, float accent);
float rs909_tick(RS909 *r);

#endif
