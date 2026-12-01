/* hcui.c - HARDCORE user interface (see hcui.h). */
#include <stddef.h>
#include "hcui.h"

/* ---- parameters ---- */
enum { K_LIN, K_PM, K_BOOL, K_HARM, K_HI3, K_ACCSRC, K_MIDF,
       K_SLEN, K_SHITS, K_SROT, K_SACC, K_UBOOL, K_MULT };
enum { F_FLOAT, F_INT, F_U8 };

typedef struct {
    const char *label;
    uint8_t cc, kind, ftype;
    uint16_t off;                    /* offset of the field in Chain */
} Param;

#ifndef HCUI_PORTRAIT_ONLY
#define HCUI_PORTRAIT_ONLY 0              /* 1: only the portrait layout (the turned pedal), saves flash */
#endif
#define CH10 0x80                    /* marker in Param.cc: send on MIDI channel 10 */
#define FLT(lbl, cc, kind, member) { lbl, cc, kind, F_FLOAT, (uint16_t)offsetof(Chain, member) }
#define INT(lbl, cc, kind, member) { lbl, cc, kind, F_INT, (uint16_t)offsetof(Chain, member) }
#define U8(lbl, cc, kind, member) { lbl, cc, kind, F_U8, (uint16_t)offsetof(Chain, member) }
#define SEQT(n) U8("LENGTE", SEQ_CC_LEN + n, K_SLEN, seq.t[n].len), U8("HITS", SEQ_CC_HITS + n, K_SHITS, seq.t[n].hits), \
                U8("ROTATIE", SEQ_CC_ROT + n, K_SROT, seq.t[n].rot), U8("ACCENT", SEQ_CC_ACC + n, K_SACC, seq.t[n].acc)

/* order = index; the pages below refer to these indices. The trigger works and has no
 * block of its own any more: only its sensitivity is on the home screen (B). Hold-off,
 * minimum gate, thru and the input mode stay MIDI-only (CC 115, 82, 116, 3). The Sherman
 * pages follow the Filterbank 2 panel; the model-only controls (clock bleed, clock ratio,
 * ADSR speed) are MIDI-only (CC 90, 106, 5). The Mackie is GAIN, EQ and VOLUME only. */
static const Param P[] = {
    /* 0  home: trigger sensitivity */
    FLT("TRIG SENS", 114, K_LIN, k_sens),
    /* 1  909 */
    FLT("TUNE", 20, K_LIN, bd.k_tune),   FLT("DECAY", 21, K_LIN, bd.k_decay),
    FLT("ATTACK", 22, K_LIN, bd.k_attack), FLT("LEVEL", 23, K_LIN, bd.k_level),
    FLT("ACCENT", 14, K_LIN, k_acc_amt), INT("ACC BRON", 15, K_ACCSRC, acc_fixed),
    FLT("PITCH", 16, K_PM, bd.k_pitch),  FLT("DIEPTE", 17, K_PM, bd.k_depth),
    /* 9  SHERMAN F1 (panel: freq, ADSR depth, reso, L-B-H, correction) */
    FLT("FREQ 1", 25, K_LIN, sh.k_f1),   FLT("ADSR>F1", 88, K_PM, sh.k_env1),
    FLT("RESO 1", 26, K_LIN, sh.k_r1),   FLT("L-B-H 1", 27, K_LIN, sh.f[0].morph),
    FLT("CORRECT 1", 28, K_PM, sh.f[0].corr),
    /* 14 SHERMAN F2 (+ harmonics, which sits on filter 2) */
    FLT("FREQ 2", 29, K_LIN, sh.k_f2),   FLT("ADSR>F2", 89, K_PM, sh.k_env2),
    FLT("RESO 2", 30, K_LIN, sh.k_r2),   FLT("L-B-H 2", 31, K_LIN, sh.f[1].morph),
    FLT("CORRECT 2", 85, K_PM, sh.f[1].corr), INT("HARMONICS", 86, K_HARM, sh.harm),
    /* 20 SHERMAN ADSR */
    FLT("ATTACK", 102, K_LIN, sh.k_a),   FLT("DECAY", 103, K_LIN, sh.k_d),
    FLT("SUSTAIN", 104, K_LIN, sh.k_s),  FLT("RELEASE", 105, K_LIN, sh.k_r),
    /* 24 SHERMAN IN / ROUTING */
    FLT("INPUT", 24, K_LIN, sh.k_in),    INT("HI", 80, K_HI3, sh.hi_sw),
    INT("LIMIT", 81, K_BOOL, sh.limit),  FLT("PAR-SER", 87, K_LIN, sh.k_ser),
    /* 28 MACKIE: on the panel only GAIN (= TRIM, the drive), the EQ and VOLUME (= MAIN MIX) */
    FLT("GAIN", 107, K_LIN, mk.k_trim),  FLT("HI", 111, K_PM, mk.k_hi),
    FLT("MID", 110, K_PM, mk.k_mid),     FLT("MID FREQ", 9, K_MIDF, mk.k_midf),
    FLT("LOW", 109, K_PM, mk.k_lo),      FLT("VOLUME", 113, K_LIN, mk.k_main),
    /* 34 sequencer: per track LENGTE HITS ROTATIE ACCENT (index 34 + 4*track + param) */
    SEQT(0), SEQT(1), SEQT(2), SEQT(3), SEQT(4), SEQT(5), SEQT(6), SEQT(7),
    /* 66 SEQ KLOK */
    U8("KLOK INGANG", SEQ_CC_CLK_IN, K_UBOOL, seq.clk_in), U8("INGANG", SEQ_CC_IN_MODE, K_MULT, seq.in_mode),
    U8("KLOK MIDI", SEQ_CC_CLK_MIDI, K_UBOOL, seq.clk_midi), U8("INGANG>BD", SEQ_CC_IN_BD, K_UBOOL, seq.in_bd),
    /* 70 */
    U8("MIDI UIT CH10", SEQ_CC_MIDI_OUT, K_UBOOL, seq.midi_out),
    /* 71 DRUMS: the 909 kit voices. CC | CH10: sent on MIDI channel 10 (CC 32-63 on other
     * channels are the sequencer tracks); not in presets yet */
    FLT("SD TUNE", 32 | CH10, K_LIN, sd.k_tune),   FLT("SD TONE", 33 | CH10, K_LIN, sd.k_tone),
    FLT("SD SNAPPY", 34 | CH10, K_LIN, sd.k_snappy), FLT("SD LEVEL", 35 | CH10, K_LIN, sd.k_level),
    FLT("LT TUNE", 52 | CH10, K_LIN, tom.tune[0]), FLT("LT DECAY", 53 | CH10, K_LIN, tom.decay[0]),
    FLT("LT LEVEL", 54 | CH10, K_LIN, tom.level[0]),
    FLT("MT TUNE", 55 | CH10, K_LIN, tom.tune[1]), FLT("MT DECAY", 56 | CH10, K_LIN, tom.decay[1]),
    FLT("MT LEVEL", 57 | CH10, K_LIN, tom.level[1]),
    FLT("HT TUNE", 58 | CH10, K_LIN, tom.tune[2]), FLT("HT DECAY", 59 | CH10, K_LIN, tom.decay[2]),
    FLT("HT LEVEL", 43 | CH10, K_LIN, tom.level[2]),
    FLT("CP TONE", 48 | CH10, K_LIN, clap.tone),   FLT("CP DECAY", 49 | CH10, K_LIN, clap.decay),
    FLT("CP DENSITY", 50 | CH10, K_LIN, clap.density), FLT("CP LEVEL", 51 | CH10, K_LIN, clap.level),
    FLT("RS TUNE", 44 | CH10, K_LIN, rs.tune),     FLT("RS TONE", 45 | CH10, K_LIN, rs.tone),
    FLT("RS DECAY", 46 | CH10, K_LIN, rs.decay),   FLT("RS LEVEL", 47 | CH10, K_LIN, rs.level),
    FLT("HH TUNE", 60 | CH10, K_LIN, hh.tune),     FLT("HH DECAY", 61 | CH10, K_LIN, hh.decay),
    FLT("HH TONE", 62 | CH10, K_LIN, hh.tone),     FLT("HH LEVEL", 63 | CH10, K_LIN, hh.level),
    FLT("CYM TUNE", 64, K_LIN, cym.tune),          FLT("CYM DECAY", 65, K_LIN, cym.decay),
    FLT("CYM TONE", 66, K_LIN, cym.tone),          FLT("CYM LEVEL", 67, K_LIN, cym.level),
    FLT("CB TUNE", 68, K_LIN, cb.tune),            FLT("CB DECAY", 69, K_LIN, cb.decay),
    FLT("CB TONE", 70, K_LIN, cb.tone),
};
#define NP ((int)(sizeof P / sizeof P[0]))
#define SEQ_P0 34
_Static_assert(sizeof P / sizeof P[0] <= 128, "def[] te klein");
static const uint8_t INMODE_CC[SEQ_IN_MODES] = { 0, 32, 64, 96, 127 };
static const char *const INMODE_TXT[SEQ_IN_MODES] = { "AUTO", "PULS", "PULS 24", "AUDIO X1", "AUDIO X4" };
static const char *const TRACK[SEQ_TRACKS] = { "BD", "SD", "LT", "MT", "HT", "CP", "CH", "OH" };
#define TRACKS_SOUNDING SEQ_TRACKS   /* every track plays its 909 voice */

typedef struct { const char *name; uint8_t first, count; } Page;
typedef struct { const char *name, *tag; VecColor color; uint8_t npages; Page pages[9]; } Block;

static const Block BLOCKS[HCUI_BLOCKS] = {
    { "909", "909", { 255, 106, 43 }, 3, { { "1", 1, 4 }, { "2", 5, 4 }, { "TRIG", 0, 1 } } },
    { "SHERMAN", "SHRMN", { 242, 194, 48 }, 4,
      { { "F1", 9, 5 }, { "F2", 14, 6 }, { "ADSR", 20, 4 }, { "IN", 24, 4 } } },
    { "MACKIE", "MACKIE", { 57, 194, 176 }, 1, { { "STRIP", 28, 6 } } },
    { "SEQ", "SEQ", { 150, 120, 255 }, 1, { { "KLOK", 66, 5 } } },
    { "DRUMS", "DRUMS", { 255, 92, 120 }, 9,
      { { "SD", 71, 4 }, { "LT", 75, 3 }, { "MT", 78, 3 }, { "HT", 81, 3 }, { "CP", 84, 4 },
        { "RS", 88, 4 }, { "HH", 92, 4 }, { "CYM", 96, 4 }, { "CB", 100, 3 } } },
};
static const uint8_t HOME_KEY[HCUI_BLOCKS] = { 2, 9, 28, 67, 74 };   /* value shown per block */
#define SEQ_COLOR (BLOCKS[HCUI_B_SEQ].color)

int hcui_param_count(void) { return NP; }
const char *hcui_param_label(int i) { return i >= 0 && i < NP ? P[i].label : ""; }
int hcui_param_cc(int i) { return i >= 0 && i < NP ? P[i].cc : -1; }

static float fget(const Chain *c, int i) { return *(const float *)((const char *)c + P[i].off); }
static int iget(const Chain *c, int i) { return *(const int *)((const char *)c + P[i].off); }
static int u8get(const Chain *c, int i) { return *((const uint8_t *)c + P[i].off); }
/* the sequencer track a sequencer parameter belongs to */
static const SeqTrack *strk(const Chain *c, int i) { return &c->seq.t[(i - SEQ_P0) / 4 % SEQ_TRACKS]; }
static int r127(float v) { int x = (int)(v * 127.f + .5f); return x < 0 ? 0 : x > 127 ? 127 : x; }
static int clamp127(int x) { return x < 0 ? 0 : x > 127 ? 127 : x; }
/* HARMONICS: chain index = round(v * 11); CC for index k = smallest CC that rounds to k */
static int harm_cc(int k) { return k <= 0 ? 0 : k >= 11 ? 127 : (int)(((float)k - .5f) * 127.f / 11.f) + 1; }

int hcui_param_get(const Chain *c, int i)
{
    if (!c || i < 0 || i >= NP) return 0;
    switch (P[i].kind) {
    case K_LIN:   return r127(fget(c, i));
    case K_PM:    { int x = (int)(fget(c, i) * 63.f + (fget(c, i) < 0 ? -.5f : .5f)) + 64; return clamp127(x); }
    case K_BOOL: case K_ACCSRC: return iget(c, i) ? 127 : 0;
    case K_HARM:  return harm_cc(iget(c, i));
    case K_MIDF:  return r127(fget(c, i));
    case K_HI3:   { int s = iget(c, i); return s <= 0 ? 0 : s == 1 ? 64 : 127; }
    case K_SLEN:  return seq_len(strk(c, i));
    case K_SHITS: return seq_hits(strk(c, i));
    case K_SROT:  return seq_rot(strk(c, i));
    case K_SACC:  return seq_acc(strk(c, i));
    case K_UBOOL: return u8get(c, i) ? 127 : 0;
    case K_MULT:  return INMODE_CC[u8get(c, i) % SEQ_IN_MODES];   /* input kind */
    }
    return 0;
}

int hcui_param_step(const Chain *c, int i, int d, int step)
{
    int v = hcui_param_get(c, i);
    if (!d) return v;
    switch (P[i].kind) {
    case K_BOOL: case K_ACCSRC: case K_UBOOL: return d > 0 ? 127 : 0;
    case K_MULT: { int s = u8get(c, i) + (d > 0 ? 1 : -1); return INMODE_CC[s < 0 ? 0 : s >= SEQ_IN_MODES ? SEQ_IN_MODES - 1 : s]; }
    case K_SLEN:  { int n = v + d; return n < 1 ? 1 : n > SEQ_MAXLEN ? SEQ_MAXLEN : n; }
    case K_SHITS: { int n = v + d, m = seq_len(strk(c, i)); return n < 0 ? 0 : n > m ? m : n; }
    case K_SROT:  { int m = seq_len(strk(c, i)), n = ((v + d) % m + m) % m; return n; }   /* rotation wraps */
    case K_SACC:  { int n = v + d, m = seq_hits(strk(c, i)); return n < 0 ? 0 : n > m ? m : n; }
    case K_HI3: { int s = (v < 43 ? 0 : v < 86 ? 1 : 2) + (d > 0 ? 1 : -1); s = s < 0 ? 0 : s > 2 ? 2 : s; return s == 0 ? 0 : s == 1 ? 64 : 127; }
    case K_HARM: { int k = iget(c, i) + (d > 0 ? 1 : -1); k = k < 0 ? 0 : k > 11 ? 11 : k; return harm_cc(k); }
    default: return clamp127(v + d * (step < 1 ? 1 : step));
    }
}

static int is_switch(int i)
{
    int k = P[i].kind;
    return k == K_BOOL || k == K_ACCSRC || k == K_HI3 || k == K_UBOOL || k == K_MULT;
}

/* ---- text helpers (no libc) ---- */
static char *put_int(char *d, int n)
{
    char r[12]; int k = 0;
    if (n < 0) { *d++ = '-'; n = -n; }
    do { r[k++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (k) *d++ = r[--k];
    *d = 0; return d;
}
static char *put_str(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }

void hcui_param_text(const Chain *c, int i, char *o)
{
    static const char *const HARM[12] = { "FREE", "1", "1.5", "2", "3", "4", "5", "6", "7", "8", "9", "16" };
    o[0] = 0;
    if (!c || i < 0 || i >= NP) { put_str(o, "--"); return; }
    int v = hcui_param_get(c, i);
    switch (P[i].kind) {
    case K_LIN:   put_int(o, (v * 100 + 63) / 127); return;
    case K_PM:    { int x = v - 64; if (x > 0) *o++ = '+'; put_int(o, x); return; }
    case K_BOOL:  put_str(o, v ? "AAN" : "UIT"); return;
    case K_ACCSRC: put_str(o, v ? "VAST" : "INPUT"); return;
    case K_HARM:  { int k = iget(c, i); put_str(o, HARM[k < 0 ? 0 : k > 11 ? 11 : k]); return; }
    case K_MIDF: {                    /* Hz like the Mackie panel: 100 .. 2.5K .. 8K */
        float f = 2500.f;             /* 2500 * 80^(v/127 - 93/127), no libm: 63 halvings/doublings */
        int e = v - 93;               /* each CC step = 80^(1/127) = x1.03509 */
        float s = e >= 0 ? 1.0350867f : 1.f / 1.0350867f; for (int k = e < 0 ? -e : e; k > 0; k--) f *= s;
        int hz = (int)(f + .5f);
        if (hz >= 1000) { char *q = put_int(o, hz / 1000); int d = (hz % 1000 + 50) / 100; if (d == 10) { q = put_int(o, hz / 1000 + 1); d = 0; } q = put_str(q, "."); q = put_int(q, d); put_str(q, "K"); }
        else put_int(o, (hz + 5) / 10 * 10);
        return; }
    case K_HI3:   put_str(o, v < 43 ? "CUT" : v < 86 ? "FLAT" : "BOOST"); return;
    case K_SLEN: case K_SHITS: case K_SROT: case K_SACC: put_int(o, v); return;
    case K_UBOOL: put_str(o, v ? "AAN" : "UIT"); return;
    case K_MULT:  put_str(o, INMODE_TXT[u8get(c, i) % SEQ_IN_MODES]); return;
    }
}

/* ---- state machine ---- */
void hcui_init(HcUi *u)
{
    char *p = (char *)u;
    for (unsigned i = 0; i < sizeof *u; i++) p[i] = 0;
    u->dirty = 1;
    u->preset_slot = 1;
}

static void emit(HcUiOut *o, int cc, int v)
{
    for (int k = 0; k < o->n; k++) if (o->cc[k] == cc) { o->val[k] = (uint8_t)v; return; }
    if (o->n < HCUI_MAX_OUT) { o->cc[o->n] = (uint8_t)cc; o->val[o->n] = (uint8_t)v; o->n++; }
}

/* a block's controls in page order, as one list */
static int blk_n(int b) { int n = 0; for (int p = 0; p < BLOCKS[b].npages; p++) n += BLOCKS[b].pages[p].count; return n; }
static int blk_pi(int b, int k, int *page, int *row)
{
    const Block *bk = &BLOCKS[b];
    for (int p = 0; p < bk->npages; p++) {
        if (k < bk->pages[p].count) { if (page) *page = p; if (row) *row = k; return bk->pages[p].first + k; }
        k -= bk->pages[p].count;
    }
    if (page) *page = 0;
    if (row) *row = 0;
    return bk->pages[0].first;
}
/* the parameter under a knob (0 = A, 1 = B); -1 on the KLANK screen */
static int knob_param(const HcUi *u, int which)
{
    if (u->screen == HCUI_SEQ) return SEQ_P0 + 4 * (u->trk % SEQ_TRACKS) + (which ? (u->sparam & 3) : 1);
    if (u->screen == HCUI_KIT) return -1;
    return blk_pi(u->block, which ? u->rb : u->ra, 0, 0);
}
static void show_knob(HcUi *u, int which)          /* show the page of that knob's parameter */
{
    int pg, row;
    u->last = (uint8_t)which;
    blk_pi(u->block, which ? u->rb : u->ra, &pg, &row);
    u->page = (uint8_t)pg; u->row = (uint8_t)row;
}

static void say(HcUi *u, uint32_t now, const char *m) { u->msg = m; u->msg_until = now + 1200u; }

/* melding met het gekozen slot erachter, zonder printf (freestanding) */
static void preset_say(HcUi *u, uint32_t now, const char *head)
{
    char *e = u->preset_msg;
    while (*head) *e++ = *head++;
    if (u->preset_slot >= 10u) *e++ = (char)('0' + u->preset_slot / 10u);
    *e++ = (char)('0' + u->preset_slot % 10u);
    *e = 0;
    say(u, now, u->preset_msg);
}

static void pick_block(HcUi *u, int d)
{
    int b = ((int)u->block + d) % HCUI_BLOCKS; u->block = (uint8_t)(b < 0 ? b + HCUI_BLOCKS : b);
}
/* short press: that knob to the next parameter */
static void next_param(HcUi *u, int which)
{
    if (u->screen == HCUI_SEQ) {
        if (which) u->sparam = (uint8_t)(u->sparam == 0 ? 2 : u->sparam == 2 ? 3 : 0);   /* LEN ROT ACC */
        else u->trk = (uint8_t)((u->trk + 1) % SEQ_TRACKS);
    } else if (u->screen == HCUI_BLOCK) {
        int n = blk_n(u->block);
        if (which) u->rb = (uint8_t)((u->rb + 1) % n); else u->ra = (uint8_t)((u->ra + 1) % n);
        show_knob(u, which);
    }
}
static void open_block(HcUi *u)
{
    int n = blk_n(u->block);
    u->screen = HCUI_BLOCK; u->ra = 0; u->rb = (uint8_t)(n > 1 ? 1 : 0); show_knob(u, 0);
}

/* B turns slowly = steps of 1 (fine, every CC value reachable); a quick turn speeds up
 * to 2 and then 4 per count. No mode to remember and nothing on the screen to check. */
static int accel(uint8_t *run, uint32_t *last, uint32_t now)
{
    if (now - *last <= HCUI_ACCEL_GAP_MS) { if (*run < 255) (*run)++; }
    else *run = 0;
    *last = now;
    return *run >= 8 ? 4 : *run >= 3 ? 2 : 1;
}
int hcui_accel(HcUi *u, uint32_t now) { return accel(&u->b_run, &u->b_last, now); }

/* a turn of knob which (0 A, 1 B): a value, or on KLANK the block */
static void turn(HcUi *u, const Chain *c, uint32_t now, int which, int d, HcUiOut *out)
{
    if (u->screen == HCUI_KIT) { pick_block(u, d); return; }
    if (!c) return;
    int i = knob_param(u, which);
    int step = which ? accel(&u->b_run, &u->b_last, now) : accel(&u->a_run, &u->a_last, now);
    emit(out, P[i].cc, hcui_param_step(c, i, d, step));
    if (u->screen == HCUI_BLOCK && u->last != which) show_knob(u, which);
}

void hcui_input(HcUi *u, const Chain *c, uint32_t now, int da, int db, int a, int b, HcUiOut *out)
{
    out->n = 0;
    if (c && !u->have_def) {
        for (int i = 0; i < NP; i++) u->def[i] = (uint8_t)hcui_param_get(c, i);
        u->have_def = 1;
    }
    /* preset screen: A turn = slot; B turn does nothing there */
    if (u->pmode) {
        if (now - u->pmode_t >= HCUI_PRESET_IDLE_MS && !u->a_down && !u->b_down) { u->pmode = 0; u->dirty = 1; }
        else if (da && !u->combo) {
            int n = (int)u->preset_slot + da;
            while (n < 1) n += CHAIN_PRESET_SLOTS;
            while (n > CHAIN_PRESET_SLOTS) n -= CHAIN_PRESET_SLOTS;
            u->preset_slot = (uint8_t)n; u->pmode_t = now; u->dirty = 1;
        }
        da = 0; db = 0;
    }
    /* turns: A and B each turn their own parameter */
    if (da && !u->combo) { turn(u, c, now, 0, da, out); u->dirty = 1; }
    if (db && !u->combo) { turn(u, c, now, 1, db, out); u->dirty = 1; }
    /* buttons: edges, long presses, the A+B combination */
    int was_a = u->a_down, was_b = u->b_down;
    if (a && !was_a) { u->a_down = 1; u->a_t0 = now; u->a_long = 0; }
    if (b && !was_b) { u->b_down = 1; u->b_t0 = now; u->b_long = 0; }
    if (u->a_down && u->b_down && !u->combo) { u->combo = 1; u->combo_long = 0; u->ab_t0 = now; }
    if (u->combo) {
        if (!u->combo_long && a && b && now - u->ab_t0 >= HCUI_HOLD_MS) {
            u->combo_long = 1; u->dirty = 1;
            if (!u->pmode) { u->pmode = 1; u->pmode_t = now; }   /* A+B hold: preset screen */
        }
        if (!a) u->a_down = 0;
        if (!b) u->b_down = 0;
        if (!u->a_down && !u->b_down) {             /* both released: combo ends */
            if (u->pmode && !u->combo_long) u->pmode = 0;        /* A+B on the preset screen: back */
            else if (!u->combo_long) { u->bypass ^= 1; say(u, now, u->bypass ? "BYPASS" : "KETEN AAN"); }
            u->combo = 0; u->dirty = 1;
        }
        return;
    }
    if (u->pmode) {                                 /* A press = load, B press = save, A hold = back */
        if (u->a_down) {
            if (!u->a_long && now - u->a_t0 >= HCUI_HOLD_MS) { u->a_long = 1; u->pmode = 0; u->dirty = 1; }
            if (!a) {
                u->a_down = 0;
                if (!u->a_long) { u->preset_load++; preset_say(u, now, "LADEN "); u->pmode = 0; u->dirty = 1; }
            }
        }
        if (u->b_down) {
            if (!u->b_long && now - u->b_t0 >= HCUI_HOLD_MS) u->b_long = 1;
            if (!b) {
                u->b_down = 0;
                if (!u->b_long) { u->preset_save++; preset_say(u, now, "BEWAREN "); u->pmode = 0; u->dirty = 1; }
            }
        }
        return;
    }
    /* short = that knob's next parameter; A hold = back (to the sequencer), B hold = deeper */
    if (u->a_down) {
        if (!u->a_long && now - u->a_t0 >= HCUI_HOLD_MS) {
            u->a_long = 1; u->dirty = 1;
            if (u->screen == HCUI_BLOCK) u->screen = HCUI_KIT;
            else if (u->screen == HCUI_KIT) u->screen = HCUI_SEQ;
        }
        if (!a) { u->a_down = 0; if (!u->a_long) { next_param(u, 0); u->dirty = 1; } }
    }
    if (u->b_down) {
        if (!u->b_long && now - u->b_t0 >= HCUI_HOLD_MS) {
            u->b_long = 1; u->dirty = 1;
            if (u->screen == HCUI_SEQ) u->screen = HCUI_KIT;
            else if (u->screen == HCUI_KIT) open_block(u);
        }
        if (!b) { u->b_down = 0; if (!u->b_long) { next_param(u, 1); u->dirty = 1; } }
    }
}

uint32_t hcui_signature(const HcUi *u, const Chain *c, uint32_t now)
{
    uint32_t h = 2166136261u;
#define MIX(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    MIX(u->screen); MIX(u->block); MIX(u->page); MIX(u->row); MIX(u->bypass); MIX(u->ra); MIX(u->rb);
    MIX(c != 0); MIX(u->msg && now < u->msg_until); MIX((uintptr_t)u->msg); MIX(u->cpu_pm / 50u); MIX(u->power_pm / 25u);   /* meter: redraw per 5 % */
    MIX(u->pmode); MIX(u->preset_slot); MIX(u->preset_filled);
    if (c) {
        MIX(c->trig_count != u->trig_seen || now < u->trig_flash_until);
        for (int i = 0; i < NP; i++) MIX(hcui_param_get(c, i));
        MIX(c->mode); MIX(c->sh.harm);
        if (u->screen == HCUI_SEQ) { MIX(u->trk); MIX(u->sparam); MIX(c->seq.pulses != 0);
            for (int k = 0; k < SEQ_TRACKS; k++) MIX(c->seq.t[k].pos); }
    }
#undef MIX
    return h;
}

/* ---- drawing ---- */
static const VecColor DIM = { 74, 77, 82 }, TXT = { 232, 230, 225 }, MUTED = { 155, 152, 143 };
static const VecColor WARN = { 255, 96, 48 };
static const VecColor RED = { 255, 70, 60 };

static void rect(VecFb *fb, float x, float y, float w, float h, VecColor c, float I)
{
    vec_line(fb, x, y, x + w, y, c, I); vec_line(fb, x + w, y, x + w, y + h, c, I);
    vec_line(fb, x + w, y + h, x, y + h, c, I); vec_line(fb, x, y + h, x, y, c, I);
}
static void text_r(VecFb *fb, float xr, float y, float h, const char *s, VecColor c, float I)
{
    vec_text(fb, xr - vec_text_width(s, h), y, h, 0.f, s, c, I, 0);
}
/* value bar: track + level, bipolar from the centre */

/* small vector pictures for the home screen, in a w x h box */
static void icon(VecFb *fb, int blk, float x, float y, float w, float h, VecColor c, float I)
{
    static const float KICK[] = { 0,.5f, .07f,.1f, .14f,.92f, .22f,.15f, .3f,.85f, .4f,.22f, .52f,.76f, .66f,.32f, .82f,.62f, 1,.5f };
    static const float FILT[] = { 0,.62f, .25f,.6f, .42f,.55f, .5f,.35f, .56f,.12f, .62f,.2f, .7f,.55f, .82f,.8f, 1,.95f };
    if (blk == HCUI_B_909 || blk == HCUI_B_SHERMAN) {
        const float *pt = blk == HCUI_B_909 ? KICK : FILT; int n = blk == HCUI_B_909 ? 10 : 9;
        for (int k = 1; k < n; k++)
            vec_line(fb, x + pt[2 * k - 2] * w, y + pt[2 * k - 1] * h, x + pt[2 * k] * w, y + pt[2 * k + 1] * h, c, I);
    } else if (blk == HCUI_B_MACKIE) {
        static const float LV[5] = { .2f, .55f, .9f, .4f, .7f };
        for (int k = 0; k < 5; k++) { float bx = x + w * (.1f + .2f * (float)k); vec_line(fb, bx, y + h, bx, y + h * (1.f - LV[k]), c, I); }
    } else if (blk == HCUI_B_KIT) {                   /* a hi-hat and a snare */
        vec_line(fb, x + w * .1f, y + h * .25f, x + w * .55f, y + h * .2f, c, I);
        vec_line(fb, x + w * .1f, y + h * .35f, x + w * .55f, y + h * .3f, c, I);
        vec_line(fb, x + w * .32f, y + h * .3f, x + w * .32f, y + h, c, I * .7f);
        vec_line(fb, x + w * .6f, y + h * .6f, x + w * .95f, y + h * .6f, c, I);
        vec_line(fb, x + w * .6f, y + h * .95f, x + w * .95f, y + h * .95f, c, I);
        vec_line(fb, x + w * .6f, y + h * .6f, x + w * .6f, y + h * .95f, c, I);
        vec_line(fb, x + w * .95f, y + h * .6f, x + w * .95f, y + h * .95f, c, I);
    } else if (blk == HCUI_B_SEQ) {                   /* E(5,8) as a polygon in a circle */
        static const float EX[8] = { 0.f, .7071f, 1.f, .7071f, 0.f, -.7071f, -1.f, -.7071f };
        static const int HIT[5] = { 0, 2, 3, 5, 6 };
        float cx = x + w * .5f, cy = y + h * .5f, r = (h < w ? h : w) * .45f;
        for (int k = 0; k < 8; k++) vec_line(fb, cx + EX[k] * r, cy - EX[(k + 6) % 8] * r, cx + EX[(k + 1) % 8] * r, cy - EX[(k + 7) % 8] * r, c, I * .4f);
        for (int k = 0; k < 5; k++) { int a = HIT[k], b = HIT[(k + 1) % 5];
            vec_line(fb, cx + EX[a] * r, cy - EX[(a + 6) % 8] * r, cx + EX[b] * r, cy - EX[(b + 6) % 8] * r, c, I); }
    } else {
        static const float SP[] = { .02f, .3f, .27f, .55f, .8f };
        vec_line(fb, x, y + h * .75f, x + w, y + h * .75f, c, I * .5f);
        for (int k = 0; k < 5; k++) { float sx = x + w * (SP[k] + .08f); vec_line(fb, sx, y + h * .75f, sx, y + h * (k % 2 ? .3f : .05f), c, I); }
    }
}

/* Serum-geïnspireerde vector-knop. De schaal blijft een 270-gradenboog;
 * alle punten zijn vaste vectorcoördinaten: geen libm of runtime-trig. */
#if !HCUI_PORTRAIT_ONLY
/* 270-graden schaal zoals een echte knop: begint linksonder (7:30), midden boven (12:00,
 * exact 0 bij bipolair), eindigt rechtsonder (4:30); stappen van 15 graden, y omlaag */
static const float KN_X[19] = { -.7071f,-.8660f,-.9659f,-1.0000f,-.9659f,-.8660f,-.7071f,-.5000f,-.2588f,.0000f,.2588f,.5000f,.7071f,.8660f,.9659f,1.0000f,.9659f,.8660f,.7071f };
static const float KN_Y[19] = { .7071f,.5000f,.2588f,.0000f,-.2588f,-.5000f,-.7071f,-.8660f,-.9659f,-1.0000f,-.9659f,-.8660f,-.7071f,-.5000f,-.2588f,.0000f,.2588f,.5000f,.7071f };
static void arc(VecFb *fb, float x, float y, float r, int a, int b, VecColor c, float I)
{
    if (a < 0) a = 0;
    if (b > 18) b = 18;
    for (int k = a + 1; k <= b; k++)
        vec_line(fb, x + KN_X[k-1] * r, y + KN_Y[k-1] * r,
                 x + KN_X[k] * r, y + KN_Y[k] * r, c, I);
}
static void knob(VecFb *fb, float x, float y, float r, int v, int selected,
                 VecColor c, int mod, int mod_negative, int bipolar)
{
    /* 270 graden schaal: de heldere waarde-arc, de rest van de schaal gedimd (elk stuk
     * maar één keer getekend: het scherm kost per lijn) */
    int end = (v * 18 + 63) / 127, lo = bipolar ? (end < 9 ? end : 9) : 0, hi = bipolar ? (end > 9 ? end : 9) : end;
    float I = selected ? 1.15f : .8f;
    arc(fb, x, y, r + 2.f, 0, lo, DIM, .6f);
    arc(fb, x, y, r + 2.f, lo, hi, c, I);
    arc(fb, x, y, r + 2.f, hi, 18, DIM, .6f);
    /* modulatie-ring: zoals de ADSR>F-wet (dsp/sherman.c) een fractie van wat er vanaf de
     * filterstand over is: +max reikt tot de bovenkant, -max tot de onderkant */
    if (mod > 0) {
        int room = mod_negative ? end : 18 - end;
        int span = (mod * room + 31) / 63;
        int a = end, b = end + (mod_negative ? -span : span);
        if (b < 0) b = 0;
        if (b > 18) b = 18;
        if (a < b) arc(fb, x, y, r + 6.f, a, b, (VecColor){ 92, 178, 255 }, 1.f);
        else if (b < a) arc(fb, x, y, r + 6.f, b, a, (VecColor){ 92, 178, 255 }, 1.f);
        vec_line(fb, x + KN_X[b] * (r + 4.f), y + KN_Y[b] * (r + 4.f),
                 x + KN_X[b] * (r + 7.f), y + KN_Y[b] * (r + 7.f),
                 (VecColor){ 92, 178, 255 }, 1.f);
    }
    /* wijzer */
    vec_line(fb, x, y, x + KN_X[end] * (r - 5.f), y + KN_Y[end] * (r - 5.f), c, 1.f);
    if (selected) {
        vec_line(fb, x - 3.f, y + r + 10.f, x + 3.f, y + r + 10.f, c, 1.f);
    }
}
#endif

/* sin/cos without libm (freestanding): range-reduced odd/even polynomials, error < 1e-4 */
static float hsin(float x)
{
    const float PI = 3.14159265f, TWO = 6.28318531f;
    while (x > PI) x -= TWO;
    while (x < -PI) x += TWO;
    if (x > PI * .5f) x = PI - x; else if (x < -PI * .5f) x = -PI - x;
    float x2 = x * x;
    return x * (1.f - x2 * (1.f / 6.f - x2 * (1.f / 120.f - x2 * (1.f / 5040.f))));
}
static float hcos(float x) { return hsin(x + 1.57079633f); }

/* the sequencer: every track as a step strip (one cell = one 16th for every track, so
 * different lengths line up in time) and the chosen track as a euclidean circle */
#if !HCUI_PORTRAIT_ONLY
/* the two help lines at the bottom, scaled to fit, never cut */
/* one help line at the bottom, as large as fits (8 px at most), never cut */
static void help(VecFb *fb, float W, float H, const char *l)
{
    float hs = 8.f, tw = vec_text_width(l, hs);
    if (tw > W - 10.f) hs *= (W - 10.f) / tw;
    vec_text(fb, 5.f, H - 16.f, hs, 0.f, l, MUTED, .8f, 0);
}

static void draw_seq(HcUi *u, VecFb *fb, const Chain *c, float W, float H)
{
    const int land = W >= H;
    const VecColor SC = SEQ_COLOR, BD = BLOCKS[HCUI_B_909].color;
    float y0 = 26.f, rh = land ? 20.f : 18.f, x0 = 30.f, x1 = land ? 196.f : W - 8.f;
    int maxlen = 8;
    for (int k = 0; k < SEQ_TRACKS; k++) { int n = seq_len(&c->seq.t[k]); if (n > maxlen) maxlen = n; }
    float cw = (x1 - x0) / (float)maxlen;
    for (int k = 0; k < SEQ_TRACKS; k++) {
        const SeqTrack *t = &c->seq.t[k];
        int n = seq_len(t), sel = k == u->trk, sounding = k < TRACKS_SOUNDING;
        int cur = (t->pos + n - 1) % n;                    /* the step that played last */
        float y = y0 + rh * (float)k, base = y + rh - 4.f;
        VecColor col = sounding ? BD : SC;
        if (sel) { vec_text(fb, 2.f, y + 5.f, 7.f, 0.f, ">", col, 1.f, 0); rect(fb, x0 - 3.f, y + 1.f, (float)n * cw + 4.f, rh - 2.f, col, .3f); }
        vec_text(fb, 10.f, y + 4.f, 9.f, 0.f, TRACK[k], sel ? TXT : sounding ? MUTED : DIM, sel ? 1.f : .85f, 0);
        for (int i = 0; i < n; i++) {
            float x = x0 + cw * ((float)i + .5f);
            int hit = t->hit_mask >> i & 1u, acc = t->acc_mask >> i & 1u;
            float I = (sounding ? 1.f : .6f) * (sel ? 1.f : .75f);
            if (hit) vec_line(fb, x, base, x, base - (acc ? rh - 6.f : rh * .55f), col, acc ? I * 1.15f : I);
            else vec_line(fb, x - .8f, base, x + .8f, base, DIM, .6f);
            if (i == cur && c->seq.pulses) vec_line(fb, x - cw * .45f, base + 2.5f, x + cw * .45f, base + 2.5f, TXT, 1.f);
        }
    }
    /* the chosen track: circle, steps, hits as a polygon, the current step */
    const SeqTrack *t = &c->seq.t[u->trk % SEQ_TRACKS];
    int n = seq_len(t), cur = (t->pos + n - 1) % n, sounding = u->trk < TRACKS_SOUNDING;
    VecColor col = sounding ? BD : SC;
    float cx = land ? 258.f : 58.f, cy = land ? 80.f : y0 + rh * 8.f + 48.f, r = land ? 44.f : 40.f;
    float px[SEQ_MAXLEN], py[SEQ_MAXLEN]; int hits[SEQ_MAXLEN], nh = 0;
    for (int i = 0; i < n; i++) {
        float a = 6.28318531f * (float)i / (float)n;     /* step 1 at the top, clockwise */
        px[i] = cx + hsin(a) * r; py[i] = cy - hcos(a) * r;
        int h = t->hit_mask >> i & 1u, ac = t->acc_mask >> i & 1u;
        if (h) { hits[nh++] = i;
            float ox = (px[i] - cx) / r, oy = (py[i] - cy) / r, l = ac ? 7.f : 4.f;
            vec_line(fb, px[i] - ox * 2.f, py[i] - oy * 2.f, px[i] + ox * l, py[i] + oy * l, col, ac ? 1.15f : 1.f);
        } else vec_line(fb, px[i] - 1.f, py[i], px[i] + 1.f, py[i], DIM, .8f);
    }
    for (int k = 0; k < nh && nh > 1; k++) {
        int a = hits[k], b = hits[(k + 1) % nh];
        vec_line(fb, px[a], py[a], px[b], py[b], col, .55f);
    }
    if (c->seq.pulses) {
        float ox = (px[cur] - cx) / r, oy = (py[cur] - cy) / r;
        vec_line(fb, cx + ox * (r * .25f), cy + oy * (r * .25f), cx + ox * (r - 5.f), cy + oy * (r - 5.f), TXT, .9f);
    }
    /* name and the four values, the chosen one boxed */
    char v[12];
    vec_text(fb, cx - vec_text_width(TRACK[u->trk % SEQ_TRACKS], 9.f) * .5f, cy - 4.f, 9.f, 0.f, TRACK[u->trk % SEQ_TRACKS], col, 1.f, 0);
    static const char *const LBL[4] = { "LEN", "HITS", "ROT", "ACC" };
    float gx = land ? 206.f : 116.f, gy = land ? 134.f : cy - 40.f, gw = land ? 54.f : 60.f, gh = 26.f;
    for (int p = 0; p < 4; p++) {
        int pi = SEQ_P0 + 4 * (u->trk % SEQ_TRACKS) + p, isa = p == 1, isb = p == u->sparam, s = isa || isb;
        float x = gx + gw * (float)(p % 2), y = gy + gh * (float)(p / 2);
        if (s) rect(fb, x, y, gw - 4.f, gh - 4.f, col, 1.f);
        if (s) text_r(fb, x + gw - 8.f, y + 2.f, 8.f, isa ? "A" : "B", col, 1.f);
        vec_text(fb, x + 4.f, y + 2.f, 8.f, 0.f, LBL[p], s ? TXT : MUTED, .9f, 0);
        hcui_param_text(c, pi, v);
        text_r(fb, x + gw - 8.f, y + 11.f, 10.f, v, s ? TXT : MUTED, 1.f);
    }
    /* clock sources */
    char ck[24]; char *e = ck;
    if (c->seq.clk_in) {               /* AUTO shows what it found and the tempo */
        e = put_str(e, "IN ");
        if (c->seq.in_mode == SEQ_IN_AUTO) {
            static const char *const K[3] = { "AUDIO", "TRIG", "KLOK" };
            e = put_str(e, K[c->seq.kind % 3]);
            if (c->seq.kind == SEQ_KIND_CLOCK && c->seq.res == -6) e = put_str(e, " 24");
        } else e = put_str(e, INMODE_TXT[c->seq.in_mode % SEQ_IN_MODES]);
        int bpm = seq_input_bpm(&c->seq);
        if (bpm > 0 && c->seq.since < c->seq.max_p) { e = put_str(e, " "); e = put_int(e, bpm); }
    }
    if (c->seq.clk_midi) { if (e != ck) e = put_str(e, " "); e = put_str(e, "MIDI"); }
    if (e == ck) put_str(e, "GEEN KLOK");
    if (land) text_r(fb, W - 6.f, 26.f, 6.f, ck, MUTED, .8f);
    else vec_text(fb, gx, gy + 2.f * gh + 4.f, 8.f, 0.f, ck, MUTED, .8f, 0);
    if (!sounding) vec_text(fb, land ? 206.f : gx, land ? 188.f : gy + 2.f * gh + 14.f, 5.f, 0.f, "KLANK VOLGT (909-KIT)", DIM, .9f, 0);
    help(fb, W, H, "A DRUK: SPOOR  B LANG: KLANK");
}

#endif

/* ---- staand beeld (de unit een kwart slag gedraaid, knoppen onder) ----
 * Onderaan een "dock" met twee kaarten, links A en rechts B, recht boven de knoppen:
 * wat de knop nu doet, de waarde groot en een balk. Daarboven de inhoud van het scherm. */
#define DOCK_H 74.f
static void card(VecFb *fb, float x, float y, float w, float h, const char *key, const char *label,
                 const char *val, int v127, int bip, VecColor col)
{
    rect(fb, x, y, w, h, col, .9f);
    vec_text(fb, x + 6.f, y + 6.f, 10.f, 0.f, key, col, 1.f, 0);
    float lh = 9.f, lw = vec_text_width(label, lh);
    if (lw > w - 26.f) { lh *= (w - 26.f) / lw; lw = w - 26.f; }
    text_r(fb, x + w - 6.f, y + 7.f, lh, label, TXT, .9f);
    float vh = 20.f, vw = vec_text_width(val, vh);
    if (vw > w - 12.f) { vh *= (w - 12.f) / vw; vw = w - 12.f; }
    vec_text(fb, x + (w - vw) * .5f, y + 24.f, vh, 0.f, val, TXT, 1.f, 0);
    if (v127 >= 0) {                                   /* value bar, bipolar from the centre */
        float bx = x + 8.f, bw = w - 16.f, by = y + h - 9.f, f = (float)v127 / 127.f;
        vec_line(fb, bx, by, bx + bw, by, DIM, .6f);
        if (bip) vec_line(fb, bx + bw * .5f, by, bx + bw * f, by, col, 1.f);
        else vec_line(fb, bx, by, bx + bw * f, by, col, 1.f);
    }
}
static void dock(HcUi *u, VecFb *fb, const Chain *c, float W, float H, VecColor col)
{
    float y = H - DOCK_H, w = (W - 14.f) * .5f, h = DOCK_H - 6.f;
    char va[16], vb[16];
    for (int k = 0; k < 2; k++) {
        float x = 5.f + (w + 4.f) * (float)k;
        if (u->screen == HCUI_KIT) {
            card(fb, x, y, w, h, k ? "B" : "A", "BLOK", BLOCKS[u->block].tag, -1, 0, BLOCKS[u->block].color);
            continue;
        }
        int pi = knob_param(u, k);
        char *v = k ? vb : va;
        hcui_param_text(c, pi, v);
        int x127 = hcui_param_get(c, pi);
        if (is_switch(pi)) x127 = x127 ? 127 : 0;
        card(fb, x, y, w, h, k ? "B" : "A", P[pi].label, v, x127, P[pi].kind == K_PM, col);
    }
    static const char *const HINT[3] = { "B LANG: KLANK", "B LANG: OPEN   A LANG: SEQ", "DRUK: VOLGENDE   A LANG: TERUG" };
    float hs = 7.f, tw = vec_text_width(HINT[u->screen % 3], hs);
    if (tw > W - 10.f) hs *= (W - 10.f) / tw;
    vec_text(fb, (W - vec_text_width(HINT[u->screen % 3], hs)) * .5f, y - 12.f, hs, 0.f, HINT[u->screen % 3], MUTED, .75f, 0);
}

/* sequencer, staand: 8 sporen bovenaan, onder het gekozen spoor als cirkel met zijn waarden */
static void draw_seq_p(HcUi *u, VecFb *fb, const Chain *c, float W, float H)
{
    const VecColor BD = BLOCKS[HCUI_B_909].color;
    float y0 = 26.f, rh = 17.f, x0 = 30.f, x1 = W - 8.f;
    int maxlen = 8;
    for (int k = 0; k < SEQ_TRACKS; k++) { int n = seq_len(&c->seq.t[k]); if (n > maxlen) maxlen = n; }
    float cw = (x1 - x0) / (float)maxlen;
    for (int k = 0; k < SEQ_TRACKS; k++) {
        const SeqTrack *t = &c->seq.t[k];
        int n = seq_len(t), sel = k == u->trk, cur = (t->pos + n - 1) % n;
        float y = y0 + rh * (float)k, base = y + rh - 4.f;
        if (sel) rect(fb, x0 - 3.f, y + 1.f, (float)n * cw + 4.f, rh - 2.f, BD, .35f);
        vec_text(fb, 4.f, y + 4.f, 9.f, 0.f, TRACK[k], sel ? TXT : MUTED, sel ? 1.f : .8f, 0);
        for (int i = 0; i < n; i++) {
            float x = x0 + cw * ((float)i + .5f);
            int hit = t->hit_mask >> i & 1u, acc = t->acc_mask >> i & 1u;
            float I = sel ? 1.f : .7f;
            if (hit) vec_line(fb, x, base, x, base - (acc ? rh - 6.f : rh * .55f), BD, acc ? I * 1.15f : I);
            else vec_line(fb, x - .8f, base, x + .8f, base, DIM, .6f);
            if (i == cur && c->seq.pulses) vec_line(fb, x - cw * .45f, base + 2.5f, x + cw * .45f, base + 2.5f, TXT, 1.f);
        }
    }
    /* the chosen track as a circle, its four values beside it */
    const SeqTrack *t = &c->seq.t[u->trk % SEQ_TRACKS];
    int n = seq_len(t), cur = (t->pos + n - 1) % n;
    float top = y0 + rh * 8.f + 4.f, bot = H - DOCK_H - 16.f;
    float r = (bot - top) * .5f - 4.f; if (r > 34.f) r = 34.f;
    float cx = 8.f + r, cy = (top + bot) * .5f;
    float px = 0.f, py = 0.f, fx = 0.f, fy = 0.f; int first = 1;
    for (int i = 0; i < n; i++) {
        float a = 6.28318531f * (float)i / (float)n;
        float x = cx + hsin(a) * r, y = cy - hcos(a) * r;
        int h = t->hit_mask >> i & 1u;
        if (h) {
            if (!first) vec_line(fb, px, py, x, y, BD, .55f); else { fx = x; fy = y; first = 0; }
            px = x; py = y;
            vec_line(fb, x - 1.5f, y, x + 1.5f, y, BD, 1.f);
        } else vec_line(fb, x - .8f, y, x + .8f, y, DIM, .8f);
        if (i == cur && c->seq.pulses) vec_line(fb, cx, cy, cx + (x - cx) * .8f, cy + (y - cy) * .8f, TXT, .9f);
    }
    if (!first) vec_line(fb, px, py, fx, fy, BD, .55f);
    vec_text(fb, cx - vec_text_width(TRACK[u->trk % SEQ_TRACKS], 9.f) * .5f, cy - 4.f, 9.f, 0.f, TRACK[u->trk % SEQ_TRACKS], BD, 1.f, 0);
    static const char *const LBL[4] = { "LEN", "HITS", "ROT", "ACC" };
    float gx = cx + r + 14.f, gw = (W - 6.f - gx) * .5f, gh = (bot - top) * .5f;
    char v[12];
    for (int p = 0; p < 4; p++) {
        int pi = SEQ_P0 + 4 * (u->trk % SEQ_TRACKS) + p, on = p == 1 || p == u->sparam;
        float x = gx + gw * (float)(p % 2), y = top + gh * (float)(p / 2);
        vec_text(fb, x, y + 2.f, 8.f, 0.f, LBL[p], on ? TXT : MUTED, .9f, 0);
        hcui_param_text(c, pi, v);
        vec_text(fb, x, y + 14.f, 11.f, 0.f, v, on ? TXT : MUTED, 1.f, 0);
    }
}

/* een blok, staand: de parameters van de pagina als rijen (naam, waarde, balk) */
static void draw_block_p(HcUi *u, VecFb *fb, const Chain *c, float W, float H)
{
    const Block *bk = &BLOCKS[u->block];
    const Page *pg = &bk->pages[u->page];
    float top = 28.f, bot = H - DOCK_H - 16.f, rh = (bot - top) / (float)(pg->count < 4 ? 4 : pg->count);
    if (rh > 34.f) rh = 34.f;
    char val[16];
    for (int r = 0; r < pg->count; r++) {
        int pi = pg->first + r, isa = pi == knob_param(u, 0), isb = pi == knob_param(u, 1), on = isa || isb;
        float y = top + rh * (float)r;
        if (on) rect(fb, 4.f, y + 1.f, W - 8.f, rh - 3.f, bk->color, .5f);
        if (on) vec_text(fb, 8.f, y + rh * .5f - 5.f, 9.f, 0.f, isa && isb ? "AB" : isa ? "A" : "B", bk->color, 1.f, 0);
        vec_text(fb, 28.f, y + rh * .5f - 6.f, 9.f, 0.f, P[pi].label, on ? TXT : MUTED, on ? 1.f : .8f, 0);
        hcui_param_text(c, pi, val);
        text_r(fb, W - 10.f, y + rh * .5f - 7.f, 12.f, val, on ? TXT : MUTED, 1.f);
        int v = hcui_param_get(c, pi); if (is_switch(pi)) v = v ? 127 : 0;
        float bx = 28.f, bw = W - 38.f - 60.f, by = y + rh - 6.f, f = (float)v / 127.f;
        vec_line(fb, bx, by, bx + bw, by, DIM, .5f);
        if (P[pi].kind == K_PM) vec_line(fb, bx + bw * .5f, by, bx + bw * f, by, bk->color, on ? 1.f : .6f);
        else vec_line(fb, bx, by, bx + bw * f, by, bk->color, on ? 1.f : .6f);
    }
}

int hcui_render(HcUi *u, VecFb *fb, const Chain *c, uint32_t now)
{
    float W = (float)fb->w, H = (float)fb->h;
    int anim = 0;
    vec_clear(fb);

    /* header: name, where we are, trigger lamp, state */
    vec_text(fb, 6.f, 5.f, 9.f, .15f, "NHC", BLOCKS[HCUI_B_909].color, 1.f, 0);
    if (u->screen == HCUI_SEQ) vec_text(fb, 40.f, 5.f, 9.f, 0.f, "SEQ", SEQ_COLOR, 1.f, 0);
    else if (u->screen == HCUI_KIT) vec_text(fb, 40.f, 5.f, 9.f, 0.f, "KLANK", TXT, .8f, 0);
    if (u->screen == HCUI_BLOCK) {
        const Block *bk = &BLOCKS[u->block];
        char t[24]; char *e = put_str(t, bk->name);
        if (bk->npages > 1) { e = put_str(e, " "); put_str(e, bk->pages[u->page].name); }
        vec_text(fb, 40.f, 5.f, 9.f, 0.f, t, bk->color, 1.f, 0);
    }
    if (c && c->trig_count != u->trig_seen) { u->trig_seen = c->trig_count; u->trig_flash_until = now + 120u; }
    float lx = W - 14.f, ly = 9.5f;
    int lit = now < u->trig_flash_until;
    VecColor lc = lit ? BLOCKS[HCUI_B_909].color : DIM;
    vec_line(fb, lx - 4.f, ly, lx, ly - 4.f, lc, 1.f); vec_line(fb, lx, ly - 4.f, lx + 4.f, ly, lc, 1.f);
    vec_line(fb, lx + 4.f, ly, lx, ly + 4.f, lc, 1.f); vec_line(fb, lx, ly + 4.f, lx - 4.f, ly, lc, 1.f);
    if (lit) { vec_line(fb, lx - 2.f, ly, lx + 2.f, ly, TXT, 1.f); anim = 1; }
    float rx = lx - 10.f;
    if (u->cpu_pm) {                                   /* CPU-meter: balk + percentage */
        char cpu[8]; char *e = put_int(cpu, (u->cpu_pm + 5) / 10); put_str(e, "%");
        int hot = u->cpu_pm >= 700;
        float bw = 22.f, bx = rx - bw;
        vec_line(fb, bx, 17.5f, bx + bw, 17.5f, DIM, .5f);
        vec_line(fb, bx, 17.5f, bx + bw * (float)(u->cpu_pm > 1000 ? 1000 : u->cpu_pm) / 1000.f, 17.5f, hot ? RED : BLOCKS[HCUI_B_MACKIE].color, 1.f);
        text_r(fb, bx + bw, 4.f, 7.f, cpu, hot ? RED : MUTED, .9f);
        rx = bx - 6.f;
    }
    if (u->bypass) text_r(fb, rx, 5.f, 9.f, "BYPASS", RED, 1.f);
    vec_line(fb, 4.f, 21.f, W - 4.f, 21.f, DIM, .6f);

    char val[16];
    const int port = W < H;
    if (port && c) {                                   /* staand: inhoud + dock */
        VecColor dc = u->screen == HCUI_SEQ ? BLOCKS[HCUI_B_909].color : BLOCKS[u->block].color;
        if (u->screen == HCUI_SEQ) draw_seq_p(u, fb, c, W, H);
        else if (u->screen == HCUI_BLOCK) draw_block_p(u, fb, c, W, H);
        else {                                         /* KLANK: de blokken onder elkaar */
            float by0 = 28.f, gap = 5.f, bh = (H - DOCK_H - 16.f - by0 - (float)(HCUI_BLOCKS - 1) * gap) / (float)HCUI_BLOCKS;
            for (int k = 0; k < HCUI_BLOCKS; k++) {
                const Block *bk = &BLOCKS[k];
                float y = by0 + (bh + gap) * (float)k; int f = k == u->block;
                rect(fb, 6.f, y, W - 12.f, bh, f ? bk->color : DIM, f ? 1.f : .55f);
                vec_text(fb, 12.f, y + bh * .5f - 6.f, 12.f, 0.f, bk->tag, bk->color, f ? 1.f : .7f, 0);
                icon(fb, k, W * .42f, y + 5.f, W * .26f, bh - 10.f, bk->color, f ? .9f : .45f);
                hcui_param_text(c, HOME_KEY[k], val);
                text_r(fb, W - 12.f, y + bh * .5f - 7.f, 12.f, val, TXT, f ? 1.f : .7f);
            }
        }
        dock(u, fb, c, W, H, dc);
    }
#if !HCUI_PORTRAIT_ONLY                           /* liggend (niet op de gedraaide pedal) */
    else if (u->screen == HCUI_SEQ) {
        if (c) draw_seq(u, fb, c, W, H);
    } else if (u->screen == HCUI_KIT) {
        /* the chain: the blocks side by side (stacked on a portrait panel) */
        int cols = W >= H ? HCUI_BLOCKS : 1, rows = (HCUI_BLOCKS + cols - 1) / cols;
        float gap = 6.f, bx0 = 8.f, by0 = 30.f;
        float bw = (W - 2.f * bx0 - gap * (float)(cols - 1)) / (float)cols;
        float bh = (H - by0 - 58.f - gap * (float)(rows - 1)) / (float)rows;
        if (bh > 160.f) bh = 160.f;
        for (int k = 0; k < HCUI_BLOCKS; k++) {
            const Block *bk = &BLOCKS[k];
            float x = bx0 + (bw + gap) * (float)(k % cols), y = by0 + (bh + gap) * (float)(k / cols);
            int f = k == u->block;
            rect(fb, x, y, bw, bh, f ? bk->color : DIM, f ? 1.f : .55f);
            if (f) rect(fb, x + 2.f, y + 2.f, bw - 4.f, bh - 4.f, bk->color, .35f);
            vec_text(fb, x + 5.f, y + 6.f, 10.f, 0.f, bk->tag, bk->color, f ? 1.f : .7f, 0);
            int pi = HOME_KEY[k];
            hcui_param_text(c, pi, val);
            if (cols == 1) {                               /* stacked: picture left, value right */
                icon(fb, k, x + 6.f, y + 20.f, bw * .55f, bh - 28.f, bk->color, f ? .9f : .5f);
                text_r(fb, x + bw - 6.f, y + bh * .5f - 14.f, 9.f, P[pi].label, MUTED, .85f);
                text_r(fb, x + bw - 6.f, y + bh * .5f, 13.f, val, TXT, 1.f);
            } else {
                icon(fb, k, x + 6.f, y + 20.f, bw - 12.f, bh * .34f, bk->color, f ? .9f : .5f);
                vec_text(fb, x + 5.f, y + bh - 30.f, 7.f, 0.f, P[pi].label, MUTED, .8f, 0);
                vec_text(fb, x + 5.f, y + bh - 18.f, 10.f, 0.f, val, TXT, 1.f, 0);
            }
            if (k < HCUI_BLOCKS - 1 && cols == HCUI_BLOCKS)
                vec_text(fb, x + bw + 1.f, y + bh * .5f - 3.f, 6.f, 0.f, ">", DIM, .8f, 0);
        }
        help(fb, W, H, "B LANG: OPEN  A LANG: SEQ");
    } else {
        const Block *bk = &BLOCKS[u->block];
        const Page *pg = &bk->pages[u->page];
        /* Grote vector-knoppen in een vast raster: staand (240x320) 2 kolommen en
         * maximaal 4 rijen, liggend (320x240) 4 kolommen en maximaal 2 rijen. De
         * encoder kiest nog steeds per rij. */
        int cols = W > H ? 4 : 2, rows = (pg->count + cols - 1) / cols;
        float top = 29.f, bottom = 20.f, cellw = (W - 20.f) / (float)cols;
        float cellh = (H - top - bottom) / (float)rows;
        float rad = cellh < 78.f ? 15.f : cellh < 100.f ? 19.f : 22.f;
        for (int r = 0; r < pg->count; r++) {
            int pi = pg->first + r, isa = pi == knob_param(u, 0), isb = pi == knob_param(u, 1), selected = isa || isb;
            int col = r % cols, row = r / cols;
            float cx = 10.f + cellw * ((float)col + .5f);
            float cy = top + cellh * ((float)row + .5f) - 2.f;
            float I = selected ? 1.f : .62f;
            if (selected) rect(fb, 7.f + cellw * (float)col, top + cellh * (float)row + 2.f,
                               cellw - 4.f, cellh - 4.f, bk->color, .35f);
            if (selected) vec_text(fb, 11.f + cellw * (float)col, top + cellh * (float)row + 5.f, 9.f, 0.f,
                                   isa && isb ? "AB" : isa ? "A" : "B", bk->color, 1.f, 0);
            hcui_param_text(c, pi, val);
            float lh = 9.f, nw = vec_text_width(P[pi].label, lh);
            if (nw > cellw - 26.f) { lh *= (cellw - 26.f) / nw; nw = cellw - 26.f; }
            vec_text(fb, cx - nw * .5f, cy - rad - 13.f, lh, 0.f, P[pi].label,
                     selected ? TXT : MUTED, I, 0);
            int mod = 0, modneg = 0;
            if (u->block == HCUI_B_SHERMAN && (pi == 9 || (pi == 14 && !c->sh.harm))) {   /* HARMONICS: F2 volgt F1 */
                int envpi = pi == 9 ? 10 : 15;
                int env = hcui_param_get(c, envpi) - 64;
                modneg = env < 0; mod = env < 0 ? -env : env;
            }
            int v = hcui_param_get(c, pi);
            if (is_switch(pi)) v = v ? 127 : 0;
            knob(fb, cx, cy + 2.f, rad, v, selected, bk->color, mod, modneg, P[pi].kind == K_PM);
            float vw = vec_text_width(val, 11.f);
            vec_text(fb, cx - vw * .5f, cy + rad + 11.f, 11.f, 0.f, val, selected ? TXT : MUTED, I, 0);
            if (mod)                           /* legenda van de blauwe ring, links in de cel */
                vec_text(fb, 10.f + cellw * (float)col + 4.f, cy + rad + 14.f, 5.f, 0.f, "ENV",
                         (VecColor){ 92, 178, 255 }, .8f, 0);
        }
        /* page dots */
        for (int k = 0; k < bk->npages; k++) {
            float dx = W - 12.f - 10.f * (float)(bk->npages - 1 - k), dy = H - 12.f;
            vec_line(fb, dx - 2.f, dy, dx + 2.f, dy, k == u->page ? bk->color : DIM, 1.f);
        }
        /* both knobs, also when the other one sits on another page */
        char ab[48]; char *e = put_str(ab, "A ");
        e = put_str(e, P[knob_param(u, 0)].label); e = put_str(e, "  B "); put_str(e, P[knob_param(u, 1)].label);
        help(fb, W - 30.f, H, ab);
    }
#endif

    if (c == 0) text_r(fb, W - 8.f, H - 30.f, 7.f, "KETEN START...", MUTED, .8f);
    if (u->msg && now < u->msg_until) {
        float mh = 14.f; if (vec_text_width(u->msg, mh) > W - 40.f) mh = 14.f * (W - 40.f) / vec_text_width(u->msg, 14.f);
        float mw = vec_text_width(u->msg, mh), mx = (W - mw) * .5f, my = H * .5f - 12.f;
        vec_clear_rect(fb, (int)(mx - 14.f), (int)(my - 12.f), (int)(mw + 28.f), (int)(mh + 24.f));
        rect(fb, mx - 10.f, my - 8.f, mw + 20.f, mh + 16.f, TXT, .9f);
        vec_text(fb, mx, my, mh, 0.f, u->msg, TXT, 1.f, 0);
        anim = 1;
    }
    if (u->pmode) {
        /* preset screen: 8 slots, the chosen one big; filled slots solid */
        static const VecColor PC = { 232, 230, 225 };
        float bx = 24.f, bw = W - 48.f, bh = 132.f, by = (H - bh) * .5f;
        vec_clear_rect(fb, (int)bx - 4, (int)by - 4, (int)bw + 8, (int)bh + 8);
        rect(fb, bx, by, bw, bh, PC, 1.f);
        vec_text(fb, bx + 10.f, by + 10.f, 9.f, 0.f, "PRESET", PC, 1.f, 0);
        char num[4]; num[0] = (char)('0' + u->preset_slot % 10u); num[1] = 0;
        text_r(fb, bx + bw - 10.f, by + 8.f, 22.f, num, PC, 1.f);
        int full = (u->preset_filled >> (u->preset_slot - 1u)) & 1u;
        vec_text(fb, bx + 10.f, by + 24.f, 6.f, 0.f, full ? "BEZET" : "LEEG", MUTED, .9f, 0);
        float sw = (bw - 20.f) / (float)CHAIN_PRESET_SLOTS;
        for (int k = 0; k < CHAIN_PRESET_SLOTS; k++) {
            float x0 = bx + 10.f + sw * (float)k + 2.f, x1 = x0 + sw - 4.f, y0 = by + 44.f;
            int sel = k + 1 == u->preset_slot, f = (u->preset_filled >> k) & 1;
            rect(fb, x0, y0, x1 - x0, 14.f, sel ? PC : DIM, sel ? 1.f : .7f);
            if (f) for (float yy = y0 + 3.f; yy <= y0 + 11.f; yy += 2.f) vec_line(fb, x0 + 3.f, yy, x1 - 3.f, yy, sel ? PC : MUTED, .8f);
        }
        vec_text(fb, bx + 10.f, by + 72.f, 7.f, 0.f, "A DRAAIEN: SLOT", MUTED, .9f, 0);
        vec_text(fb, bx + 10.f, by + 84.f, 7.f, 0.f, "A DRUK: LADEN", PC, 1.f, 0);
        vec_text(fb, bx + 10.f, by + 96.f, 7.f, 0.f, "B DRUK: BEWAREN", PC, 1.f, 0);
        vec_text(fb, bx + 10.f, by + 108.f, 7.f, 0.f, "A LANG: TERUG", MUTED, .9f, 0);
        vec_text(fb, bx + 10.f, by + 120.f, 5.f, 0.f, "WEG NA UITZETTEN", MUTED, .7f, 0);
    }
    if (u->power_pm) {
        /* power-off hold timer, like the original: fills from 0.2 s to 1.5 s of holding */
        float bw = W - 80.f, bx = 40.f, by = H * .5f - 34.f, bh = 68.f;
        vec_clear_rect(fb, (int)bx - 4, (int)by - 4, (int)bw + 8, (int)bh + 8);
        rect(fb, bx, by, bw, bh, WARN, 1.f);
        const char *t = u->power_pm >= 1000u ? "UIT" : "UITZETTEN";
        float th = 14.f, tw = vec_text_width(t, th);
        vec_text(fb, (W - tw) * .5f, by + 10.f, th, 0.f, t, WARN, 1.f, 0);
        enum { SEG = 20 };
        float sx = bx + 12.f, sw = (bw - 24.f) / SEG, sy = by + 40.f;
        int lit = (int)((u->power_pm * SEG + 999u) / 1000u);
        for (int k = 0; k < SEG; k++) {
            float x0 = sx + sw * (float)k + 1.5f, x1 = sx + sw * (float)(k + 1) - 1.5f;
            if (k < lit) { vec_line(fb, x0, sy, x1, sy, WARN, 1.f); vec_line(fb, x0, sy + 6.f, x1, sy + 6.f, WARN, 1.f); }
            else vec_line(fb, x0, sy + 3.f, x1, sy + 3.f, DIM, .6f);
        }
        if (u->power_pm < 1000u) {
            const char *h = "LOSLATEN = BLIJFT AAN";
            float hh = 7.f; vec_text(fb, (W - vec_text_width(h, hh)) * .5f, by + 54.f, hh, 0.f, h, MUTED, .8f, 0);
        }
    }
    u->dirty = 0;
    return anim;
}
