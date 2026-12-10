/* Single Scope (SSW, 4.1.0): a single VFO drawn as the top VFO of Dual, the lower half the
 * Falcon 950 VFO Scope (radio.c radio_scope_tick, main_screen.c draw_scope): one bar per
 * channel at the VFO's step around its frequency, 5 ms on each point, a 60 ms look at the VFO
 * every 12 points, held by a reception on the VFO; each bar the mean of its last two readings,
 * drawn again as it changes; the strongest signal's frequency and memory name for 3 s.
 * For the radio it is Single (RX_MODE_SIMPLE + gSingleScope): the VFO's own squelch, tones
 * and reception stay those of Single. All of it in its own module (scope); resident: the state's reset, the interrupt test (SSCOPE_Stepping) and the call of
 * the timeslice. */
#include <stdio.h>
#include <string.h>

#include "app/fm.h"
#include "app/spectrum.h"
#include "app/sscope.h"
#include "apps/app_overlay.h"
#include "driver/backlight.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/st7565.h"
#include "driver/system.h"
#include "driver/systick.h"
#include "frequencies.h"
#include "functions.h"
#include "misc.h"
#include "radio.h"
#include "settings.h"
#include "ui/helper.h"
#include "ui/main.h"
#include "ui/ui.h"

/* The span: 15 channels each side (PMR446's 16 from PMR1), or SSWRng NARROW 8 (the 16 from
 * PMR8): the tables sized for 15, NARROW leaves the points beyond 8 unmeasured. */
#define SS_HALF       15u
#define SS_NARROW     8u
#define SS_N          (2u * SS_HALF + 1u)
#define SS_LOOK_EVERY 12u
#define SS_LOOK_10MS  6u
#define SS_HOLD_10MS  10u /* 100 ms after a reception or a pause */
#define SS_PEAK_10MS  300u
#define SS_SIGNAL     40u /* the 950's: 20 dB (raw RSSI in 0.5 dB) over the noise floor (median) */
#define SS_WEAK       8u  /* 4 dB: a weak signal on the VFO, over the noise floor (Weak) */
#define SS_SPILL      12u /* 6 dB: a neighbour over the VFO's own bar by this much is not its spill */
#define SS_UNDER_DB   10  /* the bottom of the strip under the noise floor */
#define SS_BLINK      50u /* led 1..50: a signal off the VFO, the LED 250 ms on, 250 ms off */
#define SS_QUIET      51u /* led 51..255: none since its end, counted up to 0 (about 2 s) */

bool gSingleScope;
bool gSswBip;
bool gSswNarrow;

/* In the app scratch: an app may overwrite it; SSCOPE_Reset then starts a new pass. */
static struct {
    uint32_t centre, peakF;
    uint16_t step, peakLeft, peakCh, floor;
    uint16_t bars[SS_N], last[SS_N]; /* raw RSSI (dBm = raw / 2 - 160), 0: not measured */
    uint8_t pos, points, wait, stepping; /* stepping: 1 + the point tuned, 0 on the VFO */
    /* Resident only, after the fields the plot module uses. This state lies right under the
     * radio's stack, whose margin is small: keep it small (no copy of the bars). */
    uint8_t saved, led, fl; /* fl: the scope's timeslices since a new frequency (the floor);
                             * led: 0 none for 2 s, 1..SS_BLINK a signal, SS_QUIET..255 one ended */
    uint8_t cool; /* timeslices before a weak signal of the VFO can hold the receiver again */
    uint32_t sCentre; /* the VFO's frequency when a scan started */
} ss __attribute__((section(".app_scratch_low"), aligned(4)));

void SSCOPE_Reset(void)
{
    memset(&ss, 0, sizeof ss);
    ss.wait = SS_HOLD_10MS;
}

bool SSCOPE_Stepping(void)
{
    return ss.stepping != 0;
}

/* ---- scope module ---- */

static NATIVE_CODE(scope) unsigned Half(void)
{
    return gSswNarrow ? SS_NARROW : SS_HALF;
}

/* A point beyond the span chosen: not measured, not drawn. */
static NATIVE_CODE(scope) bool Out(unsigned i)
{
    return (i > SS_HALF ? i - SS_HALF : SS_HALF - i) > Half();
}

static NATIVE_CODE(scope) uint32_t PointFreq(unsigned i)
{
    const int k = (int)i - (int)SS_HALF;
    return (uint32_t)((int32_t)ss.centre +
                      (ss.step == 833u ? (k * 2500 + (k >= 0 ? 1 : -1)) / 3 : k * (int32_t)ss.step));
}

static NATIVE_CODE(scope) void Tune(uint32_t f)
{
    BK4819_SetFrequency(f);
    const uint16_t r = BK4819_ReadRegister(BK4819_REG_30);
    BK4819_WriteRegister(BK4819_REG_30, 0x200);
    BK4819_WriteRegister(BK4819_REG_30, r);
}


/* The points are measured with the gain fixed: with the AGC on, a strong signal lowers the
 * gain and every reading after it, the whole strip jumps then sinks. The VFO gets its AGC back
 * for the looks and receptions. */
static NATIVE_CODE(scope) void Agc(bool fixed)
{
    RADIO_SetupAGC(gRxVfo->Modulation == MODULATION_AM, fixed);
}

/* Back on the VFO: what the chip latched on the points is not ours. Never retuned while
 * transmitting: the radio has tuned the transmitter. */
static NATIVE_CODE(scope) void Back(void)
{
    if (gCurrentFunction != FUNCTION_TRANSMIT) {
        Tune(ss.centre);
        BK4819_WriteRegister(BK4819_REG_02, 0);
    }
    Agc(false);
    ss.stepping = 0;
}

/* The 950's bar: the mean of this reading and the last one of the point; at a signal's end
 * (the last reading a signal, this one not) the reading itself, the bar down with the LED. */
static NATIVE_CODE(scope) void Put(unsigned i)
{
    uint16_t raw = BK4819_GetRSSI();
    raw = raw ? raw : 1u;
    const uint16_t last = ss.last[i];
    ss.last[i] = raw;
    const uint16_t sig = ss.floor + SS_SIGNAL;
    ss.bars[i] = !last || (ss.floor && last >= sig && raw < sig) ? raw : (uint16_t)((raw + last) / 2u);
}

/* The noise floor: the median of the bars, by counting, without a buffer on the stack (its
 * margin is small). */
static NATIVE_CODE(scope) uint16_t Median(void)
{
    unsigned n = 0;
    for (unsigned j = 0; j < SS_N; j++)
        n += ss.bars[j] != 0;
    for (unsigned j = 0; j < SS_N; j++) {
        if (!ss.bars[j])
            continue;
        unsigned below = 0, same = 0;
        for (unsigned k = 0; k < SS_N; k++)
            if (ss.bars[k]) {
                below += ss.bars[k] < ss.bars[j];
                same += ss.bars[k] == ss.bars[j];
            }
        if (below <= n / 2 && n / 2 < below + same)
            return ss.bars[j];
    }
    return 0;
}

/* A weak signal on the VFO, read at the end of a look (the receiver there with its AGC): its
 * level 4 dB over the strip's noise floor and at its squelch's opening level. Only the chip
 * tells a signal from the noise (it wants its thresholds met for its open delay; one reading
 * of the noise passes them, ENABLE_SQUELCH_MORE_SENSITIVE making them loose): this only keeps
 * the receiver there long enough for the chip to judge. */
static NATIVE_CODE(scope) bool Weak(void)
{
    const uint16_t rssi = BK4819_GetRSSI();
    return ss.floor && rssi >= ss.floor + SS_WEAK && rssi >= gRxVfo->SquelchOpenRSSIThresh;
}

/* End of a pass: the strongest signal off the centre shown 3 s (the noise floor is
 * SSCOPE_Tick's). */
static NATIVE_CODE(scope) void PassDone(void)
{
    unsigned best = SS_HALF;
    for (unsigned j = 0; j < SS_N; j++)
        if (j != SS_HALF && ss.floor && ss.bars[j] >= ss.floor + SS_SIGNAL && ss.bars[j] >= ss.bars[SS_HALF] + SS_SPILL &&
            (best == SS_HALF || ss.bars[j] > ss.bars[best])) /* 6 dB over the VFO's own: not its spill */
            best = j;
    if (best != SS_HALF) {
        const uint32_t f = PointFreq(best);
        if (f != ss.peakF || !ss.peakLeft)
            ss.peakCh = APP_MemoryOnFrequency(f);
        ss.peakF = f;
        ss.peakLeft = SS_PEAK_10MS;
    }
}

/* The next point of the pass tuned (the VFO's own measured as the others); none in the
 * VFO's band: back on the VFO. */
static NATIVE_CODE(scope) void Next(void)
{
    const FREQUENCY_Band_t band = FREQUENCY_GetBand(ss.centre);
    for (unsigned n = 0; n < SS_N; n++) {
        const unsigned i = ss.pos;
        ss.pos = (uint8_t)((ss.pos + 1u) % SS_N);
        if (!ss.pos)
            PassDone();
        const uint32_t f = PointFreq(i);
        if (Out(i) || FREQUENCY_GetBand(f) != band) {
            ss.bars[i] = 0;
            ss.last[i] = 0;
            continue;
        }
        Tune(f);
        ss.stepping = (uint8_t)(i + 1u);
        return;
    }
    Back();
}

static NATIVE_CODE(scope) void Pixel(unsigned x, unsigned y)
{
    gFrameBuffer[y >> 3][x] |= (uint8_t)(1u << (y & 7u));
}

static NATIVE_CODE(scope) void Mhz3(uint32_t f, unsigned where)
{
    char t[12];
    sprintf(t, "%u.%03u", (unsigned)(f / 100000u), (unsigned)(f / 100u % 1000u));
    const unsigned w = strlen(t) * 4u;
    GUI_DisplaySmallest(t, (uint8_t)(where * (LCD_WIDTH - w) / 2u), 50, false, true); /* left, centre, right */
}

/* Pages 4-6 (also after UI_DisplayMain's Dual screen, the selected VFO on top; frozen during a
 * scan): the bars, the axis, under it the ends and the centre, or for 3 s the strongest
 * signal's frequency and memory name. */
#define SS_BASE 47u
#define SS_H    14u
NATIVE_CODE(scope) void SSCOPE_ScreenNative(void)
{
    memset(gFrameBuffer[4], 0, 3 * LCD_WIDTH);
    if (!ss.step)
        return;
    /* 4 px a point (31: 124 px), NARROW 7 (17: 119 px); the bar 1 px narrower. */
    const unsigned h0 = Half(), wb = gSswNarrow ? 7u : 4u;
    const unsigned x0 = (LCD_WIDTH - (2u * h0 + 1u) * wb) / 2u;
    for (unsigned i = SS_HALF - h0; i <= SS_HALF + h0; i++) {
        /* The 950's scale (Ferrite's level_h): 38 px for 90 dB, 2 px at least, 1 px when not
         * measured. Its bottom SS_UNDER_DB under the strip's noise floor (the K1 reads a higher
         * noise than the 950); -130 dBm before the first pass. The VFO's bar 2 px higher. */
        const uint16_t raw = ss.bars[i];
        int d = (int)(raw >> 1) - (ss.floor ? (int)(ss.floor >> 1) - SS_UNDER_DB : 30);
        d = d < 1 ? 1 : d > 90 ? 90 : d;
        unsigned h = raw ? (unsigned)d * 38u / 90u + (i == SS_HALF ? 2u : 0u) : 1u;
        h = h < 2u && raw ? 2u : h > SS_H ? SS_H : h;
        const unsigned x = x0 + (i - (SS_HALF - h0)) * wb;
        for (unsigned y = SS_BASE + 1u - h; y <= SS_BASE; y++)
            for (unsigned c = 0; c + 1u < wb; c++)
                if (i != SS_HALF || !c || c + 2u == wb || y == SS_BASE + 1u - h) /* the VFO's bar: an outline */
                    Pixel(x + c, y);
    }
    for (unsigned x = 0; x < LCD_WIDTH; x++)
        Pixel(x, SS_BASE + 1u);

    if (ss.peakLeft) {
        char t[24], name[22] = "";
        uint32_t f = ss.peakF;
        if (IS_MR_CHANNEL(ss.peakCh)) {
            f = SETTINGS_FetchChannelFrequency(ss.peakCh);
            SETTINGS_FetchChannelName(name, ss.peakCh);
            name[10] = 0;
        }
        sprintf(t, "%u.%05u %s", (unsigned)(f / 100000u), (unsigned)(f % 100000u), name);
        /* The VFO parameters' 5x5 font: 21 characters at most, the frequency and 10 of the name. */
        unsigned n = strlen(t);
        while (n && t[n - 1u] == ' ')
            n--;
        const unsigned w = n * 6u - 1u;
        UI_DrawText5x5(t, (uint8_t)(w < LCD_WIDTH ? (LCD_WIDTH - w) / 2u : 0u), 50, (uint8_t)n);
        return;
    }
    for (unsigned w = 0; w < 3u; w++) /* the ends and the centre */
        Mhz3(PointFreq(SS_HALF - h0 + w * h0), w);
}

/* Each timeslice the scope runs, two points as the 950's 5 ms: the point tuned at the last
 * timeslice read, the next tuned, 5 ms, read, the next tuned until the coming timeslice; or a
 * 60 ms look at the VFO every 12 points. Then the strip is drawn and sent again. */
NATIVE_CODE(scope) void SSCOPE_StepNative(void)
{
    for (unsigned k = 0; k < 2u && !ss.wait; k++) {
        if (k)
            SYSTICK_DelayUs(5000);
        if (ss.stepping) {
            Put(ss.stepping - 1u);
            if (++ss.points >= SS_LOOK_EVERY) {
                ss.points = 0;
                Back();
                ss.wait = SS_LOOK_10MS;
                break;
            }
        }
        Next();
    }
    if ((gLowBattery && !gLowBatteryConfirmed) || (gEeprom.KEY_LOCK && gKeypadLocked > 0))
        return;
    SSCOPE_ScreenNative();
    for (unsigned p = 4; p < 7; p++)
        ST7565_BlitLine(p);
}

/* The scope stopped (a reception, a key, another screen): back on the VFO, never while
 * transmitting (the transmitter is tuned by the radio). During a reception on the VFO its bar
 * follows it. */
NATIVE_CODE(scope) void SSCOPE_IdleNative(void)
{
    if (ss.stepping) {
        Back();
        return;
    }
    Put(SS_HALF);
    gUpdateDisplay = true;
}

/* A VFO scan from SSW runs in Spectre's loop, which draws the screen (UI_DisplayMain) but not
 * this file's timeslice: each of its frames saves the scope once, and at each reception centres
 * it on the frequency received, its bar at the signal, the label its frequency and memory name.
 * Frozen while the scan moves on; restored at the end by SSCOPE_Tick. */
static NATIVE_CODE(scope) void ScanFrame(void)
{
    if (!ss.step)
        return;
    if (!ss.saved) {
        ss.saved = 1;
        ss.sCentre = ss.centre;
        ss.peakLeft = 0;  /* no label from before the scan */
        ss.stepping = 0;  /* the scan owns the receiver now */
    }
    if (!APP_VfoScanListening())
        return;
    const uint32_t f = gRxVfo->pRX->Frequency;
    if (f != ss.centre || !ss.peakLeft) {
        ss.centre = f;
        memset(ss.bars, 0, sizeof ss.bars);
        memset(ss.last, 0, sizeof ss.last);
        ss.peakF = f;
        ss.peakCh = APP_MemoryOnFrequency(f);
        ss.peakLeft = SS_PEAK_10MS; /* kept until the scan's end: the timeslice is not running */
    }
    const uint16_t raw = BK4819_GetRSSI();
    ss.bars[SS_HALF] = raw ? raw : 1u;
}

/* The Dual screen drawn by UI_DisplayMain, the selected VFO on top: during a VFO scan the
 * scope follows it, then the scope is drawn. */
NATIVE_CODE(scope) void SSCOPE_FrameNative(void)
{
    if (APP_GetScanningVfo() != UINT8_MAX)
        ScanFrame();
    SSCOPE_ScreenNative();
}

/* ---- each 10 ms timeslice, after the radio's interrupts ---- */

/* A signal off the VFO appears, none for 2 s before: the backlight on and, SSW BIP ON, one beep
 * (1500 Hz, 25 ms) by the chip's tone generator, as the other beeps. The chip is then given back
 * its receive registers and the VFO: the point being measured is read again in the next pass. */
static NATIVE_CODE(scope) void Alert(void)
{
    BACKLIGHT_TurnOn();
    if (!gSswBip || gCurrentFunction == FUNCTION_TRANSMIT)
        return;
    const uint16_t r30 = BK4819_ReadRegister(BK4819_REG_30);
    const uint16_t r47 = BK4819_ReadRegister(BK4819_REG_47);
    const uint16_t r70 = BK4819_ReadRegister(BK4819_REG_70);
    /* As the firmware's beeps (F4HWN AUDIO_PlayBeep): the speaker amplifier needs about 60 ms
     * after it is switched on, the tone muted meanwhile. */
    BK4819_PrepareToPlayTone(true);
    SYSTEM_DelayMs(2);
    GPIO_EnableAudioPath();
    SYSTEM_DelayMs(60);
    BK4819_PlayToneRaw(1500, 25);
    GPIO_DisableAudioPath();
    BK4819_WriteRegister(BK4819_REG_70, r70);
    BK4819_WriteRegister(BK4819_REG_47, r47);
    BK4819_WriteRegister(BK4819_REG_30, r30);
    Back();
}

/* The green LED while the last reading of a point off the VFO is a signal (the label's 20 dB
 * over the noise floor and not the VFO's spill): off one pass at most after its end. Blinking 250 ms on, 250 ms off: steady is a reception on the VFO. Run in
 * every timeslice of the scope, the looks included, so that the blink keeps its pace. */
static NATIVE_CODE(scope) void Led(void)
{
    bool sig = false;
    for (unsigned i = 0; i < SS_N; i++)
        if (i != SS_HALF && !Out(i) && ss.floor && ss.last[i] >= ss.floor + SS_SIGNAL &&
            ss.last[i] >= ss.bars[SS_HALF] + SS_SPILL)
            sig = true;
    if (sig) {
        if (!ss.led || ss.led > SS_BLINK) {
            const bool alert = !ss.led;
            ss.led = 1;
            if (alert)
                Alert();
        }
        if (ss.led == 1u || ss.led == SS_BLINK / 2u + 1u)
            BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, ss.led == 1u);
        if (++ss.led > SS_BLINK)
            ss.led = 1;
    } else if (ss.led && ss.led <= SS_BLINK) {
        ss.led = SS_QUIET;
        BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, false);
    }
}

static NATIVE_CODE(scope) void TickNative(void)
{
    if (ss.led > SS_BLINK)
        ss.led++; /* 255 + 1: 0, a new signal alerts again */
    if (ss.peakLeft && !--ss.peakLeft)
        gUpdateDisplay = true;
    /* The end of a scan from SSW (ScanFrame saved the scope): back as it was. A scan runs
     * in Spectre's loop, without this timeslice. */
    const bool scanning = APP_GetScanningVfo() != UINT8_MAX;
    if (ss.saved && !scanning) {
        ss.saved = 0;
        ss.centre = ss.sCentre; /* a new pass fills the scope again in about 0.25 s */
        memset(ss.bars, 0, sizeof ss.bars);
        memset(ss.last, 0, sizeof ss.last);
        ss.peakLeft = 0; /* a label found around another centre is not this one's */
        gUpdateDisplay = true;
    }
    if (!gSingleScope || gEeprom.RX_MODE != RX_MODE_SIMPLE || gScreenToDisplay != DISPLAY_MAIN ||
        gCurrentFunction != FUNCTION_FOREGROUND || gMonitor || g_SquelchLost ||
#ifdef ENABLE_FMRADIO
        gFmRadioMode ||
#endif
        APP_GetScanningVfo() != UINT8_MAX) {
        ss.wait = SS_HOLD_10MS;
        ss.cool = 0; /* after a reception, the next weak signal is waited for at once */
        /* The scope's LED off when it stops, unless the VFO's squelch is open: the radio lit it
         * then (CheckRadioInterrupts) and turns it off itself. */
        if (ss.led && ss.led <= SS_BLINK) {
            if (!g_SquelchLost && !FUNCTION_IsRx())
                BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, false);
            ss.led = SS_QUIET;
        }
        if (!gSingleScope)
            ss.led = 0;
        /* A reception on the VFO: the label under the scope is its frequency and memory name,
         * kept 3 s after its end. */
        if (gSingleScope && ss.step && FUNCTION_IsRx() && !scanning) {
            if (!ss.peakLeft || ss.peakF != ss.centre)
                ss.peakCh = APP_MemoryOnFrequency(ss.centre);
            ss.peakF = ss.centre;
            ss.peakLeft = SS_PEAK_10MS;
        }
        if (ss.stepping || (gSingleScope && ss.step && gScreenToDisplay == DISPLAY_MAIN && FUNCTION_IsRx() &&
                            APP_GetScanningVfo() == UINT8_MAX && !(++ss.points % 30u)))
            SSCOPE_IdleNative();
        return;
    }
    const bool narrow = gRxVfo->CHANNEL_BANDWIDTH & 1u;
    /* One bar per channel, never finer than 12.5 kHz (25 kHz in wide), as on the 950. */
    uint16_t step = gRxVfo->StepFrequency;
    if (step < 833u)
        step = narrow ? 1250u : 2500u;
    if (gRxVfo->pRX->Frequency != ss.centre || step != ss.step) {
        const uint16_t floor = ss.floor; /* the scale keeps its noise floor: no tall first pass */
        uint8_t led = ss.led;
        if (led && led <= SS_BLINK) { /* the LED off, its signal is not this frequency's */
            BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, false);
            led = SS_QUIET;
        }
        SSCOPE_Reset(); /* the radio has tuned the new frequency itself */
        ss.floor = floor;
        ss.led = led;
        ss.centre = gRxVfo->pRX->Frequency;
        ss.step = step;
    }
    Led();
    if (ss.cool)
        ss.cool--;
    if (ss.wait) {
        /* The last timeslice of a look: a weak signal keeps the receiver on the VFO 500 ms, the
         * time for the chip's squelch to open and the radio to receive (CheckRadioInterrupts
         * runs meanwhile). Once a signal: none held again for 2 s if it did not open, so that
         * a carrier under the chip's squelch does not stop the scope. */
        if (ss.wait == 1u && !ss.stepping && !ss.cool && Weak()) {
            ss.cool = 250u;
            ss.wait = 50u;
            ss.points = 0;
            return;
        }
        ss.wait--;
        return;
    }
    if (!ss.stepping)
        Agc(true); /* leaving the VFO for the points: the gain fixed */
    SSCOPE_StepNative();
    /* The noise floor, the scale's reference, as Spectre's (spectrum_activity.h): set at the
     * first pass on a frequency, then moved 1 dB a second at most toward the median of the
     * bars. A strong signal near the radio lowers the noise read on every point while it
     * lasts: a floor following it made the whole scope double at the signal's end, until
     * the next pass. */
    if (++ss.fl == 30u || !ss.floor) {
        ss.floor = Median();
    } else if (ss.fl >= 80u) { /* 0.5 dB each 50 timeslices */
        ss.fl = 30u;
        const uint16_t m = Median();
        ss.floor += (m > ss.floor) - (m < ss.floor);
    }
    /* A strong carrier on the VFO, read as a point of the sweep (20 dB over the noise floor),
     * holds the sweep at once: the receiver back on it with its AGC 300 ms. A weaker signal is
     * found at the end of the looks (Weak). */
    if (ss.floor && ss.last[SS_HALF] >= ss.floor + SS_SIGNAL && ss.wait < 30u) {
        if (ss.stepping)
            SSCOPE_IdleNative(); /* back on the VFO, its AGC */
        ss.wait = 30u;
        ss.points = 0;
        ss.last[SS_HALF] = 0; /* held once per reading: the VFO's bar is read again in the pass */
    }
}

/* Resident: the scope module loaded only while the scope runs or has something to finish (its
 * label's time, the end of a scan, its LED). */
void SSCOPE_Tick(void)
{
    if ((gSingleScope || ss.peakLeft || ss.saved || ss.led) && APP_NativeBegin(NATIVE_SCOPE)) {
        TickNative();
        APP_NativeEnd();
    }
}
