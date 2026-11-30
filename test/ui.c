/* ui.c - HARDCORE UI: parameter round trips, gestures and drawing bounds (for check.py) */
#include <stdio.h>
#include <string.h>
#include "../ui/hcui.h"

static Chain C;
static void apply(const HcUiOut *o) { for (int k = 0; k < o->n; k++) chain_midi(&C, 0xB0, o->cc[k], o->val[k]); }
static int find(const char *lbl, int cc) { for (int i = 0; i < hcui_param_count(); i++) if (hcui_param_cc(i) == cc && !strcmp(hcui_param_label(i), lbl)) return i; return -1; }

#define BLOCKS_PAGES(b) ((b) == HCUI_B_SHERMAN ? 4 : (b) == HCUI_B_SEQ ? 1 : 2)
#define STRIDE 336
static uint16_t B16[STRIDE * 340];
static uint32_t B32[STRIDE * 340];

static int guard_ok(int w, int h, int bpp)
{
    for (int y = 0; y < 340; y++) for (int x = 0; x < STRIDE; x++) {
        int in = y >= 4 && y < 4 + h && x < w;
        if (!in && (bpp == 32 ? B32[y * STRIDE + x] != 0x5a5a5a5au : B16[y * STRIDE + x] != 0x5a5a)) return 0;
    }
    return 1;
}

int main(void)
{
    chain_init(&C, 48000.f); chain_device_controls(&C, CHAIN_DEV_DEFAULTS);
    /* 1. every parameter: value -> CC -> chain -> value */
    int bad = 0, glyph_bad = 0, n = hcui_param_count();
    for (int i = 0; i < n; i++) {
        int cc = hcui_param_cc(i);
        if (!vec_has_glyphs(hcui_param_label(i))) glyph_bad++;
        for (int v = 0; v <= 127; v++) {
            int s = hcui_param_step(&C, i, v > hcui_param_get(&C, i) ? 1 : -1, 1);  /* canonical values */
            (void)s;
            chain_midi(&C, 0xB0, (uint8_t)cc, (uint8_t)v);
            int g = hcui_param_get(&C, i);
            chain_midi(&C, 0xB0, (uint8_t)cc, (uint8_t)g);           /* re-sending what we show */
            if (hcui_param_get(&C, i) != g) { bad++; printf("  instabiel %s v=%d g=%d\n", hcui_param_label(i), v, g); break; }
            char t[16]; hcui_param_text(&C, i, t); if (!vec_has_glyphs(t)) glyph_bad++;
        }
    }
    /* continuous kinds must be exact for every CC */
    int exact_bad = 0;
    const char *cont[] = { "TRIG SENS", "TUNE", "FREQ 1", "CORRECT 1", "MID", "MID FREQ", "TRIM", "LEVEL" };
    for (unsigned k = 0; k < sizeof cont / sizeof *cont; k++) {
        int i = -1; for (int j = 0; j < n; j++) if (!strcmp(hcui_param_label(j), cont[k])) { i = j; break; }
        for (int v = 0; v <= 127; v++) { chain_midi(&C, 0xB0, (uint8_t)hcui_param_cc(i), (uint8_t)v); if (hcui_param_get(&C, i) != v) { exact_bad++; break; } }
    }
    printf("params %d unstable %d inexact %d glyphs_missing %d\n", n, bad, exact_bad, glyph_bad);

    /* 2. gestures */
    chain_init(&C, 48000.f); chain_device_controls(&C, CHAIN_DEV_DEFAULTS);
    HcUi u; HcUiOut o; hcui_init(&u); uint32_t t = 0;
#define STEP(da, db, a, b) do { t += 16; hcui_input(&u, &C, t, da, db, a, b, &o); apply(&o); } while (0)
    STEP(0, 0, 0, 0);
    /* home = sequencer: A = track (wraps), A press = next value, B = +/- 1, B press = step 1,
     * A hold = KLANK and back */
    int seq_home = u.screen == HCUI_SEQ;
    STEP(1, 0, 0, 0); int trk1 = u.trk; STEP(-2, 0, 0, 0); int trk_wrap = u.trk; STEP(1, 0, 0, 0);
    STEP(0, 1, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0);
    STEP(0, 1, 0, 0); STEP(0, 1, 0, 0);                      /* 3 counts on LENGTE: 16 -> 19 */
    int len19 = seq_len(&C.seq.t[0]) == 19;
    STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); STEP(0, -1, 0, 0);   /* A press: HITS; B -1: 4 -> 3 */
    int hits3 = u.sparam == 1 && seq_hits(&C.seq.t[0]) == 3 && C.seq.t[0].hit_mask != 0;
    for (int k = 0; k < 5; k++) seq_pulse(&C.seq, 0);
    STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);                      /* B press: every track to step 1 */
    int reset = C.seq.t[0].pos == 0 && C.seq.t[6].pos == 0;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 0); STEP(0, 0, 0, 0);
    int to_kit = u.screen == HCUI_KIT;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 0); STEP(0, 0, 0, 0);
    int back_seq = u.screen == HCUI_SEQ;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 0); STEP(0, 0, 0, 0);   /* to KLANK for what follows */
    printf("sequi home %d trk %d wrap %d len %d hits %d reset %d kit %d back %d\n", seq_home, trk1, trk_wrap, len19, hits3, reset, to_kit, back_seq);
    /* KLANK: B = trigger sensitivity. Slow turn = 1 per count, a quick turn accelerates */
    int sn = find("TRIG SENS", 114), sn_0 = hcui_param_get(&C, sn);
    for (int k = 0; k < 5; k++) { STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 1, 0, 0); }
    int slow = hcui_param_get(&C, sn) - sn_0;                /* 5 slow counts (80 ms apart) */
    int before = hcui_param_get(&C, sn);
    for (int k = 0; k < 12; k++) STEP(0, -1, 0, 0);          /* 12 quick counts (16 ms apart) */
    int fast = before - hcui_param_get(&C, sn);              /* 1+1+1 + 2*5 + 4*4 = 29 */
    STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);                      /* B press on a knob: no mode, no change */
    int press_nochange = hcui_param_get(&C, sn) == before - fast;
    for (int k = 0; k < 45; k++) STEP(0, 0, 0, 1);          /* B hold ~0.7 s: back to start value */
    STEP(0, 0, 0, 0); int f1_reset = hcui_param_get(&C, sn) == sn_0;
    STEP(1, 0, 0, 0); int blk1 = u.block;                   /* A turn: next block */
    STEP(-2, 0, 0, 0); int blk_wrap = u.block;              /* 1 - 2 -> 3 (wraps over 4 blocks) */
    STEP(-1, 0, 0, 0);                                       /* MACKIE */
    STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); int opened = u.screen == HCUI_BLOCK;   /* A press: open MACKIE */
    STEP(1, 0, 0, 0); STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);   /* row 1 = LOW CUT, B press toggles */
    int lc = C.mk.lowcut;
    STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); int page2 = u.page == 1;  /* A press: next page */
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 0);          /* A hold: one level up (KLANK) */
    STEP(0, 0, 0, 0); int home = u.screen == HCUI_KIT;
    STEP(0, 0, 1, 1); STEP(0, 0, 0, 0); int byp = u.bypass; /* A+B press: bypass */
    STEP(0, 0, 1, 1); for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1);
    STEP(0, 0, 0, 0); int byp_after_long = u.bypass;        /* A+B hold: no toggle */
    u.pmode = 0;                                             /* (that hold opened the preset screen) */
    /* bipolar reset = exact 0: MACKIE strip HI */
    u.screen = HCUI_BLOCK; u.block = HCUI_B_MACKIE; u.page = 0; u.row = 2;
    STEP(0, 9, 0, 0); for (int k = 0; k < 45; k++) STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);
    /* presetscherm (A+B lang): A draaien = slot, B druk = bewaren, A druk = laden,
     * A lang / A+B / 8 s niets = terug. De UI telt alleen; de firmware voert uit. */
    uint8_t sl0 = u.preset_slot, sv0 = u.preset_save, ld0 = u.preset_load;
    int byp0 = u.bypass, scr0 = u.screen;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1);          /* A+B ~0.7 s */
    int opened_p = u.pmode;
    STEP(0, 0, 0, 0);                                       /* loslaten: scherm blijft open */
    int stays = u.pmode && u.preset_save == sv0 && u.bypass == byp0;
    STEP(2, 5, 0, 0);                                       /* A +2 = slot 3; B draaien doet niets */
    int slot_pick = u.preset_slot, no_cc = 1;
    STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);                     /* B druk = bewaren */
    int saves = u.preset_save - sv0, closed_after_save = !u.pmode;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1); STEP(0, 0, 0, 0);
    STEP(0, 0, 1, 0); STEP(0, 0, 0, 0);                     /* A druk = laden */
    int loads = u.preset_load - ld0;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1); STEP(0, 0, 0, 0);
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 0); STEP(0, 0, 0, 0);   /* A lang = terug */
    int cancel = !u.pmode && u.preset_save - sv0 == 1 && u.preset_load - ld0 == 1 && u.screen == scr0;
    for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1); STEP(0, 0, 0, 0);
    for (int k = 0; k < 520; k++) STEP(0, 0, 0, 0);         /* 8.3 s niets: sluit vanzelf */
    int idle = !u.pmode && u.preset_save - sv0 == 1 && u.preset_load - ld0 == 1;
    STEP(0, 0, 1, 1); STEP(0, 0, 0, 0);                     /* korte A+B: alleen bypass */
    int short_ok = u.bypass != byp0 && !u.pmode && u.preset_save - sv0 == 1;
    STEP(0, 0, 1, 1); STEP(0, 0, 0, 0);                     /* en weer terug */
    (void)sl0; (void)no_cc;
    printf("gestures slow %d fast %d press_nochange %d reset %d blk %d wrap %d open %d lowcut %d page2 %d home %d bypass %d bypass_long %d hi_zero %d preset_open %d preset_stays %d preset_slot %d preset_save %d preset_closed %d preset_load %d preset_cancel %d preset_idle %d preset_short %d\n",
           slow, fast, press_nochange, f1_reset, blk1, blk_wrap, opened, lc, page2, home, byp, byp_after_long, C.mk.k_hi == 0.f,
           opened_p, stays, slot_pick, saves, closed_after_save, loads, cancel, idle, short_ok);

    /* 3. drawing: every screen, 16 and 32 bit, landscape and portrait, no writes outside */
    int gbad = 0, screens = 0;
    for (int orient = 0; orient < 2; orient++) for (int bpp = 16; bpp <= 32; bpp += 16) {
        int w = orient ? 240 : 320, h = orient ? 320 : 240;
        for (int i = 0; i < STRIDE * 340; i++) { B16[i] = 0x5a5a; B32[i] = 0x5a5a5a5au; }
        VecFb fb = { bpp == 32 ? (void *)(B32 + 4 * STRIDE) : (void *)(B16 + 4 * STRIDE), w, h, STRIDE, bpp };
        HcUi v; hcui_init(&v); v.msg = "BYPASS"; v.msg_until = 99999;
        hcui_render(&v, &fb, &C, 10); screens++;
        for (int b = 0; b < HCUI_BLOCKS; b++) for (int p = 0; p < 4; p++) {
            v.screen = HCUI_BLOCK; v.block = (uint8_t)b; v.page = (uint8_t)p; v.row = 0;
            if (p >= BLOCKS_PAGES(b)) continue;
            hcui_render(&v, &fb, &C, 10); screens++;
        }
        v.screen = HCUI_SEQ; hcui_render(&v, &fb, &C, 10); screens++;
        v.trk = 5; v.sparam = 3; hcui_render(&v, &fb, &C, 10); screens++;
        v.screen = HCUI_KIT; v.page = 0; v.pmode = 1; v.preset_slot = 8; v.preset_filled = 0xa5; v.power_pm = 600;   /* overlays */
        hcui_render(&v, &fb, &C, 10); screens++;
        v.pmode = 0; v.power_pm = 0;
        vec_boot(&fb, 3000); screens++;
        if (!guard_ok(w, h, bpp)) gbad++;
    }
    printf("draw screens %d outside %d\n", screens, gbad);
    return 0;
}
