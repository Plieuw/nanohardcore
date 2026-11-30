/* seq.h - euclidean step sequencer, 8 tracks (one per future 909 voice).
 *
 * Every track has its own LENGTH (1..32 steps, so tracks run polymetric), HITS spread as
 * evenly as possible over that length (Bjorklund/Bresenham), a ROTATION and euclidean
 * ACCENTS: ACC accents spread as evenly as possible over the track's hits.
 *
 * The sequencer has no tempo of its own: every clock pulse plays the current step of every
 * track and moves each one on. Pulses come from the pedal input and/or MIDI clock (24 ppqn,
 * a step every 6 clocks = 16ths; MIDI Start resets to step 1). Both sources can be on at
 * the same time; what that means musically is up to the player.
 *
 * Input clock (SEQ_CC_IN_MODE). AUTO (default) recognises what is plugged in, per event,
 * from its waveform (chain.c, input classifier):
 *  - CLOCK: a square wave (edge to peak in < 0.4 ms) that stays high for a good part of
 *    its period (>= 25 %, or >= 20 ms): an analog clock out. Every rising edge counts;
 *    it never plays the BD.
 *  - TRIGGER: the same sharp edge but short (a few ms): an analog trigger out. A drum
 *    hit: plays the BD (INGANG>BD) and moves the sequencer, right on the edge.
 *  - AUDIO: anything that takes longer to reach its peak: a drum sound, e.g. the BD out
 *    of a drum computer. Found by the kick detector; plays the BD and moves the sequencer.
 * The kind is a vote over the last 4 events, so one odd event changes nothing.
 * Resolution from the tempo: the median of the last 3 intervals is read as the 16th that
 * lands between 80 and 160 BPM: ~10-31 ms = 24 ppqn (a step every 6), 83-188 ms = one
 * step per event, 188-375 ms = 8ths (2), 375-750 ms = quarters (4 steps: the 16ths in
 * between follow at a quarter of the last interval). When the next event comes early,
 * steps that did not play yet are skipped silently: the bar stays on the events.
 * The manual modes fix the kind and resolution: PULS (1 step per edge), PULS 24,
 * AUDIO X1, AUDIO X4.
 *
 * Freestanding C99 like the rest of dsp/: no libc, no allocation, no floats.
 */
#ifndef SEQ_H
#define SEQ_H
#include <stdint.h>

#define SEQ_TRACKS 8
#define SEQ_MAXLEN 32
#define SEQ_MIDI_DIV 6           /* MIDI clocks per step: 24 ppqn / 4 = 16ths */

/* CCs (chain_midi): track t = 0..7 */
#define SEQ_CC_LEN  32           /* 32..39  length 1..32 (0 counts as 1)            */
#define SEQ_CC_HITS 40           /* 40..47  hits 0..length                          */
#define SEQ_CC_ROT  48           /* 48..55  rotation 0..length-1 (to the right)     */
#define SEQ_CC_ACC  56           /* 56..63  accents 0..hits                         */
#define SEQ_CC_CLK_IN   76       /* >= 64: every input hit is a clock pulse         */
#define SEQ_CC_CLK_MIDI 77       /* >= 64: MIDI clock moves the sequencer           */
#define SEQ_CC_IN_BD    78       /* >= 64: every input hit still triggers the BD    */
#define SEQ_CC_IN_MODE  79       /* 0-25 AUTO, 26-51 PULS, 52-77 PULS 24, 78-103 AUDIO X1, 104+ AUDIO X4 */
enum { SEQ_IN_AUTO = 0, SEQ_IN_PULS = 1, SEQ_IN_PULS24 = 2, SEQ_IN_AUDIO1 = 3, SEQ_IN_AUDIO4 = 4, SEQ_IN_MODES = 5 };
enum { SEQ_KIND_AUDIO = 0, SEQ_KIND_TRIG = 1, SEQ_KIND_CLOCK = 2 };   /* what AUTO found */
#define SEQ_CC_RESET    83       /* any value: every track back to step 1 (not stored) */
#define SEQ_CC_MIDI_OUT 84       /* >= 64: every step goes out as a note on MIDI channel 10 */
/* drum computer on MIDI channel 10 (General MIDI drum map), out and in */
#define SEQ_MIDI_CH 9            /* 0-based: channel 10 */
static const uint8_t SEQ_GM_NOTE[8] = { 36, 38, 41, 45, 48, 39, 42, 46 };   /* BD SD LT MT HT CP CH OH */
#define SEQ_VEL_NORMAL 100
#define SEQ_VEL_ACCENT 127

typedef struct {
    uint8_t len, hits, rot, acc;     /* as set (CC values, clamped when used) */
    uint8_t pos;                     /* step that plays on the next pulse, 0..len-1 */
    uint32_t hit_mask, acc_mask;     /* bit i = step i (rotation applied) */
} SeqTrack;

typedef struct {
    SeqTrack t[SEQ_TRACKS];
    uint8_t clk_in, clk_midi, in_bd, in_mode, puls_cnt, midi_out;
    uint8_t kind;                    /* AUTO: SEQ_KIND_* (vote over the last events) */
    int8_t  res;                     /* resolution in use: steps per event, -6 = one per 6 */
    uint8_t sub_left;                /* input clock: 16ths still to come in this beat */
    uint32_t since, period, sub_timer, sub_len, min_p, max_p;   /* samples */
    uint32_t per[3];                 /* last intervals (median -> resolution) */
    uint32_t fs;
    uint8_t midi_run, midi_cnt;
    uint8_t last_hits, last_acc;     /* tracks that fired / were accented on the last pulse */
    uint32_t pulses;                 /* pulses since start (for the UI) */
} Seq;

void seq_init(Seq *s, uint32_t fs);
/* track masks from len/hits/rot/acc; call after changing them */
void seq_build_track(SeqTrack *t);
/* effective (clamped) length, hits, rotation, accents of a track (inline: the UI uses
 * them without linking the DSP) */
static inline int seq_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int seq_len(const SeqTrack *t)  { return seq_clampi(t->len, 1, SEQ_MAXLEN); }
static inline int seq_hits(const SeqTrack *t) { return seq_clampi(t->hits, 0, seq_len(t)); }
static inline int seq_rot(const SeqTrack *t)  { return seq_clampi(t->rot, 0, seq_len(t) - 1); }
static inline int seq_acc(const SeqTrack *t)  { return seq_clampi(t->acc, 0, seq_hits(t)); }
/* one clock pulse: plays the current step of every track and moves on.
 * Returns the tracks that hit (bit t); *acc gets the accented ones. */
uint8_t seq_pulse(Seq *s, uint8_t *acc);
/* input clock: call on every input event (edge or hit). res: steps per event (1, 2, 4),
 * -6 = one step per 6 events, 0 = from the tempo (AUTO). Returns 1 when a step played
 * now (then *hits / *acc are set). */
int seq_input_event(Seq *s, int res, uint8_t *hits, uint8_t *acc);
/* the resolution the tempo suggests (see above), from the median of the last intervals */
int seq_tempo_res(const Seq *s);
static inline uint32_t seq_median3(const uint32_t *p)
{
    uint32_t a = p[0], b = p[1], c = p[2];
    if (!a || !b || !c) return a ? a : b ? b : c;
    return a > b ? (b > c ? b : a > c ? c : a) : (a > c ? a : b > c ? c : b);
}

/* tempo of the input in BPM (0 = unknown), for the screen */
static inline int seq_input_bpm(const Seq *s)
{
    uint32_t p = seq_median3(s->per);
    if (!p || !s->fs) return 0;
    int r = s->res ? s->res : 1;
    /* 16th = p / r (r > 0) or p * 6; BPM = 60 / (4 * 16th) */
    uint32_t q = r < 0 ? p * (uint32_t)(-r) * 4u : p * 4u / (uint32_t)r;   /* p <= 2 s: fits 32 bit */
    return q ? (int)(s->fs * 60u / q) : 0;
}

/* input clock: call once per sample; returns 1 when a following 16th plays now */
static inline int seq_input_tick(Seq *s, uint8_t *hits, uint8_t *acc)
{
    if (s->since < 0xffffffffu) s->since++;
    if (!s->sub_left || !s->sub_timer || --s->sub_timer) return 0;
    s->sub_left--; s->sub_timer = s->sub_left ? s->sub_len : 0;
    *hits = seq_pulse(s, acc);
    return 1;
}
/* back to step 1 on every track (MIDI Start) */
void seq_reset(Seq *s);
/* MIDI realtime: 0xF8 clock, 0xFA start, 0xFB continue, 0xFC stop.
 * Returns 1 when that message produced a pulse (then *hits / *acc are set). */
int seq_realtime(Seq *s, uint8_t status, uint8_t *hits, uint8_t *acc);
#endif
