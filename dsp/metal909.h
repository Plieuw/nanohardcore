/* metal909.h - kit core: master oscillators + dividers + one noise.
 *
 * Architecture (consistent drum machine style):
 *   - 2 master phase accumulators (square cores)
 *   - 6 metal taps via fixed frequency ratios (dividers / multiples)
 *     so all partials stay phase-related → one “machine” character
 *   - 1 shared LFSR noise for SD / toms / clap / anything noisy
 *
 * metal_tick() once per sample from chain. Voices only read.
 */
#ifndef METAL909_H
#define METAL909_H
#include <stdint.h>

#define METAL_N 6
#define METAL_MASTERS 2

typedef struct {
    float fs;
    float tune;                     /* 0.5 .. 2 */
    /* masters */
    float m_phase[METAL_MASTERS];
    float m_inc0[METAL_MASTERS];    /* base inc at tune=1 */
    float m_inc[METAL_MASTERS];
    /* derived square levels ±1 for each tap (updated in tick) */
    float sq[METAL_N];
    /* single kit noise */
    uint32_t noise_s;
} MetalBank;

void  metal_init(MetalBank *m, float fs);
void  metal_set_tune(MetalBank *m, float ratio);
void  metal_tick(MetalBank *m);
float metal_sq(const MetalBank *m, int i);
float metal_mix6(const MetalBank *m);
float metal_xor2(const MetalBank *m, int a, int b);
float metal_xor3(const MetalBank *m, int a, int b, int c);
float metal_noise(MetalBank *m);

#endif
