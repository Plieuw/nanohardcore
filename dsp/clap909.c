#include "clap909.h"
#include "mathx.h"

MX_COLD void clap909_init(CLAP909 *c, MetalBank *bank, float fs)
{
    c->bank = bank;
    c->fs = fs > 1.f ? fs : 48000.f;
    c->lfsr = 0xC1A9CAFEu;
    c->tone = 0.55f; c->decay = 0.4f; c->density = 0.55f; c->level = 0.7f;
    c->env_burst = c->env_tail = 0.f;
    c->burst_idx = c->samples_to_next = c->burst_spacing = 0;
    c->n_bursts = 4;
    c->bp_lo = c->bp_hi = 0.f;
    c->active = 0; c->accent = 1.f;
    clap909_set(c, c->tone, c->decay, c->density, c->level);
}

MX_COLD void clap909_set(CLAP909 *c, float tone, float decay, float density, float level)
{
    c->tone = mx_clamp(tone,0,1); c->decay = mx_clamp(decay,0,1);
    c->density = mx_clamp(density,0,1); c->level = mx_clamp(level,0,1);
    c->a_burst = mx_exp(-1.f / ((0.008f + (1.f - c->decay) * 0.017f) * c->fs));
    c->a_tail  = mx_exp(-1.f / ((0.08f + c->decay * 0.37f) * c->fs));
    c->n_bursts = 3 + (int)(c->density * 2.2f);
    c->burst_spacing = (int)((14.f - c->density * 6.f) * 0.001f * c->fs);
    float fc = 800.f + c->tone * 2000.f;
    c->a_lo = mx_exp(-2.f * MX_PI * (fc * 0.55f) / c->fs);
    c->a_hi = mx_exp(-2.f * MX_PI * (fc * 1.8f) / c->fs);
}

void clap909_trigger(CLAP909 *c, float accent)
{
    c->accent = mx_clamp(accent, 0.f, 1.f);
    c->burst_idx = 0;
    c->env_burst = 1.15f;
    c->env_tail = 0.55f;
    c->samples_to_next = c->burst_spacing;
    c->active = 1;
}

float clap909_tick(CLAP909 *c)
{
    if (!c->active && c->env_burst < 1e-5f && c->env_tail < 1e-5f) return 0.f;
    if (c->active && c->burst_idx < c->n_bursts - 1) {
        if (--c->samples_to_next <= 0) {
            c->burst_idx++;
            uint32_t s = c->bank ? c->bank->noise_s : c->lfsr;
            float wobble = 1.f + ((s & 7u) - 3.5f) * 0.04f;
            c->samples_to_next = (int)(c->burst_spacing * wobble);
            c->env_burst = mx_clamp(1.f - c->burst_idx * 0.12f, 0.4f, 1.f);
        }
    } else if (c->burst_idx >= c->n_bursts - 1) c->active = 0;

    float n = c->bank ? metal_noise(c->bank) : mx_noise(&c->lfsr);
    c->bp_lo = n + c->a_lo * (c->bp_lo - n);
    float hp = n - c->bp_lo;
    c->bp_hi = hp + c->a_hi * (c->bp_hi - hp);
    c->env_burst *= c->a_burst;
    c->env_tail  *= c->a_tail;
    if (c->env_burst < 1e-5f) c->env_burst = 0.f;
    if (c->env_tail  < 1e-5f) c->env_tail  = 0.f;
    float env = c->env_burst * 0.85f + c->env_tail * 0.45f;
    return c->bp_hi * env * (0.5f + 0.5f * c->accent) * c->level * 2.4f;
}
