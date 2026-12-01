/* seq.c - euclidean step sequencer (see seq.h) */
#include "seq.h"
#include "mathx.h"


/* euclidean pattern: k hits over n steps, first hit on step 0.
 * Bresenham form of Bjorklund: step j hits when (j*k) mod n < k. E(3,8) = x..x..x. */
static int euclid(int j, int k, int n) { return n > 0 && (j * k) % n < k; }

void seq_build_track(SeqTrack *t)
{
    int n = seq_len(t), k = seq_hits(t), r = seq_rot(t), a = seq_acc(t), h = 0;
    uint32_t hm = 0, am = 0;
    for (int j = 0; j < n; j++) {
        if (!euclid(j, k, n)) continue;
        int i = (j + r) % n;                       /* rotation: the pattern moves right */
        hm |= 1u << i;
        if (euclid(h, a, k)) am |= 1u << i;        /* accents spread over the hits */
        h++;
    }
    t->hit_mask = hm; t->acc_mask = am;
    if (t->pos >= n) t->pos = 0;
}

/* standard patterns (16 steps, 909 house/techno): length, hits, rotation, accents */
static const uint8_t DEF[SEQ_TRACKS][4] = {
    { 16, 4, 0, 0 },     /* BD  x...x...x...x... four on the floor      */
    { 16, 2, 4, 0 },     /* SD  ....x.......x... backbeat               */
    { 16, 0, 2, 0 },     /* LT  off by default (3 hits: ..x.....x....x.. tresillo) */
    { 16, 0, 6, 0 },     /* MT  off by default (2 hits: ......x.......x.)  */
    { 16, 0, 14, 0 },    /* HT  off by default (1 hit:  ..............x. pickup) */
    { 16, 2, 4, 1 },     /* CP  ....X.......x... with the snare          */
    { 16, 8, 0, 4 },     /* CH  X.x.X.x.X.x.X.x. 8ths, accent on the beat */
    { 16, 4, 2, 0 },     /* OH  ..x...x...x...x. offbeat                 */
};

MX_COLD void seq_init(Seq *s, uint32_t fs)
{
    uint8_t *p = (uint8_t *)s;
    for (unsigned i = 0; i < sizeof *s; i++) p[i] = 0;
    for (int k = 0; k < SEQ_TRACKS; k++) {
        SeqTrack *t = &s->t[k];
        t->len = DEF[k][0]; t->hits = DEF[k][1]; t->rot = DEF[k][2]; t->acc = DEF[k][3];
        seq_build_track(t);
    }
    s->clk_in = 1; s->clk_midi = 1; s->in_bd = 1; s->in_mode = SEQ_IN_AUTO; s->midi_run = 1; s->midi_out = 1;
    s->fs = fs; s->min_p = fs / 125u; s->max_p = fs * 2u;   /* 8 ms .. 2 s between events */
}

static void advance(Seq *s)                          /* a step that does not play */
{
    for (int k = 0; k < SEQ_TRACKS; k++) {
        SeqTrack *t = &s->t[k]; int n = seq_len(t);
        t->pos = (uint8_t)(t->pos + 1 >= n ? 0 : t->pos + 1);
    }
}

int seq_tempo_res(const Seq *s)
{
    uint32_t p = seq_median3(s->per), ms = s->fs ? p * 1000u / s->fs : 0;   /* p <= 2 s: fits 32 bit */
    if (!ms) return 1;
    if (ms >= 10 && ms < 32) return -6;          /* 24 ppqn: 16th = 6 pulses */
    if (ms < 188) return 1;                      /* 16ths (and anything faster) */
    if (ms < 375) return 2;                      /* 8ths */
    return 4;                                    /* quarters */
}

int seq_input_event(Seq *s, int res, uint8_t *hits, uint8_t *acc)
{
    while (s->sub_left) { advance(s); s->sub_left--; }   /* early event: keep the bar */
    uint32_t p = s->since; s->since = 0;
    s->period = p >= s->min_p && p <= s->max_p ? p : 0;
    if (s->period) { s->per[2] = s->per[1]; s->per[1] = s->per[0]; s->per[0] = s->period; }
    int r = res ? res : seq_tempo_res(s);
    s->res = (int8_t)r;
    if (r < 0) {                                 /* divide: one step per -r events */
        int fire = s->puls_cnt == 0;
        s->puls_cnt = (uint8_t)((s->puls_cnt + 1) % (uint8_t)(-r));
        if (!fire) return 0;
        *hits = seq_pulse(s, acc);
        return 1;
    }
    s->puls_cnt = 0;
    *hits = seq_pulse(s, acc);
    if (r > 1) {
        s->sub_left = (uint8_t)(r - 1);
        s->sub_len = s->period / (uint32_t)r;
        s->sub_timer = s->sub_len;               /* 0 = tempo unknown: skipped at the next event */
    }
    return 1;
}

uint8_t seq_pulse(Seq *s, uint8_t *acc)
{
    uint8_t hits = 0, ac = 0;
    for (int k = 0; k < SEQ_TRACKS; k++) {
        SeqTrack *t = &s->t[k];
        int n = seq_len(t);
        if (t->pos >= n) t->pos = 0;
        if (t->hit_mask >> t->pos & 1u) { hits |= (uint8_t)(1u << k); if (t->acc_mask >> t->pos & 1u) ac |= (uint8_t)(1u << k); }
        t->pos = (uint8_t)(t->pos + 1 >= n ? 0 : t->pos + 1);
    }
    s->last_hits = hits; s->last_acc = ac; s->pulses++;
    if (acc) *acc = ac;
    return hits;
}

void seq_reset(Seq *s)
{
    for (int k = 0; k < SEQ_TRACKS; k++) s->t[k].pos = 0;
    s->midi_cnt = 0; s->puls_cnt = 0;
}

int seq_realtime(Seq *s, uint8_t status, uint8_t *hits, uint8_t *acc)
{
    switch (status) {
    case 0xFA: seq_reset(s); s->midi_run = 1; return 0;          /* start: from step 1 */
    case 0xFB: s->midi_run = 1; return 0;                         /* continue */
    case 0xFC: s->midi_run = 0; return 0;                         /* stop */
    case 0xF8:
        if (!s->clk_midi || !s->midi_run) return 0;
        {
            int fire = s->midi_cnt == 0;
            s->midi_cnt = (uint8_t)((s->midi_cnt + 1) % SEQ_MIDI_DIV);
            if (!fire) return 0;
        }
        *hits = seq_pulse(s, acc);
        return 1;
    default: return 0;
    }
}
