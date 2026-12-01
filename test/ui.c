/* ui.c - HARDCORE UI: parameter round trips, gestures and drawing bounds (for check.py) */
#include <stdio.h>
#include <string.h>
#include "../ui/hcui.h"

static Chain C;
static void apply(const HcUiOut *o) { for (int k = 0; k < o->n; k++) chain_midi(&C, 0xB0, o->cc[k], o->val[k]); }
static int find(const char *lbl, int cc) { for (int i = 0; i < hcui_param_count(); i++) if (hcui_param_cc(i) == cc && !strcmp(hcui_param_label(i), lbl)) return i; return -1; }

#define BLOCKS_PAGES(b) ((b) == HCUI_B_SHERMAN ? 4 : (b) == HCUI_B_909 ? 3 : (b) == HCUI_B_KIT ? 9 : 1)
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
            uint8_t st = cc & 0x80 ? 0xB9 : 0xB0;                   /* kit voices: channel 10 */
            chain_midi(&C, st, (uint8_t)(cc & 0x7f), (uint8_t)v);
            int g = hcui_param_get(&C, i);
            chain_midi(&C, st, (uint8_t)(cc & 0x7f), (uint8_t)g);  /* re-sending what we show */
            if (hcui_param_get(&C, i) != g) { bad++; printf("  instabiel %s v=%d g=%d\n", hcui_param_label(i), v, g); break; }
            char t[16]; hcui_param_text(&C, i, t); if (!vec_has_glyphs(t)) glyph_bad++;
        }
    }
    /* continuous kinds must be exact for every CC */
    int exact_bad = 0;
    const char *cont[] = { "TRIG SENS", "TUNE", "FREQ 1", "CORRECT 1", "MID", "MID FREQ", "GAIN", "LEVEL",
                           "SD TUNE", "HT LEVEL", "CP DENSITY", "HH DECAY", "CYM LEVEL", "CB TONE" };
    for (unsigned k = 0; k < sizeof cont / sizeof *cont; k++) {
        int i = -1; for (int j = 0; j < n; j++) if (!strcmp(hcui_param_label(j), cont[k])) { i = j; break; }
        int cc = hcui_param_cc(i);
        for (int v = 0; v <= 127; v++) { chain_midi(&C, cc & 0x80 ? 0xB9 : 0xB0, (uint8_t)(cc & 0x7f), (uint8_t)v); if (hcui_param_get(&C, i) != v) { exact_bad++; break; } }
    }
    printf("params %d unstable %d inexact %d glyphs_missing %d\n", n, bad, exact_bad, glyph_bad);

    /* 2. gestures */
    chain_init(&C, 48000.f); chain_device_controls(&C, CHAIN_DEV_DEFAULTS);
    HcUi u; HcUiOut o; hcui_init(&u); uint32_t t = 0;
#define STEP(da, db, a, b) do { t += 16; hcui_input(&u, &C, t, da, db, a, b, &o); apply(&o); } while (0)
    STEP(0, 0, 0, 0);
#define HOLD(a, b) do { for (int k_ = 0; k_ < 45; k_++) STEP(0, 0, a, b); STEP(0, 0, 0, 0); } while (0)
#define SLOW(da, db) do { STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(0, 0, 0, 0); STEP(da, db, 0, 0); } while (0)
    /* home = sequencer: A = HITS, B = LEN (B press: ROT, ACC), A press = next track */
    int seq_home = u.screen == HCUI_SEQ;
    SLOW(1, 0); int hits5 = seq_hits(&C.seq.t[0]) == 5;
    SLOW(0, 1); SLOW(0, 1); SLOW(0, 1); int len19 = seq_len(&C.seq.t[0]) == 19;
    STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); int trk1 = u.trk;
    for (int k = 0; k < 7; k++) { STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); }
    int trk_wrap = u.trk;                                    /* 8 presses: back to BD */
    STEP(0, 0, 0, 1); STEP(0, 0, 0, 0); SLOW(0, 1);          /* B press: ROT; +1 */
    int rot1 = u.sparam == 2 && seq_rot(&C.seq.t[0]) == 1;
    HOLD(1, 0); int a_home_stays = u.screen == HCUI_SEQ;     /* A hold on home: stays home */
    HOLD(0, 1); int to_kit = u.screen == HCUI_KIT;           /* B hold: deeper = KLANK */
    printf("sequi home %d hits %d len %d trk %d wrap %d rot %d stay %d kit %d\n", seq_home, hits5, len19, trk1, trk_wrap, rot1, a_home_stays, to_kit);
    /* KLANK: A and B turn pick the block (wraps) */
    SLOW(1, 0); int blk1 = u.block;
    SLOW(0, -2); int blk_wrap = u.block;                     /* 1 - 2 -> 4 (5 blocks) */
    SLOW(0, -1); SLOW(0, -1);                                /* MACKIE */
    HOLD(0, 1); int opened = u.screen == HCUI_BLOCK && u.ra == 0 && u.rb == 1;   /* B hold: open; A GAIN, B HI */
    SLOW(0, 1); int lc = C.mk.k_hi > 0.f;                   /* B turn: HI up */
    /* A turn: slow = 1 per count, a quick turn accelerates */
    int tr = find("GAIN", 107), tr_0 = hcui_param_get(&C, tr);
    for (int k = 0; k < 5; k++) SLOW(1, 0);
    int slow = hcui_param_get(&C, tr) - tr_0, before = hcui_param_get(&C, tr);
    for (int k = 0; k < 12; k++) STEP(-1, 0, 0, 0);
    int fast = before - hcui_param_get(&C, tr);
    STEP(0, 0, 0, 1); STEP(0, 0, 0, 0);                     /* B press: next parameter, no value change */
    int press_nochange = hcui_param_get(&C, tr) == before - fast && u.rb == 2;
    int mk_n = 0; for (int k = 0; k < 6; k++) { STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); mk_n += u.page == 0; }
    int mk_only = mk_n == 6 && u.ra == 0;                   /* MACKIE: 6 controls on one page, wraps */
    HOLD(1, 0); int back_kit = u.screen == HCUI_KIT;
    SLOW(-1, 0); HOLD(0, 1);                                 /* SHERMAN: A over the pages */
    for (int k = 0; k < 5; k++) { STEP(0, 0, 1, 0); STEP(0, 0, 0, 0); }
    int page2 = mk_only && u.ra == 5 && u.page == 1 && u.last == 0;   /* 6th control = FREQ 2, page F2 */
    HOLD(1, 0);
    HOLD(1, 0); int home = u.screen == HCUI_SEQ;           /* A hold twice: home */
    HOLD(0, 1);                                              /* KLANK again for what follows */
    STEP(0, 0, 1, 1); STEP(0, 0, 0, 0); int byp = u.bypass; /* A+B press: bypass */
    STEP(0, 0, 1, 1); for (int k = 0; k < 45; k++) STEP(0, 0, 1, 1);
    STEP(0, 0, 0, 0); int byp_after_long = u.bypass;        /* A+B hold: no toggle */
    u.pmode = 0;                                             /* (that hold opened the preset screen) */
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
    printf("gestures slow %d fast %d press_nochange %d blk %d wrap %d open %d hi %d page2 %d backkit %d home %d bypass %d bypass_long %d preset_open %d preset_stays %d preset_slot %d preset_save %d preset_closed %d preset_load %d preset_cancel %d preset_idle %d preset_short %d\n",
           slow, fast, press_nochange, blk1, blk_wrap, opened, lc, page2, back_kit, home, byp, byp_after_long,
           opened_p, stays, slot_pick, saves, closed_after_save, loads, cancel, idle, short_ok);

    /* 3. drawing: every screen, 16 and 32 bit, landscape and portrait, no writes outside */
    int gbad = 0, screens = 0;
    for (int orient = 0; orient < 4; orient++) for (int bpp = 16; bpp <= 32; bpp += 16) {
        /* 2: 240x320 panel turned (picture 320x240); 3: 320x240 panel turned (picture 240x320,
         * the NanoCore) */
        int w = orient == 1 || orient == 3 ? 240 : 320, h = orient == 1 || orient == 3 ? 320 : 240;
        for (int i = 0; i < STRIDE * 340; i++) { B16[i] = 0x5a5a; B32[i] = 0x5a5a5a5au; }
        VecFb fb = { bpp == 32 ? (void *)(B32 + 4 * STRIDE) : (void *)(B16 + 4 * STRIDE), w, h, STRIDE, bpp, orient >= 2 };
        HcUi v; hcui_init(&v); v.msg = "BYPASS"; v.msg_until = 99999;
        hcui_render(&v, &fb, &C, 10); screens++;
        for (int b = 0; b < HCUI_BLOCKS; b++) for (int p = 0; p < 9; p++) {
            if (p >= BLOCKS_PAGES(b)) continue;
            v.screen = HCUI_BLOCK; v.block = (uint8_t)b; v.ra = 0; v.rb = 1; v.page = (uint8_t)p; v.row = 0;
            hcui_render(&v, &fb, &C, 10); screens++;
        }
        v.screen = HCUI_SEQ; hcui_render(&v, &fb, &C, 10); screens++;
        v.trk = 5; v.sparam = 3; hcui_render(&v, &fb, &C, 10); screens++;
        v.screen = HCUI_KIT; v.page = 0; v.pmode = 1; v.preset_slot = 8; v.preset_filled = 0xa5; v.power_pm = 600;   /* overlays */
        hcui_render(&v, &fb, &C, 10); screens++;
        v.pmode = 0; v.power_pm = 0;
        vec_boot(&fb, 3000); screens++;
        if (!guard_ok(orient >= 2 ? h : w, orient >= 2 ? w : h, bpp)) gbad++;
    }
    /* the turned panel shows exactly the landscape picture, a quarter turn: column = y,
     * row = 319 - x */
    static uint16_t L16[320 * 240], T16[240 * 320];
    VecFb fl = { L16, 320, 240, 320, 16, 0 }, ft = { T16, 320, 240, 240, 16, 1 };
    HcUi v; hcui_init(&v); v.screen = HCUI_SEQ;
    hcui_render(&v, &fl, &C, 10); hcui_render(&v, &ft, &C, 10);
    int rot_bad = 0;
    for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) rot_bad += L16[y * 320 + x] != T16[(319 - x) * 240 + y];
    /* the NanoCore: 320x240 panel turned, the portrait picture: column = y, row = 239 - x */
    VecFb fp = { T16, 240, 320, 240, 16, 0 }, fr = { L16, 240, 320, 320, 16, 1 };
    hcui_render(&v, &fp, &C, 10); hcui_render(&v, &fr, &C, 10);
    for (int y = 0; y < 320; y++) for (int x = 0; x < 240; x++) rot_bad += T16[y * 240 + x] != L16[(239 - x) * 320 + y];
    printf("draw screens %d outside %d rotated_diff %d\n", screens, gbad, rot_bad);
    return 0;
}
