/* chain.c - audio/MIDI triggered TR-909 BD -> Sherman filterbank -> Mackie 1202 gain stage.
 *
 * Trigger: the pedal input (guitar jack) is watched by a transient detector that fires
 * on a clock/trigger pulse or on a drum hit. Peak level in a 1.5 ms window after the
 * onset sets the 909 ACCENT (pulse voltage). Retrigger hold-off prevents double hits
 * from ringing drum samples. MIDI note-on also triggers (velocity = accent).
 * The dry input can optionally be mixed into the Sherman ("thru").
 *
 * MIDI CC map (channel ignored unless noted; CC 120-127 are channel-mode messages):
 *   909 BD : 20 TUNE 21 DECAY 22 ATTACK 23 LEVEL 14 ACCENT 15 accent source (0-63 hit, 64+ fixed)
 *            16 pitch trim +-12 st (64 stock) 17 sweep depth (64 stock)
 *   Kit    : ch10 notes 35/36 BD, 37 RS, 38/40 SD, 39 CP, 41/43 LT, 45/47 MT, 48/50 HT,
 *            42/44 CH (closes OH), 46 OH, 49 crash, 51 ride, 56 cowbell
 *            on MIDI channel 10 only: SD 32 TUNE 33 TONE 34 SNAPPY 35 LEVEL
 *            RS 44 TUNE 45 TONE 46 DECAY 47 LEVEL   CP 48 TONE 49 DECAY 50 DENSITY 51 LEVEL
 *            TOM tune/decay/level LT 52-54 MT 55-57 HT 58 59 43   HH 60 TUNE 61 DECAY 62 TONE 63 LEVEL
 *            any channel: CYM 64 TUNE 65 DECAY 66 TONE 67 LEVEL   CB 68 TUNE 69 DECAY 70 TONE
 *            XG: 71 harmonic content 72 release 73 attack 74 brightness 75 decay;
 *            drum NRPN 99 (MSB) 98 (note) 6 (value): 0x14 cutoff 0x15 reso 0x17 decay
 *            0x18 pitch 0x1A level
 *   Sherman: 24 INPUT 25 FREQ1 26 RESO1 27 L-B-H 1 28 CORR 1
 *            29 FREQ2 30 RESO2 31 L-B-H 2 85 CORR 2 86 HARMONICS (0 free, 1..11)
 *            87 PAR<>SER 88 ADSR->f1 89 ADSR->f2 (bipolar, 64 = 0) 90 clock bleed
 *            102 A 103 D 104 S 105 R 5 ADSR speed (0 = 4x) 106 clock ratio 50/100
 *            80 HI cut/flat/boost 81 LIMIT 82 minimum gate
 *   Mackie : 107 TRIM 108 LOW CUT 109 LOW 110 MID 9 MID FREQ (93 = 2.5 kHz) 111 HI 112 GAIN
 *            18 PAN 19 MUTE (MIDI only) 113 MAIN MIX
 *   Input  : 3 mode (0-63 TRIGGER: input fires the 909, 64+ AUDIO: 909 bypassed, input
 *            goes through Sherman + Mackie)
 *   Routing: 91 kit (SD..CB) through the Sherman (>= 64; default: straight to the Mackie)
 *            92 Mackie 2x oversampling (>= 64, default on; off = light, ~20 % less CPU)
 *   Chain  : 114 trigger sensitivity 115 hold-off 116 thru 117 out level
 *            118 Sherman -> Mackie line level 119 auto level
 *   Seq    : 32-39 LENGTH, 40-47 HITS, 48-55 ROTATION, 56-63 ACCENTS (track 1..8; not
 *            on channel 10, that is the kit), 76 input = clock, 77 MIDI clock,
 *            78 input triggers the BD, 79 input mode, 83 reset (seq.h);
 *            84 steps out as notes on MIDI channel 10 (GM drum map);
 *            MIDI realtime F8 clock / FA start / FB continue / FC stop;
 *            channel 10 notes in play the kit (tracks 1-8 = BD SD LT MT HT CP CH OH)
 */
#include "chain.h"
#define CHAIN_IN_MAX 4.f   /* CAL: input clamp, 12 dB above full scale (1.0) */
#include "mathx.h"

#define VOLT_PER_FS 1.0f      /* digital in: 1.0 FS = 1 V (pedal input stage)        */
/* Sherman main out -> Mackie line in: line-level interface. The default (k_line 0.5)
 * puts a full accent kick at ~0.45 V peak (-10 dBV nominal), so the Mackie is clean at
 * TRIM 0 dB and starts to clip around +30 dB TRIM, like a real channel. */
#define LINE_MAX 0.16f
#define OUT_SCALE 1.1f        /* nominal kick (0.45 V at the main out, TRIM 0 dB) -> -6 dBFS */
#define CLIP_ONSET_DB 14.f    /* TRIM where the first stage (U40A, ~11.5 dB hot at GAIN detent) clips at nominal level */
#define WIN_MS 1.5f
#define AUDIO_IN_GAIN 2.0f
#define KIT_DIRECT 3.2f        /* CAL: kit straight to the Mackie at the level it has through the Sherman (defaults) */      /* AUDIO mode: guitar/line level -> ~kick level into Sherman */

MX_COLD void chain_init(Chain *c, float fs)
{
    char *p = (char *)c;
    for (unsigned i = 0; i < sizeof(*c); i++) p[i] = 0;
    c->fs = fs;
    bd909_init(&c->bd, fs);
    sd909_init(&c->sd, &c->metal, fs);
    c->nrpn_msb = c->nrpn_lsb = -1;
    metal_init(&c->metal, fs);
    hh909_init(&c->hh, &c->metal, fs);
    cym909_init(&c->cym, &c->metal, fs);
    cb909_init(&c->cb, &c->metal, fs);
    tom909_init(&c->tom, &c->metal, fs);
    clap909_init(&c->clap, &c->metal, fs);
    rs909_init(&c->rs, fs);
    sherman_init(&c->sh, fs);
    mackie_init(&c->mk, fs);
    c->sh.k_in = 0.333f;
    sherman_update(&c->sh);
    c->k_sens = 0.5f; c->k_hold = 0.3f; c->k_thru = 0.f; c->k_out = 0.8f; c->k_line = 0.5f;
    c->autolvl = 1; c->autolvl_g = 1.f; c->dirty = 1;
    c->k_gmin = 0.02f;
    c->k_acc_amt = 1.f; c->acc_fixed = 0; c->k_pan = 0.f; c->mute = 0; c->mute_g = 1.f;
    c->mode = 0; c->grace_left = (int)(CHAIN_GRACE_S * fs); c->wet_g = 0.f; c->fmax_cap = 12000.f;
    c->pan_l = c->pan_r = 1.f; c->thr_p = mx_exp2((-20.f - 40.f * c->k_sens) * 0.33219281f);
    c->a_hp = mx_rc_coef(1.f / (2.f * MX_PI * 30.f), 1.f / fs);
    c->a_fast = mx_rc_coef(0.001f, 1.f / fs);
    c->a_slow = mx_rc_coef(0.030f, 1.f / fs);
    for (int i = 0; i < CHAIN_CC_N; i++) c->cc[i] = 0xff;   /* nothing set over MIDI yet */
    seq_init(&c->seq, (uint32_t)fs);
    c->ic_high = c->ic_on = c->ic_sq = c->ic_votes = c->ic_nvotes = 0; c->ic_n = c->ic_tpk = 0; c->ic_peak = 0.f; c->ic_sq_age = 0xffffffu;
}

static float cc01(uint8_t v) { return (float)v * (1.f / 127.f); }
static float ccpm(uint8_t v) { return ((float)v - 64.f) * (1.f / 63.f); }

/* a BD hit from MIDI, the input or the sequencer: 909 + Sherman gate */
static void bd_hit(Chain *c, float acc)
{
    bd909_trigger(&c->bd, acc);
    sherman_gate(&c->sh, 1);
    c->gate = 1; c->gate_hold = (int)(c->k_gmin * c->fs);
    c->bd_count++;
}

/* any 909 voice by GM drum note (channel 10 map; unknown notes play the BD) */
static void kit_hit(Chain *c, uint8_t n, float acc)
{
    switch (n) {
    case 35: case 36: bd_hit(c, acc); return;
    case 38: case 40: sd909_trigger(&c->sd, acc); break;
    case 41: case 43: tom909_trigger(&c->tom, 0, acc); break;
    case 45: case 47: tom909_trigger(&c->tom, 1, acc); break;
    case 48: case 50: tom909_trigger(&c->tom, 2, acc); break;
    case 42: case 44: hh909_trigger_closed(&c->hh, acc); break;   /* closes the open hat */
    case 46: hh909_trigger_open(&c->hh, acc); break;
    case 49: cym909_trigger_crash(&c->cym, acc); break;
    case 51: cym909_trigger_ride(&c->cym, acc); break;
    case 56: cb909_trigger(&c->cb, acc); break;
    case 39: clap909_trigger(&c->clap, acc); break;
    case 37: rs909_trigger(&c->rs, acc); break;
    default: bd_hit(c, acc); return;
    }
    sherman_gate(&c->sh, 1);
    c->gate = 1; c->gate_hold = (int)(c->k_gmin * c->fs);
}

/* sequencer hits: every track goes out on MIDI channel 10 (when on) and plays its 909 voice;
 * track 1 = the BD
 * (tracks 2-8 play SD LT MT HT CP CH OH). bd_played: the input already played the BD
 * at this moment, so it does not sound twice (the note still goes out). */
static void seq_play(Chain *c, uint8_t hits, uint8_t acc, int bd_played)
{
    if (hits && c->seq.midi_out) {
        uint32_t h = c->mo_head;
        c->mo_hits[h % 16u] = hits; c->mo_acc[h % 16u] = acc;
        __asm__ volatile("" ::: "memory");
        c->mo_head = h + 1u;
    }
    if (c->mode == 1) return;                      /* AUDIO: the 909 is bypassed */
    for (int i = 0; i < SEQ_TRACKS; i++) {
        if (!(hits >> i & 1u) || (i == 0 && bd_played)) continue;
        float a = (acc >> i & 1u) ? SEQ_ACC_BASE + (1.f - SEQ_ACC_BASE) * c->k_acc_amt : SEQ_ACC_BASE;
        kit_hit(c, SEQ_GM_NOTE[i], a);
    }
}

MX_COLD void chain_midi(Chain *c, uint8_t st, uint8_t d1, uint8_t d2)
{
    uint8_t type = st & 0xF0;
    if (st >= 0xF8) {                              /* MIDI realtime: clock / start / stop */
        uint8_t h = 0, a = 0;
        if (seq_realtime(&c->seq, st, &h, &a)) seq_play(c, h, a, 0);
        return;
    }
    if (type == 0x90 && d2 > 0) {                  /* note-on */
        float acc = (c->acc_fixed ? 1.f : cc01(d2)) * c->k_acc_amt;
        uint8_t ch = st & 0x0F;
        if (ch == SEQ_MIDI_CH) kit_hit(c, d1, acc);       /* channel 10: GM drum map */
        else bd_hit(c, acc);
        c->notes++; c->trig_count++;
        return;
    }
    if (type == 0x80 || (type == 0x90 && d2 == 0)) { if (c->notes > 0) c->notes--; return; }
    if (type != 0xB0) return;
    if (d1 >= 120) return;                         /* channel-mode messages: not parameters */
    /* CC 32-63: on MIDI channel 10 the 909 kit voices, on every other channel the
     * sequencer tracks (kit voice CCs are not part of the preset snapshot yet) */
    int kit10 = (st & 0x0F) == SEQ_MIDI_CH && d1 >= SEQ_CC_LEN && d1 < SEQ_CC_ACC + SEQ_TRACKS;
    if (!kit10 && d1 >= SEQ_CC_LEN && d1 < SEQ_CC_ACC + SEQ_TRACKS) {   /* sequencer track parameters */
        SeqTrack *t = &c->seq.t[(d1 - SEQ_CC_LEN) % SEQ_TRACKS];
        int f = (d1 - SEQ_CC_LEN) / SEQ_TRACKS;
        if (f == 0) t->len = d2 ? d2 : 1; else if (f == 1) t->hits = d2; else if (f == 2) t->rot = d2; else t->acc = d2;
        seq_build_track(t);
        c->cc[d1] = d2;
        return;
    }
    if (d1 == SEQ_CC_RESET) { seq_reset(&c->seq); c->seq.sub_left = 0; return; }
    if (d1 == SEQ_CC_MIDI_OUT) { c->seq.midi_out = d2 >= 64; c->cc[d1] = d2; return; }
    if (d1 >= SEQ_CC_CLK_IN && d1 <= SEQ_CC_IN_MODE) {
        uint8_t on = d2 >= 64;
        if (d1 == SEQ_CC_CLK_IN) { c->seq.clk_in = on; if (!on) c->seq.sub_left = 0; }
        else if (d1 == SEQ_CC_CLK_MIDI) c->seq.clk_midi = on;
        else if (d1 == SEQ_CC_IN_BD) c->seq.in_bd = on;
        else {
            c->seq.in_mode = (uint8_t)(d2 < 26 ? SEQ_IN_AUTO : d2 < 52 ? SEQ_IN_PULS : d2 < 78 ? SEQ_IN_PULS24 : d2 < 104 ? SEQ_IN_AUDIO1 : SEQ_IN_AUDIO4);
            c->seq.sub_left = 0; c->seq.puls_cnt = 0;
        }
        c->cc[d1] = d2;
        return;
    }
    float v = cc01(d2);
    BD909 *b = &c->bd; Sherman *s = &c->sh; Mackie *m = &c->mk;
    switch (d1) {
    case 20: b->k_tune = v; break;     case 21: b->k_decay = v; break;
    case 22: b->k_attack = v; break;   case 23: b->k_level = v; break;
    /* kit voices; 32-63 only on MIDI channel 10 (kit10), 64-70 on any channel */
    case 32: c->sd.k_tune = v;   sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level); break;
    case 33: c->sd.k_tone = v;   sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level); break;
    case 34: c->sd.k_snappy = v; sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level); break;
    case 35: c->sd.k_level = v;  sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level); break;
    case 60: c->hh.tune = v;  hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level); break;
    case 61: c->hh.decay = v; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level); break;
    case 62: c->hh.tone = v;  hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level); break;
    case 63: c->hh.level = v; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level); break;
    case 64: c->cym.tune = v;  cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level); break;
    case 65: c->cym.decay = v; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level); break;
    case 66: c->cym.tone = v;  cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level); break;
    case 67: c->cym.level = v; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level); break;
    case 68: c->cb.tune = v;  cb909_set(&c->cb, c->cb.tune, c->cb.decay, c->cb.tone, c->cb.level); break;
    case 69: c->cb.decay = v; cb909_set(&c->cb, c->cb.tune, c->cb.decay, c->cb.tone, c->cb.level); break;
    case 70: c->cb.tone = v;  cb909_set(&c->cb, c->cb.tune, c->cb.decay, c->cb.tone, c->cb.level); break;
    case 52: tom909_set(&c->tom, 0, v, c->tom.decay[0], c->tom.level[0]); break;
    case 53: tom909_set(&c->tom, 0, c->tom.tune[0], v, c->tom.level[0]); break;
    case 54: tom909_set(&c->tom, 0, c->tom.tune[0], c->tom.decay[0], v); break;
    case 55: tom909_set(&c->tom, 1, v, c->tom.decay[1], c->tom.level[1]); break;
    case 56: tom909_set(&c->tom, 1, c->tom.tune[1], v, c->tom.level[1]); break;
    case 57: tom909_set(&c->tom, 1, c->tom.tune[1], c->tom.decay[1], v); break;
    case 58: tom909_set(&c->tom, 2, v, c->tom.decay[2], c->tom.level[2]); break;
    case 59: tom909_set(&c->tom, 2, c->tom.tune[2], v, c->tom.level[2]); break;
    case 43: tom909_set(&c->tom, 2, c->tom.tune[2], c->tom.decay[2], v); break;  /* hi tom level (ch10) */
    case 48: c->clap.tone = v;    clap909_set(&c->clap, c->clap.tone, c->clap.decay, c->clap.density, c->clap.level); break;
    case 49: c->clap.decay = v;   clap909_set(&c->clap, c->clap.tone, c->clap.decay, c->clap.density, c->clap.level); break;
    case 50: c->clap.density = v; clap909_set(&c->clap, c->clap.tone, c->clap.decay, c->clap.density, c->clap.level); break;
    case 51: c->clap.level = v;   clap909_set(&c->clap, c->clap.tone, c->clap.decay, c->clap.density, c->clap.level); break;
    case 44: c->rs.tune = v;  rs909_set(&c->rs, c->rs.tune, c->rs.tone, c->rs.decay, c->rs.level); break;
    case 45: c->rs.tone = v;  rs909_set(&c->rs, c->rs.tune, c->rs.tone, c->rs.decay, c->rs.level); break;
    case 46: c->rs.decay = v; rs909_set(&c->rs, c->rs.tune, c->rs.tone, c->rs.decay, c->rs.level); break;
    case 47: c->rs.level = v; rs909_set(&c->rs, c->rs.tune, c->rs.tone, c->rs.decay, c->rs.level); break;
    case 24: s->k_in = v; break;       case 25: s->k_f1 = v; break;
    case 26: s->k_r1 = v; break;       case 27: s->f[0].morph = v; break;
    case 28: s->f[0].corr = ccpm(d2); break;
    case 29: s->k_f2 = v; break;       case 30: s->k_r2 = v; break;
    case 31: s->f[1].morph = v; break; case 85: s->f[1].corr = ccpm(d2); break;
    case 86: s->harm = (int)(v * 11.f + 0.5f); break;
    case 87: s->k_ser = v; break;      case 88: s->k_env1 = ccpm(d2); break;     /* ccpm(64) == 0 exactly */
    case 89: s->k_env2 = ccpm(d2); break; case 90: s->k_bleed = v; break;
    case 5:   s->k_speed = 4.f - 3.f * v; break;           /* like the unit's CC5: 0 = 4x faster */
    case 102: s->k_a = v; break;       case 103: s->k_d = v; break;
    case 104: s->k_s = v; break;       case 105: s->k_r = v; break;
    case 106: s->ratio = d2 < 64 ? 50.f : 100.f; s->fmax = c->fmax_cap; break;
    case 107: m->k_trim = v; break;    case 108: m->lowcut = d2 >= 64; break;
    case 109: m->k_lo = ccpm(d2); break; case 110: m->k_mid = ccpm(d2); break;
    case 111: m->k_hi = ccpm(d2); break; case 112: m->k_gain = v; break;
    case 9:   m->k_midf = v; break;                          /* MID FREQ sweep */
    case 113: m->k_main = v; break;
    case 114: c->k_sens = v; break;    case 115: c->k_hold = v; break;
    case 116: c->k_thru = v; break;    case 117: c->k_out = v; break;
    case 118: c->k_line = v; break;
    case 119: c->autolvl = d2 >= 64; break;
    case 91: c->kit_sh = d2 >= 64; break;                    /* kit through the Sherman */
    case 92: c->mk.hq = d2 >= 64; break;                     /* Mackie 2x oversampling (off = light) */
    
    /* --- Yamaha XG channel CCs (GM2 sound controllers) --- */
    case 71: { /* Harmonic Content -> tone/snappy edge */
        float t = v;
        c->hh.tone = t; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level);
        c->cym.tone = t; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level);
        c->sd.k_snappy = t; sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level);
    } break;
    case 72: { /* Release -> longer open/crash decays */
        float d = v;
        c->hh.decay = d; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level);
        c->cym.decay = d; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level);
    } break;
    case 73: { /* Attack -> BD attack */
        c->bd.k_attack = v;
    } break;
    case 74: { /* Brightness -> tune/brightness */
        float t = v;
        c->hh.tune = t; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, c->hh.level);
        c->cym.tune = t; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, c->cym.level);
        c->sd.k_tone = t; sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level);
    } break;
    case 75: { /* Decay Time */
        float d = v;
        c->bd.k_decay = d;
        c->sd.k_tone = d; /* tone acts as noise decay on SD */
        sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level);
        for (int i = 0; i < 3; i++) tom909_set(&c->tom, i, c->tom.tune[i], d, c->tom.level[i]);
    } break;
    /* XG NRPN select + data entry */
    case 99: c->nrpn_msb = d2; break;
    case 98: c->nrpn_lsb = d2; break;
    case 6: { /* Data Entry MSB -> apply NRPN if drum param */
        int msb = c->nrpn_msb, note = c->nrpn_lsb;
        float x = v; /* 0..1; XG often bipolar around 0.5 */
        if (msb < 0 || note < 0) break;
        /* 0x14..0x1A drum params */
        if (msb == 0x18) { /* pitch coarse -> tune */
            if (note == 35 || note == 36) c->bd.k_tune = x;
            else if (note == 38 || note == 40) { c->sd.k_tune = x; sd909_set(&c->sd, x, c->sd.k_tone, c->sd.k_snappy, c->sd.k_level); }
            else if (note == 41 || note == 43) tom909_set(&c->tom, 0, x, c->tom.decay[0], c->tom.level[0]);
            else if (note == 45 || note == 47) tom909_set(&c->tom, 1, x, c->tom.decay[1], c->tom.level[1]);
            else if (note == 48 || note == 50) tom909_set(&c->tom, 2, x, c->tom.decay[2], c->tom.level[2]);
            else if (note == 42 || note == 44 || note == 46) { c->hh.tune = x; hh909_set(&c->hh, x, c->hh.decay, c->hh.tone, c->hh.level); }
            else if (note == 49 || note == 51) { c->cym.tune = x; cym909_set(&c->cym, x, c->cym.decay, c->cym.tone, c->cym.level); }
            else if (note == 56) { c->cb.tune = x; cb909_set(&c->cb, x, c->cb.decay, c->cb.tone, c->cb.level); }
            else if (note == 37) { c->rs.tune = x; rs909_set(&c->rs, x, c->rs.tone, c->rs.decay, c->rs.level); }
        } else if (msb == 0x17) { /* EG decay */
            if (note == 35 || note == 36) c->bd.k_decay = x;
            else if (note == 38 || note == 40) { c->sd.k_tone = x; sd909_set(&c->sd, c->sd.k_tune, x, c->sd.k_snappy, c->sd.k_level); }
            else if (note == 41 || note == 43) tom909_set(&c->tom, 0, c->tom.tune[0], x, c->tom.level[0]);
            else if (note == 45 || note == 47) tom909_set(&c->tom, 1, c->tom.tune[1], x, c->tom.level[1]);
            else if (note == 48 || note == 50) tom909_set(&c->tom, 2, c->tom.tune[2], x, c->tom.level[2]);
            else if (note == 42 || note == 44 || note == 46) { c->hh.decay = x; hh909_set(&c->hh, c->hh.tune, x, c->hh.tone, c->hh.level); }
            else if (note == 49 || note == 51) { c->cym.decay = x; cym909_set(&c->cym, c->cym.tune, x, c->cym.tone, c->cym.level); }
        } else if (msb == 0x1A) { /* level */
            if (note == 35 || note == 36) c->bd.k_level = x;
            else if (note == 38 || note == 40) { c->sd.k_level = x; sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, c->sd.k_snappy, x); }
            else if (note == 42 || note == 44 || note == 46) { c->hh.level = x; hh909_set(&c->hh, c->hh.tune, c->hh.decay, c->hh.tone, x); }
            else if (note == 49 || note == 51) { c->cym.level = x; cym909_set(&c->cym, c->cym.tune, c->cym.decay, c->cym.tone, x); }
        } else if (msb == 0x14) { /* LPF cutoff -> tone */
            if (note == 38 || note == 40) { c->sd.k_tone = x; sd909_set(&c->sd, c->sd.k_tune, x, c->sd.k_snappy, c->sd.k_level); }
            else if (note == 42 || note == 44 || note == 46) { c->hh.tone = x; hh909_set(&c->hh, c->hh.tune, c->hh.decay, x, c->hh.level); }
            else if (note == 49 || note == 51) { c->cym.tone = x; cym909_set(&c->cym, c->cym.tune, c->cym.decay, x, c->cym.level); }
        } else if (msb == 0x15) { /* resonance -> snappy */
            if (note == 38 || note == 40) { c->sd.k_snappy = x; sd909_set(&c->sd, c->sd.k_tune, c->sd.k_tone, x, c->sd.k_level); }
            else if (note == 42 || note == 44 || note == 46) { c->hh.tone = x; hh909_set(&c->hh, c->hh.tune, c->hh.decay, x, c->hh.level); }
        }
    } break;

    case 80: s->hi_sw = d2 < 43 ? 0 : (d2 < 86 ? 1 : 2); break;
    case 81: s->limit = d2 >= 64; break;
    case 82: c->k_gmin = 0.005f + 0.5f * v; break;           /* minimum gate 5..505 ms */
    /* 909: panel ACCENT knob + accent source, and two classic service mods */
    case 14: c->k_acc_amt = v; break;                        /* ACCENT level */
    case 15: c->acc_fixed = d2 >= 64; break;                 /* 0-63 hit strength, 64+ fixed */
    case 16: b->k_pitch = ccpm(d2); break;                   /* base pitch trim +-12 st (64 = stock) */
    case 17: b->k_depth = ccpm(d2); break;                   /* sweep depth 0..2x (64 = stock) */
    /* Mackie channel strip: PAN (stereo out) and MUTE */
    case 3:  c->mode = d2 >= 64; break;                      /* input: TRIGGER / AUDIO */
    case 18: c->k_pan = ccpm(d2); break;
    case 19: c->mute = d2 >= 64; break;
    default: return;
    }
    if (!kit10) c->cc[d1] = d2;
    c->dirty = 1;
}

int chain_preset_save(const Chain *c, uint8_t *out)
{
    if (!c || !out) return 0;
    out[0] = CHAIN_PRESET_VERSION;
    out[1] = CHAIN_CC_N;
    for (int i = 0; i < CHAIN_CC_N; i++) out[2 + i] = c->cc[i];
    return CHAIN_PRESET_BYTES;
}

int chain_preset_slot_for_pc(uint8_t channel, uint8_t program)
{
    if (channel != CHAIN_PRESET_CHANNEL) return -1;
    if (program < 1 || program > CHAIN_PRESET_SLOTS) return -1;
    return program - 1;                    /* PC 1 = slot 0, like preset numbers on a pedal */
}

int chain_preset_load(Chain *c, const uint8_t *in, uint32_t n)
{
    if (!c || !in || n != CHAIN_PRESET_BYTES) return -1;
    if (in[0] != CHAIN_PRESET_VERSION || in[1] != CHAIN_CC_N) return -1;
    for (int i = 0; i < CHAIN_CC_N; i++) {
        uint8_t v = in[2 + i];
        if (v == 0xff) continue;              /* never set: leave this parameter alone */
        chain_midi(c, 0xB0, (uint8_t)i, v);
    }
    return 0;
}

/* ---- input classifier for the sequencer clock (seq.h, AUTO) ----
 * Every rising edge through the trigger threshold starts an event. A square wave (clock
 * or trigger out) reaches its peak right on the edge; a drum sound keeps rising for a
 * while. 0.5 ms after the edge the event is called square or audio; when it ends (falls
 * under the threshold - 6 dB, or after 20 ms) a square event is voted clock (stayed high
 * >= 20 ms or >= a quarter of its period; without a period yet: >= 8 ms) or trigger
 * (short). Until the first vote, a square event moves the sequencer right away but its
 * BD waits for the end of the pulse: a trigger then plays (a pulse width late, ~2 ms),
 * a clock never does. */
#define IC_PEAK_MS   0.4f    /* square: the peak comes within this time of the edge   */
#define IC_DECIDE_MS 0.5f    /* square or audio is decided here                       */
#define IC_END_MS    20.f    /* a square event this long is a clock                   */
static int ic_kind_vote(const Chain *c)
{
    if (!c->ic_nvotes) return SEQ_KIND_TRIG;
    int n = c->ic_nvotes < 4 ? c->ic_nvotes : 4, ones = 0;
    for (int k = 0; k < n; k++) ones += c->ic_votes >> k & 1;
    return 2 * ones > n ? SEQ_KIND_CLOCK : 2 * ones < n ? SEQ_KIND_TRIG : ((c->ic_votes & 1) ? SEQ_KIND_CLOCK : SEQ_KIND_TRIG);
}
/* one sample; returns 1 when a square event is to be handled now (*kind = clock/trigger) */
static int ic_tick(Chain *c, float x, int *kind)
{
    float p = x > 0.f ? x * x : 0.f;
    if (c->ic_sq_age < 0xffffffu) c->ic_sq_age++;
    const uint32_t decide = (uint32_t)(IC_DECIDE_MS * 1e-3f * c->fs), endn = (uint32_t)(IC_END_MS * 1e-3f * c->fs);
    int now = 0;
    if (!c->ic_high && p > c->thr_p) {                  /* rising edge: a new event */
        c->ic_high = 1; c->ic_on = 1; c->ic_n = 0; c->ic_tpk = 0; c->ic_peak = x; c->ic_sq = 0;
        return 0;
    }
    if (!c->ic_on) { if (c->ic_high && p < c->thr_p * 0.25f) c->ic_high = 0; return 0; }
    c->ic_n++;
    if (x > c->ic_peak) { c->ic_peak = x; c->ic_tpk = c->ic_n; }
    if (c->ic_n == decide) {
        c->ic_sq = c->ic_tpk <= (uint32_t)(IC_PEAK_MS * 1e-3f * c->fs);
        if (c->ic_sq) { *kind = ic_kind_vote(c); now = 1; c->ic_sq_age = 0; c->ic_pending = !c->ic_nvotes; }
    }
    int fall = c->ic_high && p < c->thr_p * 0.25f;
    if (fall) c->ic_high = 0;
    if ((fall && c->ic_n > decide) || c->ic_n >= endn) {                 /* event over */
        if (c->ic_sq) {
            uint32_t per = c->seq.per[0];
            int clock = c->ic_n >= endn || (per ? c->ic_n * 4u >= per : c->ic_n >= (uint32_t)(0.008f * c->fs));
            if (c->ic_pending && !clock) *kind = SEQ_KIND_TRIG, now = 2;    /* the first trigger's BD */
            c->ic_pending = 0;
            c->ic_votes = (uint8_t)((c->ic_votes << 1) | (clock ? 1u : 0u));
            if (c->ic_nvotes < 4) c->ic_nvotes++;
            c->seq.kind = (uint8_t)ic_kind_vote(c);
        } else c->seq.kind = SEQ_KIND_AUDIO;
        c->ic_on = 0;
    }
    return now;
}

/* transient detector (power-ratio onset): returns accent 0..1 when a hit fires, else -1.
 * fast = 1 ms power average, slow = 30 ms power average. A steady tone keeps
 * fast/slow below ~2; a new hit pushes it far above RATIO, even over a ringing tail. */
#define ONSET_RATIO 3.0f
static float detect(Chain *c, float x)
{
    float h = c->a_hp * (c->hp_y1 + x - c->hp_x1);    /* 30 Hz DC/rumble block */
    c->hp_x1 = x; c->hp_y1 = h;
    float r = mx_abs(h), p = h * h;
    float slow_prev = c->slow;
    c->fast = p + c->a_fast * (c->fast - p);
    c->slow = p + c->a_slow * (c->slow - p);
    if (c->holdoff > 0) c->holdoff--;

    float thr_db = -20.f - 40.f * c->k_sens;          /* -20..-60 dBFS */
    if (c->window > 0) {                                /* measuring accent */
        if (r > c->peak) c->peak = r;
        if (--c->window == 0) {
            float db = 6.0206f * mx_log2(c->peak + 1e-9f) - thr_db;
            c->holdoff = (int)((0.015f + 0.25f * c->k_hold) * c->fs);
            return mx_clamp(db * (1.f / 30.f), 0.f, 1.f);
        }
        return -1.f;
    }
    float thr_p = mx_exp2(thr_db * 0.33219281f);       /* threshold as power (rms^2) */
    c->thr_p = thr_p;
    if (c->holdoff == 0 && c->fast > thr_p && c->fast > ONSET_RATIO * slow_prev) {
        c->window = (int)(WIN_MS * 1e-3f * c->fs);
        c->peak = r;
    }
    return -1.f;
}

/* the kit voices after the BD: a silent voice costs one compare, no call */
static inline float kit_tick(Chain *c)
{
    float o = 0.f;
    int hh = c->hh.env_ch != 0.f || c->hh.env_oh != 0.f, cym = c->cym.env != 0.f, cb = c->cb.env != 0.f;
    if (hh || cym || cb) {
        metal_tick(&c->metal);                    /* the square bank only runs for a sounding metal voice */
        if (hh) o += hh909_tick(&c->hh);
        if (cym) o += cym909_tick(&c->cym);
        if (cb) o += cb909_tick(&c->cb);
    }
    if (c->sd.active) o += sd909_tick(&c->sd);
    if (c->tom.env[0] != 0.f || c->tom.env[1] != 0.f || c->tom.env[2] != 0.f) o += tom909_tick(&c->tom);
    if (c->clap.active || c->clap.env_burst != 0.f || c->clap.env_tail != 0.f) o += clap909_tick(&c->clap);
    if (c->rs.env != 0.f) o += rs909_tick(&c->rs);
    return o;
}

void chain_process(Chain *c, const float *in, float *outL, float *outR, uint32_t n)
{
    if (c->dirty) {
        /* PAN R486 (dual 10k): constant-power law, normalised so centre = unity per side */
        float th = (mx_clamp(c->k_pan, -1.f, 1.f) + 1.f) * 0.25f * MX_PI;
        c->pan_l = 1.41421356f * mx_cos(th); c->pan_r = 1.41421356f * mx_sin(th);
        /* auto level: undo the TRIM gain up to clip onset (what you'd do with MAIN on a
         * real desk), so past that point TRIM adds overdrive, not loudness */
        float tdb = mx_clamp(-15.f + 60.f * c->mk.k_trim, 0.f, CLIP_ONSET_DB);
        c->autolvl_g = c->autolvl ? mx_exp2(-tdb * 0.16609640f) : 1.f;
        bd909_set(&c->bd, c->bd.k_tune, c->bd.k_decay, c->bd.k_attack, c->bd.k_level);
        sherman_update(&c->sh);
        mackie_update(&c->mk);
        c->dirty = 0;
    }
    if (c->grace_left > 0) {        /* boot grace, no DSP load: trigger mode = silence
                                     * (the input is a trigger, not audio), audio modes = dry */
        for (uint32_t i = 0; i < n; i++) {
            float x = (in && c->mode != 0) ? in[i] : 0.f;
            outL[i] = x; if (outR) outR[i] = x;
        }
        c->grace_left -= (int)n;
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        float x = in ? in[i] : 0.f;
        /* invalid input (NaN, +-inf, absurd levels) would poison every filter state for
         * good: NaN -> 0, the rest clamped to +-CHAIN_IN_MAX (far above full scale) */
        x = x > -CHAIN_IN_MAX && x < CHAIN_IN_MAX ? x : (x >= CHAIN_IN_MAX ? CHAIN_IN_MAX : (x <= -CHAIN_IN_MAX ? -CHAIN_IN_MAX : 0.f));
        float acc = detect(c, x);
        /* what is on the input: AUTO measures every event, the manual modes fix it */
        const int im = c->seq.in_mode;
        const int res = im == SEQ_IN_PULS ? 1 : im == SEQ_IN_PULS24 ? -6 : im == SEQ_IN_AUDIO1 ? 1 : im == SEQ_IN_AUDIO4 ? 4 : 0;
        int kind = SEQ_KIND_AUDIO, sq = ic_tick(c, x, &kind);
        const int fixed_puls = im == SEQ_IN_PULS || im == SEQ_IN_PULS24;
        if (fixed_puls) { kind = SEQ_KIND_CLOCK; sq = c->ic_on && c->ic_n == 0u; }   /* right on the edge */
        else if (im != SEQ_IN_AUTO) sq = 0;                                         /* AUDIO X1 / X4 */
        /* a clock or trigger pulse is not a drum sound: no drum-detector hit from it */
        const int square_in = fixed_puls || (im == SEQ_IN_AUTO && c->ic_sq_age < (uint32_t)(0.005f * c->fs));
        if (sq) {                                       /* a square event: clock or trigger */
            uint8_t h = 0, a = 0;
            const int bd_now = kind == SEQ_KIND_TRIG && (sq == 2 || !c->ic_pending);
            if (bd_now && c->seq.in_bd) {               /* trigger out: a drum hit, accent from its level */
                float db = 10.f * 0.30103f * mx_log2(c->ic_peak * c->ic_peak / c->thr_p + 1e-9f);
                if (c->mode != 1) bd_hit(c, (c->acc_fixed ? 1.f : mx_clamp(db * (1.f / 30.f), 0.f, 1.f)) * c->k_acc_amt);
                else { sherman_gate(&c->sh, 1); c->gate = 1; c->gate_hold = (int)(c->k_gmin * c->fs); }
            }
            if (sq == 1) c->trig_count++;               /* one input event */
            if (sq == 1 && c->seq.clk_in && seq_input_event(&c->seq, res, &h, &a))
                seq_play(c, h, a, kind == SEQ_KIND_TRIG && c->seq.in_bd);   /* no double BD */
        }
        if (c->seq.clk_in) {                            /* the 16ths between two events */
            uint8_t h, a;
            if (seq_input_tick(&c->seq, &h, &a)) seq_play(c, h, a, 0);
        }
        if (square_in) acc = -1.f;
        if (acc >= 0.f) {                               /* a drum sound: 909 + gate on, and/or a sequencer step */
            c->trig_count++;                            /* one input event */
            if (c->seq.in_bd) {
                if (c->mode != 1) { bd909_trigger(&c->bd, (c->acc_fixed ? 1.f : acc) * c->k_acc_amt); c->bd_count++; }
                sherman_gate(&c->sh, 1);
                c->gate = 1; c->gate_hold = (int)(c->k_gmin * c->fs);
            }
            uint8_t h = 0, a = 0;
            if (c->seq.clk_in && seq_input_event(&c->seq, res, &h, &a))
                seq_play(c, h, a, c->seq.in_bd);       /* the kick already played the BD: no double hit */
        } else if (c->gate) {                           /* gate falls when the input does */
            if (c->gate_hold > 0) c->gate_hold--;
            else if (c->notes == 0 && c->fast < c->thr_p * 0.25f) { c->gate = 0; sherman_gate(&c->sh, 0); }
        }
        float v, kit = 0.f;
        if (c->mode == 1) v = x * VOLT_PER_FS * AUDIO_IN_GAIN;                  /* AUDIO: 909 bypassed */
        else {
            kit = kit_tick(c);
            v = bd909_tick(&c->bd) + (c->kit_sh ? kit : 0.f)
              + (c->mode == 0 ? c->k_thru * x * VOLT_PER_FS : x * VOLT_PER_FS * AUDIO_IN_GAIN);   /* 909 (+AUDIO) */
            if (c->kit_sh) kit = 0.f;
        }
        v = sherman_tick(&c->sh, v);
        v = mackie_tick(&c->mk, (v + kit * KIT_DIRECT) * LINE_MAX * 2.f * c->k_line);   /* kit: straight onto the line */
        float o = mx_clamp(v * OUT_SCALE * c->k_out * c->autolvl_g, -3.f, 3.f);
        o = o * (27.f + o * o) / (27.f + 9.f * o * o);    /* output soft limiter (Pade tanh) */
        c->mute_g += (c->mute ? -1.f : 1.f) * (1.f / 220.f);          /* 5 ms mute ramp */
        c->mute_g = mx_clamp(c->mute_g, 0.f, 1.f);
        o *= c->mute_g;
        if (c->wet_g < 1.f) {                           /* 20 ms fade-in after the grace */
            c->wet_g += 1.f / (0.02f * c->fs); if (c->wet_g > 1.f) c->wet_g = 1.f;
            float d = c->mode != 0 ? x : 0.f;
            o = d + (o - d) * c->wet_g;
        }
        if (outR) { outL[i] = o * c->pan_l; outR[i] = o * c->pan_r; }
        else outL[i] = o;
    }
}

void nc_entry(void *state, const float *in_l, const float *in_r, float *out_l, float *out_r,
              uint32_t frames, const float *params, uint32_t input_mode, uint8_t *output_mode)
{
    (void)in_r; (void)params; (void)input_mode;
    chain_process((Chain *)state, in_l, out_l, out_r, frames);
    if (output_mode) *output_mode = out_r ? 1 : 0;
}

/* ---- stock-firmware parameter bank (11 controls, 0..1) ---- */
const char *const CHAIN_DEV_NAMES[CHAIN_DEV_CONTROLS] = {
    "SENS", "TUNE", "DECAY", "DRIVE", "FREQ", "RESO", "L-B-H", "ENV>F", "HARM", "INPUT", "LEVEL" };
const float CHAIN_DEV_DEFAULTS[CHAIN_DEV_CONTROLS] = {
    0.5f, 0.5f, 0.5f, 0.333f, 0.75f, 0.35f, 0.0f, 0.75f, 0.0f, 0.0f, 0.8f };
/* HARM switch: free-running clocks, or the clock divider at x2, x4, x16 (sherman.h) */
static const int DEV_HARM[4] = { 0, 3, 5, 11 };

void chain_device_set(Chain *c, int i, float v)
{
    if (i < 0 || i >= CHAIN_DEV_CONTROLS) return;
    float q = v == v ? mx_clamp(v, 0.f, 1.f) : CHAIN_DEV_DEFAULTS[i];      /* NaN -> default */
    switch (i) {
    case 0:  c->k_sens = q; break;
    case 1:  c->bd.k_tune = q; break;
    case 2:  c->bd.k_decay = q; break;
    case 3:  c->sh.k_in = q; break;
    case 4:  c->sh.k_f1 = q; break;
    case 5:  c->sh.k_r1 = q; break;
    case 6:  c->sh.f[0].morph = q; break;
    case 7:  c->sh.k_env1 = 2.f * q - 1.f; break;          /* 0.5 = exactly 0 */
    case 8:  c->sh.harm = DEV_HARM[CHAIN_DEV_CHOICE(q)]; break;
    case 9:
        switch (CHAIN_DEV_CHOICE(q)) {                      /* INPUT switch */
        case 0:  c->mode = 0; c->k_thru = 0.f;  break;     /* 909          */
        case 1:  c->mode = 0; c->k_thru = 0.5f; break;     /* 909 + DRY    */
        case 2:  c->mode = 1; c->k_thru = 0.f;  break;     /* AUDIO        */
        default: c->mode = 2; c->k_thru = 0.f;  break;     /* AUDIO + 909  */
        }
        break;
    case 10: c->k_out = q; break;
    }
    c->fmax_cap = CHAIN_DEV_FMAX;                           /* pedal: CPU ceiling */
    if (c->sh.fmax > CHAIN_DEV_FMAX) c->sh.fmax = CHAIN_DEV_FMAX;
    c->dirty = 1;
}

void chain_device_controls(Chain *c, const float *p)
{
    for (int i = 0; i < CHAIN_DEV_CONTROLS; i++) chain_device_set(c, i, p ? p[i] : CHAIN_DEV_DEFAULTS[i]);
}
