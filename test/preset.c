/* Presets (fase C): a CC snapshot must reproduce the chain's sound bit for bit, an empty
 * or damaged slot must be refused, and a parameter the preset never set must stay put. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../dsp/chain.h"
#define FS 48000
#define N FS
static float in[N], aL[N], aR[N], bL[N], bR[N];

static void run(Chain *c, float *oL, float *oR)
{
    for (int i = 0; i < N; i += 64) chain_process(c, in + i, oL + i, oR + i, 64);
}

/* the chain field as the CC value the UI would show, to compare without guessing */
static int cc_of(float v) { return (int)(v * 127.f + .5f); }

int main(void)
{
    static Chain a, b, c;
    static uint8_t p[CHAIN_PRESET_BYTES], bad[CHAIN_PRESET_BYTES];
    for (int i = 0; i < N; i++)
        in[i] = i < 240 ? 0.6f : i < 900 ? 0.f : 0.2f * (float)sin(2 * M_PI * 110.0 * i / FS);

    /* ascending CC order, so setting the parameters directly and replaying the snapshot
     * later do the same work in the same order */
    static const uint8_t set[][2] = {
        { 3,127 },{ 9,20 },{ 20,90 },{ 21,70 },{ 22,30 },{ 23,110 },{ 24,80 },{ 25,70 },
        { 26,100 },{ 27,20 },{ 28,90 },{ 29,60 },{ 30,80 },{ 31,100 },{ 85,40 },{ 86,100 },
        { 87,20 },{ 88,80 },{ 89,30 },{ 107,70 },{ 108,127 },{ 109,50 },{ 110,90 },{ 111,110 },
        { 113,100 },{ 114,60 },{ 115,40 },
    };
    chain_init(&a, FS); chain_init(&b, FS); chain_init(&c, FS);
    for (unsigned k = 0; k < sizeof set / sizeof set[0]; k++)
        chain_midi(&a, 0xB0, set[k][0], set[k][1]);

    int n = chain_preset_save(&a, p);
    int rc = chain_preset_load(&b, p, CHAIN_PRESET_BYTES);
    a.grace_left = b.grace_left = 0; a.wet_g = b.wet_g = 1.f;
    run(&a, aL, aR);
    run(&b, bL, bR);
    size_t bytes = sizeof(float) * N;
    printf("save_bytes %d\n", n);
    printf("load_rc %d\n", rc);
    printf("identical %d\n", memcmp(aL, bL, bytes) == 0 && memcmp(aR, bR, bytes) == 0);

    /* GAIN (CC 112) is not in the preset: it must keep the value it has now */
    chain_midi(&c, 0xB0, 112, 50);
    int kept_rc = chain_preset_load(&c, p, CHAIN_PRESET_BYTES);
    printf("unset_kept %d\n", kept_rc == 0 && cc_of(c.mk.k_gain) == 50);

    /* TUNE and RESO 1 are: loading the slot must override a different setting */
    chain_midi(&c, 0xB0, 20, 0);
    chain_midi(&c, 0xB0, 26, 0);
    int changed_rc = chain_preset_load(&c, p, CHAIN_PRESET_BYTES);
    printf("restored %d\n", changed_rc == 0 && cc_of(c.bd.k_tune) == 90 && cc_of(c.sh.k_r1) == 100);

    /* recall interface: PC 1..8 on channel 16 only, everything else stays native */
    int pc_map = chain_preset_slot_for_pc(15, 1) == 0 && chain_preset_slot_for_pc(15, 8) == 7
              && chain_preset_slot_for_pc(15, 0) == -1 && chain_preset_slot_for_pc(15, 9) == -1
              && chain_preset_slot_for_pc(14, 1) == -1 && chain_preset_slot_for_pc(0, 1) == -1;
    printf("pc_map %d\n", pc_map);

    /* short, wrong-version and empty slots are refused and leave the chain untouched */
    memcpy(bad, p, sizeof bad);
    int r_short = chain_preset_load(&c, bad, CHAIN_PRESET_BYTES - 1);
    bad[0] = 99;
    int r_ver = chain_preset_load(&c, bad, CHAIN_PRESET_BYTES);
    memset(bad, 0, sizeof bad);
    int r_empty = chain_preset_load(&c, bad, CHAIN_PRESET_BYTES);
    printf("reject_short %d\n", r_short);
    printf("reject_version %d\n", r_ver);
    printf("reject_empty %d\n", r_empty);
    printf("unchanged %d\n", cc_of(c.bd.k_tune) == 90 && cc_of(c.sh.k_r1) == 100);
    return 0;
}
