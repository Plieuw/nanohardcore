#include "tom909.h"
#include "mathx.h"

static const float TOM_BASE[TOM_N] = { 78.f, 118.f, 165.f };

MX_COLD void tom909_init(TOM909 *t, MetalBank *bank, float fs)
{
    t->fs = fs > 1.f ? fs : 48000.f;
    t->inv_fs = 1.f / t->fs;
    t->bank = bank;
    t->lfsr = 0xA5A5A5A5u;
    t->a_noise_lp = mx_exp(-2.f * MX_PI * 2800.f / t->fs);
    for (int i = 0; i < TOM_N; i++) {
        t->tune[i] = 0.5f; t->decay[i] = 0.45f; t->level[i] = 0.7f;
        t->phase[i] = t->env[i] = t->pitch_env[i] = t->noise_lp[i] = 0.f;
        t->accent[i] = 1.f;
        tom909_set(t, i, 0.5f, 0.45f, 0.7f);
    }
}

MX_COLD void tom909_set(TOM909 *t, int which, float tune, float decay, float level)
{
    if (which < 0 || which >= TOM_N) return;
    t->tune[which]  = mx_clamp(tune,  0.f, 1.f);
    t->decay[which] = mx_clamp(decay, 0.f, 1.f);
    t->level[which] = mx_clamp(level, 0.f, 1.f);
    t->base_hz[which] = TOM_BASE[which] * mx_exp2((t->tune[which] - 0.5f) * 1.2f);
    float td = 0.08f + t->decay[which] * 0.62f;
    t->a_dec[which] = mx_exp(-1.f / (td * t->fs));
    float tp = 0.025f + (1.f - t->decay[which]) * 0.035f;
    t->a_pitch[which] = mx_exp(-1.f / (tp * t->fs));
}

void tom909_trigger(TOM909 *t, int which, float accent)
{
    if (which < 0 || which >= TOM_N) return;
    t->accent[which] = mx_clamp(accent, 0.f, 1.f);
    t->env[which] = 1.f;
    t->pitch_env[which] = 1.f;
    t->phase[which] = 0.f;
    t->noise_lp[which] = 0.f;
}

float tom909_tick(TOM909 *t)
{
    float out = 0.f;
    for (int i = 0; i < TOM_N; i++) {
        if (t->env[i] < 1e-5f) { t->env[i] = 0.f; continue; }
        float freq = t->base_hz[i] * (1.f + 0.55f * t->pitch_env[i]);
        t->phase[i] += freq * t->inv_fs;
        if (t->phase[i] >= 1.f) t->phase[i] -= 1.f;
        float tri = t->phase[i] < 0.5f ? t->phase[i] * 4.f - 1.f : 3.f - t->phase[i] * 4.f;
        float body = tri - tri * tri * tri * 0.28f;
        float n = t->bank ? metal_noise(t->bank) : mx_noise(&t->lfsr);
        t->noise_lp[i] = n + t->a_noise_lp * (t->noise_lp[i] - n);
        float attack = t->env[i] * t->env[i];
        float tone = body * 0.78f + t->noise_lp[i] * 0.28f
                   + (t->phase[i] < 0.02f ? attack * 0.35f : 0.f)
                   + n * attack * 0.22f;
        t->env[i] *= t->a_dec[i];
        t->pitch_env[i] *= t->a_pitch[i];
        out += tone * t->env[i] * (0.55f + 0.45f * t->accent[i]) * t->level[i] * 1.7f;
    }
    return out;
}
