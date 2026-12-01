/* rs909.c - rimshot = 2 squares + gate.
 *
 * f1 ≈ 450 Hz, f2 ≈ 750 Hz (inharmonic), both track TUNE.
 * TONE: 0 = pure sum, 1 = XOR (harder metallic edge).
 * DECAY: gate 4 ms … 40 ms.
 */
#include "rs909.h"
#include "mathx.h"

MX_COLD void rs909_init(RS909 *r, float fs)
{
    r->fs = fs > 1.f ? fs : 48000.f;
    r->tune = 0.5f;
    r->tone = 0.35f;
    r->decay = 0.25f;
    r->level = 0.75f;
    r->phase1 = r->phase2 = 0.f;
    r->env = 0.f;
    r->a_env = 0.f;
    r->f1 = 450.f;
    r->f2 = 750.f;
    r->accent = 1.f;
    rs909_set(r, r->tune, r->tone, r->decay, r->level);
}

MX_COLD void rs909_set(RS909 *r, float tune, float tone, float decay, float level)
{
    r->tune  = mx_clamp(tune,  0.f, 1.f);
    r->tone  = mx_clamp(tone,  0.f, 1.f);
    r->decay = mx_clamp(decay, 0.f, 1.f);
    r->level = mx_clamp(level, 0.f, 1.f);

    float ratio = mx_exp2((r->tune - 0.5f) * 1.4f);   /* ± ~8 semitones */
    r->f1 = 450.f * ratio;
    r->f2 = 750.f * ratio;

    float td = 0.004f + r->decay * 0.036f;            /* 4–40 ms */
    r->a_env = mx_exp(-1.f / (td * r->fs));
}

void rs909_trigger(RS909 *r, float accent)
{
    r->accent = mx_clamp(accent, 0.f, 1.f);
    r->env = 1.f;
    r->phase1 = 0.f;          /* hard reset → consistent click */
    r->phase2 = 0.25f;        /* slight phase offset for thicker first sample */
}

float rs909_tick(RS909 *r)
{
    if (r->env < 1e-5f) {
        r->env = 0.f;
        return 0.f;
    }

    r->phase1 += r->f1 / r->fs;
    r->phase2 += r->f2 / r->fs;
    if (r->phase1 >= 1.f) r->phase1 -= 1.f;
    if (r->phase2 >= 1.f) r->phase2 -= 1.f;

    float s1 = r->phase1 < 0.5f ? 1.f : -1.f;
    float s2 = r->phase2 < 0.5f ? 1.f : -1.f;

    float sum = (s1 + s2) * 0.5f;
    float xor = (s1 * s2);                 /* same polarity when equal → ±1 */
    /* tone: blend sum → harder XOR edge */
    float osc = sum * (1.f - r->tone) + xor * r->tone;

    r->env *= r->a_env;
    float g = (0.55f + 0.45f * r->accent) * r->level;
    return osc * r->env * g * 1.9f;
}
