/* cb909.c - cowbell: high metal taps + env (shared core) */
#include "cb909.h"
#include "mathx.h"

void cb909_init(CB909 *b, MetalBank *bank, float fs)
{
    b->bank = bank;
    b->fs = fs > 1.f ? fs : 48000.f;
    b->tune = 0.5f; b->decay = 0.4f; b->tone = 0.5f; b->level = 0.7f;
    b->env = 0.f; b->a_dec = 0.f; b->bp_lo = 0.f; b->a_lo = 0.f; b->accent = 1.f;
    cb909_set(b, b->tune, b->decay, b->tone, b->level);
}

MX_COLD void cb909_set(CB909 *b, float tune, float decay, float tone, float level)
{
    b->tune = mx_clamp(tune,0,1); b->decay = mx_clamp(decay,0,1);
    b->tone = mx_clamp(tone,0,1); b->level = mx_clamp(level,0,1);
    if (b->bank) metal_set_tune(b->bank, 0.9f + b->tune * 0.5f);
    b->a_dec = mx_exp(-1.f / ((0.06f + b->decay * 0.28f) * b->fs));
    b->a_lo = mx_exp(-2.f * MX_PI * (600.f + b->tone * 1200.f) / b->fs);
}

void cb909_trigger(CB909 *b, float accent)
{
    b->accent = mx_clamp(accent,0,1);
    b->env = 1.f;
}

float cb909_tick(CB909 *b)
{
    if (!b->bank || b->env < 1e-5f) { b->env = 0.f; return 0.f; }
    float clank = metal_sq(b->bank, 3) * 0.55f + metal_sq(b->bank, 5) * 0.45f;
    float edge  = metal_xor2(b->bank, 3, 5) * 0.25f;
    float src = clank + edge * b->tone;
    b->bp_lo = src + b->a_lo * (b->bp_lo - src);
    float body = src - b->bp_lo * 0.35f;
    b->env *= b->a_dec;
    return body * b->env * (0.55f + 0.45f * b->accent) * b->level * 1.5f;
}
