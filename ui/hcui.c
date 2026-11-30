/* hcui.c - HARDCORE user interface (see hcui.h). */
#include <stddef.h>
#include "hcui.h"

/* ---- parameters ---- */
enum { K_LIN, K_PM, K_BOOL, K_HARM, K_HI3, K_ACCSRC, K_MIDF };
enum { F_FLOAT, F_INT };

typedef struct {
    const char *label;
    uint8_t cc, kind, ftype;
    uint16_t off;                    /* offset of the field in Chain */
} Param;

#define FLT(lbl, cc, kind, member) { lbl, cc, kind, F_FLOAT, (uint16_t)offsetof(Chain, member) }
#define INT(lbl, cc, kind, member) { lbl, cc, kind, F_INT, (uint16_t)offsetof(Chain, member) }

/* order = index; the pages below refer to these indices. The trigger works and has no
 * block of its own any more: only its sensitivity is on the home screen (B). Hold-off,
 * minimum gate, thru and the input mode stay MIDI-only (CC 115, 82, 116, 3). The Sherman
 * pages follow the Filterbank 2 panel; the model-only controls (clock bleed, clock ratio,
 * ADSR speed) and the Mackie PAN/MUTE are MIDI-only (CC 90, 106, 5, 18, 19). */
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
    /* 28 MACKIE (channel strip order) */
    FLT("TRIM", 107, K_LIN, mk.k_trim),  INT("LOW CUT", 108, K_BOOL, mk.lowcut),
    FLT("HI", 111, K_PM, mk.k_hi),       FLT("MID", 110, K_PM, mk.k_mid),
    FLT("MID FREQ", 9, K_MIDF, mk.k_midf), FLT("LOW", 109, K_PM, mk.k_lo),
    FLT("GAIN", 112, K_LIN, mk.k_gain),
    /* 35 MACKIE OUT */
    FLT("MAIN", 113, K_LIN, mk.k_main),  FLT("OUT", 117, K_LIN, k_out),
    FLT("LINE", 118, K_LIN, k_line),     INT("AUTO LVL", 119, K_BOOL, autolvl),
};
#define NP ((int)(sizeof P / sizeof P[0]))
_Static_assert(sizeof P / sizeof P[0] <= 64, "def[] te klein");

typedef struct { const char *name; uint8_t first, count; } Page;
typedef struct { const char *name, *tag; VecColor color; uint8_t npages; Page pages[4]; } Block;

static const Block BLOCKS[HCUI_BLOCKS] = {
    { "909", "909", { 255, 106, 43 }, 2, { { "1", 1, 4 }, { "2", 5, 4 } } },
    { "SHERMAN", "SHRMN", { 242, 194, 48 }, 4,
      { { "F1", 9, 5 }, { "F2", 14, 6 }, { "ADSR", 20, 4 }, { "IN", 24, 4 } } },
    { "MACKIE", "MACKIE", { 57, 194, 176 }, 2, { { "STRIP", 28, 7 }, { "UIT", 35, 4 } } },
};
#define MACRO 0                      /* TRIG SENS: B on the home screen */
static const uint8_t HOME_KEY[HCUI_BLOCKS] = { 2, 9, 28 };   /* value shown per block */
#define TRIG_COLOR ((VecColor){ 232, 230, 225 })

int hcui_param_count(void) { return NP; }
const char *hcui_param_label(int i) { return i >= 0 && i < NP ? P[i].label : ""; }
int hcui_param_cc(int i) { return i >= 0 && i < NP ? P[i].cc : -1; }

static float fget(const Chain *c, int i) { return *(const float *)((const char *)c + P[i].off); }
static int iget(const Chain *c, int i) { return *(const int *)((const char *)c + P[i].off); }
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
    }
    return 0;
}

int hcui_param_step(const Chain *c, int i, int d, int step)
{
    int v = hcui_param_get(c, i);
    if (!d) return v;
    switch (P[i].kind) {
    case K_BOOL: case K_ACCSRC: return d > 0 ? 127 : 0;
    case K_HI3: { int s = (v < 43 ? 0 : v < 86 ? 1 : 2) + (d > 0 ? 1 : -1); s = s < 0 ? 0 : s > 2 ? 2 : s; return s == 0 ? 0 : s == 1 ? 64 : 127; }
    case K_HARM: { int k = iget(c, i) + (d > 0 ? 1 : -1); k = k < 0 ? 0 : k > 11 ? 11 : k; return harm_cc(k); }
    default: return clamp127(v + d * (step < 1 ? 1 : step));
    }
}

static int is_switch(int i)
{
    int k = P[i].kind;
    return k == K_BOOL || k == K_ACCSRC || k == K_HI3;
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

static int sel_param(const HcUi *u)
{
    if (u->screen == HCUI_HOME) return MACRO;
    const Page *pg = &BLOCKS[u->block].pages[u->page];
    return pg->first + (u->row < pg->count ? u->row : 0);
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

static void act_a_turn(HcUi *u, int d)
{
    if (u->screen == HCUI_HOME) { int b = ((int)u->block + d) % HCUI_BLOCKS; u->block = (uint8_t)(b < 0 ? b + HCUI_BLOCKS : b); }
    else { int n = BLOCKS[u->block].pages[u->page].count, r = (int)u->row + d; u->row = (uint8_t)(r < 0 ? 0 : r >= n ? n - 1 : r); }
}
static void act_a_press(HcUi *u)
{
    if (u->screen == HCUI_HOME) { u->screen = HCUI_BLOCK; u->page = 0; u->row = 0; }
    else { u->page = (uint8_t)((u->page + 1) % BLOCKS[u->block].npages); u->row = 0; }
}

/* B turns slowly = steps of 1 (fine, every CC value reachable); a quick turn speeds up
 * to 2 and then 4 per count. No mode to remember and nothing on the screen to check. */
int hcui_accel(HcUi *u, uint32_t now)
{
    if (now - u->b_last <= HCUI_ACCEL_GAP_MS) { if (u->b_run < 255) u->b_run++; }
    else u->b_run = 0;
    u->b_last = now;
    return u->b_run >= 8 ? 4 : u->b_run >= 3 ? 2 : 1;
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
    /* turns */
    if (da && !u->combo) { act_a_turn(u, da); u->dirty = 1; }
    if (db && c && !u->combo) {
        int i = sel_param(u);
        int v = hcui_param_step(c, i, db, hcui_accel(u, now));
        emit(out, P[i].cc, v); u->dirty = 1;
    }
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
    if (u->a_down) {
        if (!u->a_long && now - u->a_t0 >= HCUI_HOLD_MS) { u->a_long = 1; u->screen = HCUI_HOME; u->dirty = 1; }
        if (!a) { u->a_down = 0; if (!u->a_long) { act_a_press(u); u->dirty = 1; } }
    }
    if (u->b_down) {
        int i = sel_param(u);
        if (!u->b_long && now - u->b_t0 >= HCUI_HOLD_MS) {
            u->b_long = 1;
            if (c && u->have_def) emit(out, P[i].cc, P[i].kind == K_PM ? 64 : u->def[i]);
            u->dirty = 1;
        }
        if (!b) {
            u->b_down = 0;
            if (!u->b_long) {
                if (c && is_switch(i)) {
                    int v = hcui_param_get(c, i);
                    emit(out, P[i].cc, P[i].kind == K_HI3 ? (v < 43 ? 64 : v < 86 ? 127 : 0) : (v ? 0 : 127));
                }
                u->dirty = 1;
            }
        }
    }
}

uint32_t hcui_signature(const HcUi *u, const Chain *c, uint32_t now)
{
    uint32_t h = 2166136261u;
#define MIX(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    MIX(u->screen); MIX(u->block); MIX(u->page); MIX(u->row); MIX(u->bypass);
    MIX(c != 0); MIX(u->msg && now < u->msg_until); MIX((uintptr_t)u->msg); MIX(u->cpu_pm); MIX(u->power_pm / 25u);
    MIX(u->pmode); MIX(u->preset_slot); MIX(u->preset_filled);
    if (c) {
        MIX(c->trig_count != u->trig_seen || now < u->trig_flash_until);
        for (int i = 0; i < NP; i++) MIX(hcui_param_get(c, i));
        MIX(c->mode); MIX(c->sh.harm);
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
static void bar(VecFb *fb, float x, float y, float w, int v, int bipolar, VecColor c, float I)
{
    vec_line(fb, x, y, x + w, y, DIM, .5f);
    float p = x + w * (float)v / 127.f;
    if (bipolar) { float m = x + w * .5f; vec_line(fb, m, y - 2.f, m, y + 2.f, MUTED, .6f); vec_line(fb, m, y, p, y, c, I); }
    else vec_line(fb, x, y, p, y, c, I);
    vec_line(fb, p, y - 3.f, p, y + 3.f, TXT, I);
}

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
    } else {
        static const float SP[] = { .02f, .3f, .27f, .55f, .8f };
        vec_line(fb, x, y + h * .75f, x + w, y + h * .75f, c, I * .5f);
        for (int k = 0; k < 5; k++) { float sx = x + w * (SP[k] + .08f); vec_line(fb, sx, y + h * .75f, sx, y + h * (k % 2 ? .3f : .05f), c, I); }
    }
}

/* Serum-geïnspireerde vector-knop. De schaal blijft een 270-gradenboog;
 * alle punten zijn vaste vectorcoördinaten: geen libm of runtime-trig. */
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

int hcui_render(HcUi *u, VecFb *fb, const Chain *c, uint32_t now)
{
    float W = (float)fb->w, H = (float)fb->h;
    int anim = 0;
    vec_clear(fb);

    /* header: name, where we are, trigger lamp, state */
    vec_text(fb, 6.f, 5.f, 9.f, .15f, "NHC", BLOCKS[HCUI_B_909].color, 1.f, 0);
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
    if (u->screen == HCUI_HOME) {
        /* the chain: three blocks side by side (stacked on a portrait panel) */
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
            vec_text(fb, x + 5.f, y + 6.f, 8.f, 0.f, bk->tag, bk->color, f ? 1.f : .7f, 0);
            int pi = HOME_KEY[k];
            hcui_param_text(c, pi, val);
            if (cols == 1) {                               /* stacked: picture left, value right */
                icon(fb, k, x + 6.f, y + 20.f, bw * .55f, bh - 28.f, bk->color, f ? .9f : .5f);
                text_r(fb, x + bw - 6.f, y + bh * .5f - 12.f, 7.f, P[pi].label, MUTED, .8f);
                text_r(fb, x + bw - 6.f, y + bh * .5f, 10.f, val, TXT, 1.f);
            } else {
                icon(fb, k, x + 6.f, y + 20.f, bw - 12.f, bh * .34f, bk->color, f ? .9f : .5f);
                vec_text(fb, x + 5.f, y + bh - 30.f, 7.f, 0.f, P[pi].label, MUTED, .8f, 0);
                vec_text(fb, x + 5.f, y + bh - 18.f, 10.f, 0.f, val, TXT, 1.f, 0);
            }
            if (k < HCUI_BLOCKS - 1 && cols == HCUI_BLOCKS)
                vec_text(fb, x + bw + 1.f, y + bh * .5f - 3.f, 6.f, 0.f, ">", DIM, .8f, 0);
        }
        /* B = trigger sensitivity */
        float my = H - 46.f, lw = vec_text_width(P[MACRO].label, 8.f);
        rect(fb, 8.f, my, W - 16.f, 22.f, DIM, .5f);
        vec_text(fb, 14.f, my + 7.f, 8.f, 0.f, "B", TRIG_COLOR, 1.f, 0);
        vec_text(fb, 26.f, my + 7.f, 8.f, 0.f, P[MACRO].label, TXT, 1.f, 0);
        hcui_param_text(c, MACRO, val);
        text_r(fb, W - 14.f, my + 7.f, 8.f, val, TXT, 1.f);
        bar(fb, 34.f + lw, my + 11.f, W - 84.f - lw, hcui_param_get(c, MACRO), 0, TRIG_COLOR, 1.f);
        vec_text(fb, 8.f, H - 15.f, 6.f, 0.f, "A: BLOK  A DRUK: OPEN  A+B: BYPASS", MUTED, .7f, 0);
    } else {
        const Block *bk = &BLOCKS[u->block];
        const Page *pg = &bk->pages[u->page];
        /* Grote vector-knoppen in een vast raster: staand (240x320) 2 kolommen en
         * maximaal 4 rijen, liggend (320x240) 4 kolommen en maximaal 2 rijen. De
         * encoder kiest nog steeds per rij. */
        int cols = W > H ? 4 : 2, rows = (pg->count + cols - 1) / cols;
        float top = 29.f, bottom = 25.f, cellw = (W - 20.f) / (float)cols;
        float cellh = (H - top - bottom) / (float)rows;
        float rad = cellh < 78.f ? 15.f : cellh < 100.f ? 19.f : 22.f;
        for (int r = 0; r < pg->count; r++) {
            int pi = pg->first + r, selected = r == u->row;
            int col = r % cols, row = r / cols;
            float cx = 10.f + cellw * ((float)col + .5f);
            float cy = top + cellh * ((float)row + .5f) - 2.f;
            float I = selected ? 1.f : .62f;
            if (selected) rect(fb, 7.f + cellw * (float)col, top + cellh * (float)row + 2.f,
                               cellw - 4.f, cellh - 4.f, bk->color, .35f);
            hcui_param_text(c, pi, val);
            float nw = vec_text_width(P[pi].label, 7.f);
            vec_text(fb, cx - nw * .5f, cy - rad - 12.f, 7.f, 0.f, P[pi].label,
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
            float vw = vec_text_width(val, 8.f);
            vec_text(fb, cx - vw * .5f, cy + rad + 13.f, 8.f, 0.f, val, selected ? TXT : MUTED, I, 0);
            if (mod)                           /* legenda van de blauwe ring, links in de cel */
                vec_text(fb, 10.f + cellw * (float)col + 4.f, cy + rad + 14.f, 5.f, 0.f, "ENV",
                         (VecColor){ 92, 178, 255 }, .8f, 0);
        }
        /* page dots */
        for (int k = 0; k < bk->npages; k++) {
            float dx = W - 12.f - 10.f * (float)(bk->npages - 1 - k), dy = H - 12.f;
            vec_line(fb, dx - 2.f, dy, dx + 2.f, dy, k == u->page ? bk->color : DIM, 1.f);
        }
        char cc[16]; char *e = put_str(cc, "CC "); put_int(e, P[sel_param(u)].cc);
        vec_text(fb, 8.f, H - 15.f, 6.f, 0.f, cc, MUTED, .7f, 0);
        vec_text(fb, 52.f, H - 15.f, 6.f, 0.f, "A: KIES  A DRUK: PAGINA  A LANG: HOME", MUTED, .7f, 0);
    }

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
