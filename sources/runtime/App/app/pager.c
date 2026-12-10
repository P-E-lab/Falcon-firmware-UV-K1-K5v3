/* Falcon: POCSAG on the VFO (app/pager.h), as Ferrite 0.9.9's pager on the RT-950 Pro.
 *
 * A channel of the list POCSAG is received wide, with no sub-tone (radio.c), and while the pager
 * runs with the receive set-up for data (no high-pass, de-emphasis, noise gate nor AFC). The
 * BK4829's FSK modem finds POCSAG's sync codeword itself and hands each batch over through its
 * FIFO (Ferrite's bench-tested settings: 1.2K, receive gain 0, 16 preamble bytes, CRC off, a
 * 2036-byte frame of 30 batches). Resident: the modem set up after a retune, its words read as
 * they fall due (16 bits at 1200 or 512 Bd, the speed found by itself), the watch held on the VFO while a transmission runs.
 * Module "fm": the batches decoded (BCH with two errors corrected, polarity, Ferrite's page and
 * text rules) into the page held in Spectre's band table (.app_scratch_pager: free while no
 * Spectre or app runs; the POCSAG scan keeps its carriers' start there), written to the POCSAG journal;
 * a double beep at the transmission's end.
 * The scan of the list POCSAG (long *) leaves Spectre on a memory with a carrier: received here as
 * on a VFO (PAGER_HandOff), the scan started again once the transmission is over. ML WATCH scans
 * the list POCSAG as any other, with no pager. */
#include <stddef.h>
#include <string.h>

#include "app/app.h"
#include "app/pager.h"
#include "app/pocsaglog.h"
#include "app/sscope.h"
#include "apps/app_overlay.h"
#include "driver/backlight.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/system.h"
#include "functions.h"
#include "misc.h"
#include "py32f0xx.h"
#include "radio.h"
#include "settings.h"
#include "ui/ui.h"
#ifdef ENABLE_FMRADIO
#include "app/fm.h"
#endif

#define INT_PAGER    0x2002u /* REG_3F/REG_02: FSK RX finished, FSK sync */
#define INT_SYNC     0x0002u
#define INT_DONE     0x2000u
#define CTRL         0x00F8u /* REG_59: 16 preamble bytes, 4-byte sync */
#define CTRL_CLEAR   0x4000u /* RX FIFO cleared */
#define CTRL_RX      0x1000u /* receive on */
#define FRAME_WORDS  1018u   /* the modem's frame: a batch, then 29 more behind their syncs (2036 bytes) */
#define BATCH_WORDS  34u     /* a batch's 32 words and the next sync's 2: decoded at once */
#define WORDS_MAX    40u
#define READ_MAX     8u      /* FIFO words read in one timeslice at the most */
#define GAP_TICKS    120u    /* 1.2 s without a word: the transmission is over */
#define HOLD_TICKS   20u     /* the watch kept on the VFO meanwhile */
#define DWELL_TICKS  20u     /* dual watch: 200 ms on a POCSAG VFO (the other VFO keeps 100 ms): with a
                                300 ms cycle, a whole 200 ms visit always falls inside the 480 ms preamble,
                                and the modem finds the first sync about 135 ms after it is set up */
#define AWAKE_TICKS  100u    /* no battery save for 1 s after a POCSAG VFO */
#define LOOK_TICKS   3u      /* dual watch: the level read 30 ms after the retune */
#define RSSI_MARGIN  6u      /* REG_67 this far over the VFO's floor: a carrier (POCSAG Scan 2.6F's margin) */
#define WEAK_HOLD    60u     /* the watch kept 600 ms on it: time for the modem to find the preamble */
#define HANDOFF_TICKS 60u    /* POCSAG scan: 600 ms on the channel at least (the sync ends the 480 ms preamble) */
/* 512 Bd (Ferrite 0.9.12's DEC-23.2: the same 1.2K mode, the bit clock REG_72 set for 512), found by itself:
 * the modem waits at one speed, and a carrier with no sync SWITCH_TICKS after it began is tried at the
 * other (a sync 510 ms after the carrier's start at 1200, 1190 ms at 512: its 1125 ms preamble still runs),
 * the channel held TRY_TICKS more for it. A channel whose page came at 512 starts at 512 next time. */
#define RATE_1200    0x3065u /* REG_72: baud x 10.32444 */
#define RATE_512     0x14A6u
#define SLOW         0x80u   /* pg.slow at 512, and the journal page's func bit that says so */
#define SWITCH_TICKS 55u
#define TRY_TICKS    85u
#define GAP_SLOW     281u    /* 512 Bd: no word for 2.8 s, the transmission is over (a batch is 1063 ms) */
#define SLOWS        4u      /* channels last heard at 512 */
/* The speed heard, the squelch open (the AF output on): POCSAG Scan's rate finder (radio-tested there),
 * the RX audio on PA4 (app_af_capture_*) sampled at 9.6 kHz by TIM14's interrupt (the main loop never
 * waits on it: a listen that held the loop made the scan jerky, radio), the DC taken out, a box of 4
 * samples, a slicer at 2/8 of the peak; the samples between two flips classed, 6-10 for 1200 Bd (8 a
 * bit), 15-23 for 512 (18.75); AF_RUNS flips in a row in one class are a preamble at that rate
 * (1 0 1 0..., 480 ms at 1200, 1125 ms at 512), the modem set to it at once. Nothing heard (a carrier
 * keyed before its preamble, a voice): the 512 try waits, AF_TICKS at the most, then the rule above. */
#define AF_ARR       4999u   /* TIM14 at 48 MHz: 9.6 kHz */
#define AF_SETTLE    480u    /* 50 ms: PA4's bias and the filters settle, no flip classed */
#define AF_RUNS      8u      /* POCSAG Scan's PRE_HOLD */
#define AF_TICKS     130u    /* 1.3 s of listening with nothing heard */
#define AF_BIAS      2048u

#define SYNC         0x7CD215D8u
#define IDLE         0x7A89C197u
#define GEN          0x769u  /* BCH (31,21): x^10 + x^9 + x^8 + x^6 + x^5 + x^3 + 1 */
#define SYNC_ERRS    4u      /* a sync between two batches with more wrong bits: the transmission ended */
#define TEXT_MAX     230u    /* characters of a page (Sonic POCSAG 254) */
#define BITS_MAX     (TEXT_MAX * 7u) /* a page's message bits: TEXT_MAX characters of text */
#define FLOORS       PAGER_FLOORS /* POCSAG scan: memories of the list POCSAG with a noise floor */
#define LEARN        8u      /* POCSAG scan: looks averaged before a carrier can be seen */
#define LOOKS        3u      /* POCSAG scan: looks in a row RSSI_MARGIN over it make a carrier (ML WATCH's rule) */
#define NOISE_CAP    4u      /* POCSAG scan: a look this far over the noise is not averaged into it */
#define SEEN         16u     /* pages kept to spot one sent again (Ferrite's DEC-4.3) */
#define REPEAT_S     600u    /* the same page this long after: a repeat, not shown */

/* The receive set-up for data on a POCSAG VFO, as Ferrite 0.9.9's pager chip (APRS-55, stock's flat
 * mode): REG_2B the 300 Hz high-pass and de-emphasis off, REG_28<8> the AF noise gate off, REG_73<4>
 * AFC off. */
#define DATA_2B      0x0500u
#define GATE_28      0x0100u
#define AFC_OFF_73   0x0010u

enum { OP_FRAME, OP_SYNC, OP_END };

/* The decoder and the page, in Spectre's band table. */
typedef struct {
    uint16_t w[WORDS_MAX]; /* FIFO words not decoded yet */
    uint8_t nw;
    uint8_t half;          /* hi holds a codeword's first word */
    uint8_t n;             /* codewords of the batch */
    uint8_t syncLeft;      /* words of the next sync codeword still to come */
    uint8_t over;          /* the frame ran past the transmission's end */
    uint8_t neg;           /* the next batch's way up as its sync showed: 0 not known (a frame's first), 1 plain, 2 inverted */
    uint8_t has, func;     /* a page open, its function */
    uint8_t cut, pad;      /* its bits ran past BITS_MAX */
    uint16_t bits;         /* its message bits */
    uint16_t tailBad;      /* bad codewords at its end so far */
    uint16_t hi, syncHi;
    uint32_t ric;
    uint32_t batch[16];
    uint32_t seen[SEEN];   /* the last pages' hashes (0: none) */
    uint16_t seenAt[SEEN]; /* and when, in seconds */
    union {
        struct {
            PLOG_Page_t page; /* then the text: PLOG_Append's payload */
            char text[TEXT_MAX];
            uint8_t data[(BITS_MAX + 7u) / 8u]; /* the message bits, first off the air first */
        };
        struct { /* the rate finder, before a frame (its page closed) */
            int32_t dc, sum, amp, lvl, box[4];
            uint16_t n;
            uint8_t run, cls, streak;
            volatile uint8_t found; /* 1 1200 Bd, 2 512 Bd */
        } rate;
    };
} Scratch;

_Static_assert(offsetof(Scratch, text) == offsetof(Scratch, page) + sizeof(PLOG_Page_t), "journal payload");
_Static_assert(sizeof(Scratch) <= PAGER_SCRATCH_SIZE, "Spectre's band table holds it");

extern uint32_t __pager_scratch[]; /* the linker script: Spectre's band table, word-aligned (a byte array made every field a byte-by-byte access) */
#define S ((Scratch *)(void *)__pager_scratch)

bool gPagerUnread;

static struct {
    bool want;    /* the VFO being received is a POCSAG channel */
    bool hw;      /* the modem is set up */
    bool open;    /* a transmission since the last end: its page to close */
    bool beep;    /* a page was written in this transmission */
    bool rearm;   /* the beep used the chip: the modem set up again */
    bool led;     /* the unread flash is lit */
    bool quiet;   /* screen redraws held while a frame is read */
    bool handoff; /* the POCSAG scan stopped on a channel of the list POCSAG: received here */
    uint16_t left, read;
    uint32_t atSync, last, seen, freq;
    uint16_t channel;
    uint8_t look; /* ticks since the retune (dual watch) */
    uint8_t hold; /* ticks the watch stays on a weak carrier */
    struct {
        uint16_t floor, channel; /* each VFO's noise floor (REG_67), on that channel */
    } vfo[2];
    uint32_t handoffAt; /* POCSAG scan: when the scan handed its channel over */
    bool data;          /* the receive set-up for data written, the voice one kept below */
    uint16_t r2b, r28, r73;
    uint8_t slow;       /* SLOW: the modem at 512 Bd */
    bool tried;         /* this carrier tried at the other speed */
    uint32_t carrierAt; /* when the carrier began (0: none) */
    bool af;            /* the RX audio capture open (PA4 biased; the battery ADC yields to it, board.c) */
    uint8_t afLooks;    /* ticks this carrier was listened to with no preamble heard */
} pg __attribute__((section(".app_scratch_low"), aligned(4))); /* as the SSW state: an app may overwrite it, PAGER_Reset then */

void PAGER_Reset(void)
{
    memset(&pg, 0, sizeof pg);
}

/* ---------------------------------------------------------------- resident */

bool PAGER_Memory(uint16_t channel)
{
    const ChannelAttributes_t *a = IS_MR_CHANNEL(channel) ? MR_GetChannelAttributes(channel) : NULL;
    const uint8_t l = a ? a->scanlist : 0;
    return l && l <= MR_CHANNELS_LIST && !memcmp(gListName[l - 1u], "POCSAG", 6);
}

bool PAGER_Channel(const VFO_Info_t *v)
{
    return v->Modulation == MODULATION_FM && PAGER_Memory(v->CHANNEL_SAVE);
}

/* The main loop's VFOs (not in ML WATCH). */
static bool PagerVfo(void)
{
    if (gSingleScope || (gEeprom.RX_MODE == RX_MODE_ML && !pg.handoff)
#ifdef ENABLE_FMRADIO
        || gFmRadioMode
#endif
    )
        return false;
    return PAGER_Channel(gRxVfo);
}

static void Ctrl(uint16_t bits)
{
    BK4819_WriteRegister(BK4819_REG_59, CTRL | bits);
}

static void Listen(void)
{
    Ctrl(CTRL_CLEAR | CTRL_RX);
    Ctrl(CTRL_RX);
}

/* The modem for POCSAG: register, value (Ferrite 0.9.9's bench-tested settings). */
static const struct {
    uint8_t reg;
    uint16_t value;
} ARM[] = {
    {BK4819_REG_58, 0x00C1u}, /* FSK 1.2K, receive gain 0, on */
    {BK4819_REG_70, 0x00ACu}, /* tone 2 on, tuning gain 44 */
    {BK4819_REG_72, 0x3065u}, /* 1200 Bd */
    {BK4819_REG_5A, 0x7CD2u}, /* the sync codeword */
    {BK4819_REG_5B, 0x15D8u},
    {BK4819_REG_5C, 0x5625u}, /* the chip's CRC off */
    {BK4819_REG_5D, 0xF3E0u}, /* 2036 bytes */
    {BK4819_REG_59, CTRL},
};

/* The receive set-up for data, after RADIO_SetupRegisters wrote the voice one (kept to put back). */
static void Data(void)
{
    if (pg.data)
        return;
    pg.r2b = BK4819_ReadRegister(BK4819_REG_2B);
    pg.r28 = BK4819_ReadRegister(BK4819_REG_28);
    pg.r73 = BK4819_ReadRegister(BK4819_REG_73);
    BK4819_WriteRegister(BK4819_REG_2B, DATA_2B);
    BK4819_WriteRegister(BK4819_REG_28, pg.r28 & ~GATE_28);
    BK4819_WriteRegister(BK4819_REG_73, pg.r73 | AFC_OFF_73);
    pg.data = true;
}

static void Voice(void)
{
    if (!pg.data)
        return;
    BK4819_WriteRegister(BK4819_REG_2B, pg.r2b);
    BK4819_WriteRegister(BK4819_REG_28, pg.r28);
    BK4819_WriteRegister(BK4819_REG_73, pg.r73);
    pg.data = false;
}

static void Arm(void)
{
    Data();
    for (unsigned i = 0; i < sizeof ARM / sizeof ARM[0]; i++)
        BK4819_WriteRegister(ARM[i].reg, ARM[i].value);
    if (pg.slow)
        BK4819_WriteRegister(BK4819_REG_72, RATE_512);
    /* the FIFO thresholds as the chip's reset leaves them (Ferrite never writes them): an app may
     * have left others (FMessage: 0x3204), and 2 pages in 10 were lost after it (radio, 2026-11-28) */
    BK4819_WriteRegister(BK4819_REG_5E, gBK4819_FskBoot[2]);
    Listen();
    pg.hw = true;
    pg.left = 0;
}

/* One RX audio sample (TIM14's interrupt): the rate finder. */
__attribute__((noinline)) void PAGER_AfFeed(int32_t adc)
{
    __typeof__(S->rate) *q = &S->rate;
    if (q->found)
        return;
    q->dc += ((adc << 4) - q->dc) >> 8;
    const int32_t x = adc - (q->dc >> 4);
    int32_t *b = &q->box[q->n & 3u];
    q->sum += x - *b;
    *b = x;
    const int32_t sum = q->sum, a = sum < 0 ? -sum : sum;
    if (a > q->amp)
        q->amp += (a - q->amp) >> 2;
    else
        q->amp -= q->amp >> 10;
    const int32_t t = q->amp >> 2;
    int32_t r = q->lvl;
    if (sum > t)
        r = 1;
    else if (sum < -t)
        r = -1;
    const bool flipped = (r > 0) != (q->lvl > 0);
    q->lvl = r;
    if (q->n < UINT16_MAX)
        q->n++;
    if (q->run < UINT8_MAX)
        q->run++;
    if (!flipped)
        return;
    const unsigned run = q->run;
    q->run = 0;
    if (q->n <= AF_SETTLE)
        return;
    const uint8_t c = run - 6u <= 4u ? 1u : run - 15u <= 8u ? 2u : 0;
    if (c && c == q->cls) {
        if (++q->streak >= AF_RUNS)
            q->found = c;
    } else {
        q->cls = c;
        q->streak = 1;
    }
}

static void AdcStart(void)
{
    ADC1->CR2 |= ADC_CR2_SWSTART | ADC_CR2_EXTTRIG;
}

/* The conversion an interrupt started, finished and read: the ADC free. */
static void AdcDrain(void)
{
    for (unsigned n = 0; !(ADC1->SR & ADC_SR_EOC) && n < 2000u; n++) {
    }
    (void)ADC1->DR;
}

void TIM14_IRQHandler(void)
{
    TIM14->SR = 0;
    const int32_t adc = (int32_t)(ADC1->DR & 0x0FFFu); /* the conversion the last interrupt started */
    AdcStart();
    PAGER_AfFeed(adc);
}

static void AfOpen(void)
{
    memset(&S->rate, 0, sizeof S->rate);
    S->rate.dc = (int32_t)(AF_BIAS << 4);
    app_af_capture_open();
    pg.af = true;
    RCC->APBENR2 |= RCC_APBENR2_TIM14EN;
    TIM14->CR1 = 0;
    TIM14->PSC = 0;
    TIM14->ARR = AF_ARR;
    TIM14->CNT = 0;
    TIM14->SR = 0;
    TIM14->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM14_IRQn, 3);
    AdcStart();
    NVIC_EnableIRQ(TIM14_IRQn);
    TIM14->CR1 = TIM_CR1_CEN;
}

static void AfClose(void)
{
    if (!pg.af)
        return;
    NVIC_DisableIRQ(TIM14_IRQn);
    TIM14->CR1 = 0;
    TIM14->DIER = 0;
    TIM14->SR = 0;
    NVIC_ClearPendingIRQ(TIM14_IRQn);
    RCC->APBENR2 &= ~RCC_APBENR2_TIM14EN;
    AdcDrain();
    app_af_capture_close();
    pg.af = false;
}

/* The battery read (board.c) borrows the ADC meanwhile. */
void PAGER_AfYield(bool yield)
{
    if (!pg.af)
        return;
    if (yield) {
        NVIC_DisableIRQ(TIM14_IRQn);
        AdcDrain();
    } else {
        AdcStart();
        NVIC_EnableIRQ(TIM14_IRQn);
    }
}

static void Off(void)
{
    AfClose();
    BK4819_WriteRegister(BK4819_REG_70, 0);
    BK4819_WriteRegister(BK4819_REG_58, 0);
    BK4819_RestoreFsk(); /* the chip's own sync word and FIFO thresholds given back */
    Voice();
    pg.hw = false;
    pg.left = 0;
}

void PAGER_RunNative(uint8_t op);

static void Run(uint8_t op)
{
    if (APP_NativeBegin(NATIVE_FM)) {
        PAGER_RunNative(op);
        APP_NativeEnd();
    }
}

/* A page to the journal, its speed in func (SLOW: 512 Bd); resident, the module "fm" full. */
static __attribute__((noinline)) void PageAppend(PLOG_Page_t *p, unsigned len)
{
    p->func |= pg.slow;
    PLOG_Append(p, len);
}

static uint16_t slowCh[SLOWS]; /* channel + 1 (0: free) */

static uint16_t *SlowSlot(uint16_t channel)
{
    for (unsigned k = 0; k < SLOWS; k++)
        if (slowCh[k] == channel + 1u)
            return &slowCh[k];
    return NULL;
}

static void End(void)
{
    const bool unread = gPagerUnread;
    gPagerUnread = false; /* set again by a page shown now */
    pg.open = false;
    Run(OP_END);
    const bool shown = gPagerUnread;
    gPagerUnread |= unread;
    if (!shown)
        return;
    /* a page shown: its channel's speed kept for its next carrier */
    uint16_t *k = SlowSlot(pg.channel);
    if (pg.slow && !k) {
        k = SlowSlot(UINT16_MAX); /* a free one, or the first */
        *(k ? k : slowCh) = (uint16_t)(pg.channel + 1u);
    } else if (!pg.slow && k) {
        *k = 0;
    }
}

uint16_t PAGER_Setup(void)
{
    const bool want = PagerVfo();
    const uint32_t f = gRxVfo->pRX->Frequency;
    if (want && pg.hw && f == pg.freq && (pg.left || pg.open)) {
        pg.data = false; /* the modem kept; the voice set-up written next, data again at the next tick */
        return INT_PAGER; /* the same channel again inside a transmission */
    }
    PAGER_Stop();
    pg.want = want;
    pg.freq = f;
    pg.channel = gRxVfo->CHANNEL_SAVE;
    pg.look = pg.hold = 0;
    pg.slow = SlowSlot(pg.channel) ? SLOW : 0;
    pg.tried = false;
    pg.carrierAt = 0;
    pg.afLooks = 0;
    return want ? INT_PAGER : 0;
}

void PAGER_Stop(void)
{
    if (pg.quiet) { /* a redraw held: drawn now */
        pg.quiet = false;
        gUpdateDisplay = true;
    }
    if (pg.open)
        End();
    if (pg.hw)
        Off();
    pg.want = false;
}

/* From the squelch's opening on a POCSAG VFO to the transmission's end: nothing drawn (a redraw can
 * hold the loop longer than the modem's FIFO lasts, 8 words, about 100 ms at 1200 Bd). */
bool PAGER_Busy(void)
{
    return pg.want && (pg.left || pg.open || gCurrentFunction == FUNCTION_INCOMING ||
                       gCurrentFunction == FUNCTION_RECEIVE);
}

bool PAGER_Wanted(void)
{
    return pg.want;
}

bool PAGER_Awake(void)
{
    return pg.want || gGlobalSysTickCounter - pg.seen < AWAKE_TICKS;
}

static uint16_t flChannel[FLOORS]; /* channel + 1 (0: free) */
static uint16_t flFloor[FLOORS];   /* its REG_67 level's average x 16 */
static uint8_t flLooks[FLOORS];    /* looks averaged up to LEARN, then LEARN + looks in a row over it */
static bool flKeep;                /* the scan resumes after a handoff: the noise kept */

/* The scan of the list POCSAG stopped on one of its memories and left Spectre, its VFO on that
 * memory; RADIO_SetupRegisters, called next, sets it up. The scan starts again once released
 * (PAGER_Tick, app.c). */
void PAGER_HandOff(void)
{
    pg.handoff = flKeep = true;
    pg.handoffAt = gGlobalSysTickCounter;
}

bool PAGER_HandedOff(void)
{
    return pg.handoff;
}

/* RADIO_SetModulation at the squelch's opening wrote the voice set-up back (REG_2B, the noise gate,
 * the AFC on) and the page was received with it: kept to put back, data again at the next tick. A
 * scan's stop opens it 100-350 ms into the preamble: the AFC started late, some syncs lost (radio). */
void PAGER_Voiced(void)
{
    pg.data = false;
}

/* The scan of the list POCSAG (long *), while Spectre scans. Its only stop (no scan squelch, no
 * previous channel), ML WATCH's (ba8db52): each memory's level RSSI_MARGIN over its own noise, the
 * level's running average (1/8 a look, LEARN looks first; not the lowest reading, 3 dB over it is
 * inside the jitter), LOOKS looks in a row. (A 150 ms minimum on top, 7cd00b9, came with the stops
 * that left Spectre the whole way, flash writes and chip init: emulated, a carrier handed over 60 ms
 * after its start in ML WATCH, 245 ms in this scan; it left Spectre as ML WATCH does since.) A look
 * NOISE_CAP or more over the noise is left out of it: a weak page no longer lifts its own threshold;
 * a stop nudges it up 1/8 instead. The noise kept through a handoff (learnt again when the scan
 * starts, not when it resumes after a page: a page sent right after, on the air meanwhile, was taken
 * for the noise: radio, two pages the same minute on Ferrite, the second missed); the run, in the
 * page's room, taken again. */
bool PAGER_FloorReset(void)
{
    if (flKeep) {
        flKeep = false;
        for (unsigned k = 0; k < FLOORS; k++)
            if (flLooks[k] > LEARN)
                flLooks[k] = LEARN;
        return false;
    }
    memset(flChannel, 0, sizeof flChannel);
    return true;
}

__attribute__((noinline)) bool PAGER_Carrier(uint16_t channel, uint16_t rssi)
{
    const uint16_t id = (uint16_t)(channel + 1u);
    unsigned k = 0;
    while (k < FLOORS && flChannel[k] && flChannel[k] != id)
        k++;
    if (k == FLOORS)
        return false; /* all taken: the memories past the first FLOORS not watched (one given up made two deaf,
                       * each clearing the other's noise every tour) */
    uint16_t *f = &flFloor[k];
    uint8_t *n = &flLooks[k];
    if (flChannel[k] != id) {
        flChannel[k] = id;
        *f = (uint16_t)(rssi << 4);
        *n = 0;
        return false;
    }
    const int32_t d = (int32_t)(rssi << 4) - (int32_t)*f; /* the level over its average */
    if (*n < LEARN) {
        ++*n;
    } else if (d >= (int32_t)(RSSI_MARGIN << 4)) {
        if (++*n < LEARN + LOOKS)
            return false; /* over it: not averaged */
        *n = LEARN;
        *f = (uint16_t)(*f + (d >> 3));
        return true;
    } else {
        *n = LEARN;
    }
    if (d < (int32_t)(NOISE_CAP << 4))
        *f = (uint16_t)(*f + (d >> 3));
    return false;
}

/* The modem's sync (a frame, decoded in the module) or the end of its frame. */
__attribute__((noinline)) void PAGER_Irq(uint16_t flags)
{
    if (!pg.hw)
        return;
    if (flags & INT_SYNC) {
        AfClose(); /* the rate finder's room is the page's */
        Run(OP_SYNC);
    }
    if ((flags & INT_DONE) && !pg.left)
        Listen();
}

/* The green LED while a page is unread, as FMessage for a message: a 100 ms
 * flash every second. Left alone while it shows a reception, a transmission
 * or the SSW scope's signals. */
static void Led(uint32_t now)
{
    if (!gPagerUnread && !pg.led)
        return;
    const bool idle = (gCurrentFunction == FUNCTION_FOREGROUND || gCurrentFunction == FUNCTION_POWER_SAVE) &&
                      !gSingleScope;
    const bool on = idle && gPagerUnread && (now * 10u & 1023u) < 100u;
    if (on != pg.led && idle)
        BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, on);
    pg.led = on;
}

void PAGER_LedPage(void)
{
    const bool on = gPagerUnread && (gGlobalSysTickCounter * 10u & 1023u) < 100u;
    if (on != pg.led) {
        BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, on);
        pg.led = on;
    }
}

__attribute__((noinline)) void PAGER_Tick(void)
{
    const uint32_t now = gGlobalSysTickCounter;
    Led(now);
    /* the POCSAG scan's memory given back: no transmission (or the modem stopped) and the squelch closed */
    if (pg.handoff && gCurrentFunction == FUNCTION_FOREGROUND &&
        (!pg.want || (!pg.open && !pg.left && !pg.hold && now - pg.handoffAt >= HANDOFF_TICKS))) {
        pg.handoff = false;
        RADIO_SelectVfos();
        RADIO_SetupRegisters(true); /* the modem off (PAGER_Setup); app.c then starts the scan again */
        gUpdateDisplay = true;
        return;
    }
    if (!pg.want || gCurrentFunction == FUNCTION_TRANSMIT)
        return;
    pg.seen = now;
    if (!pg.hw || pg.rearm) { /* after a retune (the receiver on), a beep or a frame past its end */
        pg.rearm = false;
        if (!pg.hw && gEeprom.RX_MODE != RX_MODE_SIMPLE && gDualVfoCountdown_10ms < DWELL_TICKS)
            gDualVfoCountdown_10ms = DWELL_TICKS; /* a new visit of the dual watch: a longer one */
        if (pg.hw)
            Off(); /* a modem set up: off before it is set up again */
        Arm();
        return;
    }
    Data(); /* after a retune that kept the modem */
    /* Dual watch: a carrier too weak to open the squelch still holds the watch here (as POCSAG
     * Scan: the level against the VFO's own floor, which falls at once and rises a step a look). */
    if (pg.look < UINT8_MAX)
        pg.look++;
    if (pg.hold)
        pg.hold--;
    if (pg.look == LOOK_TICKS && !pg.open && gEeprom.RX_MODE != RX_MODE_SIMPLE) {
        const uint16_t r = BK4819_GetRSSI();
        __typeof__(pg.vfo[0]) *v = &pg.vfo[gEeprom.RX_VFO & 1u];
        if (v->channel != pg.channel || r < v->floor)
            v->floor = r, v->channel = pg.channel;
        else if (r > v->floor)
            v->floor++;
        if (r >= v->floor + RSSI_MARGIN)
            pg.hold = WEAK_HOLD;
    }
    /* The carrier's start: the scan's stop, the squelch's opening, a weak one held. */
    const bool carrier = pg.handoff || pg.hold || gCurrentFunction == FUNCTION_RECEIVE ||
                         gCurrentFunction == FUNCTION_INCOMING;
    if (pg.open || pg.left) {
        AfClose();
        pg.tried = true; /* a page on this carrier: its speed found, no 512 try once it ends (the same page to
                          * other RICs right after was read at 512 and lost: radio, 1 page of 4, Ferrite all) */
    } else if (!carrier) {
        AfClose();
        pg.carrierAt = 0;
        pg.tried = false;
        pg.afLooks = 0;
        const uint8_t kept = SlowSlot(pg.channel) ? SLOW : 0;
        if (pg.slow != kept) { /* the other speed tried for nothing: back to the channel's */
            pg.slow = kept;
            pg.rearm = true;
        }
    } else if (!pg.carrierAt) {
        pg.carrierAt = now; /* the scan's stop: its carrier's age not known, taken as new (the 1200 sync never after the switch) */
    } else if (!pg.tried && gCurrentFunction == FUNCTION_RECEIVE && pg.afLooks < AF_TICKS) {
        if (!pg.af) /* the squelch open: the speed heard */
            AfOpen();
        const uint8_t r = S->rate.found;
        pg.carrierAt = now; /* nothing heard yet: the 512 try from the listening's end */
        if (!r) {
            if (++pg.afLooks >= AF_TICKS)
                AfClose();
        } else {
            AfClose();
            pg.tried = true;
            const uint8_t s = r == 2u ? SLOW : 0;
            if (s) {
                pg.hold = TRY_TICKS; /* the watch kept for its 1125 ms preamble */
                pg.rearm = true;     /* set up again in the preamble even when already at 512: set up before
                                      * the carrier, it read the channel's first page only (radio) */
            }
            if (s != pg.slow) {
                pg.slow = s;
                pg.rearm = true;
            }
        }
    } else if (!pg.tried && now - pg.carrierAt >= SWITCH_TICKS) {
        AfClose();
        pg.tried = true; /* no sync: the other speed */
        pg.slow ^= SLOW;
        pg.rearm = true;
        pg.hold = TRY_TICKS;
    }
    /* No redraw from the squelch's opening on this VFO to the transmission's end: in dual watch a
     * redraw can hold the loop longer than the modem's FIFO lasts (8 words, about 100 ms at
     * 1200 Bd) and the page's first words are lost (radio, 2026-11-28: 8/10 pages, 10/10 without). */
    if (PAGER_Busy()) {
        if (gUpdateDisplay)
            pg.quiet = true;
        gUpdateDisplay = false;
    }
    if (pg.left) {
        Run(OP_FRAME); /* a frame being received: its words read in the module */
    } else {
        if (pg.quiet && !pg.open && gCurrentFunction != FUNCTION_RECEIVE && gCurrentFunction != FUNCTION_INCOMING) {
            pg.quiet = false; /* the screen drawn again once the transmission is over */
            gUpdateDisplay = true;
        }
        Listen(); /* no frame: the FIFO kept empty for the next sync */
        if (pg.open && now - pg.last > (pg.slow ? GAP_SLOW : GAP_TICKS))
            End();
    }
    /* the watch stays on this VFO (the POCSAG scan's memory: until it is given back) */
    if ((pg.open || pg.hold || pg.handoff) && gEeprom.RX_MODE != RX_MODE_SIMPLE) {
        if (gDualVfoCountdown_10ms < HOLD_TICKS)
            gDualVfoCountdown_10ms = HOLD_TICKS;
        gDualVfoSchedule = false;
    }
}

/* ------------------------------------------------------------ module "fm" */

/* The decoding is Ferrite 0.9.9's (crates/ferrite-core/src/pagerrx.rs and decoders.rs, digimodes/upocsag:
 * bch.rs and decode.rs): two bit errors corrected in a codeword, a page kept through bad codewords (only
 * an idle codeword or another address ends it; the bad ones at its end dropped), its text read the way it
 * most likely is (Page::from, DEC-4.1). */

static const char NUMERIC[16] NATIVE_DATA(fm) = {'0', '1', '2', '3', '4', '5', '6', '7',
                                                 '8', '9', '.', 'U', ' ', '-', ']', '['};

static NATIVE_CODE(fm) unsigned Ones(uint32_t v)
{
    unsigned n = 0;
    for (; v; v &= v - 1u)
        n++;
    return n;
}

/* Remainder of the 31 upper bits by the generator: 0 for a valid codeword. */
static NATIVE_CODE(fm) uint32_t Syndrome(uint32_t cw)
{
    uint32_t r = cw >> 1;
    for (unsigned i = 30; i >= 10u; i--)
        if (r & (1u << i))
            r ^= GEN << (i - 10u);
    return r;
}

/* The syndrome of a single error one bit further up. */
static NATIVE_CODE(fm) uint32_t Up(uint32_t t)
{
    t <<= 1;
    return t & 0x400u ? t ^ GEN : t;
}

/* Up to two bit errors corrected; the parity bit then rejects most triple errors (upocsag's
 * bch::correct). 0 = bad, 1 = right, 2 = corrected. */
static NATIVE_CODE(fm) unsigned Fix(uint32_t *pcw)
{
    const uint32_t cw = *pcw, s = Syndrome(cw);
    const unsigned even = (Ones(cw) & 1u) ^ 1u;
    if (!s) { /* at most the parity bit wrong */
        *pcw = cw ^ even ^ 1u;
        return 2u - even;
    }
    /* one error (with the parity still even, the parity bit is wrong too), else two: the code's
     * distance keeps a two-error match from hiding a one-error one */
    uint32_t a = 1;
    for (unsigned i = 0; i < 31u; i++, a = Up(a)) {
        if (a == s) {
            *pcw = cw ^ (2u << i) ^ even;
            return 2;
        }
        uint32_t b = a;
        for (unsigned j = i + 1u; even && j < 31u; j++)
            if ((a ^ (b = Up(b))) == s) {
                *pcw = cw ^ (2u << i) ^ (2u << j);
                return 2;
            }
    }
    return 0; /* three errors or more (two keep the parity even) */
}

/* A codeword's 20 message bits, first off the air first. */
static NATIVE_CODE(fm) void Append(uint32_t v)
{
    for (unsigned b = 20; b--;) {
        if (S->bits >= BITS_MAX) {
            S->cut = 1;
            return;
        }
        const unsigned k = S->bits++;
        const uint8_t m = (uint8_t)(0x80u >> (k & 7u));
        if ((v >> b) & 1u)
            S->data[k >> 3] |= m;
        else
            S->data[k >> 3] &= (uint8_t)~m;
    }
}

/* A character of w bits from bit k, least significant bit first. */
static NATIVE_CODE(fm) unsigned Take(unsigned k, unsigned w)
{
    unsigned v = 0;
    for (unsigned j = 0; j < w; j++, k++)
        v |= (unsigned)((S->data[k >> 3] >> (7u - (k & 7u))) & 1u) << j;
    return v;
}

static NATIVE_CODE(fm) void AddC(unsigned ch)
{
    if (S->page.chars < TEXT_MAX)
        S->text[S->page.chars++] = (char)ch;
}

/* Ferrite's pager_hit (crates/ferrite-app/src/pager.rs): a page with no letter nor digit (tone only,
 * padding, punctuation alone, DEC-4.2) or the same as one shown in the last 10 minutes (capcode,
 * function and text, DEC-4.3) is not shown. */
static NATIVE_CODE(fm) bool Shown(void)
{
    uint32_t h = (S->ric << 2 | S->func) * 0x01000193u;
    bool any = false;
    for (unsigned i = 0; i < S->page.chars; i++) {
        const unsigned c = (uint8_t)S->text[i];
        h = (h ^ c) * 0x01000193u;
        any |= (c | 32u) - 'a' < 26u || c - '0' < 10u;
    }
    if (!any)
        return false;
    h |= 1u;
    const uint16_t now = (uint16_t)(gGlobalSysTickCounter / 100u);
    unsigned old = 0;
    for (unsigned i = 0; i < SEEN; i++) {
        const uint16_t age = (uint16_t)(now - S->seenAt[i]);
        if (S->seen[i] == h && age <= REPEAT_S)
            return false;
        if (age > (uint16_t)(now - S->seenAt[old]))
            old = i; /* the oldest takes it */
    }
    S->seen[old] = h;
    S->seenAt[old] = now;
    return true;
}

/* The page to the journal, its text read the way it most likely is (Page::from, DEC-4.1): 7-bit text
 * when nine characters in ten are printable (the padding senders end with, NUL, ETX and EOT, left out),
 * else digits; function 0 is numeric by convention, so there a clean digit reading (digits, space, '-'
 * and '.' only) still wins. Then Ferrite's pager_hit: no empty page, no repeat. */
static NATIVE_CODE(fm) void Close(void)
{
    if (!S->has)
        return;
    S->has = 0;
    if (!S->cut && S->tailBad) /* the bad codewords at its end: a fade or the signal lost */
        S->bits -= (uint16_t)(20u * S->tailBad);
    S->tailBad = 0;
    const unsigned na = S->bits / 7u, nd = S->bits / 4u;
    unsigned ok = 0, pad = 0;
    for (unsigned i = 0; i < na; i++) {
        const unsigned c = Take(i * 7u, 7);
        ok += c - 32u < 95u;
        pad = (c == 0 || c == 3u || c == 4u) ? pad + 1u : 0;
    }
    bool digits = true;
    for (unsigned i = 0; i < nd && digits; i++) {
        const unsigned c = (uint8_t)NUMERIC[Take(i * 4u, 4)];
        digits = c == ' ' || c == '-' || c == '.' || c - '0' < 10u;
    }
    const unsigned n = na - pad;
    S->page.chars = 0;
    if (n && ok * 10u >= n * 9u && (S->func || !digits)) {
        for (unsigned i = 0; i < na; i++) {
            const unsigned c = Take(i * 7u, 7);
            if (c - 32u < 95u)
                AddC(c);
        }
    } else {
        for (unsigned i = 0; i < nd; i++)
            AddC((uint8_t)NUMERIC[Take(i * 4u, 4)]);
        while (S->page.chars && S->text[S->page.chars - 1u] == ' ')
            S->page.chars--; /* numeric pages end padded with spaces */
    }
    if (!Shown())
        return;
    PLOG_Page_t *p = &S->page;
    p->ric = S->ric;
    p->t = gGlobalSysTickCounter * 10u;
    p->freq = pg.freq;
    p->rssi = BK4819_GetRSSI_dBm();
    p->channel = pg.channel;
    p->func = S->func;
    PageAppend(p, sizeof *p + p->chars);
    pg.beep = true;
}

/* One codeword (index i of its batch), as upocsag's Decoder::word: an idle codeword ends the page, an
 * address ends it and opens the next (the frame gives the address's low bits), a message codeword adds
 * its 20 bits; a bad one inside a page adds its bits as they came. */
static NATIVE_CODE(fm) void Codeword(uint32_t cw, unsigned i)
{
    const uint32_t raw = cw;
    if (!Fix(&cw)) {
        if (S->has) {
            S->tailBad++;
            Append((raw >> 11) & 0xFFFFFu);
        }
        return;
    }
    if (cw == IDLE) {
        Close();
        return;
    }
    if (cw >> 31) {
        if (S->has) {
            S->tailBad = 0;
            Append((cw >> 11) & 0xFFFFFu);
        }
        return;
    }
    Close();
    S->ric = (((cw >> 13) & 0x3FFFFu) << 3) | (i >> 1);
    S->func = (uint8_t)((cw >> 11) & 3u);
    S->has = 1;
    S->bits = S->tailBad = 0;
    S->cut = 0;
}

/* The batch's codewords to the decoder, the right way up (Ferrite 0.9.10's DEC-4.4): as the sync
 * codeword before it showed; in a frame's first batch (its sync the modem's), by its idle codewords,
 * else by its first codeword that corrects, which can't be a message's (nothing came before it to
 * continue). An inverted codeword is a codeword too, address and message swapped: a busy network's
 * batches have no idle codeword, and one read the way the last frame was came out upside down. The
 * all-zero and all-one words a stalled FIFO reads are idle ones, never address 0. */
static NATIVE_CODE(fm) void Flush(void)
{
    unsigned neg = S->neg;
    if (!neg) {
        unsigned plain = 0, inv = 0;
        for (unsigned i = 0; i < S->n; i++) { /* an idle codeword, 2 bits wrong at most, either way up */
            const unsigned e = Ones(S->batch[i] ^ IDLE);
            plain += e <= 2u;
            inv += e >= 30u;
        }
        neg = plain != inv ? (inv > plain) + 1u : 1u;
        for (unsigned i = 0; plain == inv && i < S->n; i++) {
            uint32_t c = S->batch[i];
            if (Fix(&c)) {
                neg = (c >> 31) + 1u; /* a message's flag: upside down */
                break;
            }
        }
    }
    for (unsigned i = 0; i < S->n; i++) {
        uint32_t cw = neg == 2u ? ~S->batch[i] : S->batch[i];
        if (cw + 1u < 2u)
            cw = IDLE;
        Codeword(cw, i);
    }
    S->n = 0;
}

static NATIVE_CODE(fm) uint16_t Swap(uint16_t w)
{
    return (uint16_t)(w << 8 | w >> 8);
}

/* A FIFO word: the first byte off the air in its low half. */
static NATIVE_CODE(fm) void Word(uint16_t w)
{
    if (S->over)
        return;
    if (S->syncLeft) { /* the sync codeword between two batches, either way up */
        if (--S->syncLeft) {
            S->syncHi = w;
            return;
        }
        const unsigned e = Ones(((uint32_t)Swap(S->syncHi) << 16 | Swap(w)) ^ SYNC);
        if (e > SYNC_ERRS && 32u - e > SYNC_ERRS) {
            S->over = 1; /* the transmission ended: what follows is noise */
            Close();
        } else
            S->neg = e > 16u ? 2u : 1u; /* the next batch is the way up its sync is */
        return;
    }
    if (!S->half) {
        S->hi = w;
        S->half = 1;
        return;
    }
    S->half = 0;
    S->batch[S->n++] = (uint32_t)Swap(S->hi) << 16 | Swap(w);
    if (S->n == 16u) {
        Flush();
        S->syncLeft = 2;
    }
}

/* Two beeps, 800 Hz 40 ms each, after the speaker amplifier's 60 ms (as the SSW beep).
 * Resident, as Frame: the fm module is full. */
static __attribute__((noinline)) void Beep(void)
{
    const uint16_t r30 = BK4819_ReadRegister(BK4819_REG_30);
    const uint16_t r47 = BK4819_ReadRegister(BK4819_REG_47);
    const uint16_t r70 = BK4819_ReadRegister(BK4819_REG_70);
    BK4819_PrepareToPlayTone(true);
    SYSTEM_DelayMs(2);
    GPIO_EnableAudioPath();
    SYSTEM_DelayMs(60);
    BK4819_PlayToneRaw(800, 40);
    SYSTEM_DelayMs(40);
    BK4819_PlayToneRaw(800, 40);
    if (!gEnableSpeaker) /* the channel being heard keeps its audio */
        GPIO_DisableAudioPath();
    BK4819_WriteRegister(BK4819_REG_70, r70);
    BK4819_WriteRegister(BK4819_REG_47, r47);
    BK4819_WriteRegister(BK4819_REG_30, r30);
    pg.rearm = true; /* the modem set up again in the next timeslice */
}

/* The words read so far decoded. */
static NATIVE_CODE(fm) void Feed(void)
{
    for (unsigned i = 0; i < S->nw; i++)
        Word(S->w[i]);
    S->nw = 0;
}

/* The words due by now (16 bits at 1200 or 512 Bd since the sync, one word's time
 * in hand so that each is whole in the FIFO), decoded a batch at a time. */
static __attribute__((noinline)) void Frame(void)
{
    const uint32_t now = gGlobalSysTickCounter;
    uint32_t due = pg.slow ? (now - pg.atSync) * 8u / 25u  /* 10 ms ticks x 512 Bd / 16 bits */
                           : (now - pg.atSync) * 3u / 4u; /* 10 ms ticks x 1200 Bd / 16 bits */
    due = due ? due - 1u : 0u;
    for (unsigned k = 0; k < READ_MAX && pg.read < due && pg.left && S->nw < WORDS_MAX; k++) {
        S->w[S->nw++] = BK4819_ReadRegister(BK4819_REG_5F);
        pg.read++;
        pg.left--;
        pg.last = now;
    }
    if (S->nw < BATCH_WORDS && pg.left)
        return;
    Feed();
    if (S->over) { /* the transmission ended inside the frame: the modem off and set up again */
        S->over = 0;
        pg.left = 0;
        pg.rearm = true;
    }
}

/* What was read decoded, a batch cut short as far as it came. */
static NATIVE_CODE(fm) void Pending(void)
{
    Feed();
    if (S->n)
        Flush();
    S->half = S->syncLeft = S->over = 0;
}

NATIVE_CODE(fm) void PAGER_RunNative(uint8_t op)
{
    if (op == OP_FRAME) {
        Frame();
        return;
    }
    if (op == OP_SYNC) { /* the modem found a sync: a frame starts, its way up not known yet */
        if (pg.open)
            Pending(); /* another frame of the transmission: the last one decoded */
        else
            S->nw = S->half = S->n = S->syncLeft = S->over = S->has = 0;
        S->neg = 0;
        pg.left = FRAME_WORDS;
        pg.read = 0;
        pg.atSync = pg.last = gGlobalSysTickCounter;
        pg.open = true;
        return;
    }
    /* OP_END: the transmission is over */
    Pending();
    Close();
    if (!pg.beep)
        return;
    pg.beep = false;
    gPagerUnread = true;
    gUpdateStatus = true;
    if (gSetting_backlight_on_tx_rx & BACKLIGHT_ON_TR_RX) /* as any reception */
        BACKLIGHT_TurnOn();
    if (gCurrentFunction != FUNCTION_TRANSMIT)
        Beep();
}
