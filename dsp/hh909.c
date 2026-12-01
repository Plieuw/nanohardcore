/* hh909.c - closed/open hat: shared metal core, exclusive-group choke */
#include "hh909.h"
#include "mathx.h"

void hh909_init(HH909 *h, MetalBank *bank, float fs)
{
    h->bank = bank;
    h->fs = fs > 1.f ? fs : 48000.f;
    h->tune = 0.5f; h->decay = 0.4f; h->tone = 0.65f; h->level = 0.7f;
    h->env_ch = h->env_oh = 0.f;
    h->a_ch = h->a_oh = h->a_hp = 0.f;
    h->hp_x = h->hp_y = 0.f;
    h->open = 0; h->accent = 1.f;
    hh909_set(h, h->tune, h->decay, h->tone, h->level);
}

MX_COLD void hh909_set(HH909 *h, float tune, float decay, float tone, float level)
{
    h->tune = mx_clamp(tune,0,1); h->decay = mx_clamp(decay,0,1);
    h->tone = mx_clamp(tone,0,1); h->level = mx_clamp(level,0,1);
    if (h->bank) metal_set_tune(h->bank, 0.85f + h->tune * 0.55f);
    h->a_ch = mx_exp(-1.f / ((0.03f + h->decay * 0.08f) * h->fs));
    h->a_oh = mx_exp(-1.f / ((0.12f + h->decay * 0.45f) * h->fs));
    float f_hp = 4000.f + h->tone * 5000.f;
    h->a_hp = mx_exp(-2.f * MX_PI * f_hp / h->fs);
}

void hh909_trigger_closed(HH909 *h, float accent)
{
    h->accent = mx_clamp(accent, 0.f, 1.f);
    h->env_ch = 1.f;
    h->env_oh = 0.f;   /* exclusive: choke open */
    h->open = 0;
}

void hh909_trigger_open(HH909 *h, float accent)
{
    h->accent = mx_clamp(accent, 0.f, 1.f);
    h->env_oh = 1.f;
    h->env_ch = 0.f;   /* exclusive: choke closed */
    h->open = 1;
}

float hh909_tick(HH909 *h)
{
    if (!h->bank || (h->env_ch == 0.f && h->env_oh == 0.f)) return 0.f;   /* silent: no work */
    float src = metal_mix6(h->bank) * 0.12f
              + metal_xor2(h->bank, 0, 3) * 0.28f
              + metal_xor2(h->bank, 1, 5) * 0.22f
              + metal_xor3(h->bank, 2, 4, 5) * 0.18f;
    float hp = src - h->hp_x + h->a_hp * h->hp_y;
    h->hp_x = src;
    h->hp_y = hp;
    h->env_ch *= h->a_ch;
    h->env_oh *= h->a_oh;
    if (h->env_ch < 1e-5f) h->env_ch = 0.f;
    if (h->env_oh < 1e-5f) h->env_oh = 0.f;
    float env = h->env_ch > h->env_oh ? h->env_ch : h->env_oh;
    return hp * env * (0.5f + 0.5f * h->accent) * h->level * 1.8f;
}
