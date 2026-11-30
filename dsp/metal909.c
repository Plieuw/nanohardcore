/* metal909.c - kit core: 2 masters, polyrhythmic divider taps, 1 noise.
 *
 * Masters A/B in a loose 5:9 relationship (~205 : ~369) — classic metal region.
 * Taps use odd-limit polyrhythmic ratios so edges interleave (3:2, 4:3, 5:3, 5:4, 7:4).
 * XOR of those taps → dense metallic pulse trains without extra oscillators.
 *
 * Voices do NOT own squares/noise; they shape this core with filters + envelopes
 * (909 character lives in the voicing, not in duplicate sources).
 */
#include "metal909.h"
#include "mathx.h"

#define MASTER_A_HZ  205.3f
#define MASTER_B_HZ  369.6f   /* ≈ A * 9/5 */

void metal_init(MetalBank *m, float fs)
{
    m->fs = fs > 1.f ? fs : 48000.f;
    m->tune = 1.f;
    m->noise_s = 0xA5F09C31u;
    m->m_phase[0] = 0.f;
    m->m_phase[1] = 0.41f;          /* non-aligned masters */
    m->m_inc0[0] = MASTER_A_HZ / m->fs;
    m->m_inc0[1] = MASTER_B_HZ / m->fs;
    m->m_inc[0] = m->m_inc0[0];
    m->m_inc[1] = m->m_inc0[1];
    for (int i = 0; i < METAL_N; i++) m->sq[i] = 1.f;
}

void metal_set_tune(MetalBank *m, float ratio)
{
    m->tune = mx_clamp(ratio, 0.5f, 2.0f);
    m->m_inc[0] = m->m_inc0[0] * m->tune;
    m->m_inc[1] = m->m_inc0[1] * m->tune;
}

/* phase in [0,1) → square at mul × master (polyrhythmic tap) */
static float tap_sq(float phase, float mul)
{
    float p = phase * mul;
    p -= (float)(int)p;
    if (p < 0.f) p += 1.f;
    return p < 0.5f ? 1.f : -1.f;
}

void metal_tick(MetalBank *m)
{
    m->m_phase[0] += m->m_inc[0];
    m->m_phase[1] += m->m_inc[1];
    if (m->m_phase[0] >= 1.f) m->m_phase[0] -= 1.f;
    if (m->m_phase[1] >= 1.f) m->m_phase[1] -= 1.f;

    float a = m->m_phase[0];
    float b = m->m_phase[1];
    /* Polyrhythmic set — edges don't land together often */
    m->sq[0] = tap_sq(a, 1.f);       /* A · 1     1:1   ~205 */
    m->sq[1] = tap_sq(a, 1.5f);      /* A · 3/2   3:2   ~308 */
    m->sq[2] = tap_sq(b, 1.f);       /* B · 1     1:1   ~370 */
    m->sq[3] = tap_sq(a, 2.5f);      /* A · 5/2   5:2   ~513 */
    m->sq[4] = tap_sq(b, 1.333333f); /* B · 4/3   4:3   ~493  (beats vs A·5/2) */
    m->sq[5] = tap_sq(b, 1.75f);     /* B · 7/4   7:4   ~647  (odd, sizzly) */
}

float metal_sq(const MetalBank *m, int i) { return m->sq[i & 7]; }

float metal_mix6(const MetalBank *m)
{
    return m->sq[0] + m->sq[1] + m->sq[2] + m->sq[3] + m->sq[4] + m->sq[5];
}

float metal_xor2(const MetalBank *m, int a, int b)
{
    return (m->sq[a] * m->sq[b] < 0.f) ? 1.f : -1.f;
}

float metal_xor3(const MetalBank *m, int a, int b, int c)
{
    float x = (m->sq[a] * m->sq[b] < 0.f) ? 1.f : -1.f;
    return (x * m->sq[c] < 0.f) ? 1.f : -1.f;
}

float metal_noise(MetalBank *m) { return mx_noise(&m->noise_s); }
