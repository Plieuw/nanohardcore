/* screen.c - fase B: eigen scherm en knoppen op NanoCore-firmware 1.2.
 *
 * Wat de firmware doet (docs/eigen-firmware.md, fase B):
 *  - LVGL 9 draait in de taak "LVGL": lus van lv_timer_handler (0x4004f4b8) en een
 *    mdelay van 8..16 ms. Het display is aicfb (ST7789), dubbel gebufferd in direct
 *    mode; de flush doet cache schoonmaken, ioctl 0x4643 (pan naar buffer 0/1) en
 *    0x4620 (vsync).
 *  - De taak "enc_poll" scant elke 2 ms de drukknoppen en roept elke 8 ms de
 *    knoppendispatcher 0x40017f72 aan. De encoders tellen in GPIO-interrupts:
 *    enc1 = PB.5/PB.6 (+ knop PB.7, kort en lang), enc2 = PE.9/PE.10 (+ knop PE.11).
 *
 * Twee haken (build.py):
 *  - 0x40017ab2  jal lv_timer_handler -> jal nc_hc_ui_tick
 *  - 0x40018004  jal 0x40017f72       -> jal nc_hc_enc_dispatch
 * De eerste NC_UI_GRACE_MS na de start van de LVGL-taak draait alles native. Daarna
 * (als aicfb een bruikbaar formaat meldt) tekenen wij met de vector-engine in de
 * framebuffer en lezen de encoders en knoppen zelf. Meldt aicfb iets onverwachts, dan
 * blijft alles native (en dat wordt in nc_hc_screen gezet).
 *
 * Na de overname blijft de native lv_timer_handler elke tick draaien: alle native
 * LVGL-timers (huishouding, wachtrijen, aan/uit) lopen door. Alleen de native WEERGAVE
 * ligt stil (LVGL 9.2, display = lv_display_get_default()):
 *  - lv_inv_area(disp, NULL) wist wat nog ongetekend klaarstond;
 *  - lv_display_enable_invalidation(disp, false): niets wordt nog ongeldig, dus de
 *    refresh-timer (die zichzelf pauzeert en alleen bij een REFR_REQUEST hervat) tekent
 *    niets meer;
 *  - vangnet: de flush-callback (+0x28) wordt nc_hc_lv_flush: meldt "klaar" zonder te
 *    pannen. Tekent native toch iets (in direct mode in onze framebuffer), dan tekenen
 *    wij de volgende tick het hele beeld opnieuw.
 */
#include <stdint.h>
#include "../../ui/hcui.h"

#define NATIVE_TICKS      0x4004393cu   /* 64-bit timer, 4 MHz */
#define LV_TIMER_HANDLER  0x4004f4b8u
/* LVGL 9.2 in stock 1.2 (docs/eigen-firmware.md, fase B) */
#define LV_DISP_DEFAULT   0x30118db4u   /* lv_global.disp_default (lv_display_get_default 0x4004fed8) */
#define LV_INV_AREA       0x4004c952u   /* lv_inv_area(disp, area); NULL = alles wissen (inv_p = 0) */
#define LV_DISP_INV_EN    0x40050124u   /* lv_display_enable_invalidation(disp, en): inv_en_cnt +-1 */
#define LV_DISP_FLUSH_RDY 0x4005003eu   /* lv_display_flush_ready(disp): flushing = 0 */
#define LV_TIMER_PAUSE    0x4004f64eu   /* lv_timer_pause(t): flags(+0x14) |= 1 */
#define NATIVE_FLUSH_CB   0x40017b86u   /* de native flush (cache, pan, vsync) */
#define DISP_FLUSH_CB     0x28u
#define DISP_INV_P        0x264u
#define DISP_INV_EN_CNT   0x268u
#define DISP_REFR_TIMER   0x2f8u
#define ENC_DISPATCH      0x40017f72u
#define AICFB_HANDLE      0x30118f3cu   /* pointer naar { rt_device *dev; int refs } */
#define AICFB_CTL         0x4005cb68u   /* (handle, cmd, arg) -> rt_device_control */
#define DCACHE_CLEAN      0x40017b48u   /* (adres, lengte) */
#define PIN_READ          0x40045290u   /* rt_pin_read(pin) */
#define ENC1_TAKE         0x40042c7eu   /* int16 delta lezen en wissen (kritieke sectie) */
#define ENC2_TAKE         0x40042ca8u
#define BTN1_SHORT_TAKE   0x40042cd2u
#define BTN2_SHORT_TAKE   0x40042cfcu
#define BTN1_LONG_TAKE    0x40042d26u
/* aan/uit-knop: de taak enc_poll meet de druktijd (0x40043376, elke 2 ms); de
 * knoppendispatcher (0x40017f9c..0x40017fb2) geeft hem door aan de Livtra-UI-timer
 * 0x4001d310, die na > 1,5 s de native uitschakeling start (0x4001b3ca). */
#define PWR_KEY_MS        0x400432d8u   /* () -> druktijd in ms (0 = losgelaten), 16 bit */
#define PWR_KEY_POST      0x4001dbd6u   /* (ms) -> naar de Livtra-UI */
#define PWR_KEY_PREV      0x30111620u   /* uint16: vorige waarde (de variabele van de native dispatcher) */
#define PIN_BTN1          0x30117f78u   /* pin-id van PB.7 */
#define PIN_BTN2          0x30117f7cu   /* pin-id van PE.11 */
#define FB_GET_SCREENINFO 0x4662
#define FB_PAN_DISPLAY    0x4643
#define FB_WAIT_VSYNC     0x4620
#define MPP_FMT_ARGB8888  0
#define MPP_FMT_XRGB8888  4
#define MPP_FMT_RGB565    14

/* welke encoder A en welke B is, en de draairichting. Op verzoek van de eigenaar (beta16)
 * omgedraaid: A = encoder 2, B = encoder 1 (docs/eigen-firmware.md) */
#ifndef NC_UI_A_IS_ENC1
#define NC_UI_A_IS_ENC1 0
#endif
#ifndef NC_UI_DIR_A
#define NC_UI_DIR_A 1
#endif
#ifndef NC_UI_DIR_B
#define NC_UI_DIR_B 1
#endif
#ifndef NC_UI_GRACE_MS
#define NC_UI_GRACE_MS 3000u
#endif

/* ---- fase D1: SPL alleen-lezen uitlezen (docs/eigen-firmware.md) ----
 * De partitie "spl" wordt gelezen met dezelfde functies die de native updater-start
 * (0x400384be) gebruikt, en per blok als SysEx verstuurd met de native verzender:
 *   F0 7D 4E 43 5C <7-bit-verpakt: "NH" tag "1" (S = spl, P = presets, E = env),
 *   offset, totaal, crc32, data[<=768]> F7
 * Er wordt niets geschreven. */
#define MTD_FIND          0x4000e65eu   /* (naam) -> partitie (+0x38 = grootte) */
#define MTD_READ          0x4000e6acu   /* (partitie, offset, buf, len) -> gelezen */
#define NC_SYSEX_SEND     0x4001854cu   /* (poort, cmd, data, len <= 0x400): F0 7D 4E 43 cmd … F7 */
#define SPL_CMD           0x5c
#define SPL_CHUNK         768u
typedef void *(*FindFn)(const char *);
typedef int (*ReadFn)(void *, uint32_t, void *, uint32_t);
typedef void (*SendFn)(int, int, const void *, uint32_t);
extern volatile uint32_t nc_hc_spl_req, nc_hc_spl_which;
/* fase C: presets (adapter.c) */
extern volatile uint32_t nc_hc_preset_done, nc_hc_preset_slot_now, nc_hc_preset_state, nc_hc_preset_filled;
/* wachtrij voor een preset-aanvraag: op 1 = bewaren, 2 = laden (adapter.c, preset_apply) */
extern volatile uint32_t nc_hc_preset_req, nc_hc_preset_op, nc_hc_preset_slot;
/* toestand, offset, totaal, blokken, crc32 van alles, aanvragen afgehandeld */
volatile uint32_t nc_hc_spl[6];
static uint8_t spl_buf[16 + SPL_CHUNK];
static void *spl_part;
static char spl_tag = 'S';

static uint32_t crc32_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* één blok per aanroep; geeft 1 terug zolang er nog iets te doen is */
static int spl_step(void)
{
    if (nc_hc_spl[0] == 0) {
        if (nc_hc_spl[5] == nc_hc_spl_req) return 0;
        nc_hc_spl[5] = nc_hc_spl_req;
        static const char *const NAMES[4] = { "spl", "spl", "presets", "env" };
        static const char TAGS[4] = { 'S', 'S', 'P', 'E' };
        uint32_t w = nc_hc_spl_which < 4u ? nc_hc_spl_which : 1u;
        spl_tag = TAGS[w];
        spl_part = ((FindFn)MTD_FIND)(NAMES[w]);
        uint32_t total = spl_part ? *(volatile uint32_t *)((uint8_t *)spl_part + 0x38) : 0;
        if (!spl_part || total == 0 || total > 0x100000u) { nc_hc_spl[0] = 3; return 0; }
        nc_hc_spl[0] = 1; nc_hc_spl[1] = 0; nc_hc_spl[2] = total; nc_hc_spl[3] = 0; nc_hc_spl[4] = 0;
    }
    if (nc_hc_spl[0] != 1) { if (nc_hc_spl[5] != nc_hc_spl_req) nc_hc_spl[0] = 0; return 0; }
    uint32_t off = nc_hc_spl[1], total = nc_hc_spl[2];
    uint32_t n = total - off < SPL_CHUNK ? total - off : SPL_CHUNK;
    uint8_t *d = spl_buf + 16;
    if (((ReadFn)MTD_READ)(spl_part, off, d, n) != (int)n) { nc_hc_spl[0] = 4; return 0; }
    spl_buf[0] = 'N'; spl_buf[1] = 'H'; spl_buf[2] = (uint8_t)spl_tag; spl_buf[3] = '1';
    put32(spl_buf + 4, off); put32(spl_buf + 8, total); put32(spl_buf + 12, crc32_upd(0, d, n));
    ((SendFn)NC_SYSEX_SEND)(0, SPL_CMD, spl_buf, 16 + n);
    nc_hc_spl[4] = crc32_upd(nc_hc_spl[4], d, n);
    nc_hc_spl[1] = off + n; nc_hc_spl[3]++;
    if (nc_hc_spl[1] >= total) nc_hc_spl[0] = 2;          /* klaar */
    return 1;
}

/* uit adapter.c */
extern volatile uint32_t nc_octave_fault;
extern volatile uint32_t nc_hc_bypass;
extern volatile uint32_t nc_hc_load[4];
const Chain *nc_hc_chain(void);
void nc_hc_ui_cc(uint8_t cc, uint8_t value);

typedef struct {                        /* Luban-Lite aicfb_screeninfo (zoals 0x40017c68 hem leest) */
    uint32_t format, bpp, stride, width, height;
    uint8_t *framebuffer;
    uint32_t smem_len;
    uint32_t spare[9];
} FbInfo;

enum { WAIT = 0, ON = 1, FAULT = 2 };
/* de eigenaar gebruikt de unit een kwart slag met de klok mee gedraaid: de knoppen (rechts
 * van het scherm) zitten dan onder. Het paneel is liggend (320x240, panel-st7789); het beeld
 * wordt een kwart slag gedraaid getekend en is dan staand (240x320) voor wie kijkt. */
#ifndef NC_SCREEN_TURNED
#define NC_SCREEN_TURNED 1
#endif
#define UI_ANIM_MS 200u   /* bewegend beeld zonder knopbediening: hoogstens 5 fps */

static struct {
    uint32_t started, t0, state, boot_t0, last_draw, back, deb_a, deb_b, a, b, sig, cpu_t, spl_t, spl_shown, preset_shown;
    uint8_t preset_save, preset_load;   /* laatst doorgegeven tellers van de UI */
    char msg[32], spl_msg[28], preset_msg[28];
    void *handle;
    uint8_t *disp;                      /* het native LVGL-display (stilgelegd) */
    FbInfo info;
    HcUi ui;
} S;
/* toestand, reden van terugval, frames, formaat, breedte, hoogte, bpp, laatste pan,
 * UI-scherm, gekozen blok, stride, framebuffer, aantal UI-ticks */
volatile uint32_t nc_hc_screen[13];
/* native LVGL na de overname: lv_timer_handler-aanroepen, onderschepte native flushes */
volatile uint32_t nc_hc_lvgl[2];
/* aan/uit-knop na de overname: laatste druktijd (ms), aantal doorgegeven waarden,
 * getoonde afteltimer (promille) */
volatile uint32_t nc_hc_pwr[3];

typedef uint64_t (*TicksFn)(void);
typedef uint32_t (*U32Fn)(void);
typedef int (*TakeFn)(void);
typedef int (*CtlFn)(void *, int, void *);
typedef int (*PinFn)(int);
typedef void (*CleanFn)(void *, int);
typedef void (*VoidFn)(void);
typedef void (*InvAreaFn)(void *, const void *);
typedef void (*InvEnFn)(void *, int);
typedef void (*PtrFn)(void *);
typedef uint32_t (*PwrMsFn)(void);
typedef void (*PwrPostFn)(uint32_t);

static char *put_u(char *d, uint32_t n)
{
    char r[10]; int k = 0;
    do { r[k++] = (char)('0' + n % 10u); n /= 10u; } while (n && k < 10);
    while (k) *d++ = r[--k];
    return d;
}

/* ms-achtige teller: eenheden van 1,024 ms (4 MHz >> 12), zonder 64-bit deling */
static uint32_t now_ms(void) { return (uint32_t)(((TicksFn)NATIVE_TICKS)() >> 12); }
static uint32_t native_lvgl(void) { return ((U32Fn)LV_TIMER_HANDLER)(); }

static int ctl(int cmd, void *arg) { return ((CtlFn)AICFB_CTL)(S.handle, cmd, arg); }

static uint32_t fault(uint32_t why)
{
    S.state = FAULT; nc_hc_screen[0] = FAULT; nc_hc_screen[1] = why;
    return native_lvgl();
}

/* lv_color_format per mpp-formaat 4..14, precies de tabel die de native displayinit
 * (0x40017c68) gebruikt; andere formaten worden daar ARGB8888 (0x10) */
#define LV_FMT_TABLE 0x40088f84u
static uint32_t bpp_of(uint32_t mpp)
{
    uint32_t lv = mpp - 4u <= 10u ? *(const volatile uint8_t *)(LV_FMT_TABLE + mpp - 4u) : 0x10u;
    return lv == 0x12u ? 16u : lv == 0x0fu ? 24u : (lv == 0x10u || lv == 0x11u) ? 32u : 0u;
}

/* vervangt de native flush-callback zolang ons scherm actief is: niet pannen, alleen
 * "klaar" melden (anders wacht LVGL eeuwig), en alles opnieuw laten tekenen */
static void nc_hc_lv_flush(void *disp, const void *area, void *px)
{
    (void)area; (void)px;
    nc_hc_lvgl[1]++;
    S.ui.dirty = 1; S.last_draw -= 16u;
    ((PtrFn)LV_DISP_FLUSH_RDY)(disp);
}

/* het native display vinden en de weergave ervan stilleggen; 0 = gelukt */
static int quiet_native_display(void)
{
    uint8_t *d = *(uint8_t *volatile *)LV_DISP_DEFAULT;
    if (!d || *(volatile uint32_t *)(d + DISP_FLUSH_CB) != NATIVE_FLUSH_CB) return 7;
    S.disp = d;
    ((InvAreaFn)LV_INV_AREA)(d, 0);                       /* wachtende gebieden weg */
    ((InvEnFn)LV_DISP_INV_EN)(d, 0);                      /* niets wordt nog ongeldig */
    *(void *volatile *)(d + DISP_FLUSH_CB) = (void *)nc_hc_lv_flush;
    void *t = *(void *volatile *)(d + DISP_REFR_TIMER);
    if (t) ((PtrFn)LV_TIMER_PAUSE)(t);
    return 0;
}

/* zo dicht mogelijk bij hoe de native displayinit de scherminfo gebruikt: hij kijkt
 * niet naar de returnwaarde of smem_len en zet buffer 2 op fb + stride * hoogte */
static int takeover(void)
{
    S.handle = *(void *volatile *)AICFB_HANDLE;
    if (!S.handle) return 1;
    uint32_t *w = (uint32_t *)&S.info;
    for (unsigned i = 0; i < sizeof S.info / 4; i++) w[i] = 0;
    (void)ctl(FB_GET_SCREENINFO, &S.info);
    FbInfo *f = &S.info;
    nc_hc_screen[3] = f->format; nc_hc_screen[4] = f->width; nc_hc_screen[5] = f->height; nc_hc_screen[6] = f->bpp;
    nc_hc_screen[10] = f->stride; nc_hc_screen[11] = (uint32_t)(uintptr_t)f->framebuffer;
    uint32_t bpp = bpp_of(f->format);
    if (!bpp) return 3;
    f->bpp = bpp;                         /* het formaat beslist, niet het bpp-veld */
    if (f->width < 64 || f->height < 64 || f->width > 800 || f->height > 800) return 4;
    uint32_t bytes = bpp / 8;
    if (f->stride < f->width * bytes && f->stride >= f->width) f->stride *= bytes;   /* stride in pixels */
    if (!f->framebuffer || f->stride < f->width * bytes || f->stride % bytes) return 5;
    return 0;
}

static void read_input(int *da, int *db, int *a, int *b)
{
    int e1 = ((TakeFn)ENC1_TAKE)(), e2 = ((TakeFn)ENC2_TAKE)();
    (void)((TakeFn)BTN1_SHORT_TAKE)(); (void)((TakeFn)BTN2_SHORT_TAKE)(); (void)((TakeFn)BTN1_LONG_TAKE)();
    int p1 = ((PinFn)PIN_READ)(*(volatile int *)PIN_BTN1) == 0;     /* actief laag */
    int p2 = ((PinFn)PIN_READ)(*(volatile int *)PIN_BTN2) == 0;
    int pa = NC_UI_A_IS_ENC1 ? p1 : p2, pb = NC_UI_A_IS_ENC1 ? p2 : p1;
    /* ontdenderen: twee gelijke lezingen achter elkaar (>= 16 ms) */
    if (pa == (int)S.deb_a) S.a = (uint32_t)pa;
    if (pb == (int)S.deb_b) S.b = (uint32_t)pb;
    S.deb_a = (uint32_t)pa; S.deb_b = (uint32_t)pb;
    *da = (NC_UI_A_IS_ENC1 ? e1 : e2) * NC_UI_DIR_A;
    *db = (NC_UI_A_IS_ENC1 ? e2 : e1) * NC_UI_DIR_B;
    *a = (int)S.a; *b = (int)S.b;
}

static void present(uint32_t now, int boot)
{
    FbInfo *f = &S.info;
    uint32_t bytes = f->bpp / 8, size = f->stride * f->height;   /* buffer 2 = fb + size, zoals native */
    uint8_t *buf = f->framebuffer + S.back * size;
    VecFb fb = { buf, (int)f->width, (int)f->height, (int)(f->stride / bytes), (int)f->bpp, 0 };
    if (NC_SCREEN_TURNED) { fb.w = (int)f->height; fb.h = (int)f->width; fb.rot = 1; }   /* kwart slag: 320x240 paneel -> staand beeld */
    if (boot) vec_boot(&fb, now - S.boot_t0);
    else hcui_render(&S.ui, &fb, nc_hc_chain(), now);
    ((CleanFn)DCACHE_CLEAN)(buf, (int)size);
    int idx = (int)S.back;
    ctl(FB_PAN_DISPLAY, &idx);
    ctl(FB_WAIT_VSYNC, 0);
    nc_hc_screen[2]++; nc_hc_screen[7] = S.back;
    S.back ^= 1u; S.last_draw = now;
}

/* vervangt lv_timer_handler in de LVGL-taak; geeft de wachttijd in ms terug */
uint32_t nc_hc_ui_tick(void)
{
    uint32_t now = now_ms();
    nc_hc_screen[12]++;
    if (!S.started) { S.started = 1; S.t0 = now; }
    if (S.state == FAULT) return native_lvgl();
    if (S.state == WAIT) {
        if (now - S.t0 < NC_UI_GRACE_MS) return native_lvgl();
        uint32_t why = (uint32_t)takeover();
        if (!why) why = (uint32_t)quiet_native_display();
        if (why) return fault(why);
        S.state = ON; nc_hc_screen[0] = ON; S.boot_t0 = now; S.back = 1;
        hcui_init(&S.ui);
    }
    /* native LVGL-timers blijven lopen (alleen de weergave ligt stil) */
    uint32_t wait = native_lvgl();
    nc_hc_lvgl[0]++;
    if (wait > 16u) wait = 16u;
    int da, db, a, b;
    read_input(&da, &db, &a, &b);
    HcUiOut out;
    const Chain *c = nc_hc_chain();
    hcui_input(&S.ui, c, now, da, db, a, b, &out);
    for (int k = 0; k < out.n; k++) nc_hc_ui_cc(out.cc[k], out.val[k]);
    /* fase C: het presetscherm (A+B lang) bewaart (B) of laadt (A). De aanvraag gaat via
     * dezelfde wachtrij als de PC-recall: wij zetten alleen op/slot/verzoek, preset_apply
     * voert het uit in de audiotaak tussen twee blokken, dus nooit midden in een sample.
     * Eén aanvraag per tick; de UI doet er per druk maar één. */
    if (S.preset_save != S.ui.preset_save || S.preset_load != S.ui.preset_load) {
        int save = S.preset_save != S.ui.preset_save;
        S.preset_save = S.ui.preset_save; S.preset_load = S.ui.preset_load;
        nc_hc_preset_op = save ? 1u : 2u;
        nc_hc_preset_slot = (uint32_t)(S.ui.preset_slot ? S.ui.preset_slot - 1u : 0u);
        __asm__ volatile("" ::: "memory");
        nc_hc_preset_req++;
    }
    S.ui.preset_filled = (uint8_t)nc_hc_preset_filled;
    nc_hc_bypass = S.ui.bypass;
    nc_hc_screen[8] = S.ui.screen; nc_hc_screen[9] = S.ui.block;
    if (nc_octave_fault && S.ui.msg != S.msg) {
        /* "CPU LIMIT 97%" (eigen meting) of "CHAIN LIMIT 3X 81%" (native deadline gemist) */
        char *e = S.msg; const char *w = nc_octave_fault == 2 ? "CHAIN LIMIT " : "CPU LIMIT ";
        while (*w) *e++ = *w++;
        if (nc_octave_fault == 2) { e = put_u(e, nc_hc_load[3]); *e++ = 'X'; *e++ = ' '; }
        e = put_u(e, (nc_hc_load[2] + 5u) / 10u); *e++ = '%'; *e = 0;
        S.ui.msg = S.msg; S.ui.msg_until = 0xffffffffu; S.ui.dirty = 1;
    }
    {   /* afteltimer van de aan/uit-knop, met dezelfde schaal als de Livtra-UI (0x4001b026):
         * < 200 ms niets, daarna 0..1000 tot 1500 ms; daar zet de native code de pedal uit */
        uint32_t ms = nc_hc_pwr[0];
        uint16_t pp = S.ui.power_pm;
        S.ui.power_pm = (uint16_t)(ms < 200u ? 0u : ms > 1499u ? 1000u : (ms - 200u) * 1000u / 1300u);
        if (ms >= 200u && !S.ui.power_pm) S.ui.power_pm = 1;
        if (S.ui.power_pm != pp) S.ui.dirty = 1;            /* afteltimer: meteen tekenen */
        nc_hc_pwr[2] = S.ui.power_pm;
    }
    if (now - S.cpu_t >= 500u) {                        /* CPU-meter: 2x per seconde, in stappen van 5% */
        S.cpu_t = now;
        uint32_t pm = (nc_hc_load[0] + 25u) / 50u * 50u;
        S.ui.cpu_pm = (uint16_t)(pm ? pm : 1u);
    }

    /* SPL-dump (fase D1): één blok per ~32 ms, voortgang als melding */
    if (nc_hc_spl[0] == 1 || nc_hc_spl[5] != nc_hc_spl_req) {
        if (now - S.spl_t >= 30u) { S.spl_t = now; spl_step(); }
        char *e = S.spl_msg; const char *w = spl_tag == 'P' ? "PRESETS LEZEN " : spl_tag == 'E' ? "ENV LEZEN " : "SPL LEZEN ";
        while (*w) *e++ = *w++;
        e = put_u(e, nc_hc_spl[2] ? nc_hc_spl[1] * 100u / nc_hc_spl[2] : 0u); *e++ = '%'; *e = 0;
        S.ui.msg = S.spl_msg; S.ui.msg_until = now + 1500u; S.ui.dirty = 1;
    } else if (nc_hc_spl[0] >= 2 && S.spl_shown != nc_hc_spl[5]) {
        S.spl_shown = nc_hc_spl[5];
        S.ui.msg = nc_hc_spl[0] == 2 ? "LEZEN KLAAR" : "LEZEN FOUT"; S.ui.msg_until = now + 4000u; S.ui.dirty = 1;
    }
    /* fase C: preset bewaard of geladen, of een leeg slot */
    if (S.preset_shown != nc_hc_preset_done) {
        S.preset_shown = nc_hc_preset_done;
        char *e = S.preset_msg;
        const char *w = nc_hc_preset_state == 3u ? "PRESET LEEG" :
                        nc_hc_preset_state == 1u ? "PRESET BEWAARD" : "PRESET GELADEN";
        while (*w) *e++ = *w++;
        if (nc_hc_preset_state != 3u) { *e++ = ' '; e = put_u(e, nc_hc_preset_slot_now); }
        *e = 0;
        S.ui.msg = S.preset_msg; S.ui.msg_until = now + 2000u; S.ui.dirty = 1;
        /* A+B bewaart dan in hetzelfde slot als het laatst geladen/bewaarde */
        if (nc_hc_preset_slot_now >= 1u && nc_hc_preset_slot_now <= CHAIN_PRESET_SLOTS)
            S.ui.preset_slot = (uint8_t)nc_hc_preset_slot_now;
    }
    uint32_t since = now - S.last_draw;
    if (now - S.boot_t0 < VEC_BOOT_MS) {
        if (since >= 100u) present(now, 1);               /* opstartscherm: ~10 fps. Een frame kost ~11 ms;
                                                           * op 20 fps at het met een lopende klok de audio op */
    } else if (since >= 16u) {
        /* alleen tekenen als het beeld verandert. Een knop: meteen (tot ~60 fps). Alleen
         * beweging (sequencerstap, triggerlampje, MIDI): hoogstens UI_ANIM_MS. Een frame
         * kost ~20 ms CPU; bij een snelle klok tekende het scherm elke stap en duwde het de
         * audio over de grens (beta13: CPU LIMIT 108 %). */
        uint32_t sig = hcui_signature(&S.ui, c, now);
        if (S.ui.dirty || S.last_draw - S.boot_t0 < VEC_BOOT_MS || (sig != S.sig && since >= UI_ANIM_MS)) {
            S.sig = sig; present(now, 0);
        }
    }
    return wait;
}

/* ---- MIDI uit: de sequencer als drumcomputer op kanaal 10 ----
 * De audiotaak zet elke stap in een ring in de keten (mo_hits/mo_acc); hier, in de taak
 * enc_poll (elke ~8 ms, gewone taakcontext), gaan ze als noten naar buiten. De native
 * schrijver per poort komt uit 0x4001851a(poort) (0 = USB, 1 = BLE), net zoals de
 * native SysEx-verzender 0x4001854c hem gebruikt, onder dezelfde mutex. Note-off volgt
 * bij de volgende ronde (~8 ms later). */
#define MIDI_WRITER_FOR 0x4001851au   /* (poort) -> schrijffunctie(buf, len) of 0 */
#define MIDI_TX_MUTEX   0x30111650u   /* rt_mutex van de verzender */
#define MIDI_TX_MUTEX_ON 0x3011167cu  /* byte: mutex in gebruik */
#define RT_MUTEX_TAKE   0x4000c94cu
#define RT_MUTEX_RELEASE 0x4000ca56u
typedef void (*MidiWrFn)(const uint8_t *, uint32_t);
typedef MidiWrFn (*MidiWrForFn)(uint32_t);
typedef int (*MutexTakeFn)(void *, int32_t);
typedef int (*MutexRelFn)(void *);
volatile uint32_t nc_hc_midi_out[3];  /* noten aan, noten uit, rondes met iets te sturen */
static uint32_t mo_tail;
static uint8_t mo_off;                /* sporen waarvan de note-off nog moet */

static void midi_send(const uint8_t *b, uint32_t n)
{
    MidiWrFn usb = ((MidiWrForFn)MIDI_WRITER_FOR)(0u), ble = ((MidiWrForFn)MIDI_WRITER_FOR)(1u);
    int lock = *(volatile uint8_t *)MIDI_TX_MUTEX_ON;
    if (lock) ((MutexTakeFn)RT_MUTEX_TAKE)((void *)MIDI_TX_MUTEX, -1);
    if (usb) usb(b, n);
    if (ble && ble != usb) ble(b, n);
    if (lock) ((MutexRelFn)RT_MUTEX_RELEASE)((void *)MIDI_TX_MUTEX);
}

static void midi_out_poll(void)
{
    const Chain *c = nc_hc_chain();
    if (!c) return;
    uint8_t buf[3 * 2 * SEQ_TRACKS]; uint32_t n = 0;
    for (int k = 0; k < SEQ_TRACKS; k++)                  /* note-off van de vorige ronde */
        if (mo_off >> k & 1u) { buf[n++] = 0x80 | SEQ_MIDI_CH; buf[n++] = SEQ_GM_NOTE[k]; buf[n++] = 0; nc_hc_midi_out[1]++; }
    mo_off = 0;
    uint32_t h = c->mo_head;
    __asm__ volatile("" ::: "memory");
    if (h - mo_tail > 16u) mo_tail = h - 16u;             /* te ver achter: de oudste vallen weg */
    uint8_t hits = 0, acc = 0;
    for (; mo_tail != h; mo_tail++) { hits |= c->mo_hits[mo_tail % 16u]; acc |= c->mo_acc[mo_tail % 16u]; }
    for (int k = 0; k < SEQ_TRACKS; k++) if (hits >> k & 1u) {
        buf[n++] = 0x90 | SEQ_MIDI_CH; buf[n++] = SEQ_GM_NOTE[k];
        buf[n++] = (acc >> k & 1u) ? SEQ_VEL_ACCENT : SEQ_VEL_NORMAL; nc_hc_midi_out[0]++;
    }
    mo_off = hits;
    if (n) { midi_send(buf, n); nc_hc_midi_out[2]++; }
}

/* vervangt de native knoppendispatcher in de taak enc_poll. Na de overname lezen wij
 * de encoders en knoppen zelf; alleen de aan/uit-knop gaat, precies zoals native, door
 * naar de (onzichtbare) Livtra-UI, die de pedal uitzet. */
void nc_hc_enc_dispatch(void)
{
    if (S.state != ON) { ((VoidFn)ENC_DISPATCH)(); return; }
    midi_out_poll();
    uint32_t v = ((PwrMsFn)PWR_KEY_MS)() & 0xffffu;
    volatile uint16_t *prev = (volatile uint16_t *)PWR_KEY_PREV;
    if ((*prev | v) & 0xffffu) { ((PwrPostFn)PWR_KEY_POST)(v); nc_hc_pwr[1]++; }
    *prev = (uint16_t)v;
    nc_hc_pwr[0] = v;
}
