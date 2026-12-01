/* hcui.h - the HARDCORE user interface: two push encoders (A = where, B = how much),
 * all controls of the chain, drawn with the vector engine (vec.h).
 *
 * Values are read from the running Chain (always the truth, also after MIDI) and
 * changed by emitting MIDI CCs, which the audio side applies between two blocks.
 * Freestanding C99 like dsp/ and ui/vec.c.
 */
#ifndef HCUI_H
#define HCUI_H
#include <stdint.h>
#include "vec.h"
#include "../dsp/chain.h"

#define HCUI_HOLD_MS 600u        /* long press */
#define HCUI_PRESET_IDLE_MS 8000u   /* preset screen closes by itself after this */
#define HCUI_MAX_OUT 16

/* SEQ = home: the euclidean sequencer. KIT = the sound blocks. BLOCK = one block's controls.
 * A and B both turn a value; a short press moves that knob to the next parameter.
 * B hold = one level deeper (SEQ -> KIT -> BLOCK), A hold = one level back (to SEQ). */
enum { HCUI_SEQ = 0, HCUI_KIT = 1, HCUI_BLOCK = 2 };
enum { HCUI_B_909, HCUI_B_SHERMAN, HCUI_B_MACKIE, HCUI_B_SEQ, HCUI_B_KIT, HCUI_BLOCKS };

typedef struct {
    uint8_t screen, block, page, row, b_run, bypass;
    uint8_t trk, sparam;         /* sequencer screen: track 0..7; B parameter 0, 2, 3 (LEN ROT ACC), A = HITS */
    uint8_t ra, rb, last;        /* block screen: parameter under A and under B (over all pages);
                                    last = the knob used last (0 A, 1 B), its page is shown */
    uint8_t a_run;
    uint32_t b_last, a_last;     /* turn: time of the last count, *_run = counts in quick succession */
    /* buttons: press time, long-press already fired, combo (A+B) in progress */
    uint8_t a_down, b_down, a_long, b_long, combo, combo_long;
    uint32_t a_t0, b_t0, ab_t0;
    uint32_t trig_seen, trig_flash_until, msg_until;
    const char *msg;
    uint8_t have_def;
    uint8_t def[128];             /* value of every parameter at start-up (B hold = back) */
    uint32_t dirty;              /* != 0: screen must be redrawn */
    uint16_t cpu_pm;             /* audio load in per mille, set by the firmware (0 = hide) */
    uint16_t power_pm;           /* power key hold progress in per mille, set by the firmware
                                    (0 = hide, 1000 = the pedal switches off) */
    /* fase C: presets. A+B hold opens the preset screen: A turn = slot 1..8, A press =
     * load, B press = save, A hold / A+B / 8 s idle = back without doing anything.
     * preset_save / preset_load count confirmations: the firmware turns them into requests
     * that the audio task executes between two blocks. preset_filled (bit n-1 = slot n
     * holds a preset) is set by the firmware. */
    uint8_t pmode, preset_slot, preset_save, preset_load, preset_filled;
    uint32_t pmode_t;
    char preset_msg[20];
} HcUi;

typedef struct {
    uint8_t n;                   /* CCs to send */
    uint8_t cc[HCUI_MAX_OUT], val[HCUI_MAX_OUT];
} HcUiOut;

void hcui_init(HcUi *u);
/* one input step: encoder counts since the last call, button levels (1 = pressed) */
void hcui_input(HcUi *u, const Chain *c, uint32_t now_ms, int da, int db, int a_down, int b_down,
                HcUiOut *out);
/* draw the current screen; returns 1 if the picture is animated (needs redraws) */
int hcui_render(HcUi *u, VecFb *fb, const Chain *c, uint32_t now_ms);

/* changes whenever the picture would change (state, shown values, trigger lamp,
 * message): redraw only when it differs */
uint32_t hcui_signature(const HcUi *u, const Chain *c, uint32_t now_ms);

/* parameter table (also for tests) */
int hcui_param_count(void);
const char *hcui_param_label(int i);
int hcui_param_cc(int i);
int hcui_param_get(const Chain *c, int i);              /* current value as CC 0..127 */
void hcui_param_text(const Chain *c, int i, char *out); /* value as shown, >= 12 bytes */
int hcui_param_step(const Chain *c, int i, int d, int step);   /* new CC after d counts of size step */
/* B turn acceleration: step per count from the turning speed (1 slow, 2, 4 fast); A alike */
int hcui_accel(HcUi *u, uint32_t now_ms);
#define HCUI_ACCEL_GAP_MS 60u    /* counts closer together than this belong to one quick turn */
#endif
