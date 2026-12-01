/* chain.h - NanoCore chain: audio-triggered 909 BD -> Sherman -> Mackie. */
#ifndef CHAIN_H
#define CHAIN_H
#include <stdint.h>

#define CHAIN_GRACE_S 3.0f
/* --- presets (docs/eigen-firmware.md, fase C) ---
 * A preset is the last value of every channel-message CC (0..119). Loading one replays
 * chain_midi, so it reproduces exactly what the CCs did, including the bipolar and switch
 * mappings. 0xff means "never set": such a parameter keeps whatever it has now. */
#define CHAIN_CC_N 120
#define CHAIN_PRESET_VERSION 1
#define CHAIN_PRESET_BYTES (2 + CHAIN_CC_N)
/* Recall over MIDI: program change 1..CHAIN_PRESET_SLOTS on channel 16 (0-based 15)
 * selects one of our slots. Every other channel keeps the firmware's own preset change. */
#define CHAIN_PRESET_SLOTS 8
#define CHAIN_PRESET_CHANNEL 15
#include "bd909.h"
#include "sd909.h"
#include "metal909.h"
#include "hh909.h"
#include "cym909.h"
#include "cb909.h"
#include "tom909.h"
#include "clap909.h"
#include "rs909.h"
#include "sherman.h"
#include "mackie.h"
#include "seq.h"

typedef struct {
    float fs;
    BD909 bd; SD909 sd; MetalBank metal; HH909 hh; CYM909 cym; CB909 cb; TOM909 tom; CLAP909 clap; RS909 rs;
    Sherman sh; Mackie mk;
    /* trigger detector */
    float k_sens, k_hold, k_thru, k_out, k_line;
    int   autolvl; float autolvl_g;
    /* gate (Sherman ADSR): high from a detected hit while the input stays above the
     * trigger level, at least k_gmin long; or while a MIDI note is held */
    int   gate, gate_hold, notes;
    /* XG NRPN (drum) */
    int nrpn_msb, nrpn_lsb;
    float k_gmin, thr_p;
    /* input classifier (sequencer clock): comparator, the event being measured, and the
     * clock-or-trigger vote over the last square events (bit = 1: clock) */
    uint8_t ic_high, ic_on, ic_sq, ic_votes, ic_nvotes, ic_pending;
    uint32_t ic_n, ic_tpk, ic_sq_age;   /* ic_sq_age: samples since the last square event */
    float ic_peak;
    float k_acc_amt; int acc_fixed;
    float k_pan, pan_l, pan_r; int mute; float mute_g;
    /* input mode: 0 = TRIGGER (input fires the 909), 1 = AUDIO (909 bypassed, the input
     * itself goes through Sherman + Mackie; hits still gate the Sherman ADSR),
     * 2 = AUDIO + 909 (input and the 909 it triggers both go into the Sherman) */
    int   mode;
    int   kit_sh;      /* CC 91 >= 64: the kit (SD..CB) goes through the Sherman, else straight to the Mackie */
    /* boot safety: after init the chain passes the input dry for CHAIN_GRACE_S seconds,
     * then cross-fades in. A preset that has this effect enabled therefore cannot load
     * the CPU before the stock firmware (USB/MIDI, updater entry) is fully up. */
    int   grace_left; float wet_g;
    float fmax_cap;      /* Sherman cutoff ceiling allowed on this platform (CC 106 respects it) */
    float hp_x1, hp_y1, a_hp;
    float fast, slow, a_fast, a_slow;
    int   window, holdoff, armed;
    float peak;
    int   dirty;
    uint32_t trig_count;      /* input events (drum hit, trigger, clock edge) + MIDI notes: the lamp */
    uint32_t bd_count;        /* BD hits played, from any source */
    /* sequencer steps for MIDI out (channel 10): written by the audio task, read by the
     * firmware's sender (its own tail); 16 deep */
    uint8_t mo_hits[16], mo_acc[16];
    volatile uint32_t mo_head;
    uint8_t cc[CHAIN_CC_N];   /* last CC value per controller, 0xff = never set */
    Seq   seq;                /* euclidean sequencer (seq.h); track 1 plays the BD */
} Chain;

void chain_init(Chain *c, float fs);
void chain_midi(Chain *c, uint8_t status, uint8_t d1, uint8_t d2);  /* CC + note-on */
void chain_process(Chain *c, const float *in, float *outL, float *outR, uint32_t n);

/* the 11 controls exposed through the stock firmware's parameter bank (0..1 each).
 * Index 8 (HARM) and 9 (INPUT) are 4-position switches: value*3 rounded. */
#define CHAIN_DEV_CONTROLS 11
#define CHAIN_DEV_CHOICE(v) ((int)((v) * 3.f + .5f))
/* Sherman cutoff ceiling on the pedal (incl. ENV): keeps the worst knob setting at
 * ~57% of the 48 kHz budget (RV32, 360 instr/us), below the 65% guard (make rv) */
#define CHAIN_DEV_FMAX 8000.f
extern const char *const CHAIN_DEV_NAMES[CHAIN_DEV_CONTROLS];
extern const float CHAIN_DEV_DEFAULTS[CHAIN_DEV_CONTROLS];
void chain_device_controls(Chain *c, const float *p);   /* p: 11 values 0..1 */
/* one bank control; leaves everything else (e.g. values set over MIDI) alone */
void chain_device_set(Chain *c, int index, float value);

/* preset snapshot: writes CHAIN_PRESET_BYTES (version, count, the CC values) and returns
 * that count; 0 when there is nowhere to write. */
int chain_preset_save(const Chain *c, uint8_t *out);
/* applies a snapshot; 0 = ok, -1 = wrong length, version or count (the chain is then
 * left untouched, so an empty or damaged slot is harmless) */
int chain_preset_load(Chain *c, const uint8_t *in, uint32_t n);
/* slot for a program change (1..CHAIN_PRESET_SLOTS on CHAIN_PRESET_CHANNEL), -1 = not ours */
int chain_preset_slot_for_pc(uint8_t channel, uint8_t program);

/* sequencer: normal (not accented) hits play the BD at this accent level; accented ones
 * at SEQ_ACC_BASE + (1 - SEQ_ACC_BASE) * ACCENT (CC 14), like the 909's accent bus */
#define SEQ_ACC_BASE 0.45f

/* NanoCore delegated-effect ABI (re-nanocore docs/custom-fx-patch-site.txt) */
void nc_entry(void *state, const float *in_l, const float *in_r, float *out_l, float *out_r,
              uint32_t frames, const float *params, uint32_t input_mode, uint8_t *output_mode);
#endif
