/* Resident APRS RX - see aprs.h.
 *
 * Demodulator ported verbatim from the overlay app App/apps/aprsrx/aprsrx_app.c
 * (Armel F4HWN, Apache-2.0): DC removal, 1625 Hz band-pass, 1200/2200 Hz sliding
 * correlators over one bit, per-tone AGC, 3 slicers each with its DPLL, NRZI,
 * HDLC and FCS. The front-end init state and the two cosine tables, read from
 * the overlay assets there, are baked here as constants (gen_assets.py:
 * 127*cos(2 pi f n / 9600)).
 *
 * Falcon: the PA4 capture and its 9.6 kHz timer are those of the loader and of the POCSAG pager
 * (app_overlay.c, app/pager.c), the RX buffers borrow Spectre's scan tables, an ACK goes out only
 * on the frequency its message came in on.
 *
 * Every frame goes to the APRS log in the external flash; the APRS RX overlay
 * app shows it (aprs_ctl, API level 5) and runs this demodulator while it is
 * open: one demodulator, one store.
 *
 * With overlay apps, a compact scheduler ported from the UV-K10 Pro also flags
 * direct messages, queues their ACK (AprsAk) and keeps the paged APRS app's
 * beacon interval (AprsBn); the APRS app, loaded silently, builds and sends
 * each frame.
 */
#include "app/aprs.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "py32f0xx.h"
#include "driver/bk4819.h"
#include "driver/py25q16.h"
#include "settings.h"
#include "functions.h"
#include "misc.h"
#include "driver/backlight.h"
#include "driver/gpio.h"
#include "helper/battery.h"
#include "radio.h"
#include "apps/app_api.h"
#include "apps/app_overlay.h"
#include "apps/aprs_profile.h"
#include "app/pager.h"
#include "app/app.h"
#ifdef ENABLE_FMRADIO
#include "app/fm.h"
#endif


/* ---- sampling ---- */
#define FS              9600u
#define DUP_MS          1000u              /* the same frame from another slicer */
#define RING_SZ         512u               /* power of two, ~53 ms of 9.6 kHz samples:
                                              longer than a typical sector erase (35 ms) */

/* ---- demodulator (aprsrx test/model_rx.py, class Demod) ---- */
#define BP_B0       5356
#define BP_A1     (-10714)
#define BP_A2       5673
#define AGC_ATT     5
#define AGC_DEC     10
#define PK_MIN      16
#define PLL_STEP    8192
#define PLL_CTR     36864
#define PLL_SHIFT   2
#define NSL         3
#define PRE_BITS    24u

/* ---- AX.25 ---- */
#define FRAME_MAX   330u
#define FRAME_MIN   18u
#define FCS_GOOD    0xF0B8u

/* ---- APRS log: two 4 KiB sectors of the external flash, right below the
 * lowest page of the app pool (0x18A000). ---- */
#define LOG_BASE    0x188000u
#define LOG_SECTOR  0x1000u
#define LOG_TAG     8u                     /* start word + done word */
#define LOG_FREE    0xFFFFFFFFu            /* an erased word */
#define LOG_MARK    0xA5u                  /* top byte of a start word */
#define LOG_ALL     0xFFFFu                /* log_walk: count every frame */

_Static_assert(LOG_BASE + 2u * LOG_SECTOR == APP_POOL_HIGH_BASE &&
               2u * LOG_SECTOR == APP_APRS_LOG_SIZE,
               "the APRS log ends where the app pool's lowest page starts");
_Static_assert(FRAME_MAX == APP_APRS_FRAME_MAX, "app_aprs_frame_t holds a whole frame");

/* ---- baked front-end init (overlay DEMOD_INIT / COS1200 / COS2200) ---- */
static const int8_t COS1200[8]  = { 127, 90, 0, -90, -127, -90, 0, 90 };
static const int8_t COS2200[48] = {
     127,  17,-123, -49, 110,  77, -90,-101,  64, 117, -33,-126,
       0, 126,  33,-117, -63, 101,  90, -77,-110,  49, 123, -17,
    -127, -17, 123,  49,-110, -77,  90, 101, -64,-117,  33, 126,
       0,-126, -33, 117,  63,-101, -90,  77, 110, -49,-123,  17,
};

/* the front end shared by the slicers */
typedef struct {
    int32_t  dc;
    int32_t  x1, x2, y1, y2;
    int32_t  im, qm, is, qs;
    int32_t  pm, ps;
    uint32_t r, ks;
    int16_t  ring[8][4];
    int8_t   cm[8], cs[48];
} dem_t;

/* one slicer: decision weights, DPLL, NRZI, HDLC */
typedef struct {
    int32_t  dprev, phase;
    uint16_t n, crc;
    uint8_t  wa, wb, last;
    uint8_t  sr, ones, byte, nb;
    uint8_t  inframe, hdr;
    uint8_t  bits;
    bool     pre;
    uint8_t  buf[FRAME_MAX];
} sl_t;

/* ---- module state ----
 * The big buffers (2264 bytes) take no RAM of their own: every RX start rebuilds them.
 *   in the background  Spectre's disposable scan tables (.app_scratch, as the POCSAG pager's page):
 *                      RX stops before Spectre, a VFO scan or ML WATCH starts and while the pager
 *                      watches a VFO. The state above and below them (Full Watch's VFOs, the pager's,
 *                      the SGL SCOPE's, ML WATCH's) is not touched;
 *   in the APRS app    the lowest RAM an app's stack may borrow, the farthest from it: that state
 *                      is loaded again after any app.
 * The frames themselves are in the flash log, out of reach. */
typedef struct {
    dem_t             dem;              /* persistent demod front-end */
    sl_t              sl[NSL];
    volatile uint16_t ring[RING_SZ];    /* TIM14 ISR -> aprs_drain */
} aprs_ram_t;
_Static_assert(sizeof(aprs_ram_t) == APRS_RAM_SIZE, "the linker script checks this size");

extern uint32_t __app_stack_floor[], __app_scratch_start[]; /* the linker script */
static aprs_ram_t *s_buf = (aprs_ram_t *)(void *)__app_scratch_start;
#define s_ram (*s_buf)

static uint32_t aprs_ms(void) { return gGlobalSysTickCounter * 10u; }

/* ---- background sampler state (TIM14 ISR at FS Hz -> ring -> aprs_drain) ---- */
bool gAprsRxActive   = false;          /* drives power-save suppression + main-loop BgPoll */
#define gAprsAutoListen ((gAprsOptions & APRS_OPT_LISTEN) != 0u)

static bool              s_held;       /* an overlay app runs (APRS_Suspend) */
static volatile uint16_t s_head;       /* ISR writes */
static uint16_t          s_tail;       /* aprs_drain reads */

/* The last frame logged, to drop the copy another slicer gives of it. */
static uint16_t s_rx;                  /* frames logged since power-on */
static uint16_t s_seen;                /* s_rx at APRS RX's last poll: the frames
                                          after it are unread (status bar) */
static uint16_t s_message_rx;           /* sequence of the newest direct message */
static uint8_t  s_message_ack;          /* its ackNN ID, or 0 for the newest frame */
static bool     s_message_unread;       /* it has not been opened in APRS RX */
static uint16_t s_last_n, s_last_fcs;
static uint32_t s_last_ms;

static uint32_t s_beacon_freq;       /* AprsBn: its beacon goes out on this TX frequency only */
uint8_t gAprsOptions;               /* APRS_OPT_* (settings.h) */

static void rx_message(const uint8_t *buf, uint16_t n, uint16_t fcs);
static void tx_init(void);
static void tx_beacon_rearm(void);
static void tx_ack_cancel(void);
static uint8_t tx_app_slot(void);
static void tx_beacon_tick(void);
static void tx_poll(void);

static inline void aprs_push(uint16_t v)
{
    uint16_t h = s_head;
    s_ram.ring[h & (RING_SZ - 1u)] = v;
    s_head = (uint16_t)(h + 1u);
}

/* The transmitter runs, or the POCSAG pager watches a VFO (it needs the same RAM, the same timer
 * and the receiver set up for data), or the FM radio plays: no APRS then. While an app runs, only
 * the first counts (the pager is stopped, its state under the app's stack). */
static bool aprs_busy_elsewhere(void)
{
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return true;
    if (s_held)
        return false;
#ifdef ENABLE_FMRADIO
    if (gFmRadioMode)
        return true;
#endif
    return PAGER_Awake();
}

/* front-end + slicer init */
static void aprs_demod_init(void)
{
    for (uint8_t k = 0; k < NSL; k++) {
        sl_t *m = &s_ram.sl[k];
        for (unsigned b = 0; b < sizeof *m; b++) ((uint8_t *)m)[b] = 0;
    }
    s_ram.sl[0].wa = 2; s_ram.sl[0].wb = 3;
    s_ram.sl[1].wa = 1; s_ram.sl[1].wb = 1;
    s_ram.sl[2].wa = 3; s_ram.sl[2].wb = 2;
    for (unsigned b = 0; b < sizeof s_ram.dem; b++) ((uint8_t *)&s_ram.dem)[b] = 0;
    s_ram.dem.dc = 2048 << 4;
    s_ram.dem.pm = 64; s_ram.dem.ps = 64;
    for (uint8_t k = 0; k < 8u; k++)  s_ram.dem.cm[k] = COS1200[k];
    for (uint8_t k = 0; k < 48u; k++) s_ram.dem.cs[k] = COS2200[k];
}

/* 9.6 kHz tick (TIM14_IRQHandler, app/pager.c): the conversion the last one started, into the ring. */
void APRS_Sample(uint16_t adc)
{
    aprs_push(adc);
}

/* ---- the APRS log ----
 * Two sectors, newest frames last, shown newest first. A sector starts with
 * its generation, programmed right after its erase: of two sectors, the one
 * with the higher generation is the newest, the other one is full. Then come
 * the frames, one after the other, each in a place of its own size: a start
 * word (LOG_MARK in the top byte, -RSSI in dBm, the frame bytes with their
 * FCS in the low half), a done word, the bytes (rounded up to 4). The start
 * word is programmed first, so the place after the last one started is always
 * blank; then the bytes; the done word (0) last, so a frame a switch-off cut
 * short is skipped. When the next frame does not fit in the newest sector, it
 * erases the other one, which becomes the newest: the frames it held, the
 * oldest, are dropped. As rec_log (app_overlay.c) does, every erase and program
 * goes straight to the flash, never through the sector cache, which is the
 * RAM an overlay app runs from: the app writes here through aprs_ctl. The log
 * lies above the config banks, where physical and mapped addresses agree. */
static struct {
    uint32_t cur;          /* the newest sector; 0: none written yet */
    uint32_t gen;          /* its generation                         */
    uint16_t used;         /* its bytes used: where the next frame goes */
    uint16_t count;        /* complete frames in the newest sector   */
    uint16_t count_old;    /* complete frames in the other one       */
} s_log;

static uint32_t log_other(uint32_t sector)
{
    return sector == LOG_BASE ? LOG_BASE + LOG_SECTOR : LOG_BASE;
}

/* Walk a sector from its first place: the complete frames before the n-th one
 * (LOG_ALL: all of them), *off where the walk stopped, at that frame or at the
 * first blank place. A word that is neither blank nor a start word ends the
 * sector (*off = LOG_SECTOR): nothing is ever programmed over it. */
static uint16_t log_walk(uint32_t sector, uint16_t n, uint32_t *off)
{
    uint32_t o = 4u;
    uint16_t done = 0;
    while (o + LOG_TAG <= LOG_SECTOR) {
        uint32_t tag[2];
        PY25Q16_ReadBuffer(sector + o, tag, sizeof tag);
        if (tag[0] == LOG_FREE)
            break;
        const uint32_t len = tag[0] & 0xFFFFu;
        if ((tag[0] >> 24) != LOG_MARK || len < FRAME_MIN || len > FRAME_MAX) {
            o = LOG_SECTOR;
            break;
        }
        if (tag[1] == 0u) {
            if (done == n)
                break;
            done++;
        }
        o += LOG_TAG + ((len + 3u) & ~3u);
    }
    *off = o;
    return done;
}

static void log_open(void)
{
    uint32_t other = 0;
    s_log.cur = 0;
    for (uint32_t s = LOG_BASE; s < LOG_BASE + 2u * LOG_SECTOR; s += LOG_SECTOR) {
        uint32_t gen;
        PY25Q16_ReadBuffer(s, &gen, sizeof gen);
        if (gen == LOG_FREE)
            continue;
        if (s_log.cur && gen < s_log.gen) {
            other = s;
            continue;
        }
        other     = s_log.cur;
        s_log.cur = s;
        s_log.gen = gen;
    }
    s_log.count = s_log.count_old = 0;
    if (s_log.cur) {
        uint32_t off;
        s_log.count = log_walk(s_log.cur, LOG_ALL, &off);
        s_log.used  = (uint16_t)off;
        if (other)
            s_log.count_old = log_walk(other, LOG_ALL, &off);
    }
}

/* One frame, FCS included. Three page programs (about 1.5 ms); a sector erase
 * first when the newest sector is full (35 ms typically, 300 ms at worst). */
static void log_append(const uint8_t *buf, uint16_t n, int16_t rssi)
{
    const uint32_t place = LOG_TAG + ((n + 3u) & ~3u);
    if (!s_log.cur || s_log.used + place > LOG_SECTOR) {
        const uint32_t s = log_other(s_log.cur);
        s_log.count_old = s_log.cur ? s_log.count : 0u;
        s_log.gen++;
        PY25Q16_EraseRaw(s);
        PY25Q16_ProgramRaw(s, &s_log.gen, sizeof s_log.gen);
        s_log.cur   = s;
        s_log.count = 0;
        s_log.used  = 4u;
    }
    const uint32_t a = s_log.cur + s_log.used;
    const uint32_t level = rssi < 0 ? (uint32_t)(-rssi) & 0xFFu : 0u;
    const uint32_t tag[2] = { ((uint32_t)LOG_MARK << 24) | (level << 16) | n, 0u };
    PY25Q16_ProgramRaw(a, &tag[0], sizeof tag[0]);
    PY25Q16_ProgramRaw(a + LOG_TAG, buf, n);
    PY25Q16_ProgramRaw(a + 4u, &tag[1], sizeof tag[1]);
    s_log.count++;
    s_log.used = (uint16_t)(s_log.used + place);
}

/* ---- demodulator (verbatim from aprsrx_app.c) ---- */
static bool callChar(uint8_t c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' '; }

static bool isUI(const uint8_t *f, uint16_t n)
{
    uint16_t end = (uint16_t)(n - 2u), e = 13;
    while (!(f[e] & 1u) && e + 7u < end) e += 7;
    return (f[e] & 1u) && e + 2u < end && f[e + 1] == 0x03u && f[e + 2] == 0xF0u;
}

/* A good frame from a slicer: logged unless another slicer just gave it (the
 * same length and FCS within DUP_MS). */
static void accept(const sl_t *m)
{
    const uint16_t n   = m->n;
    const uint16_t fcs = (uint16_t)(m->buf[n - 2u] | (m->buf[n - 1u] << 8));
    const uint32_t t   = aprs_ms();
    if (!(s_rx && n == s_last_n && fcs == s_last_fcs && t - s_last_ms < DUP_MS)) {
        log_append(m->buf, n, BK4819_GetRSSI_dBm());   /* while the carrier is still up */
        s_message_ack = 0u;             /* rx_message sets it for a direct ACK */
        rx_message(m->buf, n, fcs);     /* direct-message alert + optional ACK */
        s_last_n   = n;
        s_last_fcs = fcs;
        s_rx++;
    }
    s_last_ms = t;
}

__attribute__((noinline))
static void hdlcBit(sl_t *m, uint8_t b)
{
    if (m->bits < 255u) m->bits++;
    m->sr = (uint8_t)((m->sr >> 1) | (b << 7));
    if (m->sr == 0x7Eu) {
        bool ok = m->inframe && m->n >= FRAME_MIN && m->crc == FCS_GOOD && isUI(m->buf, m->n);
        m->pre  = m->bits == 8u;
        m->bits = 0;
        if (ok) accept(m);
        m->inframe = 1; m->hdr = 1; m->n = 0; m->crc = 0xFFFFu;
        m->ones = m->byte = m->nb = 0;
        return;
    }
    if (b) {
        if (++m->ones > 6u) { m->ones = 7; m->inframe = 0; return; }
    } else {
        if (m->ones == 5u) { m->ones = 0; return; }
        m->ones = 0;
    }
    if (!m->inframe) return;
    m->byte |= (uint8_t)(b << m->nb);
    if (++m->nb == 8u) {
        if (m->n < FRAME_MAX) {
            uint16_t c = m->crc ^ m->byte;
            for (uint8_t i = 0; i < 8u; i++) c = (c & 1u) ? (uint16_t)((c >> 1) ^ 0x8408u) : (uint16_t)(c >> 1);
            m->crc = c;
            if (m->n < 6u && ((m->byte & 1u) || !callChar((uint8_t)(m->byte >> 1)))) m->hdr = 0;
            m->buf[m->n++] = m->byte;
        } else m->inframe = 0;
        m->byte = m->nb = 0;
    }
}

static int32_t mag(int32_t i, int32_t q)
{
    if (i < 0) i = -i;
    if (q < 0) q = -q;
    if (i < q) { int32_t t = i; i = q; q = t; }
    return i + (q >> 2) + (q >> 3);
}

__attribute__((noinline))
static int32_t tone(int32_t i, int32_t q, int32_t *pk)
{
    int32_t mt = mag(i, q), p = *pk;
    p += mt > p ? (mt - p) >> AGC_ATT : -(p >> AGC_DEC);
    if (p < PK_MIN) p = PK_MIN;
    *pk = p;
    return mt;
}

static void front(dem_t *m, int32_t adc, int32_t *a, int32_t *b)
{
    m->dc += ((adc << 4) - m->dc) >> 6;
    int32_t x = adc - (m->dc >> 4);
    int32_t y = (BP_B0 * (x - m->x2) - BP_A1 * m->y1 - BP_A2 * m->y2) >> 14;
    m->x2 = m->x1; m->x1 = x; m->y2 = m->y1; m->y1 = y;

    int16_t *o = m->ring[m->r];
    uint32_t k = m->ks + 12u; if (k >= 48u) k -= 48u;
    int32_t p;
    p = (y * m->cm[m->r]) >> 8;             m->im += p - o[0]; o[0] = (int16_t)p;
    p = (y * m->cm[(m->r + 6u) & 7u]) >> 8; m->qm += p - o[1]; o[1] = (int16_t)p;
    p = (y * m->cs[m->ks]) >> 8;            m->is += p - o[2]; o[2] = (int16_t)p;
    p = (y * m->cs[k]) >> 8;                m->qs += p - o[3]; o[3] = (int16_t)p;
    m->r = (m->r + 1u) & 7u;
    if (++m->ks >= 48u) m->ks = 0;

    int32_t mm = tone(m->im, m->qm, &m->pm), ms = tone(m->is, m->qs, &m->ps);
    *a = mm * m->ps;
    *b = ms * m->pm;
}

static void slice(sl_t *m, int32_t a, int32_t b)
{
    int32_t d = a * m->wa - b * m->wb;
    m->phase += PLL_STEP;
    if ((d > 0) != (m->dprev > 0)) m->phase += (PLL_CTR - m->phase) >> PLL_SHIFT;
    m->dprev = d;
    if (m->phase >= 65536) {
        m->phase -= 65536;
        uint8_t lv = d > 0;
        hdlcBit(m, lv == m->last);
        m->last = lv;
    }
}

/* Drain the sample ring through the demodulator. Past an overrun (a sector
 * erase longer than the ring) the oldest samples are gone: skip to the
 * RING_SZ newest instead of decoding a ring the ISR has lapped. */
static void aprs_drain(void)
{
    const uint16_t head = s_head;           /* volatile snapshot */
    if ((uint16_t)(head - s_tail) > RING_SZ)
        s_tail = (uint16_t)(head - RING_SZ);
    while (s_tail != head) {
        int32_t adc = (int32_t)s_ram.ring[s_tail & (RING_SZ - 1u)];
        s_tail = (uint16_t)(s_tail + 1u);
        int32_t a, b;
        front(&s_ram.dem, adc, &a, &b);
        for (uint8_t k = 0; k < NSL; k++) slice(&s_ram.sl[k], a, b);
    }
}

/* ---- background RX: start / stop / poll ---- */

/* Arm continuous Bell 202 RX on the current VFO/channel. PA4 audio is captured
 * by the TIM14 ISR at FS Hz into the ring; aprs_drain() runs the demodulator,
 * from the main loop (APRS_BgPoll) or from the APRS RX app (aprs_ctl). */
static void aprs_rx_start(void)
{
    if (gAprsRxActive)
        return;

    s_buf = (aprs_ram_t *)(void *)(s_held ? __app_stack_floor : __app_scratch_start);
    aprs_demod_init();
    s_head = s_tail = 0;

    app_af_timer_open();
    gAprsRxActive = true;
}

/* Stop background RX and give PA4 / the ADC / DAC back to the firmware. */
void APRS_RxStop(void)
{
    if (!gAprsRxActive)
        return;
    app_af_timer_close();
    gAprsRxActive = false;
}

/* An overlay app runs: it may capture PA4 itself (API level 3) and the main
 * loop stops, so stop sampling for the duration instead of racing the app for
 * ADC1 conversions; its stack may also take the RX buffers (s_ram). The APRS
 * RX app restarts RX itself (aprs_ctl). */
void APRS_Suspend(void)
{
    s_held = true;
    APRS_RxStop();
    /* Look the APRS slot up here if it changed, not under the app's stack when
     * a direct message comes in: no slot changes while an app runs. */
    (void)tx_app_slot();
}

/* The app returned: the main loop re-arms RX if AprsRx is on. RX the APRS RX
 * app started ends with it otherwise. */
void APRS_Resume(bool rearm_beacon)
{
    APRS_RxStop();                          /* its buffers under the app's stack; the main loop starts it again */
    s_held = false;
    if (rearm_beacon)
        tx_beacon_rearm();                /* its timer/config may have changed */
    gUpdateStatus = true;                   /* APRS RX may have read the unread frames */
}

static uint8_t SETTINGS_FetchAprsOptions(void)
{
    uint8_t rec[2];
    PY25Q16_ReadBuffer(APRS_SETTING_ADDR, rec, sizeof(rec));
    return rec[1] == APRS_SETTING_MAGIC ? rec[0] & APRS_OPT_MASK : 0u;
}

static void SETTINGS_SaveAprsOptions(uint8_t options)
{
    const uint8_t rec[2] = { options, APRS_SETTING_MAGIC };
    PY25Q16_WriteBuffer(APRS_SETTING_ADDR, rec, sizeof(rec), false);
}

/* Saved options (SETTINGS_FetchAprsOptions, APRS_SETTING_ADDR): all off
 * when the marker is missing, as listening keeps the radio out of power
 * save. The options live in the settings sector of the active
 * config bank: read at boot, and again when a config bank is applied without
 * a reboot (SetCfg). */
void APRS_LoadSetting(void)
{
    gAprsOptions = SETTINGS_FetchAprsOptions();
    PY25Q16_ReadBuffer(APRS_BEACON_FREQ_ADDR, &s_beacon_freq, sizeof(s_beacon_freq));
    if (!gAprsAutoListen)
        APRS_RxStop();    /* ON starts from the main loop (APRS_BgPoll) */
    if (!(gAprsOptions & APRS_OPT_ACK))
        tx_ack_cancel();
    tx_beacon_rearm();
}

/* Then find the newest frames in the log. */
__attribute__((noinline)) void APRS_Init(void)
{
    tx_init();
    APRS_LoadSetting();
    log_open();
}

/* The menu: APRS_OPT_* saved and applied now (AprsRx starts from the main loop). AprsBn takes the
 * frequency of the VFO that transmits; ON chosen again takes the new one. */
__attribute__((noinline)) void APRS_SetOption(uint8_t option, bool on)
{
    if (on && option == APRS_OPT_BEACON)
        PY25Q16_WriteBuffer(APRS_BEACON_FREQ_ADDR, &gTxVfo->pTX->Frequency, sizeof(uint32_t), false);
    SETTINGS_SaveAprsOptions(on ? gAprsOptions | option : gAprsOptions & (uint8_t)~option);
    APRS_LoadSetting();
}

/* Drain the sample ring and run the demodulator. Call once per main loop. */
__attribute__((noinline)) void APRS_BgPoll(void)
{
    if (s_held)                             /* never grab PA4/DAC under an app */
        return;

    tx_beacon_tick();
    if (aprs_busy_elsewhere() || !gAprsAutoListen) {
        APRS_RxStop();
    } else {
        aprs_rx_start();                    /* listen on the current VFO without a key press */
        /* Every retune (dual watch, a menu, the end of a transmission) and some beeps leave the AF
         * output muted until the squelch opens: PA4 would be silent for a weak station, for one
         * without the VFO's CTCSS, and for the start of any frame. The speaker's amplifier is off. */
        if (!gEnableSpeaker && gCurrentFunction == FUNCTION_FOREGROUND && gRxVfo->Modulation == MODULATION_FM &&
            (BK4819_ReadRegister(BK4819_REG_47) >> 8 & 0xFu) != BK4819_AF_FM)
            BK4819_SetAF(BK4819_AF_FM);
        const uint16_t rx = s_rx;
        aprs_drain();
        if (s_rx != rx)
            gUpdateStatus = true;           /* unread count / direct-message badge */
    }
    tx_poll();
}

/* A slicer is busy inside a preamble (two back-to-back flags, then 3 bytes) or
 * a frame whose first bytes look like a callsign: noise is busy ~4 % of the time. */
bool APRS_IsBusy(void)
{
    if (!gAprsRxActive)
        return false;
    for (uint8_t k = 0; k < NSL; k++) {
        const sl_t *m = &s_ram.sl[k];
        if ((m->pre && m->bits < PRE_BITS) || (m->inframe && m->n && m->hdr))
            return true;
    }
    return false;
}

/* ================= compact resident APRS scheduler ========================
 * Detection, one ACK descriptor, channel access and beacon timing stay in the
 * MCU. The paged APRS app is loaded silently for frame construction and AFSK
 * keying, so its codec and modem are not duplicated in internal flash. */
#define TX_CLEAR_MS        300u
#define TX_SLOT_MS         100u
#define TX_RETRY_MS        5000u
#define TX_CONFIG_POLL_MS  5000u
#define TX_ACK_REPEAT_MS   30000u
#define TX_ACK_EXPIRE_MS   30000u
#define TX_PERSIST         63u       /* one chance in four per clear slot */

static struct {
    uint32_t beacon_due, config_due, channel_due, ack_expires, last_ack_ms, ack_freq;
    uint16_t interval_s, last_ack_fcs, ack_fcs;
    uint8_t  app_slot, app_revision;
    uint8_t  ack_source[7], ack_id[5];
    uint8_t  ack_id_len, worker_kind;
    bool     beacon_armed, beacon_pending, ack_pending;
    bool     worker_taken, worker_sent, power_save_wake;
} s_tx;

_Static_assert(sizeof(s_tx) <= 52u,
               "resident APRS scheduler state exceeded its normal-BSS budget");

static void tx_ack_cancel(void)
{
    s_tx.ack_pending = false;
    s_tx.ack_id_len = 0u;
}

/* A due job may wake only the radio out of power-save. Keep the LCD/backlight
 * state untouched, then put the BK4819 back to sleep after the attempt. User
 * input reloads gBatterySaveCountdown_10ms and thereby cancels our ownership,
 * so we never put the radio back to sleep underneath the operator. */
static void tx_power_save_restore(void)
{
    if (!s_tx.power_save_wake)
        return;
    s_tx.power_save_wake = false;
    if (gCurrentFunction == FUNCTION_FOREGROUND)
        FUNCTION_Select(FUNCTION_POWER_SAVE);
}

/* Slot of the installed APRS app, large enough for the station store; 0xFF if
 * none. The headers are read again only after a slot changed. Cached slot
 * number only: profile bytes are always read live, so APRS Edit takes effect
 * when it returns without a resident profile cache. Not inlined: the header
 * stays off the already nested direct-message stack. */
__attribute__((noinline))
static uint8_t tx_app_slot(void)
{
    const uint8_t revision = APP_SlotRevision();
    if (s_tx.app_revision == revision)
        return s_tx.app_slot;

    s_tx.app_revision = revision;
    s_tx.app_slot = 0xFFu;
    for (uint8_t slot = 0; slot < APP_SLOT_COUNT; slot++) {
        app_header_t h;
        if (APP_ValidateSlot(slot, &h) == APP_OK &&
            !memcmp(h.name, APRS_APP_NAME, sizeof(APRS_APP_NAME)) &&
            h.asset_size >= APRS_STORE_ASSET_OFFSET + APRS_STORE_LEN) {
            s_tx.app_slot = slot;
            break;
        }
    }
    return s_tx.app_slot;
}

static bool tx_permitted(void)
{
    if (gPttIsPressed || GPIO_IsPttPressed() ||
        gCurrentFunction != FUNCTION_FOREGROUND ||
        SerialConfigInProgress())
        return false;
    if (TX_freq_check(gTxVfo->pTX->Frequency) != 0)
        return false;
    if (gBatteryDisplayLevel == 0u || gBatteryDisplayLevel > 6u)
        return false;
    if (gTxVfo->Modulation != MODULATION_FM)
        return false;
    return true;
}

static bool tx_store_config(uint8_t cfg[APRS_TX_CFG_LEN])
{
    const uint8_t slot = tx_app_slot();
    if (slot >= APP_SLOT_COUNT)
        return false;
    const uint32_t store = APP_SLOT_BASE(slot) + APP_ASSET_OFFSET +
                           APRS_STORE_ASSET_OFFSET;
    uint32_t magic;
    PY25Q16_ReadBuffer(store, &magic, sizeof(magic));
    if (magic != APRS_PROFILE_MAGIC)
        return false;
    PY25Q16_ReadBuffer(store + APRS_STORE_CONFIG, cfg, APRS_TX_CFG_LEN);
    return cfg[0] == APRS_TX_CFG_MAGIC;
}

/* While an app runs, the main loop does not follow the squelch: read it. */
static bool tx_channel_busy(void)
{
    return (s_held ? (BK4819_ReadRegister(BK4819_REG_0C) & 2u) != 0u : FUNCTION_IsRx()) ||
           APRS_IsBusy();
}

/* Channel access: clear for TX_CLEAR_MS, then one chance in four per slot. */
static bool tx_channel_ready(uint32_t now)
{
    if (tx_channel_busy()) {
        s_tx.channel_due = now + TX_CLEAR_MS;
        return false;
    }
    if ((int32_t)(now - s_tx.channel_due) < 0)
        return false;
    if (((BK4819_ReadRegister(BK4819_REG_67) ^ (uint16_t)now) & 0xFFu) > TX_PERSIST) {
        s_tx.channel_due = now + TX_SLOT_MS;
        return false;
    }
    return true;
}

/* Too old, or the VFO that transmits is not (dual watch), or no more, on the message's frequency. */
static void tx_ack_expire(uint32_t now)
{
    if (s_tx.ack_pending && ((int32_t)(now - s_tx.ack_expires) >= 0 ||
                             gTxVfo->pRX->Frequency != s_tx.ack_freq))
        tx_ack_cancel();
}

/* The pending ACK is on the air, or handed to the app that sends it. */
static void tx_ack_done(uint32_t now)
{
    s_tx.ack_pending = false;
    s_tx.last_ack_fcs = s_tx.ack_fcs;
    s_tx.last_ack_ms = now;
}

static int32_t tx_fill_job(app_aprs_tx_job_t *job, uint8_t kind)
{
    memset(job, 0, sizeof(*job));
    job->kind = kind;
    if (kind == APP_APRS_TX_JOB_ACK) {
        job->id_len = s_tx.ack_id_len;
        memcpy(job->source, s_tx.ack_source, sizeof(job->source));
        memcpy(job->id, s_tx.ack_id, sizeof(job->id));
    }
    return (int32_t)sizeof(*job);
}

static void tx_poll(void)
{
    const uint32_t now = aprs_ms();
    tx_ack_expire(now);
    const bool ack = s_tx.ack_pending;
    /* A beacon due while the VFO is elsewhere waits: one goes out once it is back. */
    if (!ack && (!s_tx.beacon_pending || gTxVfo->pTX->Frequency != s_beacon_freq)) {
        tx_power_save_restore();
        return;
    }

    /* Battery-save/SetOff leave the CPU scheduler alive but put the BK4819 in
     * FUNCTION_POWER_SAVE. Wake it just long enough to observe a clear channel
     * and run the worker; unlike a key press this does not wake the display.
     * After a refusal, stay asleep until the retry is due: waking at once would
     * toggle the radio in every main pass and never open its receive window. */
    if (gCurrentFunction == FUNCTION_POWER_SAVE) {
        if ((int32_t)(now - s_tx.channel_due) < 0)
            return;
        s_tx.power_save_wake = true;
        FUNCTION_Select(FUNCTION_FOREGROUND);
        /* FUNCTION_Select(FOREGROUND) deliberately preserves the expired
         * battery-save timer. Keep zero as our wake-ownership marker; a key,
         * PTT or real RX reloads it through the ordinary firmware paths. */
        gBatterySaveCountdown_10ms = 0u;
        gSchedulePowerSave = false;
        s_tx.channel_due = now + TX_CLEAR_MS;
        return;
    }
    if (s_tx.power_save_wake &&
        (gBatterySaveCountdown_10ms || gPttIsPressed || GPIO_IsPttPressed()))
        s_tx.power_save_wake = false;       /* the operator owns this wake now */
    if (s_tx.power_save_wake && FUNCTION_IsRx()) {
        s_tx.channel_due = now + TX_CLEAR_MS;
        return;                             /* receive first, transmit after clear */
    }

    if (!tx_permitted()) {
        tx_power_save_restore();
        s_tx.channel_due = now + TX_RETRY_MS;
        return;
    }
    if (!tx_channel_ready(now))
        return;

    /* The loader refuses an empty slot, and a visible-only build, which would
     * open its UI and wait instead of returning after one frame: nothing was
     * sent then, and the job is retried like any other refusal. */
    s_tx.worker_kind = ack ? APP_APRS_TX_JOB_ACK : APP_APRS_TX_JOB_BEACON;
    s_tx.worker_taken = false;
    s_tx.worker_sent = false;
    const uint8_t rc = APP_RunSilentService(tx_app_slot());
    const bool sent = rc == APP_OK && s_tx.worker_taken && s_tx.worker_sent;
    s_tx.worker_kind = 0u;
    tx_power_save_restore();
    if (!sent) {
        /* CRC/profile/radio refusal: retain the job. ACK expiry and the normal
         * beacon cadence bound retries; never relaunch in every main pass. */
        s_tx.channel_due = aprs_ms() + TX_RETRY_MS;
        return;
    }
    if (ack) {
        tx_ack_done(now);
    } else {
        s_tx.beacon_pending = false;
    }
    s_tx.channel_due = aprs_ms() + TX_CLEAR_MS;
}

static uint16_t tx_beacon_interval(void)
{
    static const uint8_t minutes[APRS_TX_INTERVAL_COUNT] = { 0u, 1u, 5u, 15u, 30u, 60u };
    uint8_t cfg[APRS_TX_CFG_LEN];
    if (!tx_store_config(cfg))
        return 0u;
    const uint8_t index = cfg[APRS_TX_CFG_INTERVAL];
    if (index >= APRS_TX_INTERVAL_COUNT)
        return 0u;
    return (uint16_t)minutes[index] * 60u;
}

static void tx_beacon_rearm(void)
{
    s_tx.beacon_armed = false;
    s_tx.beacon_pending = false;
    s_tx.config_due = aprs_ms();          /* read the interval at the next tick */
}

void APRS_AppSlotsChanged(void)
{
    /* Stay invalid even if the 8-bit slot revision wrapped back to the value
     * cached before a batch update. */
    s_tx.app_revision = (uint8_t)~APP_SlotRevision();
}

static void tx_init(void)
{
    APRS_AppSlotsChanged();                  /* no slot looked up yet */
    tx_beacon_rearm();
}

static void tx_beacon_tick(void)
{
    if (!(gAprsOptions & APRS_OPT_BEACON)) {
        tx_beacon_rearm();
        return;
    }

    const uint32_t now = aprs_ms();
    /* Also the pace without an interval or without APRS installed: each read
     * costs flash accesses, up to one header per slot. */
    if ((int32_t)(now - s_tx.config_due) >= 0) {
        const uint16_t interval = tx_beacon_interval();
        s_tx.config_due = now + TX_CONFIG_POLL_MS;
        if (!interval) {
            s_tx.interval_s = 0u;
            s_tx.beacon_armed = false;
            s_tx.beacon_pending = false;
            return;
        }
        if (!s_tx.beacon_armed || interval != s_tx.interval_s) {
            s_tx.interval_s = interval;
            s_tx.beacon_due = now + (uint32_t)interval * 1000u;
            s_tx.beacon_pending = false;
        }
        s_tx.beacon_armed = true;
    }
    if (s_tx.beacon_armed && (int32_t)(now - s_tx.beacon_due) >= 0) {
        s_tx.beacon_due = now + (uint32_t)s_tx.interval_s * 1000u;
        s_tx.beacon_pending = true;
        if ((int32_t)(s_tx.channel_due - now) < 0)
            s_tx.channel_due = now + TX_CLEAR_MS;
    }
}

static bool tx_own_addressee(char out[9])
{
    uint8_t n = 0, ssid = 0;
    const uint8_t slot = tx_app_slot();
    if (slot < APP_SLOT_COUNT) {
        /* The SSID is the APRS profile's; the callsign is MyCall. */
        uint8_t prefix[APRS_PROFILE_ROUTE + 1u];
        uint32_t magic;
        PY25Q16_ReadBuffer(APP_SLOT_BASE(slot) + APP_ASSET_OFFSET +
                           APRS_STORE_ASSET_OFFSET, prefix, sizeof(prefix));
        memcpy(&magic, prefix, sizeof(magic));
        if (magic == APRS_PROFILE_MAGIC)
            ssid = prefix[APRS_PROFILE_ROUTE] & 15u;
    }
    char call[SETTINGS_MY_CALL_LEN + 1u];
    APP_MyCall(call, sizeof(call));   /* with a MyCall an app staged */
    for (; call[n]; n++) {
        /* An AX.25 source: six characters, no '/' (see APRS_CALL_MAX). */
        if (n >= APRS_CALL_MAX || call[n] == '/')
            return false;
        out[n] = call[n];
    }
    if (!n)
        return false;
    if (ssid) {
        out[n++] = '-';
        if (ssid >= 10u) {
            out[n++] = '1';
            ssid -= 10u;
        }
        out[n++] = (char)('0' + ssid);
    }
    while (n < 9u) out[n++] = ' ';
    return true;
}

/* A direct APRS message for MyCall and the profile SSID. The body already lives
 * in the flash log: RAM keeps only a counter and, for auto-ACK, source + id. */
static void rx_message(const uint8_t *buf, uint16_t n, uint16_t fcs)
{
    uint16_t end = (uint16_t)(n - 2u), address = 13u;
    while (!(buf[address] & 1u) && address + 7u < end) address += 7u;
    const uint16_t info = (uint16_t)(address + 3u);
    if (info + 11u > end || buf[info] != ':' || buf[info + 10u] != ':')
        return;

    char own[9];
    if (!tx_own_addressee(own) || memcmp(buf + info + 1u, own, sizeof(own)) != 0)
        return;

    /* The paged Messages leaf needs only this result, not a second copy and
     * parser for the complete flash-log frame. Keep 0 for malformed IDs. */
    if (info + 16u <= end && buf[info + 11u] == 'a' &&
        buf[info + 12u] == 'c' && buf[info + 13u] == 'k') {
        const uint8_t tens = (uint8_t)(buf[info + 14u] - '0');
        const uint8_t units = (uint8_t)(buf[info + 15u] - '0');
        if (tens < 10u && units < 10u)
            s_message_ack = (uint8_t)(tens * 10u + units);
    }
    s_message_rx = (uint16_t)(s_rx + 1u); /* accept() increments s_rx just after us */
    s_message_unread = true;
    BACKLIGHT_TurnOn();
    gUpdateStatus = true;

    /* An ACK that expired while an app ran must not refuse this one. */
    tx_ack_expire(aprs_ms());
    if (!(gAprsOptions & APRS_OPT_ACK) || s_tx.ack_pending ||
        (s_tx.last_ack_ms && fcs == s_tx.last_ack_fcs &&
         aprs_ms() - s_tx.last_ack_ms < TX_ACK_REPEAT_MS))
        return;

    /* APRS message id: 1..5 printable characters after the last '{'. */
    const uint8_t *id = NULL;
    for (uint16_t i = (uint16_t)(info + 11u); i < end; i++)
        if (buf[i] == '{') id = buf + i + 1u;
    if (!id || id >= buf + end)
        return;
    uint8_t id_len = 0;
    while (id + id_len < buf + end && id_len < sizeof(s_tx.ack_id)) {
        const uint8_t c = id[id_len];
        if (c < '!' || c > '~' || c == '}') break;
        s_tx.ack_id[id_len++] = c;
    }
    if (!id_len)
        return;

    memcpy(s_tx.ack_source, buf + 7u, sizeof(s_tx.ack_source));
    s_tx.ack_id_len = id_len;
    s_tx.ack_fcs = fcs;
    s_tx.ack_freq = gRxVfo->pRX->Frequency;
    s_tx.ack_pending = true;
    const uint32_t now = aprs_ms();
    s_tx.ack_expires = now + TX_ACK_EXPIRE_MS;
    s_tx.channel_due = now + TX_CLEAR_MS;
}


/* Frame `back` of the log (0 the newest) into *out; its length, or
 * APP_APRS_ERROR (out->len 0) past the oldest. */
static int32_t log_read(uint32_t back, app_aprs_frame_t *out)
{
    out->len  = 0;
    out->rssi = 0;
    if (back >= (uint32_t)s_log.count + s_log.count_old)
        return APP_APRS_ERROR;
    /* The newest sector's frames, then the other one's. */
    uint32_t sector = s_log.cur;
    uint32_t i = s_log.count - 1u - back;
    if (back >= s_log.count) {
        sector = log_other(sector);
        i += s_log.count_old;
    }
    uint32_t off;
    log_walk(sector, (uint16_t)i, &off);
    if (off + LOG_TAG > LOG_SECTOR)
        return APP_APRS_ERROR;
    uint32_t tag;
    PY25Q16_ReadBuffer(sector + off, &tag, sizeof tag);
    const uint32_t n = tag & 0xFFFFu;
    if ((tag >> 24) != LOG_MARK || n < FRAME_MIN || n > FRAME_MAX)
        return APP_APRS_ERROR;
    PY25Q16_ReadBuffer(sector + off + LOG_TAG, out->buf, n);
    out->len  = (uint16_t)n;
    out->rssi = (int16_t)-(int16_t)((tag >> 16) & 0xFFu);
    return (int32_t)n;
}

/* The aprs_ctl service (API level 5, APP_APRS_* in app_api.h), as on
 * the UV-K10 Pro, one-shot beacon and ACK jobs included. */
int32_t APRS_Ctl(uint8_t op, uint32_t arg, void *out)
{
    switch (op) {
    case APP_APRS_POLL:
        /* The loader suspended RX for the app: this app asks for it. */
        if (arg & APP_APRS_POLL_RESET_RX) {
            /* After the app's own TX (APP_APRS_RX_STOP before it): a clean
             * start, from a fresh demodulator. */
            APRS_RxStop();
            aprs_rx_start();
        }
        if (!aprs_busy_elsewhere()) {
            aprs_rx_start();
            aprs_drain();
        }
        /* A pending ACK cannot load APRS over the APRS RX code currently
         * executing in the shared overlay. The app takes it (TAKE_ACK), or the
         * resident background poll sends it after this app returns. */
        if (!(arg & APP_APRS_POLL_PRESERVE_UNREAD)) {
            s_seen = s_rx;                  /* APRS RX shows them: none unread */
            s_message_unread = false;
        }
        return s_rx;
    case APP_APRS_BUSY:
        return APRS_IsBusy();
    case APP_APRS_COUNT:
        return (int32_t)s_log.count + s_log.count_old;
    case APP_APRS_READ:
        return log_read(arg, out);
    case APP_APRS_CLEAR:
        PY25Q16_EraseRaw(LOG_BASE);
        PY25Q16_EraseRaw(LOG_BASE + LOG_SECTOR);
        s_log.cur = 0;
        s_log.count = s_log.count_old = 0;
        s_message_ack = 0u;
        s_message_unread = false;
        return 0;
    case APP_APRS_TX_JOB:
        if (!s_tx.worker_kind || s_tx.worker_taken || out == NULL)
            return APP_APRS_ERROR;
        s_tx.worker_taken = true;
        return tx_fill_job(out, s_tx.worker_kind);
    case APP_APRS_TX_GUARD:
        return s_tx.worker_kind && s_tx.worker_taken && tx_permitted() ? 1 : 0;
    case APP_APRS_TX_DONE:
        if (!s_tx.worker_kind || !s_tx.worker_taken)
            return APP_APRS_ERROR;
        s_tx.worker_sent = arg != 0u;
        return 0;
    case APP_APRS_RX_STOP:
        APRS_RxStop();
        return 0;
    case APP_APRS_ACK_ID:
        return s_message_ack;
    case APP_APRS_TAKE_ACK: {
        const uint32_t now = aprs_ms();
        tx_ack_expire(now);
        if (!s_tx.ack_pending || s_tx.worker_kind || out == NULL ||
            !tx_permitted() || !tx_channel_ready(now))
            return APP_APRS_ERROR;
        tx_ack_done(now);
        return tx_fill_job(out, APP_APRS_TX_JOB_ACK);
    }
    default:
        return APP_APRS_ERROR;
    }
}

uint8_t APRS_Unread(void)
{
    uint16_t n = (uint16_t)(s_rx - s_seen);
    /* Only with APRS RX installed: it alone reads them, and clears the count.
     * Looked up after n, so a status redraw with nothing unread costs nothing. */
    if (!n || !APP_OverlayShortcutInstalled(APP_SHORTCUT_APRS))
        return 0;
    /* Only those still in the log: an erase drops the oldest sector to make
     * room, and APRS RX cannot show them any more. The count never exceeds
     * the n of APRS RX's "1/n", and falls with the log when it overflows. */
    const uint16_t held = (uint16_t)(s_log.count + s_log.count_old);
    if (n > held)
        n = held;
    return n > 99u ? 99u : (uint8_t)n;
}

uint8_t APRS_MessageUnread(void)
{
    if (!s_message_unread || !APP_OverlayShortcutInstalled(APP_SHORTCUT_APRS))
        return 0u;
    /* If the two-sector ring has already discarded that frame, the badge must
     * not promise a message APRS RX can no longer display. */
    const uint16_t held = (uint16_t)(s_log.count + s_log.count_old);
    if (!held || (uint16_t)(s_rx - s_message_rx) >= held) {
        s_message_unread = false;
        return 0u;
    }
    return 1u;
}

