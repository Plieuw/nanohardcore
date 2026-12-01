/* sd909.h - Roland TR-909 SNARE DRUM, simplified component-level model.
 * Sources: TR-909 Service Notes (voicing board SNARE), firstpr / Robin Whittle
 * analysis, SOS Synth Secrets (Gordon Reid), phosphor-dsp kit_909 reference values.
 *
 * Architecture (core, simplified):
 *   - Two triangle VCOs (integrator + Schmitt) at ~185 Hz / ~330 Hz, shared pitch CV
 *   - Diode pair waveshapers (triangle → rounded "sine")
 *   - Separate crude transistor VCAs with independent exponential envelopes (accent-scaled)
 *   - Shared short pitch pulse (independent of accent) for the classic 909 "bump"
 *   - Digital noise → dual HP paths (main snappy + bright transient)
 *   - TONE = noise decay, SNAPPY = noise level, TUNE = base pitch of both VCOs
 *
 * All internal quantities volts / seconds. Output scaled like the BD model.
 * CAL_* = values fitted or taken from published measurements / reference models.
 */
#ifndef SD909_H
#define SD909_H
#include <stdint.h>
#include "metal909.h"

#define SD_SHAPER_N 128

typedef struct {
    float fs, dt;
    /* knobs 0..1 */
    float k_tune, k_tone, k_snappy, k_level;
    /* calibration / derived */
    float f_low, f_high;          /* base frequencies after TUNE */
    float a_pitch;                /* pitch-pulse decay coef */
    float a_env_lo, a_env_hi;     /* amp envelope decay coefs (accent stretch applied at trigger) */
    float a_noise;                /* noise env decay (from TONE) */
    float a_hp1, a_hp2;           /* noise HP filters */
    float a_dc, a_trans;
    /* state */
    float phase1, phase2;
    float env_lo, env_hi, env_noise, env_pitch, env_trans;
    float hp1_x, hp1_y, hp2_x, hp2_y;
    float dc_x1, dc_y1;
    float accent;                 /* last accent 0..1 */
    uint32_t seed;
    MetalBank *bank;  /* shared noise if non-NULL */
    int active;
} SD909;

void  sd909_init(SD909 *s, MetalBank *bank, float fs);
void  sd909_set(SD909 *s, float tune, float tone, float snappy, float level);
void  sd909_trigger(SD909 *s, float accent);   /* accent 0..1 */
float sd909_tick(SD909 *s);

#endif
