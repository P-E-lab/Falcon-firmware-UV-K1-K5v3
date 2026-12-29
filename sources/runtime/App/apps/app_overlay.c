/* Copyright 2026 Armel F4HWN
 * https://github.com/armel
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software
 *     distributed under the License is distributed on an "AS IS" BASIS,
 *     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *     See the License for the specific language governing permissions and
 *     limitations under the License.
 */

#include "app/pager.h"
#include "app/fkeys.h"
#include "app/spectrum.h"
#include "app/sscope.h"
#include "apps/app_overlay.h"
#include "apps/app_config_proxy.h"
#include "store.h"

#ifdef ENABLE_FEAT_F4HWN_OVERLAY_APPS

#include <string.h>
#include <stddef.h> /* offsetof */
#include "py32f0xx.h"

#include "driver/bk4819.h"
#include "driver/bk4819-regs.h"
#ifdef ENABLE_FMRADIO
#include "driver/bk1080.h"
#include "app/fm.h"
#endif
#include "driver/keyboard.h"
#include "driver/mb_flash.h"
#include "driver/py25q16.h"
#include "driver/st7565.h"
#include "driver/system.h"
#include "driver/backlight.h"
#include "app/app.h"
#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG
#include "app/rxtx_log.h"
#endif
#ifdef ENABLE_FALCON_MESSAGES
#include "app/messages.h"
#include "app/pocsaglog.h"
#endif
#include "ui/helper.h"
#include "ui/main.h"
#include "ui/multiboot.h"
#include "ui/status.h"
#include "board.h"
#include "driver/gpio.h"
#include "ui/battery.h"
#include "app/spectrum.h"
#include "app/uart.h"
#include "driver/vcp.h"
#define APP_SERIAL 1
#include "nav_invert.h"
#include "dcs.h"
#include "functions.h"
#include "frequencies.h"
#include "radio.h"
#include "scheduler.h"
#include "helper/battery.h"
#include "settings.h"
#include "misc.h" /* dBmCorrTable */
#ifdef ENABLE_FEAT_F4HWN_OVERLAY_INFO
#include "version.h"
#include "stack_usage.h"
#include "app/aprs.h"
#include "apps/aprs_profile.h"

#endif

_Static_assert(sizeof(app_header_t) == 64u && _Alignof(app_header_t) == 4u,
               "app_header_t must stay 64 bytes with word alignment");
_Static_assert(offsetof(app_header_t, magic) == 0u && offsetof(app_header_t, hdr_version) == 4u &&
                   offsetof(app_header_t, abi_major) == 6u && offsetof(app_header_t, api_min) == 7u &&
                   offsetof(app_header_t, code_size) == 8u && offsetof(app_header_t, code_crc32) == 12u &&
                   offsetof(app_header_t, entry_off) == 16u && offsetof(app_header_t, flags) == 18u &&
                   offsetof(app_header_t, name) == 20u && offsetof(app_header_t, version) == 36u &&
                   offsetof(app_header_t, link_vma) == 52u && offsetof(app_header_t, required_caps) == 56u &&
                   offsetof(app_header_t, asset_size) == 60u && offsetof(app_header_t, asset_crc) == 62u,
               "FAP1 field offsets must match existing apps and host tools");
_Static_assert(sizeof(app_api_t) <= UINT16_MAX, "app_api_t size field overflow");
_Static_assert(APP_ASSET_OFFSET + APP_ASSET_MAX == APP_CODE_OFFSET,
               "assets must end where the code sector starts");
_Static_assert(APP_ASSET_MAX <= APP_OVERLAY_MAX, "assets are CRC-checked through the overlay buffer");
_Static_assert(APP_SCREEN_SAVE_LEN == sizeof(gStatusLine) + sizeof(gFrameBuffer),
               "the saved screen is the status line plus the frame buffer");
_Static_assert(APP_POOL_LOW_BASE + APP_POOL_LOW_PAGES * APP_SECTOR_SIZE + APP_APRS_LOG_SIZE <=
               APP_POOL_HIGH_BASE,
               "the pool's low region overlaps the APRS RX log or its high region");
_Static_assert(APP_POOL_HIGH_TOP <= 0x001DE000u,
               "the app pool overlaps the Sonic 4K reserve");
_Static_assert(APP_POOL_PAGES == APP_POOL_LOW_PAGES + APP_POOL_HIGH_PAGES &&
               APP_SLOT_COUNT <= APP_POOL_LOW_PAGES,
               "slots are header pages of the low region");
_Static_assert(APP_CODE_OFFSET == APP_SECTOR_SIZE && APP_OVERLAY_MAX == APP_SECTOR_SIZE,
               "the code starts at logical sector 1; plain code fills one sector");
_Static_assert(sizeof(app_map_t) == 4u + 2u * APP_MAP_MAX &&
               offsetof(app_map_t, count) == 2u && offsetof(app_map_t, page) == 4u &&
               APP_ORDER_OFFSET + 1u <= APP_MAP_OFFSET &&
               APP_MAP_OFFSET + sizeof(app_map_t) <= APP_ASSET_OFFSET &&
               (APP_MAP_OFFSET & 3u) == 0u,
               "the page map lies between the order byte and the assets");
_Static_assert(APP_MAP_MAX <= 0xFFu && APP_POOL_PAGES <= 0xFFFFu &&
               APP_LOG_SECTORS_MAX == APP_FLAG_LOG_MASK >> APP_FLAG_LOG_SHIFT,
               "map counts are bytes, pages 16-bit, the log field holds the maximum");
_Static_assert(sizeof(app_leaf_dir_t) == 20u && sizeof(app_leaf_t) == 12u &&
               offsetof(app_leaf_dir_t, root_off) == 8u &&
               offsetof(app_leaf_dir_t, win_off) == 12u &&
               offsetof(app_leaf_dir_t, count) == 16u &&
               offsetof(app_leaf_t, crc32) == 8u && APP_LEAF_MAX < APP_LEAF_NONE,
               "FLV2 layout must match pack_app.py");

_Static_assert(STORE_ASSET_BASE == APP_POOL_HIGH_TOP && STORE_BANK_BASE >= APP_POOL_HIGH_BASE &&
                   STORE_BANK_SIZE % APP_SECTOR_SIZE == 0u,
               "Falcon's store banks are whole pages of the pool's high region");
#ifdef ENABLE_FALCON_MESSAGES
_Static_assert(PLOG_BASE >= APP_POOL_LOW_BASE + APP_POOL_LOW_PAGES * APP_SECTOR_SIZE &&
                   PLOG_BASE + PLOG_SECTORS * PLOG_SECTOR + APP_APRS_LOG_SIZE <= APP_POOL_HIGH_BASE,
               "the POCSAG journal lies between the pool's regions, before the APRS log");
#endif

enum {
    APP_AVAILABLE_CAPS = APP_CAP_CFG_PROXY | APP_CAP_BEAM2 | APP_CAP_SERIAL
#ifdef ENABLE_FMRADIO
                         | APP_CAP_FM
#endif
#ifdef ENABLE_FEAT_F4HWN_OVERLAY_INFO
                         | APP_CAP_SYSINFO
#endif
};

/* Keep the small zero-initialized state together so callbacks can address it
 * from one base. The nonzero RNG seed stays separate to keep this in .bss. */
#define APP_SHORTCUT_COUNT 7u /* positions used by app_shortcut_index() */

static struct {
    uint16_t asset_size;
    uint16_t cfg_target_offset;
    uint32_t cfg_target_magic;
    uint8_t run_slot;
    uint8_t cfg_len; /* staged length; 0 = nothing to commit */
    uint8_t cfg_target_slot;
    uint8_t cfg_proxy_len;
    bool cfg_proxy;
    bool cfg_keys; /* the staged bytes are the FKeys table */
    bool allow_screen_saver;
    bool screen_saver_wake;
    bool silent_service;  /* the APRS app sends one frame by itself: no light, no screen */
    bool shortcut_launch; /* launched by a held F1, F2 or M */
#ifdef ENABLE_FMRADIO
    bool fm_dirty;
#endif
    bool shortcuts_cached;
    uint8_t shortcut_slots[APP_SHORTCUT_COUNT]; /* per position, 0xFF = none */
    uint8_t slot_revision;
    uint8_t handoff_next, handoff_from, handoff_len;
    bool handoff_unread;
    uint32_t serial_read_total;
    uint8_t serial_evt, serial_enum;
    bool serial_used;
    uint8_t handoff_buf[APP_HANDOFF_MAX];
    uint8_t cfg_buf[APP_CONFIG_PROXY_MAX];
    /* Paged app (API level 5): the leaf in the window (APP_LEAF_NONE: none
     * usable), the leaf count (0: the running app is not paged), the window,
     * and the code area size the leaf table is bounded by. */
    uint8_t leaf_cur, leaf_count;
    uint16_t leaf_win_off, leaf_win_size;
    uint32_t leaf_code_size;
    /* The running app's storage: the logical sector of its first asset
     * sector (past its code), and its log sectors (APP_FLAG_LOG). */
    uint8_t asset_sector, log_sectors;
    /* MyCall staged by my_call_set, committed after the app returns. */
    bool my_call_pending;
    char my_call_buf[APP_MY_CALL_MAX];
} app_state;

/* The 4 KiB overlay RAM (the SPI flash sector cache) runs either an app or the
 * native code modules. An app cannot be reloaded, so nothing may disturb the
 * overlay while it runs. Native modules are read-only images kept in the
 * external store: whatever reuses the overlay RAM meanwhile (a flash write, an
 * app, another module) simply reloads the active module before returning to
 * it, so modules may write the flash and call each other. */
#define NATIVE_NESTING_MAX 6u
static uint8_t loaded_native;                    /* module image in RAM, 0 = none */
static uint8_t native_stack[NATIVE_NESTING_MAX]; /* active modules, innermost last */
static uint8_t native_depth;
static bool app_running;

bool APP_OverlayBusy(void)
{
    return app_running;
}

bool APP_NativeActive(void)
{
    return native_depth != 0;
}

void APP_InvalidateNative(void)
{
    loaded_native = 0;
}

static bool NativeLoad(uint8_t id)
{
    PY25Q16_EndBatch();
    PY25Q16_InvalidateCache(); /* the overlay RAM is the sector cache */
    if (!STORE_LoadModule(id, PY25Q16_OverlayBuffer()))
        return false;
    __DSB();
    __ISB();
    loaded_native = id;
    return true;
}

/* Called after the overlay RAM was reused: put the active module back before
 * execution returns into it. Its code cannot be missing at that point, so a
 * store that can no longer be read restarts the radio. */
void APP_NativeResume(void)
{
    if (!native_depth || loaded_native == native_stack[native_depth - 1])
        return;
    for (uint8_t attempt = 0; attempt < 3; attempt++)
        if (NativeLoad(native_stack[native_depth - 1]))
            return;
    NVIC_SystemReset();
}
static void app_draw_rect(app_fb_t fb, int16_t x1, int16_t y1, int16_t x2, int16_t y2, bool black)
{
    UI_DrawLineBuffer(fb, x1, y1, x2, y1, black);
    UI_DrawLineBuffer(fb, x1, y2, x2, y2, black);
    UI_DrawLineBuffer(fb, x1, y1, x1, y2, black);
    UI_DrawLineBuffer(fb, x2, y1, x2, y2, black);
}
static void app_audio_scope(uint8_t line, bool active)
{
    if (active && line < 7)
        UI_DrawTxAudioBar(line);
}
extern uint8_t _ebss, __app_stack_floor;
/* Stack left to an app: down to the scan tables it may borrow. */
static uint32_t app_stack_now(void)
{
    uint32_t sp;
    __asm volatile("mov %0, sp" : "=r"(sp));
    const uint32_t floor = (uint32_t)&__app_stack_floor;
    return sp > floor ? sp - floor : 0;
}
static VFO_Info_t beam_vfo;
static app_beam_channel_t beam_pending;
static uint16_t beam_slot;
static bool beam_dirty;
bool gAppVfoExit;
uint8_t gAppLastSlot;

/* ---- ABI wrappers: the few resident calls that are not a direct signature match ---- */

static void app_backlight_on(void)
{
    APP_ModalScreenSaverExit();
    BACKLIGHT_TurnOn();
}

static void app_backlight_update(void)
{
    APP_ModalBacklightTick(app_state.allow_screen_saver);
}

static uint8_t app_get_key(void)
{
    if (!app_state.serial_used)
        UART_ServiceCommands();
    KEY_Code_t key = KEYBOARD_GetKey();
    if (gSetting_nav_invert && (key == KEY_UP || key == KEY_DOWN))
        key = key == KEY_UP ? KEY_DOWN : KEY_UP;

    if (app_state.screen_saver_wake) {
        if (key == KEY_INVALID)
            app_state.screen_saver_wake = false;
        return APP_KEY_INVALID;
    }

    if (!APP_IsScreenSaverDisplayed()) {
        if (key != KEY_INVALID)
            BACKLIGHT_TurnOn(); /* re-arm BLTime on activity, mirrors ProcessKey():
                                     overlay apps bypass the resident key handler, so
                                     the saver would otherwise fire mid-use. */
        return (uint8_t)key;
    }

    if (key == KEY_INVALID)
        return APP_KEY_SAVER;

    app_backlight_on();
    if (key == KEY_PTT)
        return APP_KEY_PTT;

    app_state.screen_saver_wake = true;
    return APP_KEY_WAKE;
}


/* API level 3: a K5Viewer frame without the LCD blit (lcd_feed's apps). */
static void app_viewer_update(void)
{
}

#ifdef APP_SERIAL
/* ---- API level 3: serial ports ----
 * USB only for now: APP_SERIAL_KPLUG reports no port (serial_ctl 0).  The
 * first call drops what the main loop left unread, takes the current USB
 * counters as the reference and holds the K5Viewer lock until the app returns
 * (K5VIEWER_LOCK_HELD: the countdown CHIRP uses, frozen), so K5Viewer neither
 * reads the app's bytes as viewer commands nor mixes screen frames into the
 * app's stream, however rarely the app polls the port. */
#define APP_SERIAL_WRITE_CYC (48000000u / 20u) /* 50 ms for the host to take a write */

_Static_assert(sizeof(VCP_RxBuf) == 256u, "the ring indexes wrap as uint8_t");

static uint32_t app_cycles_raw(void);

/* Drop the unread bytes and take the receive total at the new read position,
 * with the USB interrupt held off: a packet stored in between would otherwise
 * be counted on the wrong side.  The ISR may leave the write index at the ring
 * size before wrapping it, hence uint8_t. */
static void app_serial_flush(void)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    VCP_ReadIndex = (uint8_t)VCP_RxBufPointer;
    app_state.serial_read_total = cdc_acm_rx_total;
    __set_PRIMASK(primask);
}

static bool app_serial_claim(uint8_t port)
{
    if (port != APP_SERIAL_USB)
        return false;
    if (!app_state.serial_used) {
        app_state.serial_used = true;
        app_serial_flush();
        app_state.serial_enum = cdc_acm_config_count;
    }
    return true;
}

static uint16_t app_serial_read(uint8_t port, void *buf, uint16_t len)
{
    if (!app_serial_claim(port))
        return 0;
    /* 256 bytes or more since the app's position: the ISR lapped it. */
    const uint32_t total = cdc_acm_rx_total;
    if (total - app_state.serial_read_total >= sizeof(VCP_RxBuf)) {
        app_serial_flush();
        app_state.serial_evt |= APP_SERIAL_LOST;
    }
    /* From the command parser's own read index, so the bytes an app consumed
     * are never parsed as commands once the main loop resumes. */
    const uint8_t w = (uint8_t)VCP_RxBufPointer;
    __COMPILER_BARRIER(); // ISR-filled ring: read the bytes after w
    uint8_t r = (uint8_t)VCP_ReadIndex;
    uint8_t *p = buf;
    uint16_t n = 0;
    while (n < len && r != w)
        p[n++] = VCP_RxBuf[r++];
    VCP_ReadIndex = r;
    app_state.serial_read_total += n;
    return n;
}

static bool app_serial_write(uint8_t port, const void *buf, uint16_t len)
{
    if (!app_serial_claim(port) || !dtr_enable)
        return false;
    if (!len)
        return true;
    if (cdc_acm_start_send(buf, len)) {
        const uint32_t t0 = app_cycles_raw();
        while (ep_tx_busy_flag)
            if (app_cycles_raw() - t0 >= APP_SERIAL_WRITE_CYC)
                goto timeout;
        return true;
    }
timeout:
    cdc_acm_cancel_send();
    app_state.serial_evt |= APP_SERIAL_TIMEOUT;
    return false;
}

static uint8_t app_serial_ctl(uint8_t port, uint32_t baud)
{
    (void)baud;
    if (!app_serial_claim(port))
        return 0;
    uint8_t st = APP_SERIAL_OK | app_state.serial_evt;
    app_state.serial_evt = 0;
    if (dtr_enable)
        st |= APP_SERIAL_HOST;
    const uint8_t c = cdc_acm_config_count;
    if (c != app_state.serial_enum) {
        app_state.serial_enum = c;
        st |= APP_SERIAL_ENUM;
    }
    return st;
}

/* After the app: its half-read frames must not reach the command parser or
 * K5Viewer once the main loop resumes. */
static void app_serial_release(void)
{
    if (!app_state.serial_used)
        return;
    app_state.serial_used = false;
    app_state.serial_evt = 0;
    app_serial_flush();
}
#endif


static int8_t app_nav_dir(uint8_t key)
{
    int8_t direction;

    if (key == KEY_UP)
        direction = 1;
    else if (key == KEY_DOWN)
        direction = -1;
    else
        return 0;

    return gEeprom.SET_NAV ? direction : -direction;
}

#ifdef ENABLE_FEAT_F4HWN_OVERLAY_INFO
extern uint8_t _eflash_used;
extern uint8_t _ebss;
#endif
static void app_led(bool on)
{
    BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, on);
}

static void app_play_tone(uint16_t tone, uint16_t ms)
{
    BK4819_PrepareToPlayTone(true);
    GPIO_EnableAudioPath();
    BK4819_PlayToneRaw(tone, ms);
    GPIO_DisableAudioPath();
}

static void app_beam_prepare(void)
{
    RADIO_InitInfo(&beam_vfo, FREQ_CHANNEL, DEFAULT_FREQ);
    beam_vfo.CHANNEL_BANDWIDTH = BANDWIDTH_NARROW;
    beam_vfo.OUTPUT_POWER = OUTPUT_POWER_LOW;
    RADIO_ConfigureSquelchAndOutputPower(&beam_vfo);
    gRxVfo = gTxVfo = gCurrentVfo = &beam_vfo;
    RADIO_SetupRegisters(true);
}
#define BEAM_BYTES(F)                                                                                        \
    F(rx_code, freq_config_RX.Code)                                                                          \
    F(tx_code, freq_config_TX.Code)                                                                          \
    F(tx_offset_direction, TX_OFFSET_FREQUENCY_DIRECTION) F(busy_channel_lock, BUSY_CHANNEL_LOCK)            \
        F(channel_bandwidth, CHANNEL_BANDWIDTH) F(scanlist, SCANLIST_PARTICIPATION) F(compander, Compander)
typedef struct {
    uint8_t wire, vfo;
} beam_field_t;
#define BEAM_ROW(w, v) {offsetof(app_beam_channel_t, w), offsetof(VFO_Info_t, v)},
static const beam_field_t beam_fields[] = {BEAM_BYTES(BEAM_ROW)};
#undef BEAM_ROW
#define BEAM_CHECK(w, v) _Static_assert(sizeof(((VFO_Info_t *)0)->v) == 1, #v);
BEAM_BYTES(BEAM_CHECK)
#undef BEAM_CHECK
static void beam_copy(app_beam_channel_t *wire, VFO_Info_t *vfo, bool to_vfo)
{
    for (unsigned i = 0; i < ARRAY_SIZE(beam_fields); ++i) {
        uint8_t *w = (uint8_t *)wire + beam_fields[i].wire;
        uint8_t *v = (uint8_t *)vfo + beam_fields[i].vfo;
        if (to_vfo)
            *v = *w;
        else
            *w = *v;
    }
}
/* F4HWN wire IDs differ from Falcon EEPROM IDs. Keep translation in the
 * bridge so applications and over-air BEAM payloads use the published ABI. */
static const uint8_t beam_steps[] = {STEP_2_5kHz,  STEP_5kHz,    STEP_6_25kHz, STEP_10kHz,   STEP_12_5kHz,
                                     STEP_25kHz,   STEP_8_33kHz, STEP_0_01kHz, STEP_0_05kHz, STEP_0_1kHz,
                                     STEP_0_25kHz, STEP_0_5kHz,  STEP_1kHz,    STEP_1_25kHz, STEP_9kHz,
                                     STEP_15kHz,   STEP_20kHz,   STEP_30kHz,   STEP_50kHz,   STEP_100kHz,
                                     STEP_125kHz,  STEP_200kHz,  STEP_250kHz,  STEP_500kHz};
static void app_beam_get(app_beam_channel_t *out)
{
    memset(out, 0, sizeof *out);
    VFO_Info_t *v = &gEeprom.VfoInfo[gEeprom.TX_VFO];
    beam_copy(out, v, false);
    out->rx_frequency = v->freq_config_RX.Frequency;
    out->tx_offset_frequency = v->TX_OFFSET_FREQUENCY;
    out->rx_codetype = v->freq_config_RX.CodeType;
    out->tx_codetype = v->freq_config_TX.CodeType;
    out->modulation = v->Modulation;
    out->frequency_reverse = v->FrequencyReverse;
    out->step_setting = 4; // published 12.5 kHz default
    for (unsigned i = 0; i < ARRAY_SIZE(beam_steps); ++i)
        if (beam_steps[i] == v->STEP_SETTING)
            out->step_setting = i;
    out->output_power = POWER_ToIndex(v->OUTPUT_POWER) + 1u;
    out->band = v->Band;
    memcpy(out->name, v->Name, sizeof out->name);
}
static uint16_t app_beam_save(const app_beam_channel_t *in)
{
    if (!in || beam_dirty || RX_freq_check(in->rx_frequency) < 0 || in->modulation >= MODULATION_UKNOWN ||
        in->rx_codetype > 3 || in->tx_codetype > 3)
        return UINT16_MAX;
    uint16_t ch = MR_CHANNEL_FIRST;
    while (ch < MR_CHANNELS_MAX - MAX_BANDS && RADIO_CheckValidChannel(ch, false, 0))
        ++ch;
    if (ch >= MR_CHANNELS_MAX - MAX_BANDS)
        return UINT16_MAX;
    beam_pending = *in;
    beam_slot = ch;
    beam_dirty = true;
    return ch;
}
static bool app_vfo_stage(const app_beam_channel_t *in)
{
    if (in == NULL || beam_dirty)
        return false;
    if (RX_freq_check(in->rx_frequency)) /* the radio's RX range, as the keypad */
        return false;
    memcpy(&beam_pending, in, sizeof(beam_pending));
    beam_slot = FREQ_CHANNEL;
    beam_dirty = true;
    gAppVfoExit = true;
    return true;
}

static void app_beam_commit(void)
{
    if (!beam_dirty)
        return;
    beam_dirty = false;
    RADIO_InitInfo(&beam_vfo, beam_slot, beam_pending.rx_frequency);
    beam_copy(&beam_pending, &beam_vfo, true);
    beam_vfo.freq_config_RX.Frequency = beam_pending.rx_frequency;
    beam_vfo.TX_OFFSET_FREQUENCY = beam_pending.tx_offset_frequency;
    beam_vfo.freq_config_RX.CodeType = beam_pending.rx_codetype;
    beam_vfo.freq_config_TX.CodeType = beam_pending.tx_codetype;
    beam_vfo.Modulation = beam_pending.modulation;
    beam_vfo.FrequencyReverse = beam_pending.frequency_reverse;
    beam_vfo.STEP_SETTING = beam_pending.step_setting < ARRAY_SIZE(beam_steps)
                                ? beam_steps[beam_pending.step_setting]
                                : STEP_12_5kHz;
    beam_vfo.OUTPUT_POWER = POWER_FromIndex(beam_pending.output_power >= 1 && beam_pending.output_power <= 7
                                                ? beam_pending.output_power - 1u
                                                : 0u);
    beam_vfo.StepFrequency = gStepFrequencyTable[beam_vfo.STEP_SETTING];
    beam_vfo.SCANLIST_PARTICIPATION = beam_pending.scanlist <= MR_CHANNELS_LIST ? beam_pending.scanlist : 0;
    beam_vfo.CHANNEL_BANDWIDTH = !!beam_pending.channel_bandwidth;
    beam_vfo.Compander = beam_pending.compander & 3;
    beam_vfo.Band = FREQUENCY_GetBand(beam_pending.rx_frequency);
    memcpy(beam_vfo.Name, beam_pending.name, sizeof beam_vfo.Name);
    beam_vfo.Name[sizeof beam_vfo.Name - 1] = 0;
    beam_vfo.ExactFrequency = (beam_slot == FREQ_CHANNEL);
    SETTINGS_SaveChannel(beam_slot, gEeprom.TX_VFO, &beam_vfo, 3);
    if (beam_slot == FREQ_CHANNEL)
        gEeprom.FreqChannel[gEeprom.TX_VFO] = FREQ_CHANNEL;
    else
        gEeprom.MrChannel[gEeprom.TX_VFO] = beam_slot;
    gEeprom.ScreenChannel[gEeprom.TX_VFO] = beam_slot;
    RADIO_ConfigureChannel(gEeprom.TX_VFO, VFO_CONFIGURE_RELOAD);
    RADIO_SelectVfos();
    RADIO_SetupRegisters(true);
    SETTINGS_SaveVfoIndices();
}
static void app_draw_frequency(uint32_t f_10hz, uint8_t x, uint8_t line);
static void app_beam_draw(const char *text)
{
    /* Modal app code owns the shared overlay. Draw with resident services. */
    UI_DisplayClear();
    UI_DisplayStatus();
    app_draw_frequency(gRxVfo->pRX->Frequency, 0, 1);
    UI_PrintStringSmallBold(text, 2, 127, 5);
}

/* ---- radio wrappers ---- */
static int16_t app_rssi_dbm(void)
{
    return BK4819_GetRSSI_dBm() + dBmCorrTable[gRxVfo->Band];
}
static uint16_t app_bk_read(uint8_t r)
{
    return BK4819_ReadRegister((BK4819_REGISTER_t)r);
}
static void app_bk_write(uint8_t r, uint16_t v)
{
    BK4819_WriteRegister((BK4819_REGISTER_t)r, v);
}
static void app_set_af(uint8_t m)
{
    BK4819_SetAF((BK4819_AF_Type_t)m);
}
static void app_audio_path(bool on)
{
    if (on)
        GPIO_EnableAudioPath();
    else
        GPIO_DisableAudioPath();
}
static void app_prepare_tone(void)
{
    BK4819_PrepareToPlayTone(true);
}
static void app_play_tone_raw(uint16_t hz, uint16_t ms)
{
    BK4819_PlayToneRaw(hz, ms);
}
static uint32_t app_rx_freq(void)
{
    return gRxVfo->pRX->Frequency;
}

/* ---- the app pool: pages, page maps, logical offsets (app_overlay.h) ----
 * Every access to an app's storage past its header page goes through its map,
 * read from the flash a sector at a time: no RAM holds it, and the reads
 * bypass the sector cache, so they are allowed while the app runs from it. */

/* Physical address of logical sector `sector` of the app in slot, 0 when its
 * map lists no such sector. Bounds only: app_map_read() checks the map whole
 * at launch and before an erase. */
static uint32_t app_sector_addr(uint8_t slot, uint32_t sector)
{
    const uint32_t base = APP_SLOT_BASE(slot);
    if (!sector)
        return base;
    uint8_t count;
    uint16_t page;
    PY25Q16_ReadBuffer(base + APP_MAP_OFFSET + offsetof(app_map_t, count),
                       &count, sizeof(count));
    if (count > APP_MAP_MAX || sector > count)
        return 0u;
    PY25Q16_ReadBuffer(base + APP_MAP_OFFSET + offsetof(app_map_t, page) +
                       (sector - 1u) * sizeof(page), &page, sizeof(page));
    if (page >= APP_POOL_PAGES || page == slot)
        return 0u;
    return APP_PAGE_BASE(page);
}

/* Read len bytes of the app's logical span from off, one sector at a time.
 * False when a sector is missing from the map. */
static bool app_span(uint8_t slot, uint32_t off, void *buf, uint32_t len)
{
    uint8_t *p = buf;
    while (len) {
        const uint32_t in = off & (APP_SECTOR_SIZE - 1u);
        uint32_t n = APP_SECTOR_SIZE - in;
        if (n > len)
            n = len;
        const uint32_t sector = app_sector_addr(slot, off / APP_SECTOR_SIZE);
        if (!sector)
            return false;
        PY25Q16_ReadBuffer(sector + in, p, n);
        p += n;
        off += n;
        len -= n;
    }
    return true;
}

/* CRC-32 of len bytes of that span, continuing *crc (0 to start). */
static bool app_span_crc(uint8_t slot, uint32_t off, uint32_t len, uint32_t *crc)
{
    uint8_t part[128];
    while (len) {
        const uint32_t n = len < sizeof part ? len : sizeof part;
        if (!app_span(slot, off, part, n))
            return false;
        *crc = MB_Crc32Continue(*crc, part, n);
        off += n;
        len -= n;
    }
    return true;
}

/* Sectors of code, and of assets past the header page, that a header needs. */
static uint32_t app_code_sectors(const app_header_t *h)
{
    return (h->code_size + APP_SECTOR_SIZE - 1u) / APP_SECTOR_SIZE;
}

static uint32_t app_asset_sectors(uint16_t asset_size)
{
    return asset_size > APP_ASSET_MAX
        ? (asset_size - APP_ASSET_MAX + APP_SECTOR_SIZE - 1u) / APP_SECTOR_SIZE : 0u;
}

#define APP_LOG_SECTORS(flags) (((flags) & APP_FLAG_LOG_MASK) >> APP_FLAG_LOG_SHIFT)

/* Read the page map of the app in slot into *m and check it whole: its CRC,
 * its count, and pages in the pool, never the slot's own header page. A page
 * listed twice (a host bug) only breaks that app: its CRCs refuse it. */
static bool app_map_read(uint8_t slot, app_map_t *m)
{
    PY25Q16_ReadBuffer(APP_SLOT_BASE(slot) + APP_MAP_OFFSET, m, sizeof(*m));
    if (m->count > APP_MAP_MAX ||
        (uint16_t)MB_Crc32Bytes(&m->count, 2u + 2u * (uint32_t)m->count) != m->crc)
        return false;
    for (uint8_t i = 0; i < m->count; i++) {
        if (m->page[i] >= APP_POOL_PAGES || m->page[i] == slot)
            return false;
    }
    return true;
}

/* ---- v2 config (deferred, flash-backed) ----
 * Stored per app slot in the header sector, just after the 64-byte header. cfg_load
 * reads flash at launch (ReadBuffer bypasses the overlay cache). cfg_save only stages
 * into RAM - the app runs from the sector cache, so it cannot write flash itself; the
 * loader commits the staged bytes to flash after the app returns (RMW preserves the
 * slot header), tagged with the app's name. Updating an app erases its slot: the
 * tagged config is kept across that erase and handed back to the app of that name
 * only, so an update keeps the app's settings while another app installed in the
 * slot starts from its own defaults. */
#define APP_CFG_OFFSET 0x40u /* config area within the header sector */
#define APP_CFG_OWNER  0x50u /* name of the app the config belongs to */

static void app_cfg_load(uint8_t *buf, uint8_t len)
{
    if (app_state.cfg_proxy) {
        const uint8_t requested = len;
        if (app_state.cfg_target_slot < APP_SLOT_COUNT && len <= app_state.cfg_proxy_len) {
            PY25Q16_ReadBuffer(APP_SLOT_BASE(app_state.cfg_target_slot) + APP_ASSET_OFFSET +
                                   app_state.cfg_target_offset,
                               buf, len);
        } else {
            memset(buf, 0xFF, requested);
        }
        return;
    }

    if (len > APP_CONFIG_LOCAL_MAX)
        len = APP_CONFIG_LOCAL_MAX;
    const uint32_t base = APP_SLOT_BASE(app_state.run_slot);
    char name[APP_NAME_LEN], owner[APP_NAME_LEN];
    PY25Q16_ReadBuffer(base + offsetof(app_header_t, name), name, sizeof(name));
    PY25Q16_ReadBuffer(base + APP_CFG_OWNER, owner, sizeof(owner));
    /* This app's config, or an untagged one saved before the tag existed.
     * Another app's reads as erased flash, i.e. the app's defaults. */
    if ((uint8_t)owner[0] == 0xFFu || !memcmp(owner, name, sizeof(name)))
        PY25Q16_ReadBuffer(base + APP_CFG_OFFSET, buf, len);
    else
        memset(buf, 0xFF, len);
}
static void app_cfg_save(const uint8_t *buf, uint8_t len)
{
    if (app_state.cfg_proxy) {
        uint32_t magic;
        if (app_state.cfg_target_slot >= APP_SLOT_COUNT || len != app_state.cfg_proxy_len ||
            len < sizeof(magic))
            return;
        memcpy(&magic, buf, sizeof(magic));
        if (magic != app_state.cfg_target_magic)
            return;
    } else if (len > APP_CONFIG_LOCAL_MAX) {
        len = APP_CONFIG_LOCAL_MAX;
    }
    memcpy(app_state.cfg_buf, buf, len);
    app_state.cfg_len = len; /* mark dirty; the loader commits after the app returns */
}

// FKeys: stage the key table; the loader writes it to the slot's FKeys sector.
static void app_keys_save(const uint8_t *buf, uint8_t len)
{
    if (len > APP_CONFIG_PROXY_MAX)
        len = APP_CONFIG_PROXY_MAX;
    memcpy(app_state.cfg_buf, buf, len);
    app_state.cfg_len = len;
    app_state.cfg_keys = true;
}

_Static_assert(APP_CFG_OFFSET + APP_CONFIG_LOCAL_MAX <= APP_CFG_OWNER &&
                   APP_CFG_OWNER + APP_NAME_LEN <= APP_ORDER_OFFSET,
               "config, owner tag and logical order overlap");

/* ---- API level 2: time, randomness, read-only assets ---- */
static uint32_t app_rng_state = 0x2545F491u;

static uint32_t app_ticks_ms(void)
{
    return gGlobalSysTickCounter * 10u;
}

static uint32_t app_rand32(void)
{
    uint32_t x = app_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    app_rng_state = x;
    return x;
}

/* Fold fresh entropy into the persistent state: RSSI noise LSBs, the SysTick
 * phase of the key press that launched the app, and the 10 ms counter. */
static void app_rng_mix(void)
{
    app_rng_state ^=
        ((uint32_t)BK4819_ReadRegister(BK4819_REG_67) << 16) ^ SysTick->VAL ^ gGlobalSysTickCounter;
    if (app_rng_state == 0u)
        app_rng_state = 0x2545F491u;
    app_rand32();
}

static uint16_t app_asset_read(uint16_t offset, void *buf, uint16_t len)
{
    if (offset >= app_state.asset_size)
        return 0;
    if (len > app_state.asset_size - offset)
        len = app_state.asset_size - offset;
    /* The header page's part, then the asset sectors' from asset_sector on
     * (both checked at launch). */
    uint8_t *p = buf;
    uint32_t left = len;
    if (offset < APP_ASSET_MAX) {
        uint32_t n = APP_ASSET_MAX - offset;
        if (n > left)
            n = left;
        PY25Q16_ReadBuffer(APP_SLOT_BASE(app_state.run_slot) + APP_ASSET_OFFSET + offset, p, n);
        p += n;
        offset = (uint16_t)(offset + n);
        left -= n;
    }
    if (left && !app_span(app_state.run_slot,
                          (uint32_t)app_state.asset_sector * APP_SECTOR_SIZE +
                          offset - APP_ASSET_MAX, p, left))
        return 0;
    return len;
}

/* ---- API level 5: paged apps ----
 * The window lies in the overlay, like the rest of the app: reading the code
 * area (through the app's page map) into it bypasses the sector cache, which
 * holds nothing while an app runs.
 * app_leaf_open() checked the directory at launch; each entry is bounded
 * again here, against the code area and the window. */
static bool app_leaf_load(uint8_t id)
{
    if (id >= app_state.leaf_count)
        return false;
    if (id == app_state.leaf_cur)
        return true;

    uint8_t *const win = PY25Q16_OverlayBuffer() + app_state.leaf_win_off;
    const uint16_t win_size = app_state.leaf_win_size;
    /* Called from the window: the copy would overwrite its caller. */
    const uint8_t *const ret = (const uint8_t *)__builtin_return_address(0);
    if (ret >= win && ret < win + win_size)
        return false;

    const uint8_t slot = app_state.run_slot;
    app_leaf_t leaf;
    if (!app_span(slot, APP_CODE_OFFSET + sizeof(app_leaf_dir_t) + (uint32_t)id * sizeof(leaf),
                  &leaf, sizeof(leaf)) ||
        leaf.size == 0u || leaf.size > win_size ||
        leaf.off > app_state.leaf_code_size ||
        leaf.size > app_state.leaf_code_size - leaf.off)
        return false;

    app_state.leaf_cur = APP_LEAF_NONE;   /* until the copy is verified */
    if (!app_span(slot, APP_CODE_OFFSET + leaf.off, win, leaf.size) ||
        MB_Crc32Bytes(win, leaf.size) != leaf.crc32)
        return false;

    /* A branch past the leaf meets udf #0 (HardFault), not what the previous
     * leaf left there. win_off and win_size are even (app_leaf_open). */
    for (uint16_t *p = (uint16_t *)(win + ((leaf.size + 1u) & ~1u));
         p < (uint16_t *)(win + win_size); p++)
        *p = 0xDE00u;

    __DSB();
    __ISB();
    app_state.leaf_cur = id;
    return true;
}


/* ---- API level 2: integer division ----
 * The run-time helpers the firmware links anyway (App/compact_div.S over
 * libgcc's unsigned division), served as they are: their {quotient, remainder}
 * register pair is declared as one 64-bit return value (low word = r0). */
extern uint64_t __aeabi_idivmod(int32_t n, int32_t d);
extern uint64_t __aeabi_uidivmod(uint32_t n, uint32_t d);

/* ---- v2 battery / backlight ---- */
/* ---- API level 3: number formatting ----
 * One resident copy of the decimal formatter nearly every app carried: the
 * digits come out least significant first, one __aeabi_uidivmod each (GCC
 * would call the divide twice for u % 10 and u / 10), then are copied back in
 * order. Not NUL-terminated, returns the end. */
static char *app_append_u32(char *dst, uint32_t u)
{
    char digits[10];
    char *p = digits + sizeof(digits);
    do {
        const uint64_t qr = __aeabi_uidivmod(u, 10u);
        *--p = (char)('0' + (uint32_t)(qr >> 32));
        u = (uint32_t)qr;
    } while (u);
    do
        *dst++ = *p++;
    while (p < digits + sizeof(digits));
    return dst;
}

static char *app_append_i32(char *dst, int32_t v)
{
    uint32_t u = (uint32_t)v;
    if (v < 0) {
        *dst++ = '-';
        u = 0u - u;
    }
    return app_append_u32(dst, u);
}

/* ---- API level 3: the frequency as the main screen draws it ----
 * ui/main.c with ENABLE_BIG_FREQ: below 1 GHz, "144.800" in the big digits,
 * then the last two digits ("00") in the small font on the lower line, right
 * after them (95 px in all); from 1 GHz, the whole string in the normal font
 * (80 px). The drawing routines do not clip, so x is held where both fit. */
#define APP_FREQ_X_MAX (128u - 95u)

/* The dual-VFO screen's frequency, one line high, in the small bold font. */
static void app_draw_frequency_bold(uint32_t f_10hz, uint8_t x, uint8_t line)
{
    char s[16];
    sprintf(s, "%3u.%05u", (unsigned)(f_10hz / 100000u), (unsigned)(f_10hz % 100000u));
    UI_PrintStringSmallBold(s, x, 0, line);
}

static void app_draw_frequency(uint32_t f_10hz, uint8_t x, uint8_t line)
{
    char s[16];
    UI_FormatFrequency(s, f_10hz);
    char *o = s + strlen(s) - 2; /* the last two digits */
    if (x > APP_FREQ_X_MAX)
        x = APP_FREQ_X_MAX;
    if (f_10hz >= 100000000u) {
        UI_PrintString(s, x, 0, line, 8);
        return;
    }
    UI_PrintStringSmallNormal(o, (uint8_t)(x + (o - s - 1) * 13 + 3), 0, (uint8_t)(line + 1u));
    *o = '\0';
    UI_DisplayFrequency(s, x, line, false);
}

/* ---- API level 3: RX audio capture on PA4 ----
 * The sequence the PA4 apps proved on the radio (EPIRB 406 first): PA4 has no
 * DC reference of its own, so the MCU DAC (channel 1, output buffer off,
 * software trigger) holds it at mid-scale for the whole capture; the ADC reads
 * channel 4 with the sample time the battery channel 8 was given. One app
 * runs at a time, so the snapshot lives here instead of in each overlay. The
 * VFO pager (app/pager.c) uses it too, apps stopped: the rate a POCSAG carrier
 * is sent at. */
#define APP_AFC_ADC_CH_PA4 4u
#define APP_AFC_SMP4_POS   12u
#define APP_AFC_SMP8_POS   24u
#define APP_AFC_DAC_BIAS   ((1u << 0) | (1u << 1) | (1u << 2) | (7u << 3)) /* EN1 BOFF1 TEN1 TSEL1=111 */
#define APP_AFC_BIAS_CODE  2048u

static struct {
    uint32_t moder, rcc, dac, dhr, sqr3, smpr3;
    bool open;
} app_afc;
static bool app_af_timer; /* TIM14 samples it */

static void app_afc_select_pa4(void)
{
    ADC1->SMPR3 = (app_afc.smpr3 & ~(7u << APP_AFC_SMP4_POS)) |
                  (((app_afc.smpr3 >> APP_AFC_SMP8_POS) & 7u) << APP_AFC_SMP4_POS);
    ADC1->SQR3 = (app_afc.sqr3 & ~0x1Fu) | APP_AFC_ADC_CH_PA4;
}

static void app_afc_select_battery(void)
{
    ADC1->SQR3 = app_afc.sqr3;
    ADC1->SMPR3 = app_afc.smpr3;
}

__attribute__((noinline)) void app_af_capture_open(void)
{
    if (app_afc.open)
        return;
    /* Only what is ours: PA4's mode and the DAC clock. The background APRS keeps the capture open
     * for hours while the rest of GPIOA and APBENR1 moves on (UART, USB, backlight timers). */
    app_afc.moder = GPIOA->MODER & (3u << 8);
    app_afc.rcc = RCC->APBENR1 & RCC_APBENR1_DACEN;
    app_afc.dac = DAC1->CR;
    app_afc.dhr = DAC1->DHR12R1;
    app_afc.sqr3 = ADC1->SQR3;
    app_afc.smpr3 = ADC1->SMPR3;
    app_afc.open = true;
    GPIOA->MODER |= 3u << 8; /* PA4 analog */
    RCC->APBENR1 |= RCC_APBENR1_DACEN;
    DAC1->CR = APP_AFC_DAC_BIAS;
    DAC1->DHR12R1 = APP_AFC_BIAS_CODE;
    DAC1->SWTRIGR = 1u; /* DHR -> DOR */
    app_afc_select_pa4();
}

static uint16_t app_af_capture_sample(void)
{
    ADC1->CR2 |= ADC_CR2_SWSTART | ADC_CR2_EXTTRIG;
    for (uint16_t n = 0; !(ADC1->SR & ADC_SR_EOC) && n < 2000u; n++) {
    }
    return (uint16_t)(ADC1->DR & 0x0FFFu);
}

__attribute__((noinline)) void app_af_capture_close(void)
{
    if (!app_afc.open)
        return;
    app_afc.open = false;
    app_afc_select_battery();
    DAC1->CR = app_afc.dac;
    DAC1->DHR12R1 = app_afc.dhr;
    RCC->APBENR1 = (RCC->APBENR1 & ~RCC_APBENR1_DACEN) | app_afc.rcc;
    GPIOA->MODER = (GPIOA->MODER & ~(3u << 8)) | app_afc.moder;
}

/* The capture sampled at 9.6 kHz by TIM14's interrupt (app/pager.c), for the POCSAG pager's rate
 * finder and for APRS: never both, APRS stops while the pager watches a VFO. */
static void app_af_start(void)
{
    ADC1->CR2 |= ADC_CR2_SWSTART | ADC_CR2_EXTTRIG;
}
/* The conversion an interrupt started, finished and read: the ADC free. */
static void app_af_drain(void)
{
    for (unsigned n = 0; !(ADC1->SR & ADC_SR_EOC) && n < 2000u; n++) {
    }
    (void)ADC1->DR;
}
void app_af_timer_open(void)
{
    app_af_capture_open();
    app_af_timer = true;
    RCC->APBENR2 |= RCC_APBENR2_TIM14EN;
    TIM14->CR1 = 0;
    TIM14->PSC = 0;
    TIM14->ARR = 4999u; /* 48 MHz / 5000 */
    TIM14->CNT = 0;
    TIM14->SR = 0;
    TIM14->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM14_IRQn, 3);
    app_af_start();
    NVIC_EnableIRQ(TIM14_IRQn);
    TIM14->CR1 = TIM_CR1_CEN;
}
void app_af_timer_close(void)
{
    if (!app_af_timer)
        return;
    app_af_timer = false;
    NVIC_DisableIRQ(TIM14_IRQn);
    TIM14->CR1 = 0;
    TIM14->DIER = 0;
    TIM14->SR = 0;
    NVIC_ClearPendingIRQ(TIM14_IRQn);
    RCC->APBENR2 &= ~RCC_APBENR2_TIM14EN;
    app_af_drain();
    app_af_capture_close();
}

/* ---- API level 3: 48 MHz cycle clock ----
 * Re-read the tick until it is stable around the SysTick read. A reload the
 * interrupt has not served yet leaves the tick one behind: then count it and
 * take a fresh, post-reload phase.
 * At every launch the count is set APP_CYC_DIAGNOSTIC_WRAP_S seconds before
 * its 32-bit wrap, as Linux starts jiffies before theirs: an app that compares
 * it without a signed difference fails a few seconds after it starts, every
 * run, instead of once in a while depending on radio uptime. */
#define APP_CYC_HZ                48000000u
#define APP_CYC_DIAGNOSTIC_WRAP_S 10u
_Static_assert(APP_CYC_DIAGNOSTIC_WRAP_S > 0u && APP_CYC_DIAGNOSTIC_WRAP_S <= INT32_MAX / APP_CYC_HZ,
               "the diagnostic wrap must fit the signed deadline window");
#define APP_CYC_DIAGNOSTIC_START (0u - APP_CYC_HZ * APP_CYC_DIAGNOSTIC_WRAP_S)
static uint32_t app_cyc_base;

static uint32_t app_cycles_raw(void)
{
    uint32_t tick, val;
    do {
        tick = gGlobalSysTickCounter;
        val = SysTick->VAL;
    } while (tick != gGlobalSysTickCounter);
    if (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) {
        val = SysTick->VAL;
        tick++;
    }
    return tick * (SysTick->LOAD + 1u) + (SysTick->LOAD - val);
}

static uint32_t app_cycles_48mhz(void)
{
    return app_cycles_raw() + app_cyc_base;
}


static void app_draw_battery(void)
{
    UI_DrawBattery(gStatusLine + 111, gBatteryDisplayLevel, false);
}
static void app_battery_sample(void)
{
    BOARD_ADC_GetBatteryInfo(&gBatteryVoltages[gBatteryVoltageIndex], &gBatteryCurrent);
    gBatteryVoltageIndex = (gBatteryVoltageIndex + 1) % ARRAY_SIZE(gBatteryVoltages);
    BATTERY_GetReadings(false);
}

bool APP_AfCaptureYieldAdc(void)
{
    if (!app_afc.open)
        return false;
    if (app_af_timer) {
        NVIC_DisableIRQ(TIM14_IRQn);
        app_af_drain();
    }
    app_afc_select_battery();
    return true;
}
void APP_AfCaptureResumeAdc(void)
{
    app_afc_select_pa4();
    if (app_af_timer) {
        app_af_start();
        NVIC_EnableIRQ(TIM14_IRQn);
    }
}

/* ---- v2 TX (beacon) ---- */
static uint8_t app_tx_state(void)
{
    if (TX_freq_check(gTxVfo->pTX->Frequency) != 0)
        return 1; /* TX disable */
    if (gBatteryDisplayLevel == 0)
        return 2; /* battery low */
    if (gBatteryDisplayLevel > 6)
        return 3; /* voltage high */
    if (gTxVfo->Modulation != MODULATION_FM)
        return 1;
    return 0;
}
static void app_tx_tone(uint16_t hz)
{
    BK4819_TransmitTone(false, hz);
}
static void app_tx_mute(bool on)
{
    if (on)
        BK4819_EnterTxMute();
    else
        BK4819_ExitTxMute();
}
static void app_tx_end(void)
{
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);
    RADIO_SetupRegisters(true);
}
static void app_tx_carrier(bool on)
{
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, on);
}
static uint32_t app_tx_freq(void)
{
    return gTxVfo->pTX->Frequency;
}
/* The station callsign: the one an app set (my_call_set: APRS Edit, CW Mem
 * Edit; F4HWN v8 keeps it at 0x00A190, Falcon's memory of the lists), else the one of the boot
 * message, as before API level 5. NUL-padded to len. */
#define APP_MY_CALL_ADDR SETTINGS_MY_CALL_ADDR
void APP_MyCall(char *buf, uint8_t len)
{
    char raw[12];
    uint8_t n = 0;
    memset(buf, 0, len);
    memset(raw, 0, sizeof(raw));
    if (app_state.my_call_pending)
        memcpy(raw, app_state.my_call_buf, APP_MY_CALL_MAX);
    else {
        PY25Q16_ReadBuffer(APP_MY_CALL_ADDR, raw, APP_MY_CALL_MAX);
        if (!raw[0] || (uint8_t)raw[0] == 0xFFu)
            PY25Q16_ReadBuffer(0x00A0C8u, raw, sizeof(raw));
    }
    for (uint8_t i = 0; i < sizeof(raw) && (uint8_t)(n + 1) < len; i++) {
        char c = raw[i];
        if (c == '\0' || (uint8_t)c == 0xFFu)
            break;
        if (c >= 'a' && c <= 'z')
            c -= 32;
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/')
            buf[n++] = c;
    }
}
static void app_my_call_set(const char *call, uint8_t len)
{
    for (uint8_t i = 0; i < APP_MY_CALL_MAX; i++)
        app_state.my_call_buf[i] = i < len ? call[i] : '\0';
    app_state.my_call_pending = true;
}
/* After the app: the filtered callsign, as my_call gives it. */
static void app_my_call_commit(void)
{
    if (!app_state.my_call_pending)
        return;
    char call[APP_MY_CALL_MAX + 1u];
    APP_MyCall(call, sizeof(call));
    app_state.my_call_pending = false;
    PY25Q16_WriteBuffer(APP_MY_CALL_ADDR, call, APP_MY_CALL_MAX, false);
    PY25Q16_InvalidateCache();
}

#ifdef ENABLE_FMRADIO
/* ---- v2 broadcast FM (BK1080), sovereign (no BK4819 dual-watch) ---- */
static void app_fm_enter(uint16_t f, uint8_t b)
{
    BK1080_Init(f, b);
    BK4819_PickRXFilterPathBasedOnFrequency(10320000); /* FM band antenna filter */
    GPIO_EnableAudioPath();
    gEnableSpeaker = true;
}
static void app_fm_exit(void)
{
    GPIO_DisableAudioPath();
    gEnableSpeaker = false;
    BK1080_Init0();
    BK4819_PickRXFilterPathBasedOnFrequency(gRxVfo->pRX->Frequency); /* restore RX filter */
}
static int8_t app_fm_valid(uint16_t f, uint16_t lo)
{
    return (int8_t)FM_CheckFrequencyLock(f, lo);
}

static void app_fm_state(app_fm_state_t *s, bool write)
{
    if (write) {
        gEeprom.FM_FrequencyPlaying = s->freq_playing;
        gEeprom.FM_SelectedFrequency = s->sel_freq;
        gEeprom.FM_Band = s->band & 3u;
        gEeprom.FM_IsMrMode = s->is_mr ? true : false;
        gEeprom.FM_SelectedChannel = s->sel_ch;
    } else {
        s->freq_playing = gEeprom.FM_FrequencyPlaying;
        s->sel_freq = gEeprom.FM_SelectedFrequency;
        s->band = gEeprom.FM_Band;
        s->is_mr = gEeprom.FM_IsMrMode;
        s->sel_ch = gEeprom.FM_SelectedChannel;
    }
}
static void app_fm_commit(void)
{
    app_state.fm_dirty = true;
}
#endif

/* Internal callers discard the header on failure, so read directly into their
 * aligned object without another 64-byte stack object and copy. */
static uint8_t app_read_validated_header(uint8_t slot, app_header_t *h)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;

    PY25Q16_ReadBuffer(APP_SLOT_BASE(slot), h, sizeof(*h));

    /* A paged app runs a root of at most APP_OVERLAY_MAX bytes; its code area
     * can take the whole map (checked further by app_leaf_open at launch).
     * The map itself is checked at launch (app_map_read): the scans that
     * list, resolve or shortcut apps only read the 64-byte header. */
    const bool paged = (h->flags & APP_FLAG_PAGED) != 0u;
    const uint32_t code_max = paged ? APP_MAP_MAX * APP_SECTOR_SIZE : APP_OVERLAY_MAX;

    if (h->magic != APP_MAGIC)               return APP_ERR_MAGIC;
    if (h->hdr_version != APP_HDR_VERSION)    return APP_ERR_MAGIC;
    if (h->abi_major != APP_ABI_MAJOR || h->api_min == 0u ||
        h->api_min > APP_API_LEVEL ||
        (paged && h->api_min < APP_API_LEAVES)) return APP_ERR_ABI;
    if (!(h->flags & APP_FLAG_COMMITTED))     return APP_ERR_NOT_COMMITTED;
    if (h->required_caps & ~APP_AVAILABLE_CAPS) return APP_ERR_CAP;
    if (h->code_size < 2u || h->code_size > code_max ||
        (uint32_t)h->entry_off > h->code_size - 2u ||   /* leave room for a 2-byte Thumb insn */
        (h->entry_off & 1u) != 0u ||                   /* entry must be Thumb-aligned (even) */
        app_code_sectors(h) + app_asset_sectors(h->asset_size) +
        APP_LOG_SECTORS(h->flags) > APP_MAP_MAX)
        return APP_ERR_SIZE;

    return APP_OK;
}

/* Resolve an optional configuration-proxy descriptor from the running app's
 * asset prefix.  The descriptor is declarative: resident code knows nothing
 * about APRS or any other editor/target pair.  The target may be the running
 * app itself: a block of its own assets then persists more than 16 bytes. */
static __attribute__((noinline)) void app_config_proxy_resolve(void)
{
    app_state.cfg_proxy = false;
    app_state.cfg_target_slot = 0xFFu;
    app_state.cfg_proxy_len = 0u;
    app_state.cfg_target_offset = 0u;
    app_state.cfg_target_magic = 0u;

    if (app_state.asset_size < sizeof(app_config_proxy_t))
        return;

    app_config_proxy_t proxy;
    PY25Q16_ReadBuffer(APP_SLOT_BASE(app_state.run_slot) + APP_ASSET_OFFSET, &proxy, sizeof(proxy));
    if (proxy.magic != APP_CONFIG_PROXY_MAGIC)
        return;

    /* Once the marker matches, never fall back to the editor's ordinary
     * config area: an invalid or missing target must remain a read-only error. */
    app_state.cfg_proxy = true;
    /* The block lies in the target's header page, which the commit rewrites
     * with one erase. */
    if (proxy.reserved != 0u || proxy.target_len == 0u || proxy.target_len > APP_CONFIG_PROXY_MAX ||
        proxy.target_offset > APP_ASSET_MAX - proxy.target_len)
        return;

    for (uint8_t slot = 0; slot < APP_SLOT_COUNT; slot++) {
        app_header_t target;
        if (app_read_validated_header(slot, &target) != APP_OK ||
            memcmp(target.name, proxy.target_name, APP_NAME_LEN) != 0 ||
            proxy.target_offset > target.asset_size ||
            proxy.target_len > target.asset_size - proxy.target_offset)
            continue;

        uint32_t magic;
        PY25Q16_ReadBuffer(APP_SLOT_BASE(slot) + APP_ASSET_OFFSET + proxy.target_offset, &magic,
                           sizeof(magic));
        if (magic != proxy.target_magic)
            continue;

        app_state.cfg_target_slot = slot;
        app_state.cfg_target_offset = proxy.target_offset;
        app_state.cfg_target_magic = proxy.target_magic;
        app_state.cfg_proxy_len = proxy.target_len;
        return;
    }
}

/* ---- hand-off (API level 3) ----
 * handoff() only resolves the target and stages the message; the launch happens
 * in APP_LaunchOverlay once the running app has returned and its config is
 * committed, so the overlay is never overwritten under the running code. */
_Static_assert(APP_HANDOFF_MAX >= 1u && APP_HANDOFF_MAX <= UINT8_MAX,
               "hand-off lengths are uint8_t: a larger mailbox would wrap the clamp");

/* A header's NUL-padded name against a C string, like strncmp over
 * APP_NAME_LEN: never reads name past its NUL, nor past APP_NAME_LEN bytes. */
static bool app_name_is(const char field[APP_NAME_LEN], const char *name)
{
    for (uint8_t i = 0; i < APP_NAME_LEN; i++) {
        if (field[i] != name[i])
            return false;
        if (name[i] == '\0')
            return true;
    }
    return true;
}

static bool app_handoff(const char *name, const void *msg, uint8_t len)
{
    /* The last call wins: start from an empty mailbox, which a failed call
     * leaves as is.  It also drops a message this app has not read. */
    app_state.handoff_next = 0;
    app_state.handoff_len = 0;
    app_state.handoff_unread = false;
    const uint32_t overlay_vma = (uint32_t)PY25Q16_OverlayBuffer();
    for (uint8_t slot = 0; slot < APP_SLOT_COUNT; slot++) {
        app_header_t h;
        if (app_read_validated_header(slot, &h) != APP_OK || h.link_vma != overlay_vma ||
            !app_name_is(h.name, name))
            continue;
        if (len > APP_HANDOFF_MAX)
            len = APP_HANDOFF_MAX; /* bounds the copy into handoff_buf */
        if (len)
            memcpy(app_state.handoff_buf, msg, len);
        app_state.handoff_len = len;
        app_state.handoff_from = app_state.run_slot;
        app_state.handoff_next = slot + 1u;
        return true;
    }
    return false;
}

static int16_t app_handoff_read(void *buf, uint8_t max, char *from)
{
    if (!app_state.handoff_unread)
        return -1;
    app_state.handoff_unread = false; /* read once */
    const uint8_t len = app_state.handoff_len;
    const uint8_t n = len < max ? len : max; /* bounds the copy into the app's buf */
    if (n)
        memcpy(buf, app_state.handoff_buf, n);
    if (from) {
        PY25Q16_ReadBuffer(APP_SLOT_BASE(app_state.handoff_from) + offsetof(app_header_t, name), from,
                           APP_NAME_LEN);
        from[APP_NAME_LEN] = '\0';
    }
    return len;
}


uint8_t APP_ValidateSlot(uint8_t slot, app_header_t *out_header)
{
    app_header_t h;
    const uint8_t rc = app_read_validated_header(slot, &h);
    /* Preserve the public API: a failed validation leaves out_header intact. */
    if (rc == APP_OK && out_header)
        *out_header = h;
    return rc;
}

uint8_t APP_SlotRevision(void)
{
    return app_state.slot_revision;
}

void APP_NotifySlotChanged(void)
{
    app_state.shortcuts_cached = false;
    app_state.slot_revision++;
}

/* Position of a shortcut ID in shortcut_slots[], -1 if unknown.  Every
 * position goes through SHORTCUT_POS, which refuses to compile one that is not
 * below APP_SHORTCUT_COUNT: a new shortcut takes the next position and raises
 * the count. */
#define SHORTCUT_POS(p)                                                                                      \
    __extension__({                                                                                          \
        _Static_assert((p) < APP_SHORTCUT_COUNT, "shortcut position not below APP_SHORTCUT_COUNT");          \
        (int8_t)(p);                                                                                         \
    })
static int8_t app_shortcut_index(uint8_t shortcut)
{
    if (shortcut == APP_SHORTCUT_FM)
        return SHORTCUT_POS(0);
    if (shortcut == APP_SHORTCUT_FOXHUNT)
        return SHORTCUT_POS(1);
    if (shortcut == APP_SHORTCUT_BEACON)
        return SHORTCUT_POS(2);
    if (shortcut == APP_SHORTCUT_BEAM)
        return SHORTCUT_POS(3);
    if (shortcut == APP_SHORTCUT_TONECALL)
        return SHORTCUT_POS(4);
    if (shortcut == APP_SHORTCUT_FMESSAGE)
        return SHORTCUT_POS(5);
    if (shortcut == APP_SHORTCUT_APRS) /* found by its header only: the unread APRS frames' badge */
        return SHORTCUT_POS(6);
    return -1;
}
_Static_assert(APP_SLOT_COUNT < 0xFFu, "0xFF marks a shortcut no app holds");

static void app_cache_shortcuts(void)
{
    if (app_state.shortcuts_cached)
        return;

    memset(app_state.shortcut_slots, 0xFF, sizeof(app_state.shortcut_slots));
    const uint32_t overlay_vma = (uint32_t)PY25Q16_OverlayBuffer();

    for (uint8_t slot = 0; slot < APP_SLOT_COUNT; slot++) {
        app_header_t h;
        if (app_read_validated_header(slot, &h) != APP_OK || h.link_vma != overlay_vma)
            continue;

        const uint8_t shortcut = (uint8_t)((h.flags & APP_FLAG_SHORTCUT_MASK) >> APP_FLAG_SHORTCUT_SHIFT);
        const int8_t index = app_shortcut_index(shortcut);
        if (index >= 0 && app_state.shortcut_slots[index] == 0xFFu)
            app_state.shortcut_slots[index] = slot; /* the first app wins */
    }

    app_state.shortcuts_cached = true;
}

/* Slot of the app holding a shortcut ID, 0xFF if none. */
static uint8_t app_shortcut_slot(uint8_t shortcut)
{
    const int8_t index = app_shortcut_index(shortcut);
    if (index < 0)
        return 0xFFu;
    app_cache_shortcuts();
    return app_state.shortcut_slots[index];
}

bool APP_OverlayShortcutInstalled(uint8_t shortcut)
{
    return app_shortcut_slot(shortcut) != 0xFFu;
}

uint8_t APP_LaunchOverlayShortcut(uint8_t shortcut)
{
    const uint8_t slot = app_shortcut_slot(shortcut);
    if (slot == 0xFFu)
        return APP_ERR_MAGIC;
    app_state.shortcut_launch = true;
    return APP_LaunchOverlay(slot);
}

uint8_t APP_SlotInfo(uint8_t slot, app_header_t *out_header)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    app_header_t local;
    app_header_t *h = out_header ? out_header : &local;
    /* Slot info returns the raw header even when its magic is invalid. A
     * header of another version (the fixed slots of version 1) is no app:
     * its pages are free. */
    PY25Q16_ReadBuffer(APP_SLOT_BASE(slot), h, sizeof(*h));
    return (h->magic == APP_MAGIC && h->hdr_version == APP_HDR_VERSION)
        ? APP_OK : APP_ERR_MAGIC;
}

uint8_t APP_SlotOrder(uint8_t slot)
{
    uint8_t order = APP_ORDER_NONE;
    if (slot < APP_SLOT_COUNT)
        PY25Q16_ReadBuffer(APP_SLOT_BASE(slot) + APP_ORDER_OFFSET,
                           &order, sizeof(order));
    return order < APP_SLOT_COUNT ? order : APP_ORDER_NONE;
}

uint8_t APP_SlotRead(uint8_t slot, uint32_t offset, void *data, uint32_t len)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    return len && app_span(slot, offset, data, len) ? APP_OK : APP_ERR_SIZE;
}

/* ---- API level 5: the record log ----
 * Two parts, shown as one list, newest first: the app's queue, records it
 * keeps in its own RAM (app_log_queue_t, newest first), then the log proper,
 * in the log sectors of the running app (APP_FLAG_LOG: the sectors past its
 * code and its assets, APP_LOG_SECTORS_MAX at most). FLUSH moves the queue to
 * the log, oldest first. Without a log sector the queue is all there is, and
 * FLUSH leaves it as it is.
 *
 * The log sectors make a ring, written in their order. A log sector starts
 * with its generation, programmed right after its erase: the sector with the
 * highest generation is the newest, the ones before it in the ring are older,
 * and full. Then come the records, one after the other, each in a place of
 * its own size: a start word (this power-on's tag in the upper 24 bits, the
 * bytes stored in the low byte), an end word, the bytes stored (rounded up to
 * 4). Those are the whole record, or with APP_LOG_LEN_AT, the record up to its
 * length byte and the bytes that byte counts. The start word is programmed
 * first, so the place after the last one started is always blank and the walk
 * from the first record finds every place; then the record; the end word (0)
 * last, so a record a switch-off cut short reads as lost. When the next record
 * does not fit in the newest sector, it erases the next one in the ring, which
 * becomes the newest: the records it held, the oldest, are dropped. Every
 * erase and program goes straight to the flash (the *Raw driver calls,
 * which only drop the cache), never through the sector cache the app runs
 * from. The pool lies above the config banks, where physical and mapped
 * addresses are the same. */
#define APP_LOG_TAG_SIZE  8u
#define APP_LOG_FREE      0xFFFFFFFFu   /* an erased word */

_Static_assert(APP_LOG_REC_MAX <= 0xFFu,
               "the bytes stored must fit the start word's low byte");

typedef struct {
    uint32_t start;    /* app_log_boot's upper 24 bits | the bytes stored */
    uint32_t done;     /* 0 once the record is complete                   */
} app_log_tag_t;

/* Zeroed at each launch and OPEN: nothing open (size 0), no queue, no log. */
static struct {
    void *const *queue;    /* the app's queue (OPEN), or NULL               */
    uint8_t *queued;       /* its count, kept by the app                    */
    uint32_t cur;          /* the newest sector's address; 0: none written  */
    uint32_t gen;          /* its generation                                */
    uint16_t used;         /* its bytes used: where its next record goes    */
    uint16_t held;         /* records in the log, every sector              */
    uint16_t count[APP_LOG_SECTORS_MAX];   /* records in each log sector    */
    uint8_t  size;         /* record bytes; 0: not open                     */
    uint8_t  len_at;       /* offset of the length byte + 1; 0: whole records */
    uint8_t  first;        /* logical sector of the first log sector        */
    uint8_t  sectors;      /* log sectors: 0 (no log) to APP_LOG_SECTORS_MAX */
    uint8_t  newest;       /* the newest log sector, 0-based                */
} app_log;

/* This power-on's tag, in the upper 24 bits: a record that carries it was
 * written since, so the ticks_ms values in it count from the same origin.
 * Drawn at the first OPEN, from the generator each launch mixes with RSSI
 * noise; never 0, and bit 31 clear: a start word is never an erased word. */
static uint32_t app_log_boot;

static uint32_t app_log_queued(void)
{
    return app_log.queued ? *app_log.queued : 0u;
}

/* Address of log sector i (0-based); 0 when the map lacks it, which the map
 * check at launch rules out. */
static uint32_t app_log_sector(uint32_t i)
{
    return app_sector_addr(app_state.run_slot, app_log.first + i);
}

/* Walks the records of a sector from its first one, n at most: returns how
 * many it passed, and in *off the offset of the place past them. A start
 * word that is no record's (left by an erase a switch-off cut short) ends the
 * walk with the sector taken as full. */
static uint32_t app_log_walk(uint32_t sector, uint32_t n, uint32_t *off)
{
    uint32_t i = 0u, o = 4u;
    while (i < n && o + APP_LOG_TAG_SIZE < APP_SECTOR_SIZE) {
        uint32_t w;
        PY25Q16_ReadBuffer(sector + o, &w, sizeof(w));
        if (w == APP_LOG_FREE)
            break;
        w &= 0xFFu;
        if (!w || w > app_log.size) {
            o = APP_SECTOR_SIZE;
            break;
        }
        o += APP_LOG_TAG_SIZE + ((w + 3u) & ~3u);
        i++;
    }
    *off = o;
    return i;
}

static int32_t app_log_open(uint32_t arg, const app_log_queue_t *q)
{
    const uint32_t size = arg & 0xFFFFu;
    memset(&app_log, 0, sizeof(app_log));
    if (!size || size > APP_LOG_REC_MAX || (arg >> 16) > size)
        return APP_LOG_BAD_ARG;
    app_log.size   = (uint8_t)size;
    app_log.len_at = (uint8_t)(arg >> 16);
    if (q) {
        app_log.queue  = q->rec;
        app_log.queued = q->count;
    }
    if (!app_log_boot)
        app_log_boot = (app_rand32() >> 1) | 0x100u;

    /* The log sectors follow the code and the assets (the header and the map
     * were checked at launch). */
    if (!app_state.log_sectors)
        return APP_LOG_NO_AREA;
    app_log.first   = (uint8_t)(app_state.asset_sector +
                                app_asset_sectors(app_state.asset_size));
    app_log.sectors = app_state.log_sectors;

    /* Count the records of every sector; the newest one, the highest
     * generation, also gives the place of the next record. */
    for (uint32_t i = 0u; i < app_log.sectors; i++) {
        const uint32_t sector = app_log_sector(i);
        uint32_t gen = APP_LOG_FREE;
        if (sector)
            PY25Q16_ReadBuffer(sector, &gen, sizeof(gen));
        if (gen == APP_LOG_FREE)
            continue;
        uint32_t off;
        app_log.count[i] = (uint16_t)app_log_walk(sector, APP_SECTOR_SIZE, &off);
        app_log.held = (uint16_t)(app_log.held + app_log.count[i]);
        if (!app_log.cur || gen > app_log.gen) {
            app_log.cur    = sector;
            app_log.gen    = gen;
            app_log.newest = (uint8_t)i;
            app_log.used   = (uint16_t)off;
        }
    }
    return 0;
}

static int32_t app_log_read(uint32_t back, void *rec)
{
    const uint32_t queued = app_log_queued();
    if (back < queued) {
        memcpy(rec, app_log.queue[back], app_log.size);
        return (int32_t)app_log.size + APP_LOG_THIS_BOOT;
    }
    back -= queued;
    int32_t rc = APP_LOG_BAD_ARG;
    uint32_t len = 0u;
    if (back < app_log.held) {
        /* The newest sector's records, then back along the ring. */
        uint32_t i = app_log.newest;
        while (back >= app_log.count[i]) {
            back -= app_log.count[i];
            i = (i ? i : app_log.sectors) - 1u;
        }
        const uint32_t sector = app_log_sector(i);
        uint32_t off;
        app_log_walk(sector, app_log.count[i] - 1u - back, &off);
        app_log_tag_t tag;
        PY25Q16_ReadBuffer(sector + off, &tag, sizeof(tag));
        const uint32_t n = tag.start & 0xFFu;
        rc = APP_LOG_LOST;
        if (tag.done == 0u && n <= app_log.size) {
            len = n;
            PY25Q16_ReadBuffer(sector + off + APP_LOG_TAG_SIZE, rec, len);
            rc = (int32_t)len +
                 (((tag.start ^ app_log_boot) & ~0xFFu) ? 0 : APP_LOG_THIS_BOOT);
        }
    }
    memset((uint8_t *)rec + len, 0, app_log.size - len);
    return rc;
}

/* The queue to the log, its oldest record first. When a record does not fit
 * in the newest sector (or none was written yet), it starts the next one in
 * the ring: erased (35 ms typically, 300 ms at worst), then given the next
 * generation. */
static void app_log_flush(void)
{
    if (!app_log.sectors)
        return;
    while (app_log_queued()) {
        const uint8_t *rec = app_log.queue[*app_log.queued - 1u];
        /* The bytes stored, rounded up to 4 within the record: an app may
         * keep a mark in the byte past an empty tail. */
        uint32_t len = app_log.len_at ? app_log.len_at + rec[app_log.len_at - 1u]
                                      : app_log.size;
        len = (len + 3u) & ~3u;
        if (len > app_log.size)
            len = app_log.size;
        const uint32_t place = APP_LOG_TAG_SIZE + ((len + 3u) & ~3u);
        if (!app_log.cur || app_log.used + place > APP_SECTOR_SIZE) {
            uint32_t i = 0u;
            if (app_log.cur && app_log.newest + 1u < app_log.sectors)
                i = app_log.newest + 1u;
            const uint32_t sector = app_log_sector(i);
            if (!sector)
                return;
            app_log.held = (uint16_t)(app_log.held - app_log.count[i]);
            app_log.count[i] = 0u;
            app_log.gen++;
            PY25Q16_EraseRaw(sector);
            PY25Q16_ProgramRaw(sector, &app_log.gen, sizeof(app_log.gen));
            app_log.cur    = sector;
            app_log.newest = (uint8_t)i;
            app_log.used   = 4u;
        }
        const uint32_t addr = app_log.cur + app_log.used;
        const app_log_tag_t tag = { (app_log_boot & ~0xFFu) | len, 0u };
        PY25Q16_ProgramRaw(addr, &tag.start, sizeof(tag.start));
        PY25Q16_ProgramRaw(addr + APP_LOG_TAG_SIZE, rec, len);
        PY25Q16_ProgramRaw(addr + 4u, &tag.done, sizeof(tag.done));
        app_log.count[app_log.newest]++;
        app_log.held++;
        app_log.used = (uint16_t)(app_log.used + place);
        (*app_log.queued)--;
    }
}

static void app_log_clear(void)
{
    if (app_log.queued)
        *app_log.queued = 0u;
    for (uint32_t i = 0u; i < app_log.sectors; i++) {
        const uint32_t sector = app_log_sector(i);
        if (sector)
            PY25Q16_EraseRaw(sector);
        app_log.count[i] = 0u;
    }
    app_log.cur  = 0u;
    app_log.held = 0u;
}

static int32_t app_rec_log(uint8_t op, uint32_t arg, void *rec)
{
    switch (op) {
    case APP_LOG_OPEN: {
        const int32_t rc = app_log_open(arg, rec);
        if (rc < 0)
            return rc;
        break;
    }
    case APP_LOG_COUNT:
        break;
    case APP_LOG_READ:
        return app_log_read(arg, rec);
    case APP_LOG_FLUSH:
        app_log_flush();
        break;
    case APP_LOG_CLEAR:
        app_log_clear();
        break;
    default:
        return APP_LOG_BAD_ARG;
    }
    return (int32_t)(app_log_queued() + app_log.held);
}

/* The CRC asset_crc keeps (its low 16 bits) of the assets of the app in
 * slot: the header page's part from head, in RAM, then the asset sectors'
 * from the flash. */
static bool app_assets_crc(uint8_t slot, const app_header_t *h, const uint8_t *head,
                           uint32_t *crc)
{
    const uint32_t n = h->asset_size < APP_ASSET_MAX ? h->asset_size : APP_ASSET_MAX;
    *crc = MB_Crc32Bytes(head, n);
    return h->asset_size <= APP_ASSET_MAX ||
           app_span_crc(slot, (1u + app_code_sectors(h)) * APP_SECTOR_SIZE,
                        h->asset_size - APP_ASSET_MAX, crc);
}

/* Write back the header page of the app in slot, held in the workspace, its
 * assets patched there: their new CRC goes with them in the same erase. */
static void app_assets_write(uint8_t slot, uint8_t *ws)
{
    uint32_t crc;
    if (!app_assets_crc(slot, (const app_header_t *)ws, ws + APP_ASSET_OFFSET, &crc))
        return;
    const uint16_t crc16 = (uint16_t)crc;
    memcpy(ws + offsetof(app_header_t, asset_crc), &crc16, sizeof(crc16));
    PY25Q16_OverlayWriteSector(APP_SLOT_BASE(slot));
}

/* APP_FLAG_SAVE_SCREEN: the screen the app left in the display buffers replaces
 * the last APP_SCREEN_SAVE_LEN bytes of its assets. Nothing was staged: those
 * buffers are resident RAM, and the overlay the app just left is free again to
 * hold the header sector while it is patched (screen, asset CRC) and written
 * back with one erase. An unchanged screen costs no write. The block must lie
 * in the header page. */
static void app_screen_save(uint8_t slot, uint16_t asset_size, uint8_t *ws)
{
    if (asset_size < APP_SCREEN_SAVE_LEN || asset_size > APP_ASSET_MAX)
        return;
    uint8_t *const screen = ws + APP_ASSET_OFFSET + asset_size - APP_SCREEN_SAVE_LEN;
    PY25Q16_InvalidateCache();           /* the overlay held app code */
    PY25Q16_ReadBuffer(APP_SLOT_BASE(slot), ws, APP_SECTOR_SIZE);
    if (!memcmp(screen, gStatusLine, sizeof(gStatusLine)) &&
        !memcmp(screen + sizeof(gStatusLine), gFrameBuffer, sizeof(gFrameBuffer)))
        return;
    memcpy(screen, gStatusLine, sizeof(gStatusLine));
    memcpy(screen + sizeof(gStatusLine), gFrameBuffer, sizeof(gFrameBuffer));
    app_assets_write(slot, ws);
}

/* All services are immutable.  Keeping the table in flash avoids rebuilding a
 * roughly quarter-kilobyte automatic object on every launch and removes that
 * object from the launcher's stack frame.  Callbacks must also obey the ABI's
 * no-external-flash-write rule while entry() is running. */
/* ---- API level 4: memory channels, scan lists, TX power, GPS ---- */
static uint16_t mr_pending = 0xFFFFu; /* memory staged by mr(APP_MR_STAGE) */
static bool tx_power_set;             /* tx_power changed the PA: redone after the app */

static int app_mr_read(uint16_t ch, app_mr_channel_t *out)
{
    if (ch >= MR_CHANNELS_MAX || !RADIO_CheckValidChannel(ch, false, 0))
        return APP_MR_INVALID;
    const uint32_t frequency = SETTINGS_FetchChannelFrequency(ch);
    if (frequency == 0u || frequency == UINT32_MAX)
        return APP_MR_INVALID;
    if (out) {
        out->rx_frequency = frequency;
        memset(out->name, 0, sizeof out->name);
        SETTINGS_FetchChannelName(out->name, ch);
        out->name[sizeof out->name - 1] = 0;
    }
    const uint8_t list = MR_GetChannelAttributes(ch)->scanlist;
    return list <= MR_CHANNELS_LIST ? list : 0;
}

static int app_mr(uint8_t op, uint16_t index, void *out)
{
    if (op == APP_MR_READ)
        return app_mr_read(index, out);
    if (op == APP_MR_LIST_NAME) {
        if (index < 1u || index > MR_CHANNELS_LIST)
            return APP_MR_INVALID;
        const char *const name = gListName[index - 1u];
        uint8_t n = 0;
        while (n < sizeof gListName[0] && name[n] >= 32 && name[n] < 127)
            n++;
        while (n && name[n - 1u] == ' ')
            n--;
        if (out) {
            memcpy(out, name, n);
            ((char *)out)[n] = 0;
        }
        return n;
    }
    if (op == APP_MR_STAGE) {
        if (mr_pending != 0xFFFFu || beam_dirty || app_mr_read(index, NULL) < 0)
            return APP_MR_INVALID;
        mr_pending = index;
        gAppVfoExit = true;
        return 0;
    }
    return APP_MR_INVALID;
}

/* After the app: the staged memory on the TX VFO, as a typed channel number. */
static void app_mr_commit(void)
{
    if (mr_pending == 0xFFFFu)
        return;
    const uint16_t ch = mr_pending;
    const uint8_t vfo = gEeprom.TX_VFO;
    mr_pending = 0xFFFFu;
    gEeprom.MrChannel[vfo] = ch;
    gEeprom.ScreenChannel[vfo] = ch;
    RADIO_ConfigureChannel(vfo, VFO_CONFIGURE_RELOAD);
    SETTINGS_SaveVfoIndices();
    gFlagReconfigureVfos = true;
}

/* The PA setting of the app's own transmissions; the VFO keeps its power,
 * recomputed when the app returns. */
static uint8_t app_tx_power(uint8_t level)
{
    /* v7 levels: 0 USER, 1..5 LOW1..LOW5, 6 MID, 7 HIGH; Falcon's power
     * index 0..6 is LOW..HIGH (no USER: taken as the lowest). */
    VFO_Info_t *const vfo = gTxVfo;
    const uint8_t own = vfo->OUTPUT_POWER;
    if (level <= 7u) {
        vfo->OUTPUT_POWER = POWER_FromIndex(level ? level - 1u : 0u);
        tx_power_set = true;
        RADIO_ConfigureSquelchAndOutputPower(vfo);
        vfo->OUTPUT_POWER = own;
    }
    return (uint8_t)(POWER_ToIndex(own) + 1u);
}

static bool app_gps_position(app_gps_position_t *out)
{
    (void)out;
    return false; /* no K5Viewer GPS on Falcon */
}

static uint32_t app_memory_read(uint16_t channel, char *name)
{
    if (channel == 0xffffu)
        return MR_CHANNELS_MAX;
    if (channel >= MR_CHANNELS_MAX || !RADIO_CheckValidChannel(channel, false, 0))
        return 0;
    if (name)
        SETTINGS_FetchChannelName(name, channel);
    return SETTINGS_FetchChannelFrequency(channel);
}

/* radio_ctl: the receiver, for F4HWN v8's Spectrum app (its code). Falcon has no scan range of the
 * VFOs: 0 to 0, the app then opens on the VFO. */
static int32_t app_radio_ctl(uint8_t op, uint32_t arg, void *out)
{
    /* Spectrum's scanStepBWRegValues read through its uint8_t
     * GetBWRegValueForScan(): REG_43 gets the low byte only. */
    static const uint8_t spectrum_scan_bw[] = {
        0x58u, 0x58u, 0x58u, 0x58u, 0x58u, 0x58u, 0x58u, 0x48u,
        0x48u, 0x08u, 0x28u, 0x28u, 0x28u, 0x28u, 0x28u,
    };
    static const uint16_t spectrum_listen_bw[] = { 0x3628u, 0x7F08u, 0x4858u };

    switch (op) {
        case APP_RADIO_INFO: {
            if (out == NULL)
                return APP_RADIO_ERROR;
            app_radio_info_t *const info = (app_radio_info_t *)out;
            info->scan_start = 0u;
            info->scan_stop  = 0u;
            info->f_min            = frequencyBandTable[0].lower;
            info->f_max            = frequencyBandTable[BAND_N_ELEM - 1].upper;
            info->dbm_corr         = dBmCorrTable[gRxVfo->Band];
            info->modulation       = (uint8_t)gTxVfo->Modulation;
            info->modulation_count = (uint8_t)MODULATION_UKNOWN;
            info->backlight_time   = gEeprom.BACKLIGHT_TIME;
            return 0;
        }
        case APP_RADIO_RX_PATH:
            BK4819_PickRXFilterPathBasedOnFrequency(arg);
            return 0;
        case APP_RADIO_MODULATION:
            if (arg >= (uint32_t)MODULATION_UKNOWN)
                return APP_RADIO_ERROR;
            RADIO_SetModulation((ModulationMode_t)arg);
            return 0;
        case APP_RADIO_AGC:
            if (arg & ~(APP_RADIO_AGC_LISTEN_AM | APP_RADIO_AGC_DISABLE))
                return APP_RADIO_ERROR;
            RADIO_SetupAGC((arg & APP_RADIO_AGC_LISTEN_AM) != 0u,
                           (arg & APP_RADIO_AGC_DISABLE) != 0u);
            return 0;
        case APP_RADIO_FILTER: {
            const uint32_t bw = arg & APP_RADIO_FILTER_BW_MASK;
            if (bw > (uint32_t)BK4819_FILTER_BW_NARROWER ||
                (arg & ~(APP_RADIO_FILTER_BW_MASK | APP_RADIO_FILTER_WEAK)))
                return APP_RADIO_ERROR;
            BK4819_SetFilterBandwidth((BK4819_FilterBandwidth_t)bw,
                                      (arg & APP_RADIO_FILTER_WEAK) != 0u);
            return 0;
        }
        case APP_RADIO_BRIGHTNESS:
            BACKLIGHT_SetBrightness(arg ? gEeprom.BACKLIGHT_MAX : gEeprom.BACKLIGHT_MIN);
            return 0;
        case APP_RADIO_SPECTRUM_RX: {
            const uint8_t step = (uint8_t)(arg >> APP_RADIO_SPECTRUM_STEP_SHIFT);
            const uint8_t bw = (uint8_t)(arg >> APP_RADIO_SPECTRUM_BW_SHIFT);
            if (step >= ARRAY_SIZE(spectrum_scan_bw) || bw >= ARRAY_SIZE(spectrum_listen_bw) ||
                (arg & ~(APP_RADIO_SPECTRUM_ON | APP_RADIO_SPECTRUM_AGC_DISABLE |
                         (0x0Fu << APP_RADIO_SPECTRUM_STEP_SHIFT) |
                         (0x03u << APP_RADIO_SPECTRUM_BW_SHIFT))))
                return APP_RADIO_ERROR;
            /* Spectrum's ToggleRX, in its order: AGC, GPIO6, audio path,
             * AF DAC (REG_30 bit 9), AF output (REG_47 bit 8), REG_43, tail. */
            const bool on = (arg & APP_RADIO_SPECTRUM_ON) != 0u;
            RADIO_SetupAGC(false, (arg & APP_RADIO_SPECTRUM_AGC_DISABLE) != 0u);
            BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, on);
            if (on) GPIO_EnableAudioPath(); else GPIO_DisableAudioPath();
            uint16_t reg = BK4819_ReadRegister(BK4819_REG_30);
            reg = (uint16_t)((reg & ~(1u << 9)) | (on ? 1u << 9 : 0u));
            BK4819_WriteRegister(BK4819_REG_30, reg);
            reg = BK4819_ReadRegister(BK4819_REG_47);
            reg = (uint16_t)((reg & ~(1u << 8)) | (on ? 1u << 8 : 0u));
            BK4819_WriteRegister(BK4819_REG_47, reg);
            BK4819_WriteRegister(BK4819_REG_43,
                on ? spectrum_listen_bw[bw] : spectrum_scan_bw[step]);
            if (on) BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_CxCSS_TAIL);
            return 0;
        }
        case APP_RADIO_RSSI_SAMPLE: {
            if (out == NULL) return APP_RADIO_ERROR;
            uint8_t guard = 50u;
            while (guard-- && (BK4819_ReadRegister(BK4819_REG_63) & 0xFFu) >= 200u)
                SYSTICK_DelayUs(1u);
            (void)BK4819_GetRSSI();
            *(uint16_t *)out = BK4819_GetRSSI();
            return 0;
        }
        default:
            return APP_RADIO_ERROR;
    }
}

extern uint8_t _estack;
static const app_debug_t app_debug = {
    .version = APP_DEBUG_VERSION,
    .size = sizeof(app_debug_t),
    .ram_start = (const void *)0x20000000u,
    .static_end = &__app_stack_floor,
    .shared_end = &__app_stack_floor + APRS_RAM_SIZE,
    .stack_top = &_estack,
};

/* Falcon's own services sit right before F4HWN's table (FALCON_API). */
static const struct {
    falcon_api_t falcon;
    app_api_t api;
} app_services = {.falcon = {
#ifdef ENABLE_FALCON_MESSAGES
    .plog_append = PLOG_Append,
    .plog_read = PLOG_Read,
    .plog_prev = PLOG_Prev,
    .message_save = MSG_Save,
#endif
    .draw_frequency_bold = app_draw_frequency_bold,
    .keys_save = app_keys_save,
    .memory_read = app_memory_read,
    .size = sizeof(falcon_api_t),
    .tag = FALCON_API_TAG,
}, .api = {
    .abi_major = APP_ABI_MAJOR,
    .api_level = APP_API_LEVEL,
    .api_size = sizeof(app_api_t),
    .fb = gFrameBuffer,
    .display_clear = UI_DisplayClear,
    .status_clear = UI_StatusClear,
    .draw_line = UI_DrawLineBuffer,
    .draw_rect = app_draw_rect,
    .print_bold = UI_PrintStringSmallBold,
    .print_tiny = GUI_DisplaySmallest,
    .blit_full = ST7565_BlitFullScreen,
    .blit_line = ST7565_BlitLine,
    .blit_status = ST7565_BlitStatusLine,
    .get_key = app_get_key,
    .delay_ms = SYSTEM_DelayMs,
    .play_tone = app_play_tone,
    .led = app_led,
    .print_normal = UI_PrintStringSmallNormal,
    .print_inverse = GUI_DisplaySmallestInverse,
    .display_freq = UI_DisplayFrequency,
    .rssi_dbm = app_rssi_dbm,
    .bk_read = app_bk_read,
    .bk_write = app_bk_write,
    .set_agc = BK4819_SetAGC,
    .set_af = app_set_af,
    .audio_path = app_audio_path,
    .prepare_tone = app_prepare_tone,
    .play_tone_raw = app_play_tone_raw,
    .tones_off_rx = BK4819_TurnsOffTones_TurnsOnRX,
    .rx_freq = app_rx_freq,
    .cfg_load = app_cfg_load,
    .cfg_save = app_cfg_save,
    .draw_battery = app_draw_battery,
    .battery_sample = app_battery_sample,
    .backlight_on = app_backlight_on,
    .backlight_update = app_backlight_update,
    .audio_scope = app_audio_scope,
    .status_line = gStatusLine,
    .tx_state = app_tx_state,
    .tx_set_params = RADIO_SetTxParameters,
    .tx_tone = app_tx_tone,
    .tx_mute = app_tx_mute,
    .tx_end = app_tx_end,
    .tx_carrier = app_tx_carrier,
    .tx_freq = app_tx_freq,
    .my_call = APP_MyCall,
    .print_string = UI_PrintString,
#ifdef ENABLE_FMRADIO
    .fm_enter = app_fm_enter,
    .fm_exit = app_fm_exit,
    .fm_set_freq = BK1080_SetFrequency,
    .fm_lo = BK1080_GetFreqLoLimit,
    .fm_hi = BK1080_GetFreqHiLimit,
    .fm_mute = BK1080_Mute,
    .fm_valid = app_fm_valid,
    .fm_channels = gFM_Channels,
    .fm_state = app_fm_state,
    .fm_commit = app_fm_commit,
#endif
    .nav_dir = app_nav_dir,
#if 1
    .beam_prepare = app_beam_prepare,
    /* APP_CAP_BEAM2: beam_leave, beam_send, beam_rx and beam_rx_poll stay
     * NULL, the app drives the FSK modem through bk_read/bk_write. */
    .beam_get = app_beam_get,
    .beam_save = app_beam_save,
    .beam_draw = app_beam_draw,
#endif
    .ticks_ms = app_ticks_ms,
    .rand32 = app_rand32,
    .asset_read = app_asset_read,
    .idivmod = __aeabi_idivmod,
    .uidivmod = __aeabi_uidivmod,
#ifdef ENABLE_FEAT_F4HWN_OVERLAY_INFO
    .sys_edition = Edition,
    .sys_version = Version,
    .sys_build_date = __DATE__,
    .sys_build_time = __TIME__,
    .sys_build_commit = "Falcon " VERSION_STRING_2,
    .sys_flash_end = &_eflash_used,
    .sys_ram_end = &_ebss,
    .sys_battery_voltage = &gBatteryVoltageAverage,
    .sys_battery_type = &gEeprom.BATTERY_TYPE,
    .sys_battery_percent = BATTERY_VoltsToPercent,
    .sys_storage_read = PY25Q16_ReadBuffer,
    .sys_stack_free_now = app_stack_now,
    .sys_stack_free_min = STACK_FreeMinimum, /* lowest free stack since boot */
#endif
    .append_i32 = app_append_i32,
    .af_capture_open = app_af_capture_open,
    .af_capture_sample = app_af_capture_sample,
    .af_capture_close = app_af_capture_close,
    .cycles_48mhz = app_cycles_48mhz,
    .draw_frequency = app_draw_frequency,
    .append_u32 = app_append_u32,
    /* Outside the block above: the hand-off is a loader service, available
     * wherever overlay apps are (this whole file), with or without the
     * system information; inside it, an app would call a NULL pointer. */
    .handoff = app_handoff,
    .handoff_read = app_handoff_read,
    .tx_prepare = RADIO_PrepareTx,
#ifdef APP_SERIAL
    .serial_read = app_serial_read,
    .serial_write = app_serial_write,
    .serial_ctl = app_serial_ctl,
#endif
    .blit_page = ST7565_BlitScreen,
    .lcd_feed = ST7565_Feed,
    .viewer_update = app_viewer_update,
#ifdef ENABLE_FEAT_F4HWN_OVERLAY_BEAM
    .vfo_stage = app_vfo_stage,
    .mr = app_mr,
    .tx_power = app_tx_power,
    .gps_position = app_gps_position,
#endif
    .leaf_load = app_leaf_load,
    .radio_ctl = app_radio_ctl,
    .rec_log = app_rec_log,
#ifdef ENABLE_FEAT_F4HWN_APRS
    .aprs_ctl = APRS_Ctl,
#endif
    .sys_debug = &app_debug,
    .my_call_set = app_my_call_set,
}};
_Static_assert(offsetof(__typeof__(app_services), api) == sizeof(falcon_api_t),
               "FALCON_API finds the extensions right before the table");

/* Commit the staged config of the app in slot: the FKeys table, the app's own
 * config area, or the bounded target asset selected by a validated proxy
 * descriptor. Never while an app runs: the sector cache is its code, and the
 * proxy path also uses it as a workspace, to patch the block and the asset CRC
 * of the same sector with one erase. An unchanged block costs no write.
 * Kept off the application's live stack. */
static __attribute__((noinline)) void app_commit_config(uint8_t slot, const char *name)
{
    if (!app_state.cfg_len)
        return;
    if (app_state.cfg_keys) {
        PY25Q16_WriteBuffer(ADRESS_FKEYS, app_state.cfg_buf, app_state.cfg_len, false);
        PY25Q16_InvalidateCache();
        FKEYS_Load();
        return;
    }
    if (app_state.cfg_proxy && app_state.cfg_target_slot < APP_SLOT_COUNT) {
        app_header_t target;
        uint8_t *const ws = PY25Q16_OverlayBuffer();
        const uint8_t target_slot = app_state.cfg_target_slot;
        /* The block lies in the header page (app_config_proxy_resolve); the
         * assets past it, in sectors of their own, keep their bytes and only
         * go into the new asset CRC. */
        if (app_read_validated_header(target_slot, &target) == APP_OK &&
            app_state.cfg_target_offset <= target.asset_size &&
            app_state.cfg_len <= target.asset_size - app_state.cfg_target_offset &&
            app_state.cfg_target_offset + app_state.cfg_len <= APP_ASSET_MAX) {
            uint8_t *const block = ws + APP_ASSET_OFFSET + app_state.cfg_target_offset;
            PY25Q16_ReadBuffer(APP_SLOT_BASE(target_slot), ws, APP_SECTOR_SIZE);
            if (!memcmp(block, &app_state.cfg_target_magic,
                        sizeof(app_state.cfg_target_magic)) &&
                memcmp(block, app_state.cfg_buf, app_state.cfg_len)) {
                memcpy(block, app_state.cfg_buf, app_state.cfg_len);
                app_assets_write(target_slot, ws);
            }
        }
    } else if (!app_state.cfg_proxy) {
        const uint32_t base = APP_SLOT_BASE(slot);
        PY25Q16_WriteBuffer(base + APP_CFG_OFFSET,
                           app_state.cfg_buf, app_state.cfg_len, false);
        PY25Q16_WriteBuffer(base + APP_CFG_OWNER, name, APP_NAME_LEN, false);
    }
    PY25Q16_InvalidateCache();
}

/* A paged app at launch: check its whole code area in the flash, sector by
 * sector through its map, then its directory against that area and the
 * overlay; on success fill *dir with the root to load and arm leaf_load(). */
static bool app_leaf_open(uint8_t slot, const app_header_t *h, app_leaf_dir_t *dir)
{
    app_leaf_dir_t d;
    uint32_t crc = 0u;
    if (!app_span(slot, APP_CODE_OFFSET, &d, sizeof(d)) ||
        !app_span_crc(slot, APP_CODE_OFFSET, h->code_size, &crc) ||
        crc != h->code_crc32 || d.magic != APP_LEAF_MAGIC || d.count > APP_LEAF_MAX)
        return false;

    const uint32_t table_end = sizeof(d) + (uint32_t)d.count * sizeof(app_leaf_t);
    if (d.root_off < table_end || d.root_off > h->code_size ||
        d.root_size < 2u || d.root_size > h->code_size - d.root_off ||
        (uint32_t)h->entry_off > d.root_size - 2u ||
        d.win_off < d.root_size || d.win_off > APP_OVERLAY_MAX ||
        d.win_size > APP_OVERLAY_MAX - d.win_off ||
        ((d.win_off | d.win_size) & 3u) != 0u)
        return false;

    *dir = d;
    app_state.leaf_count     = d.count;
    app_state.leaf_win_off   = d.win_off;
    app_state.leaf_win_size  = d.win_size;
    app_state.leaf_code_size = h->code_size;
    return true;
}

static __attribute__((noinline, noclone)) uint8_t app_launch(uint8_t slot)
{
    if (APP_OverlayBusy())
        return APP_ERR_BUSY;
    SETTINGS_SaveVfoNow(); /* before the app takes the sector cache */
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    app_header_t h;
    uint8_t rc = app_read_validated_header(slot, &h);
    if (rc != APP_OK)
        return rc;
    if (app_state.silent_service && !(h.flags & APP_FLAG_SILENT_SERVICE))
        return APP_ERR_CAP;

    /* The app's absolute data references only resolve if it runs at the exact
     * VMA it was linked for. The overlay VMA varies with the firmware's RAM
     * layout (per preset/features), so the app records its link VMA and we
     * refuse a mismatch cleanly instead of jumping into misaddressed code. */
    uint8_t *ws = PY25Q16_OverlayBuffer();
    if (h.link_vma != (uint32_t)ws)
        return APP_ERR_VMA;
    APP_InvalidateNative(); /* the app replaces any module image from here on */

    /* Flush and suspend RF logging before the sector cache becomes executable
     * app code. Both a pending RX and an app-owned TX could otherwise write a
     * log entry through the same 4 KiB buffer and overwrite the running app. */
#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG
    RXTX_LOG_Suspend();
#endif

    /* Repurpose the sector cache: drop any cached config sector, load the code
     * straight in (ReadBuffer bypasses the cache), and verify it in RAM before
     * trusting it. Zeroing first leaves the app's .bss clean. The assets are
     * verified first through the same buffer: a slot written by a host that
     * does not know the asset area (older UV Studio) is refused here instead of
     * handing the app unprogrammed flash. A plain app loads its whole code;
     * a paged app (API level 5) only its root, once its code area checks out.
     * First of all, the page map, through the same buffer: it must list
     * exactly the sectors the header asks for (code, assets, log), which every
     * access through the map relies on from then on. */
    PY25Q16_InvalidateCache();
    const uint32_t code_sectors = app_code_sectors(&h);
    bool ok = app_map_read(slot, (app_map_t *)ws) &&
              ((const app_map_t *)ws)->count ==
                  code_sectors + app_asset_sectors(h.asset_size) + APP_LOG_SECTORS(h.flags);
    if (ok && h.asset_size) {
        uint32_t crc;
        PY25Q16_ReadBuffer(APP_SLOT_BASE(slot) + APP_ASSET_OFFSET, ws,
                           h.asset_size < APP_ASSET_MAX ? h.asset_size : APP_ASSET_MAX);
        ok = app_assets_crc(slot, &h, ws, &crc) && (uint16_t)crc == h.asset_crc;
    }
    app_leaf_dir_t root = {.root_crc32 = h.code_crc32, .root_size = (uint16_t)h.code_size};
    app_state.leaf_count = 0u;
    app_state.leaf_cur = APP_LEAF_NONE;
    memset(&app_log, 0, sizeof(app_log)); /* no record log until this app opens its own */
    if (ok && (h.flags & APP_FLAG_PAGED))
        ok = app_leaf_open(slot, &h, &root);
    memset(ws, 0, APP_OVERLAY_MAX);

    if (!ok || !app_span(slot, APP_CODE_OFFSET + root.root_off, ws, root.root_size) ||
        MB_Crc32Bytes(ws, root.root_size) != root.root_crc32) {
        PY25Q16_InvalidateCache();
#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG
        RXTX_LOG_Resume();
#endif
        return APP_ERR_CRC;
    }

    /* Ensure every store to the overlay is visible before we branch into it. */
    __DSB();
    __ISB();

    app_state.run_slot = slot; /* for cfg_load / cfg_save / asset_read */
    app_state.asset_size = h.asset_size;
    app_state.asset_sector = (uint8_t)(1u + code_sectors);
    app_state.log_sectors = (uint8_t)APP_LOG_SECTORS(h.flags);
    app_state.cfg_len = 0;
    app_state.cfg_keys = false;
    app_config_proxy_resolve();
    beam_dirty = false;
    app_rng_mix();
#ifdef ENABLE_FMRADIO
    app_state.fm_dirty = false;
#endif

    if (!app_state.silent_service) {
    app_state.allow_screen_saver = (h.flags & APP_FLAG_SCREEN_SAVER) != 0;
    // The key of a shortcut launch is still held: as a key that woke the
    // screen, the app gets nothing of it until it is released.
    app_state.screen_saver_wake = app_state.shortcut_launch && KEYBOARD_GetKey() != KEY_INVALID;
    app_state.shortcut_launch = false;
    APP_ModalScreenSaverExit();
    BACKLIGHT_TurnOn();
    }

    /* Pin RX to the user-selected VFO before the app runs. Under dual watch
     * gRxVfo is whichever VFO the receiver was parked on when F+7 was pressed,
     * so an RF app (FoxHunt, a future S-meter, ...) would measure and display a
     * VFO the user did not pick - sometimes A, sometimes B. Point RX at the
     * selected (TX) VFO and retune so rx_freq(), rssi_dbm() and the tuned
     * hardware all agree on the selected channel. gCurrentVfo follows too:
     * RADIO_SetTxParameters keys it, and dual watch may have left it on the
     * other VFO, so a TX app (APRS TX, Beacon, SSTV) would transmit there while
     * tx_freq() shows the selected one. Save all three pointers:
     * radio apps such as BEAM temporarily replace them while they run. */
    /* Full Watch's priority VFOs live in the app scratch, which the app stack may take:
     * no pointer into them may be saved here. Back to the plain VFOs; Full Watch reloads. */
    if (gEeprom.RX_MODE == RX_MODE_FULL)
        RADIO_SelectVfos();
    const uint8_t saved_rx_vfo = gEeprom.RX_VFO;
    VFO_Info_t *const saved_rx = gRxVfo;
    VFO_Info_t *const saved_tx = gTxVfo;
    VFO_Info_t *const saved_current = gCurrentVfo;
    gEeprom.RX_VFO = gEeprom.TX_VFO;
    gRxVfo = gTxVfo;
    gCurrentVfo = gTxVfo;
    RADIO_SetupRegisters(true);
    PAGER_Stop(); /* the app has the chip, its stack the pager's page */
    APRS_Suspend(); /* and APRS's RX buffers; the APRS app starts RX again itself (aprs_ctl) */

    app_entry_t entry = (app_entry_t)(((uint32_t)ws + h.entry_off) | 1u);
    app_running = true;
    app_cyc_base = APP_CYC_DIAGNOSTIC_START - app_cycles_raw();
    entry(&app_services.api);
    /* Only the visible APRS app restarts the beacon's cadence: the silent one serves it, another
     * app must not put it off. */
    APRS_Resume(!app_state.silent_service && !memcmp(h.name, APRS_APP_NAME, sizeof(APRS_APP_NAME)));
    app_af_capture_close();
    SSCOPE_Reset(); /* its state is in the app scratch the app may have used */
    PAGER_Reset();  /* so is the pager's */
    BK4819_RestoreFsk(); /* the FSK sync word and FIFO thresholds the app may have left (a TX app,
                            FMessage before 3.1): the chip's own again, for FMessage and the pager */
    app_serial_release();
    app_running = false;
    APP_InvalidateNative();

    /* First thing after the app: nothing has drawn over its last screen yet. */
    if (!app_state.silent_service && (h.flags & APP_FLAG_SAVE_SCREEN))
        app_screen_save(slot, h.asset_size, ws);

    if (!app_state.silent_service)
        APP_ModalScreenSaverExit();
    app_state.allow_screen_saver = false;
    app_state.screen_saver_wake = false;

    /* Restore the resident RX/dual-watch tuning the app ran on top of. */
    gEeprom.RX_VFO = saved_rx_vfo;
    gRxVfo = saved_rx;
    gTxVfo = saved_tx;
    gCurrentVfo = saved_current;
    RADIO_SetupRegisters(true);

    /* The overlay held app code, not a valid config sector. */
    PY25Q16_InvalidateCache();

    if (tx_power_set) { /* drop a tx_power override */
        tx_power_set = false;
        RADIO_ConfigureSquelchAndOutputPower(gTxVfo);
    }
    app_beam_commit();
    app_mr_commit();

    app_commit_config(slot, h.name);
    app_my_call_commit();
#ifdef ENABLE_FMRADIO
    /* Commit the FM config + 48 channels the app edited (shared with resident FM). */
    if (app_state.fm_dirty) {
        app_state.fm_dirty = false;
        SETTINGS_SaveFM();
        PY25Q16_InvalidateCache();
    }
#endif
#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG
    RXTX_LOG_Resume();
#endif
    return APP_OK;
}

#define APP_HANDOFF_FAST_10MS 30u
#define APP_HANDOFF_FAST_HOPS 8u
bool APP_WaitKeyRelease(void)
{
    uint8_t stable = 0;
    uint8_t exit_left = 100; /* polls of EXIT down before it counts as held */
    while (stable < 10u) {
        const KEY_Code_t key = KEYBOARD_Poll();
        if ((GPIOB->IDR & (1u << 10)) && key == KEY_INVALID)
            stable++;
        else
            stable = 0;
        if (key == KEY_EXIT && exit_left)
            exit_left--;
        SYSTEM_DelayMs(10);
        APP_ModalBacklightTick(true);
    }
    return !exit_left;
}
static uint8_t LaunchChain(uint8_t slot);

/* Apps may be launched from native module code: the module is reloaded
 * before returning to it. */
uint8_t APP_LaunchOverlay(uint8_t slot)
{
    const uint8_t rc = LaunchChain(slot);
    APP_NativeResume();
    return rc;
}

/* The APRS app loaded for one frame, an ACK or a beacon (app/aprs.c, from the main loop). */
uint8_t APP_RunSilentService(uint8_t slot)
{
    app_state.handoff_next = 0;
    app_state.handoff_unread = false;
    app_state.silent_service = true;
    const uint8_t rc = app_launch(slot);
    app_state.silent_service = false;
    return rc;
}
static uint8_t LaunchChain(uint8_t slot)
{
    gAppVfoExit = false; /* result belongs only to this top-level launch */
    uint8_t fast_hops = 0;
    app_state.handoff_unread = false; /* a menu or shortcut launch carries no message */
    for (;;) {
        gAppLastSlot = slot;
        app_state.handoff_next = 0;
        const uint32_t started = gGlobalSysTickCounter;
        const uint8_t rc = app_launch(slot);
        if (rc != APP_OK || !app_state.handoff_next)
            return rc;
        slot = app_state.handoff_next - 1u;
        fast_hops = gGlobalSysTickCounter - started < APP_HANDOFF_FAST_10MS ? fast_hops + 1u : 0u;
        /* The key that ended the sender must not reach the target as a press. */
        if (APP_WaitKeyRelease() || fast_hops >= APP_HANDOFF_FAST_HOPS)
            return APP_CHAIN_ABORTED;
        app_state.handoff_unread = true; /* until read, or the target's own handoff() */
    }
}

/* ---- native module "apps": the slots, written for the host ----
 * It runs from the sector cache's RAM: everything here reads and programs the
 * flash directly (the *Raw driver calls), but for the logical order, whose
 * sector is rewritten by the driver, which then reloads this module. */

/* The pool page of the first bank page of a Falcon store (its bank reads up,
 * its pages count down). */
#define STORE_BANK_PAGES (STORE_BANK_SIZE / APP_SECTOR_SIZE)
static NATIVE_CODE(apps) uint32_t store_first_page(uint8_t fw_slot)
{
    return APP_POOL_LOW_PAGES - 1u +
           (APP_POOL_HIGH_TOP - STORE_BANK_BASE - fw_slot * STORE_BANK_SIZE) / APP_SECTOR_SIZE;
}

/* True when the map lists a page of the running firmware's own store. */
static NATIVE_CODE(apps) bool map_holds_store(const app_map_t *m)
{
    const uint32_t first = store_first_page(MB_GetRunningSlot());
    for (uint32_t i = 0; i < m->count; i++)
        if (first - m->page[i] < STORE_BANK_PAGES)
            return true;
    return false;
}

NATIVE_CODE(apps) uint8_t APP_SlotErase(uint8_t slot, bool preserve_config)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    const uint32_t base = APP_SLOT_BASE(slot);
    /* An update erases the slot before the host rewrites it: keep the config
     * and its owner tag across the erase (an untagged config is given the
     * installed app's name), so that the same app finds its settings again.
     * The logical order is kept as well. An untagged config no valid app
     * claims is dropped: any app would read it as its own (app_cfg_load).
     * Only the header page is erased: the pages its map listed are free from
     * then on, and the next install erases the ones it takes.
     * Only this format's own bytes are kept: those of a valid app, or of a
     * header page an interrupted update left blank (its header comes last).
     * Any other page (a header of the fixed slots, their code) holds no
     * config nor order of ours, only bytes that would read as such. */
    uint8_t keep[APP_ORDER_OFFSET + 1u - APP_CFG_OFFSET];
    uint8_t *const owner = keep + (APP_CFG_OWNER - APP_CFG_OFFSET);
    app_header_t h;
    app_map_t m;
    const bool valid = app_read_validated_header(slot, &h) == APP_OK; /* reads h first */
    /* The page that keeps this firmware's own store from the hosts. */
    if (APP_SlotInfo(slot, NULL) == APP_OK && (h.required_caps & APP_CAP_NATIVE) &&
        app_map_read(slot, &m) && map_holds_store(&m))
        return APP_ERR_CAP;
    for (uint32_t i = 0; !valid && i < sizeof(h); i++)
        if (((const uint8_t *)&h)[i] != 0xFFu)
            preserve_config = false;
    if (preserve_config) {
        PY25Q16_ReadBuffer(base + APP_CFG_OFFSET, keep, sizeof(keep));
        if (*owner == 0xFFu) {
            if (valid)
                memcpy(owner, h.name, APP_NAME_LEN);
            else
                memset(keep, 0xFF, APP_CFG_OWNER - APP_CFG_OFFSET);
        }
        if (!PY25Q16_IsHealthy())
            return APP_ERR_SPI;
    }
    PY25Q16_EraseRaw(base);
    if (preserve_config && PY25Q16_IsHealthy())
        PY25Q16_ProgramRaw(base + APP_CFG_OFFSET, keep, sizeof(keep));
    APP_NotifySlotChanged();
    return PY25Q16_IsHealthy() ? APP_OK : APP_ERR_SPI;
}

/* Erase the pages the slot's map lists, once the host wrote that map and
 * before it writes the code. The host picked them free: the firmware does
 * not check them against the other apps' maps (an app the host broke is
 * refused at launch by its CRCs), only against its own store. */
NATIVE_CODE(apps) uint8_t APP_SlotErasePages(uint8_t slot)
{
    app_map_t m;
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    if (!app_map_read(slot, &m))
        return APP_ERR_SIZE;
    if (map_holds_store(&m))
        return APP_ERR_CAP;
    for (uint32_t i = 0; i < m.count; i++) {
        PY25Q16_EraseRaw(APP_PAGE_BASE(m.page[i]));
        if (!PY25Q16_IsHealthy())
            return APP_ERR_SPI;
    }
    return APP_OK;
}

/* Program bytes at a logical offset (erased before: bits only clear). */
NATIVE_CODE(apps) uint8_t APP_SlotWrite(uint8_t slot, uint32_t offset, const uint8_t *data, uint32_t len)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    if (offset == 0 && len >= sizeof(app_header_t)) {
        app_header_t h;
        memcpy(&h, data, sizeof h);
        if (h.required_caps & APP_CAP_NATIVE)
            return APP_ERR_CAP;
    }
    while (len) {
        const uint32_t in = offset & (APP_SECTOR_SIZE - 1u);
        const uint32_t n = len < APP_SECTOR_SIZE - in ? len : APP_SECTOR_SIZE - in;
        const uint32_t sector = app_sector_addr(slot, offset / APP_SECTOR_SIZE);
        if (!sector)
            return APP_ERR_SIZE;
        PY25Q16_ProgramRaw(sector + in, data, n);
        if (!PY25Q16_IsHealthy())
            return APP_ERR_SPI;
        offset += n;
        data += n;
        len -= n;
    }
    app_state.shortcuts_cached = false;
    return APP_OK;
}

#define STORE_NAME_LEN 12u /* "FALCON DATA ", then the firmware slot */

/* Position of a firmware slot's store declaration in the list of apps. */
static NATIVE_CODE(apps) uint8_t store_order(uint8_t fw_slot)
{
    return (uint8_t)(APP_SLOT_COUNT - 1u - (fw_slot < STORE_SLOTS ? fw_slot : 0u));
}

NATIVE_CODE(apps) uint8_t APP_SlotSetOrder(uint8_t slot, uint8_t order)
{
    if (slot >= APP_SLOT_COUNT)
        return APP_ERR_SLOT;
    if (order >= APP_SLOT_COUNT)
        return APP_ERR_SIZE;
    app_header_t h;
    if (APP_SlotInfo(slot, &h) != APP_OK || !(h.flags & APP_FLAG_COMMITTED))
        return APP_ERR_MAGIC;
    /* A store declaration is no app: whatever position the host gives it, it
     * stays after them all, one place per firmware slot (last digit of its name). */
    if (h.required_caps & APP_CAP_NATIVE)
        order = store_order((uint8_t)(h.name[STORE_NAME_LEN] - '0'));
    if (APP_SlotOrder(slot) == order)
        return APP_OK;
    PY25Q16_WriteBuffer(APP_SLOT_BASE(slot) + APP_ORDER_OFFSET, &order, 1, false);
    return PY25Q16_IsHealthy() ? APP_OK : APP_ERR_SPI;
}

/* A freshly installed image has erased metadata. Give it the position the
 * launcher already shows it at (app_scan_slots: the valid orders first, a
 * duplicate keeping the lower slot, then the other apps in the free positions
 * by physical slot), so that fixing it changes nothing on screen: a new app
 * comes after the others. UV Studio may later rewrite all positions to
 * reorder the list without touching any app's pages. */
static NATIVE_CODE(apps) void slot_ensure_order(uint8_t slot)
{
    /* The positions the other apps hold, and how many apps without one come
     * before this slot: this app takes the free position after theirs. */
    uint8_t used[(APP_SLOT_COUNT + 7u) / 8u];
    uint8_t before = 0u;
    memset(used, 0, sizeof(used));
    for (uint8_t candidate = 0u; candidate < APP_SLOT_COUNT; candidate++) {
        app_header_t h;
        if (candidate == slot || APP_SlotInfo(candidate, &h) != APP_OK || !(h.flags & APP_FLAG_COMMITTED))
            continue;
        const uint8_t order = APP_SlotOrder(candidate);
        const uint8_t bit = (uint8_t)(1u << (order & 7u));
        if (order < APP_SLOT_COUNT && !(used[order >> 3] & bit))
            used[order >> 3] |= bit;
        else if (candidate < slot)
            before++;
    }
    for (uint8_t order = 0u; order < APP_SLOT_COUNT; order++)
        if (!(used[order >> 3] & (uint8_t)(1u << (order & 7u))) && before-- == 0u) {
            APP_SlotSetOrder(slot, order);
            return;
        }
}

void APP_SlotEnsureOrder(uint8_t slot)
{
    if (APP_SlotInfo(slot, NULL) != APP_OK || APP_SlotOrder(slot) != APP_ORDER_NONE ||
        !APP_NativeBegin(NATIVE_APPS))
        return;
    slot_ensure_order(slot);
    APP_NativeEnd();
}

/* Declare the running firmware's store bank in the app pool, unless it is
 * already: a header page (the last free one) whose map lists the bank's 12
 * pages. UV Studio then counts them as taken, whichever firmware answers it.
 * Its capability marks it as no app: no firmware launches it. Nothing is
 * declared when an app already took a page of the bank, or without a free
 * header page. */
static NATIVE_CODE(apps) void store_declare(void)
{
    static const char NATIVE_DATA(apps) name[] = "FALCON DATA ";
    _Static_assert(sizeof name - 1u == STORE_NAME_LEN, "the slot digit follows the name");
    const uint8_t fw_slot = MB_GetRunningSlot();
    const uint32_t first = store_first_page(fw_slot);
    uint32_t used[(APP_SLOT_COUNT + 31u) / 32u] = {0};
    app_header_t h;
    app_map_t m;
    for (uint8_t slot = 0u; slot < APP_SLOT_COUNT; slot++) {
        if (APP_SlotInfo(slot, &h) != APP_OK)
            continue;
        used[slot / 32u] |= 1u << (slot % 32u);
        if (!app_map_read(slot, &m))
            continue;
        if (map_holds_store(&m)) { /* declared, or an app of a faulty host */
            if (h.required_caps & APP_CAP_NATIVE)
                APP_SlotSetOrder(slot, 0u); /* back after the apps, if a host moved it */
            return;
        }
        for (uint8_t i = 0u; i < m.count; i++)
            if (m.page[i] < APP_SLOT_COUNT)
                used[m.page[i] / 32u] |= 1u << (m.page[i] % 32u);
    }
    uint32_t page = APP_SLOT_COUNT;
    do {
        if (!page--)
            return;
    } while (used[page / 32u] & (1u << (page % 32u)));

    m.count = STORE_BANK_PAGES;
    m.reserved = 0u;
    for (uint32_t i = 0; i < STORE_BANK_PAGES; i++)
        m.page[i] = (uint16_t)(first - i);
    m.crc = (uint16_t)MB_Crc32Bytes(&m.count, 2u + 2u * STORE_BANK_PAGES);
    memset(&h, 0, sizeof h);
    h.magic = APP_MAGIC;
    h.hdr_version = APP_HDR_VERSION;
    h.abi_major = APP_ABI_MAJOR;
    h.api_min = APP_API_LEAVES;
    h.code_size = STORE_BANK_SIZE;
    h.flags = APP_FLAG_COMMITTED | APP_FLAG_PAGED;
    memcpy(h.name, name, sizeof name - 1u);
    h.name[sizeof name - 1u] = (char)('0' + fw_slot);
    memcpy(h.version, VERSION_STRING_2, sizeof VERSION_STRING_2);
    h.required_caps = APP_CAP_NATIVE;
    const uint8_t order = store_order(fw_slot);
    const uint32_t base = APP_SLOT_BASE(page);
    PY25Q16_EraseRaw(base);
    PY25Q16_ProgramRaw(base + APP_MAP_OFFSET, &m, 4u + 2u * STORE_BANK_PAGES);
    PY25Q16_ProgramRaw(base + APP_ORDER_OFFSET, &order, 1);
    PY25Q16_ProgramRaw(base, &h, sizeof h);
}

void APP_DeclareStore(void)
{
    if (MB_GetRunningSlot() < STORE_SLOTS && APP_NativeBegin(NATIVE_APPS)) {
        store_declare();
        APP_NativeEnd();
    }
}

bool APP_NativeBegin(uint8_t id)
{
    if (app_running || id < 1 || id > NATIVE_COUNT || native_depth >= NATIVE_NESTING_MAX)
        return false;
    if (loaded_native != id && !NativeLoad(id)) {
        APP_NativeResume(); /* the caller's module, if any */
        return false;
    }
    native_stack[native_depth++] = id;
    return true;
}

void APP_NativeEnd(void)
{
    if (!native_depth)
        return;
    native_depth--;
    APP_NativeResume();
}
#endif
