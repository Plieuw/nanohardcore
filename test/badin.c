/* badin.c - one invalid input sample (NaN, inf, 3e38) must not poison the chain:
 * prints the number of non-finite output samples and the output RMS of the last
 * second (after the bad samples) next to a clean run. */
#include <stdio.h>
#include <math.h>
#include "../dsp/chain.h"
#define FS 48000
static Chain c;
static double run(float bad, int *nonfin)
{
    chain_init(&c, FS); c.grace_left = 0; c.wet_g = 1.f;
    chain_midi(&c, 0xB0, 3, 127);                    /* AUDIO: the input reaches every block */
    float in[64], L[64], R[64]; double acc = 0; long n = 0; *nonfin = 0;
    for (int b = 0; b < FS * 3 / 64; b++) {
        for (int i = 0; i < 64; i++, n++) {
            in[i] = 0.3f * sinf(2.f * 3.14159265f * 110.f * (float)n / FS);
            if (n == FS / 2 || n == FS) in[i] = bad;
        }
        chain_process(&c, in, L, R, 64);
        for (int i = 0; i < 64; i++) {
            if (!isfinite(L[i]) || !isfinite(R[i])) (*nonfin)++;
            else if (b >= FS * 2 / 64) acc += (double)L[i] * L[i];
        }
    }
    return sqrt(acc / FS);
}
int main(void)
{
    int nf; double ref = run(0.3f, &nf);
    const float bad[3] = { NAN, INFINITY, 3e38f }; const char *nm[3] = { "nan", "inf", "huge" };
    printf("ref rms %.4f nonfinite %d\n", ref, nf);
    for (int k = 0; k < 3; k++) { double r = run(bad[k], &nf); printf("%s rms %.4f nonfinite %d\n", nm[k], r, nf); }
    return 0;
}
