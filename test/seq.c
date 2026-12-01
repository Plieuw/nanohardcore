/* euclidean sequencer: patterns, rotation, accents, polymeter, clocks */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../dsp/chain.h"
static void pat(const char *name, int len, int hits, int rot, int acc)
{
    SeqTrack t; memset(&t, 0, sizeof t); t.len = (uint8_t)len; t.hits = (uint8_t)hits; t.rot = (uint8_t)rot; t.acc = (uint8_t)acc;
    seq_build_track(&t);
    printf("%s ", name);
    for (int i = 0; i < seq_len(&t); i++) putchar(t.acc_mask >> i & 1 ? 'X' : t.hit_mask >> i & 1 ? 'x' : '.');
    putchar('\n');
}
int main(void)
{
    pat("e3_8", 8, 3, 0, 0); pat("e5_8", 8, 5, 0, 0); pat("e4_16", 16, 4, 0, 0); pat("e7_12", 12, 7, 0, 0);
    pat("e3_8_r2", 8, 3, 2, 0); pat("e4_16_a2", 16, 4, 0, 2); pat("e0_8", 8, 0, 0, 0); pat("e9_8", 8, 9, 0, 0);
    pat("e1_1", 1, 1, 0, 1); pat("e5_32", 32, 5, 0, 0); pat("e8_16_a4", 16, 8, 0, 4);
    /* polymeter: 3 and 4 steps realign after 12 pulses */
    static Chain c; chain_init(&c, 48000);
    chain_midi(&c, 0xB0, SEQ_CC_LEN + 0, 3); chain_midi(&c, 0xB0, SEQ_CC_HITS + 0, 1); chain_midi(&c, 0xB0, SEQ_CC_ROT + 0, 0);
    chain_midi(&c, 0xB0, SEQ_CC_LEN + 1, 4); chain_midi(&c, 0xB0, SEQ_CC_HITS + 1, 1); chain_midi(&c, 0xB0, SEQ_CC_ROT + 1, 0);
    int both = 0, first = -1;
    for (int p = 0; p < 24; p++) { uint8_t a, h = seq_pulse(&c.seq, &a); if ((h & 3) == 3) { both++; if (first < 0 && p) first = p; } }
    printf("poly_both %d first_again %d\n", both, first);
    /* MIDI clock: 24 clocks = 4 steps; start resets; stop halts */
    chain_init(&c, 48000);
    uint32_t t0 = c.bd_count; chain_midi(&c, 0xFA, 0, 0);
    for (int k = 0; k < 96; k++) chain_midi(&c, 0xF8, 0, 0);       /* one 4/4 bar */
    printf("midi_pulses %u bd_hits %u\n", c.seq.pulses, c.bd_count - t0);
    chain_midi(&c, 0xFC, 0, 0); uint32_t p0 = c.seq.pulses;
    for (int k = 0; k < 24; k++) chain_midi(&c, 0xF8, 0, 0);
    printf("stopped_pulses %u\n", c.seq.pulses - p0);
    chain_midi(&c, 0xB0, SEQ_CC_CLK_MIDI, 0); chain_midi(&c, 0xFB, 0, 0); p0 = c.seq.pulses;
    for (int k = 0; k < 24; k++) chain_midi(&c, 0xF8, 0, 0);
    printf("midi_off_pulses %u\n", c.seq.pulses - p0);
    /* AUTO: what is on the input is recognised from the waveform. 2 s of each, at 120 BPM.
     * The BD track is silent here, so trig_count = BD hits played straight from the input. */
    static float in[96000], oL[96000], oR[96000];
    static BD909 kick;
    const char *name[5] = { "clock16", "clock24", "trigger", "audio", "trigger16" };
    for (int w = 0; w < 5; w++) {
        for (int i = 0; i < 96000; i++) in[i] = 0.f;
        if (w == 0) for (int i = 0; i < 96000; i++) in[i] = (i % 6000) < 3000 ? 0.5f * (1.f - (i % 6000) / 9000.f) : 0.f;   /* 16ths, 50 %, AC sag */
        if (w == 1) for (int i = 0; i < 96000; i++) in[i] = (i % 1000) < 500 ? 0.5f : 0.f;                                 /* DIN sync 24 ppqn */
        if (w == 2) for (int i = 0; i < 96000; i++) in[i] = (i % 24000) < 96 ? 0.6f : 0.f;                                /* 2 ms trigger, quarters */
        if (w == 4) for (int i = 0; i < 96000; i++) in[i] = (i % 6000) < 96 ? 0.6f : 0.f;                                 /* 2 ms trigger, 16ths */
        if (w == 3) { bd909_init(&kick, 48000); bd909_set(&kick, .5f, .5f, .5f, 1.f);                                     /* a 909 kick, quarters */
            for (int i = 0; i < 96000; i++) { if (i % 24000 == 0) bd909_trigger(&kick, 1.f); in[i] = .1f * bd909_tick(&kick); } }
        chain_init(&c, 48000); c.grace_left = 0; c.wet_g = 1.f; chain_midi(&c, 0xB0, SEQ_CC_HITS, 0);
        chain_process(&c, in, oL, oR, 96000);
        printf("auto_%s kind %d steps %u bd %u bpm %d res %d\n", name[w], c.seq.kind, c.seq.pulses, c.bd_count, seq_input_bpm(&c.seq), c.seq.res);
    }
    /* manual modes: PULS (a step per edge), PULS 24 (a step per 6), never a BD from a pulse */
    for (int mode = 0; mode < 2; mode++) {
        chain_init(&c, 48000); c.grace_left = 0; c.wet_g = 1.f;
        chain_midi(&c, 0xB0, SEQ_CC_IN_MODE, mode ? 60 : 30); chain_midi(&c, 0xB0, SEQ_CC_HITS, 0);
        for (int i = 0; i < 48000; i++) { int ph = i % 1000; in[i] = ph < 240 ? 0.5f * (1.f - ph / 600.f) : ph < 260 ? -0.3f : 0.f; }
        chain_process(&c, in, oL, oR, 48000);
        printf("puls%d_pulses %u puls%d_trigs %u\n", mode ? 24 : 1, c.seq.pulses, mode ? 24 : 1, c.bd_count);
    }
    /* x4 timing: the 16ths after a kick come at a quarter of the kick period */
    { static Seq q; seq_init(&q, 48000); uint8_t a, h; q.since = 24000; seq_input_event(&q, 4, &h, &a); q.since = 24000;
      seq_input_event(&q, 4, &h, &a); int at[3], n = 0; for (int i = 1; i <= 24000 && n < 3; i++) if (seq_input_tick(&q, &h, &a)) at[n++] = i;
      printf("x4_at %d %d %d\n", at[0], at[1], at[2]); }
    /* an early kick skips the 16ths that did not play: positions stay on the beat */
    { static Seq q; seq_init(&q, 48000); uint8_t a, h; q.since = 24000; seq_input_event(&q, 4, &h, &a);
      for (int i = 0; i < 12000; i++) seq_input_tick(&q, &h, &a);          /* half the beat: 2 of 3 16ths */
      seq_input_event(&q, 4, &h, &a); printf("early_pos %d\n", q.t[0].pos); }
    /* accents: an accented hit is louder than a normal one */
    chain_init(&c, 48000); c.grace_left = 0; c.wet_g = 1.f;
    chain_midi(&c, 0xB0, SEQ_CC_LEN, 2); chain_midi(&c, 0xB0, SEQ_CC_HITS, 2); chain_midi(&c, 0xB0, SEQ_CC_ACC, 1);
    chain_midi(&c, 0xB0, SEQ_CC_CLK_IN, 0); chain_midi(&c, 0xB0, SEQ_CC_IN_BD, 0);
    float vt[2];
    for (int k = 0; k < 2; k++) { for (int j = 0; j < 6; j++) chain_midi(&c, 0xF8, 0, 0); vt[k] = c.bd.vtrig; }
    printf("acc_vtrig %.3f normal_vtrig %.3f\n", vt[0], vt[1]);
    { static Chain e;
    /* MIDI out ring: every step with hits is queued for channel 10; MIDI in channel 10:
     * note 36 = BD, other drum notes wait for the kit; other channels: any note = BD */
    chain_init(&e, 48000);
    chain_midi(&e, 0xFA, 0, 0); chain_midi(&e, 0xF8, 0, 0);
    printf("mo_queued %u mo_hits %u mo_acc %u\n", e.mo_head, e.mo_hits[0], e.mo_acc[0]);
    chain_midi(&e, 0xB0, SEQ_CC_MIDI_OUT, 0); for (int k = 0; k < 6; k++) chain_midi(&e, 0xF8, 0, 0);
    printf("mo_off_queued %u\n", e.mo_head);
    chain_init(&e, 48000); uint32_t b0 = e.bd_count;
    chain_midi(&e, 0x99, 36, 100); uint32_t b1 = e.bd_count; chain_midi(&e, 0x99, 38, 100); uint32_t b2 = e.bd_count;
    chain_midi(&e, 0x90, 60, 100); uint32_t b3 = e.bd_count;
    printf("ch10_bd %u ch10_sd %u ch1_any %u sd_env %d\n", b1 - b0, b2 - b1, b3 - b2, e.sd.env_lo > 0.f);
    /* the sequencer plays the kit: step 1 of the default pattern = BD + CH */
    chain_init(&e, 48000); uint32_t s0 = e.bd_count;
    chain_midi(&e, 0xFA, 0, 0); chain_midi(&e, 0xF8, 0, 0);
    printf("seq_kit bd %u ch %d sd %d\n", e.bd_count - s0, e.hh.env_ch > 0.f, e.sd.env_lo > 0.f);
    /* CC 32: channel 10 = SD tune, other channels = track 1 length (and only that one is stored) */
    chain_init(&e, 48000); uint8_t l0 = e.seq.t[0].len;
    chain_midi(&e, 0xB9, 32, 127); int k10 = e.sd.k_tune > 0.99f && e.seq.t[0].len == l0 && e.cc[32] == 0xff;
    chain_midi(&e, 0xB0, 32, 5); int k1 = e.seq.t[0].len == 5 && e.cc[32] == 5;
    printf("cc32_split %d %d\n", k10, k1);
    }
    /* routing + Mackie light: kit straight to the Mackie at about the Sherman level;
     * light (1x) about as loud as 2x, finite */
    { static Chain e; static float z[64], L[64], R[64]; double r[3];
      for (int k = 0; k < 3; k++) {
        chain_init(&e, 48000); e.grace_left = 0; e.wet_g = 1.f; chain_midi(&e, 0xB0, SEQ_CC_CLK_IN, 0);
        chain_midi(&e, 0xB0, 91, k == 1 ? 127 : 0); chain_midi(&e, 0xB0, 92, k == 2 ? 0 : 127);
        for (int b = 0; b < 20; b++) chain_process(&e, z, L, R, 64);
        chain_midi(&e, 0x99, 36, 100); chain_midi(&e, 0x99, 38, 100);
        double q = 0; for (int b = 0; b < 150; b++) { chain_process(&e, z, L, R, 64); for (int i = 0; i < 64; i++) q += L[i] * L[i]; }
        r[k] = q;
      }
      printf("route_db %.1f light_db %.1f light_finite %d\n", 10 * log10(r[1] / r[0]), 10 * log10(r[2] / r[0]), r[2] == r[2] && r[2] < 1e9);
    }
    /* standard pattern: toms off */
    { static Chain e; chain_init(&e, 48000); printf("def_toms %d %d %d\n", e.seq.t[2].hits, e.seq.t[3].hits, e.seq.t[4].hits); }
    /* presets keep the patterns (CC snapshot) */
    static uint8_t pr[CHAIN_PRESET_BYTES]; chain_preset_save(&c, pr);
    static Chain d; chain_init(&d, 48000); chain_preset_load(&d, pr, CHAIN_PRESET_BYTES);
    printf("preset_pattern %d\n", d.seq.t[0].hit_mask == c.seq.t[0].hit_mask && d.seq.t[0].acc_mask == c.seq.t[0].acc_mask && d.seq.clk_in == 0);
    return 0;
}
