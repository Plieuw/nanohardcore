/* sd909.c - TR-909 SNARE DRUM, simplified component-level model.
 *
 * Mapping to the real circuit (Service Notes + firstpr analysis):
 *
 *   VCO1 / VCO2   integrator + Schmitt (same topology as BD IC13),
 *                 different C so rest frequencies ≈ 185 Hz / 330 Hz.
 *                 Shared CV = TUNE pot + short ENV (C56 / pitch pulse),
 *                 independent of accent.
 *   shaper        back-to-back diodes (D65/D66 etc.) rounding triangle → sine-ish
 *   VCA1 / VCA2   single-transistor (Q50 / Q51), driven by accent-scaled
 *                 exponential envelopes on C70 / C79
 *   SNAPPY        noise → HP (IC39) → two paths:
 *                   - longer ENV (TONE pot) → main body of the snare wires
 *                   - very short transient (accent-independent) for the attack click
 *   mix           body (VCOs) always full; noise level controlled by SNAPPY pot
 *
 * Simplifications vs full schematic (intentional, matching the "core" request):
 *   - shared phase-accumulator style VCO instead of two full Schmitt integrators
 *     (same triangle, same pitch law, far cheaper on RV32)
 *   - diode shaper approximated by a soft polynomial (good enough for the rounded
 *     triangle the 909 actually produces)
 *   - envelopes pure exponential (the real ones have a short flat + RC; the
 *     difference is mostly inaudible once mixed)
 *   - digital LFSR noise instead of the 909's shift-register noise (spectrum
 *     is close after the HPs)
 *
 * CAL_* values come from published measurements / reference models
 * (phosphor-dsp kit_909, SOS, firstpr).
 */
#include "sd909.h"
#include "mathx.h"

/* ----- component / reference constants ----- */
#define SD_LOW_HZ          185.0f
#define SD_HIGH_HZ         330.0f
#define SD_PITCH_DEPTH     0.55f     /* peak pitch multiply of the start pulse */
#define SD_PITCH_TAU       0.006f    /* ~6 ms */
#define SD_LOW_DECAY       0.100f    /* s, accent=1 */
#define SD_HIGH_DECAY      0.062f
#define SD_NOISE_MIN       0.040f    /* TONE = 0 */
#define SD_NOISE_MAX       0.400f    /* TONE = 1 */
#define SD_TRANSIENT_TAU   0.004f
#define SD_NOISE_HP        1400.0f
#define SD_TRANSIENT_HP    5200.0f

/* mix weights (relative, before LEVEL) */
#define W_LOW              0.55f
#define W_HIGH             0.40f
#define W_NOISE            0.70f
#define W_TRANS            0.45f

/* output scale so peak is roughly in the same ballpark as bd909 */
#define CAL_OUT            1.8f

static inline float rounded_tri(float p)
{
    /* phase [0,1) → triangle [-1,1], then soft-rounded (diode-pair approx) */
    float t = p - mx_floor(p);
    float tri = (t < 0.5f) ? (4.f * t - 1.f) : (3.f - 4.f * t);  /* [-1,1] */
    /* soft clip toward sine: keeps the 909 "rounded triangle" character */
    float a = mx_abs(tri);
    float y = tri * (1.5f - 0.5f * a * a);
    return y;
}

static inline float one_pole_hp(float *x1, float *y1, float x, float a)
{
    /* y = a * (y_prev + x - x_prev) */
    float y = a * (*y1 + x - *x1);
    *x1 = x;
    *y1 = y;
    return y;
}

MX_COLD void sd909_set(SD909 *s, float tune, float tone, float snappy, float level)
{
    s->k_tune   = mx_clamp(tune,   0.f, 1.f);
    s->k_tone   = mx_clamp(tone,   0.f, 1.f);
    s->k_snappy = mx_clamp(snappy, 0.f, 1.f);
    s->k_level  = mx_clamp(level,  0.f, 1.f);

    /* TUNE: ±1 octave around the nominal pair (classic 909 range is narrower,
       but this keeps it useful and matches the "creative from the core" brief) */
    float ratio = mx_exp2((s->k_tune - 0.5f) * 2.f);   /* 0.5× … 2× */
    s->f_low  = SD_LOW_HZ  * ratio;
    s->f_high = SD_HIGH_HZ * ratio;

    /* TONE → noise decay (log-ish) */
    float ntau = SD_NOISE_MIN * mx_pow(SD_NOISE_MAX / SD_NOISE_MIN, s->k_tone);
    s->a_noise = mx_rc_coef(ntau, s->dt);
}

MX_COLD void sd909_init(SD909 *s, MetalBank *bank, float fs)
{
    char *p = (char *)s;
    for (unsigned i = 0; i < sizeof(*s); i++) p[i] = 0;
    s->fs = fs;
    s->dt = 1.f / fs;
    s->bank = bank;
    s->seed = 0x9095Du;
    s->a_pitch = mx_rc_coef(SD_PITCH_TAU, s->dt);
    /* one-pole HP: y = a*(y_prev + x - x_prev), a = exp(-2π fc/fs) ≈ RC style */
    s->a_hp1 = mx_rc_coef(1.f / (2.f * MX_PI * SD_NOISE_HP), s->dt);
    s->a_hp2 = mx_rc_coef(1.f / (2.f * MX_PI * SD_TRANSIENT_HP), s->dt);
    s->a_dc = mx_rc_coef(1.f / (2.f * MX_PI * 8.f), s->dt);  /* ~8 Hz coupling */
    sd909_set(s, 0.5f, 0.45f, 0.7f, 0.85f);
}

void sd909_trigger(SD909 *s, float accent)
{
    s->accent = mx_clamp(accent, 0.f, 1.f);
    /* amp envelopes start high, stretch a little with accent (real circuit
       charges the caps higher → longer audible tail) */
    float stretch = 0.65f + 0.55f * s->accent;
    s->env_lo    = 1.f;
    s->env_hi    = 1.f;
    s->env_noise = 1.f;
    s->env_pitch = 1.f;          /* pitch pulse always full, independent of accent */
    s->env_trans = 1.f;
    s->a_env_lo  = mx_rc_coef(SD_LOW_DECAY  * stretch, s->dt);
    s->a_env_hi  = mx_rc_coef(SD_HIGH_DECAY * stretch, s->dt);
    /* noise decay already set by TONE; transient is fixed */
    s->phase1 = 0.f;
    s->phase2 = 0.25f;           /* slight phase offset so they don't cancel */
    s->a_trans = mx_rc_coef(SD_TRANSIENT_TAU, s->dt);
    s->active = 1;
}

float sd909_tick(SD909 *s)
{
    if (!s->active) return 0.f;

    /* pitch pulse (shared, accent-independent) */
    float bend = 1.f + SD_PITCH_DEPTH * s->env_pitch;
    s->env_pitch *= s->a_pitch;

    /* advance the two triangle oscillators */
    float f1 = s->f_low  * bend;
    float f2 = s->f_high * bend;
    s->phase1 += f1 * s->dt;
    s->phase2 += f2 * s->dt;
    if (s->phase1 >= 1.f) s->phase1 -= mx_floor(s->phase1);
    if (s->phase2 >= 1.f) s->phase2 -= mx_floor(s->phase2);

    float tri1 = rounded_tri(s->phase1);
    float tri2 = rounded_tri(s->phase2);

    /* amplitude envelopes (exponential, accent already baked into coefs) */
    s->env_lo    *= s->a_env_lo;
    s->env_hi    *= s->a_env_hi;
    s->env_noise *= s->a_noise;
    s->env_trans *= s->a_trans;

    float body = tri1 * s->env_lo * W_LOW
               + tri2 * s->env_hi * W_HIGH;

    /* noise paths */
    float raw = s->bank ? metal_noise(s->bank) : mx_noise(&s->seed);
    float n1  = one_pole_hp(&s->hp1_x, &s->hp1_y, raw, s->a_hp1);
    float n2  = one_pole_hp(&s->hp2_x, &s->hp2_y, raw, s->a_hp2);

    float snares    = n1 * s->env_noise * (0.15f + 1.1f * s->k_snappy);
    float transient = n2 * s->env_trans;

    float y = (body + (snares + transient * W_TRANS) * W_NOISE) * s->k_level * CAL_OUT;

    /* soft stop when everything is gone */
    if (s->env_lo < 0.001f && s->env_noise < 0.001f && s->env_trans < 0.001f)
        s->active = 0;

    /* output coupling */
    float o = s->a_dc * (s->dc_y1 + y - s->dc_x1);
    s->dc_x1 = y;
    s->dc_y1 = o;
    return o;
}
