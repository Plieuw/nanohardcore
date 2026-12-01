/* cym909.c - crash/ride from shared metal core; 909 character in filter + env + ride bell */
#include "cym909.h"
#include "mathx.h"

void cym909_init(CYM909 *c, MetalBank *bank, float fs)
{
    c->bank = bank;
    c->fs = fs > 1.f ? fs : 48000.f;
    c->tune = 0.5f; c->decay = 0.55f; c->tone = 0.5f; c->level = 0.65f;
    c->env = 0.f; c->a_dec = 0.f;
    c->bp_x = c->bp_y = 0.f; c->a_hp = c->a_lp = 0.f;
    c->phase_ping1 = c->phase_ping2 = 0.f;
    c->inc_ping1 = c->inc_ping2 = 0.f;
    c->is_ride = 0; c->accent = 1.f;
    cym909_set(c, c->tune, c->decay, c->tone, c->level);
}

MX_COLD void cym909_set(CYM909 *c, float tune, float decay, float tone, float level)
{
    c->tune = mx_clamp(tune,0,1); c->decay = mx_clamp(decay,0,1);
    c->tone = mx_clamp(tone,0,1); c->level = mx_clamp(level,0,1);
    if (c->bank) metal_set_tune(c->bank, 0.75f + c->tune * 0.65f);
    float f_hp = 1400.f + c->tone * 3200.f;
    float f_lp = 5500.f + c->tone * 5500.f;
    c->a_hp = mx_exp(-2.f * MX_PI * f_hp / c->fs);
    c->a_lp = mx_exp(-2.f * MX_PI * f_lp / c->fs);
    float tr = 0.85f + c->tune * 0.55f;
    c->inc_ping1 = (1320.f * tr) / c->fs;
    c->inc_ping2 = (2680.f * tr) / c->fs;
}

void cym909_trigger_crash(CYM909 *c, float accent)
{
    c->accent = mx_clamp(accent,0,1); c->is_ride = 0; c->env = 1.f;
    c->a_dec = mx_exp(-1.f / ((0.55f + c->decay * 1.9f) * c->fs));
}

void cym909_trigger_ride(CYM909 *c, float accent)
{
    c->accent = mx_clamp(accent,0,1); c->is_ride = 1; c->env = 1.f;
    c->a_dec = mx_exp(-1.f / ((0.28f + c->decay * 0.95f) * c->fs));
    c->phase_ping1 = c->phase_ping2 = 0.f;
}

float cym909_tick(CYM909 *c)
{
    if (!c->bank || c->env == 0.f) return 0.f;                          /* silent: no work */
    float body;
    if (c->is_ride) {
        float sum  = metal_mix6(c->bank) * 0.16f;
        float edge = metal_xor2(c->bank, 1, 4) * 0.22f
                   + metal_xor2(c->bank, 0, 5) * 0.16f;
        float src  = sum * 0.6f + edge * (0.5f + c->tone * 0.35f);
        float hp = src - c->bp_x + c->a_hp * c->bp_y;
        c->bp_x = src;
        c->bp_y = hp + c->a_lp * (c->bp_y - hp);
        body = c->bp_y;
        /* soft bell partials = 909 ride strike pitch (tiny extra, not a square bank) */
        c->phase_ping1 += c->inc_ping1; if (c->phase_ping1 >= 1.f) c->phase_ping1 -= 1.f;
        c->phase_ping2 += c->inc_ping2; if (c->phase_ping2 >= 1.f) c->phase_ping2 -= 1.f;
        float t1 = c->phase_ping1 < 0.5f ? c->phase_ping1*4.f-1.f : 3.f-c->phase_ping1*4.f;
        float t2 = c->phase_ping2 < 0.5f ? c->phase_ping2*4.f-1.f : 3.f-c->phase_ping2*4.f;
        body += (t1*0.5f + t2*0.3f) * c->env * c->env * 0.32f;
    } else {
        float src = metal_mix6(c->bank) * 0.11f
                  + metal_xor2(c->bank, 3, 5) * 0.26f
                  + metal_xor2(c->bank, 0, 4) * 0.18f
                  + metal_xor3(c->bank, 1, 2, 5) * 0.14f;
        float hp = src - c->bp_x + c->a_hp * c->bp_y;
        c->bp_x = src;
        c->bp_y = hp + c->a_lp * (c->bp_y - hp);
        body = c->bp_y;
    }
    c->env *= c->a_dec;
    if (c->env < 1e-5f) c->env = 0.f;
    return body * c->env * (0.5f + 0.5f * c->accent) * c->level * (c->is_ride ? 1.55f : 1.7f);
}
