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

#include "apps/app_overlay.h"

#ifdef ENABLE_FEAT_F4HWN_OVERLAY_APPS

#include <string.h>
#include "apps/app_menu.h"
#include "nav_invert.h"
#include "app/app.h"
#include "app/uart.h"
#include "driver/backlight.h"
#include "driver/st7565.h"
#include "driver/keyboard.h"
#include "driver/system.h"
#include "driver/gpio.h"
#include "ui/helper.h"

static const char app_flash_error[] NATIVE_DATA(boot) = "FLASH ERROR";
static const char app_text_0[] NATIVE_DATA(boot) = "FALCON APPS";
static const char app_text_1[] NATIVE_DATA(boot) = "--KB";
static const char app_text_2[] NATIVE_DATA(boot) = "BAD SLOT";
static const char app_text_3[] NATIVE_DATA(boot) = "NO APP";
static const char app_text_4[] NATIVE_DATA(boot) = "UPDATE APP";
static const char app_text_5[] NATIVE_DATA(boot) = "UPDATE FIRMWARE";
static const char app_text_6[] NATIVE_DATA(boot) = "REINSTALL APP";
static const char app_text_7[] NATIVE_DATA(boot) = "AUTH";
static const char app_text_8[] NATIVE_DATA(boot) = "NOT SUPPORTED";
static const char app_text_9[] NATIVE_DATA(boot) = "ERROR";
static const char app_text_10[] NATIVE_DATA(boot) = "APP ERROR";
static const char app_text_11[] NATIVE_DATA(boot) = "Press any key";
static const char app_text_12[] NATIVE_DATA(boot) = "NO APPS";
static const char app_text_13[] NATIVE_DATA(boot) = "RUN";
static const char app_text_14[] NATIVE_DATA(boot) = "QUIT";

/* "F4HWN APPS" banner and the same thin separator used by the multiboot
 * selector.  Bit 3 leaves room for the selected-row capsule's top edge. */
static NATIVE_CODE(boot) void app_status_bar(void)
{
    UI_StatusClear();
    GUI_DisplaySmallestInverse(app_text_0, 42, 0, true, true, 84);

    for (uint8_t x = 2u; x < LCD_WIDTH - 2u; x++)
        gFrameBuffer[0][x] |= 0x08u;
}

/* Fixed selection capsule around the primary information (the app name).
 * Slot number stays in the normal font; size is plain 3x5 metadata. */
#define APP_NAME_BOX_START 19u
#define APP_NAME_BOX_END   102u
#define APP_NAME_TEXT_X    21u

static void app_wait_release(void);

static NATIVE_CODE(boot) void app_invert_name(uint8_t line)
{
    gFrameBuffer[line][APP_NAME_BOX_START] ^= 0x7Fu;
    for (uint8_t x = APP_NAME_BOX_START + 1u; x < APP_NAME_BOX_END; x++) {
        gFrameBuffer[line][x] ^= 0xFFu;
        gFrameBuffer[line - 1u][x] ^= 0x80u;
    }
    gFrameBuffer[line][APP_NAME_BOX_END] ^= 0x7Fu;
}

/* UP / DOWN repeat while held: 10 ms units before the first repeat and between
 * the next ones (the debounce and the redraw add ~45 ms to each). */
#define APP_KEY_REPEAT_FIRST 40u
#define APP_KEY_REPEAT_NEXT  5u

/* Debounced blocking key read, then wait for release (mirrors mb_get_key).
 * UP and DOWN held past the repeat delay are returned without waiting for the
 * release, again and again: a held key scrolls the list. The release that ends
 * such a hold returns nothing. */
static KEY_Code_t app_get_key(void)
{
    static bool held; /* the last key was returned by the repeat delay */
#if defined(ENABLE_UART) || defined(ENABLE_USB)
    const uint8_t slot_revision = APP_SlotRevision();
#endif

    for (;;) {
#if defined(ENABLE_UART) || defined(ENABLE_USB)
        UART_ServiceCommands();
        if (APP_SlotRevision() != slot_revision)
            return KEY_INVALID;
#endif
        APP_ModalBacklightTick(true);

        if (APP_IsScreenSaverDisplayed()) {
            if (KEYBOARD_GetKey() != KEY_INVALID) {
                APP_ModalScreenSaverExit();
                BACKLIGHT_TurnOn();
                app_wait_release();
                return KEY_INVALID;
            }

            SYSTEM_DelayMs(10);
            continue;
        }

        KEY_Code_t key = KEYBOARD_Poll();
        if (key != KEY_INVALID) {
            SYSTEM_DelayMs(30);
            if (KEYBOARD_Poll() == key) {
                BACKLIGHT_TurnOn();
                uint8_t wait = 0u; /* 0: no repeat, wait for the release */
                if (key == KEY_UP || key == KEY_DOWN)
                    wait = held ? APP_KEY_REPEAT_NEXT : APP_KEY_REPEAT_FIRST;
                while (KEYBOARD_Poll() != KEY_INVALID) {
                    SYSTEM_DelayMs(10);
                    APP_ModalBacklightTick(false);
                    if (wait && --wait == 0u) {
                        held = true;
                        return key;
                    }
                }
                if (held)
                    continue; /* end of a hold: reset by the idle poll below */
                return key;
            }
        } else
            held = false;
        SYSTEM_DelayMs(10);
    }
}

static void app_wait_release(void)
{
    uint8_t stable = 0;
    while (stable < 10u) {
        if (!GPIO_IsPttPressed() && KEYBOARD_Poll() == KEY_INVALID)
            stable++;
        else
            stable = 0;
        SYSTEM_DelayMs(10);
        APP_ModalBacklightTick(true);
    }
}

static NATIVE_CODE(boot) void app_copy(char *dst, uint8_t cap, const char *src, uint8_t src_cap)
{
    uint8_t n = 0;
    while (n + 1u < cap && n < src_cap && src[n]) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

/* The code size rounded up, so that it never understates the space the app
 * takes: to 0.1 KiB below 10 KiB, to whole KiB from there (a paged app). The
 * space before "KB" is omitted: this secondary value is in the tiny 3x5 font. */
static NATIVE_CODE(boot) void app_format_size(char out[6], uint32_t bytes)
{
    uint32_t value = (bytes * 10u + 1023u) / 1024u;
    char *p = out;
    const bool whole = value >= 100u;
    if (whole)
        value = (bytes + 1023u) / 1024u;
    if (value >= 1000u) {
        memcpy(out, app_text_1, 5u);
        return;
    }
    if (value >= 100u)
        *p++ = (char)('0' + value / 100u);
    *p++ = (char)('0' + value / 10u % 10u);
    if (!whole)
        *p++ = '.';
    *p++ = (char)('0' + value % 10u);
    *p++ = 'K';
    if (p < out + 5)
        *p++ = 'B';
    *p = '\0';
}

/* Human-readable action for an APP_LaunchOverlay / APP_ValidateSlot failure. */
static NATIVE_CODE(boot) const char *app_err_text(const app_header_t *header, uint8_t rc)
{
    switch (rc) {
        case APP_ERR_SLOT:
            return app_text_2;
        case APP_ERR_MAGIC:
            return app_text_3;
        case APP_ERR_ABI:
            /* api_min == 0 also identifies pre-reset development blobs whose
             * former uint16_t ABI value occupies these two bytes. */
            if (header->api_min == 0u || header->abi_major < APP_ABI_MAJOR)
                return app_text_4;
            return app_text_5;
        case APP_ERR_NOT_COMMITTED:
            return app_text_6;
        case APP_ERR_SIZE:
            return app_text_4;
        case APP_ERR_CRC:
            return app_text_6;
        case APP_ERR_VMA:
            return app_text_4;
        case APP_ERR_SPI:
            return app_flash_error;
        case APP_ERR_AUTH:
            return app_text_7;
        case APP_ERR_CAP:
            return app_text_8;
        default:
            return app_text_9;
    }
}

/* A launch failed: name the app and the action to take, then wait for a key. Without this
 * an incompatible app would silently "do nothing" when selected. */
static NATIVE_CODE(boot) void app_error_paint(const app_header_t *header, uint8_t rc)
{
    char nm[19];
    app_copy(nm, sizeof nm, header->name, APP_NAME_LEN);
    UI_DisplayClear();
    UI_StatusClear();
    GUI_DisplaySmallestInverse(app_text_10, 46, 0, true, true, 82);
    UI_PrintStringSmallNormal(nm, 2, 0, 2);                       /* which app */
    UI_PrintStringSmallNormal(app_err_text(header, rc), 2, 0, 4); /* action */
    UI_PrintStringSmallNormal(app_text_11, 2, 0, 6);
    ST7565_BlitStatusLine();
    ST7565_BlitFullScreen();
}

static void app_show_error(const app_header_t *header, uint8_t rc)
{
    if (APP_NativeBegin(NATIVE_BOOT)) {
        app_error_paint(header, rc);
        APP_NativeEnd();
    }

    app_get_key(); /* blocking: dismiss on any key */
}

/* Five visible apps; line 0 holds the separator and line 6 the key hints. */
#define APP_MENU_ROWS       5u
#define APP_MENU_SLOT_COUNT APP_SLOT_COUNT

_Static_assert(APP_MENU_SLOT_COUNT <= UINT8_MAX, "app menu slot indexes exceed uint8_t");

static uint8_t app_find_slot(const uint8_t slots[APP_MENU_SLOT_COUNT], uint8_t count, uint8_t slot);

/* The installed apps in their logical order (APP_SlotOrder, set by UV Studio):
 * the valid orders first, a duplicate keeping the lower slot, then the other
 * apps in the free positions by physical slot. */
NATIVE_CODE(boot) static uint8_t app_scan_slots(uint8_t slots[APP_MENU_SLOT_COUNT])
{
    memset(slots, APP_ORDER_NONE, APP_MENU_SLOT_COUNT);
    for (uint8_t pass = 0; pass < 2u; pass++)
        for (uint8_t slot = 0; slot < APP_MENU_SLOT_COUNT; slot++) {
            app_header_t hdr;
            if (APP_SlotInfo(slot, &hdr) != APP_OK || !(hdr.flags & APP_FLAG_COMMITTED) ||
                (hdr.required_caps & APP_CAP_NATIVE))
                continue;
            uint8_t order = APP_SlotOrder(slot);
            if (pass) {
                if (app_find_slot(slots, APP_MENU_SLOT_COUNT, slot) < APP_MENU_SLOT_COUNT)
                    continue;
                for (order = 0u; slots[order] != APP_ORDER_NONE; order++)
                    ;
            }
            if (order < APP_MENU_SLOT_COUNT && slots[order] == APP_ORDER_NONE)
                slots[order] = slot;
        }
    uint8_t count = 0u;
    for (uint8_t order = 0u; order < APP_MENU_SLOT_COUNT; order++)
        if (slots[order] != APP_ORDER_NONE)
            slots[count++] = slots[order];
    return count;
}

static uint8_t app_find_slot(const uint8_t slots[APP_MENU_SLOT_COUNT], uint8_t count, uint8_t slot)
{
    for (uint8_t index = 0; index < count; index++) {
        if (slots[index] == slot)
            return index;
    }
    return count;
}

static NATIVE_CODE(boot) uint8_t app_render(const uint8_t *installed_slots, uint8_t installed_count,
                                            uint8_t sel, uint8_t top, bool show_version)
{
    UI_DisplayClear();
    app_status_bar(); /* also wipes the VFO status line (DW, battery, ...) */

    if (installed_count == 0u) {
        UI_PrintStringSmallNormal(app_text_12, 0, LCD_WIDTH - 1u, 3);
    } else {
        /* Slide [top, top+APP_MENU_ROWS) so it contains the selected app. */
        if (sel < top)
            top = sel;
        else if (sel >= (uint8_t)(top + APP_MENU_ROWS))
            top = (uint8_t)(sel - APP_MENU_ROWS + 1u);

        for (uint8_t index = top; index < installed_count && (uint8_t)(index - top) < APP_MENU_ROWS;
             index++) {
            const uint8_t slot = installed_slots[index];
            const uint8_t visible_number = (uint8_t)(index + 1u); /* never the slot */
            const uint8_t fbLine = (uint8_t)(index - top + 1u);
            char number[3];
            char name[14];
            char size[6];

            number[0] = (char)('0' + visible_number / 10u);
            number[1] = (char)('0' + visible_number % 10u);
            number[2] = '\0';

            UI_PrintStringSmallNormal(number, 2u, 0, fbLine);
            app_header_t hdr;
            APP_SlotInfo(slot, &hdr);
            app_copy(name, sizeof(name), hdr.name, APP_NAME_LEN);
            if (show_version) { /* "v1.5": as wide as a size, so a long version is cut */
                size[0] = 'v';
                app_copy(size + 1, sizeof(size) - 1u, hdr.version, APP_VERSION_LEN);
            } else
                app_format_size(size, hdr.code_size);
            UI_PrintStringSmallNormal(name, APP_NAME_TEXT_X, 0, fbLine);
            GUI_DisplaySmallest(size, (uint8_t)(LCD_WIDTH - 2u - strlen(size) * 4u),
                                (uint8_t)(fbLine * 8u + 1u), false, true);

            if (index == sel)
                app_invert_name(fbLine);
        }
    }

    UI_DrawMenuKeyHints(installed_count > 0u ? app_text_13 : "", app_text_14);

    ST7565_BlitStatusLine();
    ST7565_BlitFullScreen();

    return top;
}

static NATIVE_CODE(boot) uint8_t app_select(bool wait_release)
{
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return UINT8_MAX;
    APP_ModalScreenSaverExit();
    BACKLIGHT_TurnOn();


    /* Slots are header pages of the app pool; the launcher shows only the
     * persistent logical order, whatever pages each app takes. */
    uint8_t installed_slots[APP_MENU_SLOT_COUNT];
    uint8_t slot_revision = APP_SlotRevision();
    uint8_t installed_count = app_scan_slots(installed_slots);

    /* Remember the physical slot across menu openings, even when gaps exist. */
    static uint8_t selected_slot = 0u, return_top;
    uint8_t sel = app_find_slot(installed_slots, installed_count, selected_slot);
    if (sel >= installed_count)
        sel = 0u;
    uint8_t top = sel >= APP_MENU_ROWS ? (uint8_t)(sel - APP_MENU_ROWS + 1u) : 0u;
    if (!wait_release && sel >= return_top && sel < return_top + APP_MENU_ROWS)
        top = return_top;
    if (installed_count > 0u)
        selected_slot = installed_slots[sel];
    /* Right column: the code size, or the version after KEY_STAR. Kept across
     * menu openings, back to the size at power-on. */
    static bool show_version = false;
    /* Direct selection as in F4HWN v7: a digit selects the app of that shown
     * number, a second digit within one second a two-digit number. */
    uint8_t digit = KEY_INVALID;
    uint32_t digit_tick = 0u;
    if (wait_release)
        app_wait_release();

    for (;;) {
        const uint8_t current_revision = APP_SlotRevision();
        if (current_revision != slot_revision) {
            const uint8_t previous_index = sel;
            const uint8_t previous_slot = installed_count > 0u ? installed_slots[sel] : selected_slot;
            installed_count = app_scan_slots(installed_slots);
            sel = app_find_slot(installed_slots, installed_count, previous_slot);
            if (sel >= installed_count)
                sel = installed_count == 0u
                          ? 0u
                          : (previous_index < installed_count ? previous_index
                                                              : (uint8_t)(installed_count - 1u));
            if (installed_count == 0u)
                top = 0u;
            else {
                selected_slot = installed_slots[sel];
                top = sel >= APP_MENU_ROWS ? (uint8_t)(sel - APP_MENU_ROWS + 1u) : 0u;
            }
            slot_revision = current_revision;
        }

        if (APP_NativeBegin(NATIVE_BOOT)) {
            top = app_render(installed_slots, installed_count, sel, top, show_version);
            APP_NativeEnd();
        } else
            return UINT8_MAX;

        const KEY_Code_t key = app_get_key();
        if (key == KEY_EXIT)
            return UINT8_MAX;
        if (key <= KEY_9) {
            const uint32_t now = gGlobalSysTickCounter;
            uint8_t index = installed_count;
            if (digit != KEY_INVALID && (uint32_t)(now - digit_tick) < 100u) {
                const uint8_t number = (uint8_t)(digit * 10u + key);
                if (number > 0u)
                    index = (uint8_t)(number - 1u);
            }
            if (index < installed_count)
                digit = KEY_INVALID; /* a pair is complete */
            else {
                if (key != KEY_0)
                    index = (uint8_t)(key - KEY_1);
                digit = (uint8_t)key; /* even an empty slot can start a pair */
                digit_tick = now;
            }
            if (index < installed_count)
                sel = index;
        } else
            digit = KEY_INVALID;

        switch (gSetting_nav_invert && (key == KEY_UP || key == KEY_DOWN)
                    ? (key == KEY_UP ? KEY_DOWN : KEY_UP)
                    : key) {
            case KEY_UP:
                if (installed_count > 0u)
                    sel = sel == 0u ? (uint8_t)(installed_count - 1u) : (uint8_t)(sel - 1u);
                break;
            case KEY_DOWN:
                if (installed_count > 0u)
                    sel = (uint8_t)((sel + 1u) % installed_count);
                break;
            case KEY_STAR:
                show_version = !show_version;
                break;
            case KEY_MENU: {
                if (installed_count == 0u)
                    break;

                return_top = top;
                selected_slot = installed_slots[sel];
                return selected_slot;
            }
            default:
                break;
        }

        if (installed_count > 0u)
            selected_slot = installed_slots[sel];
    }
}

static __attribute__((noinline)) bool app_finished(uint8_t rc)
{
    app_header_t hdr;
    APP_SlotInfo(gAppLastSlot, &hdr);
    if (rc != APP_OK && rc != APP_CHAIN_ABORTED)
        app_show_error(&hdr, rc);
    app_wait_release();
    const bool to_main = rc == APP_OK && ((hdr.flags & APP_FLAG_EXIT_TO_MAIN) || gAppVfoExit);
    gAppVfoExit = false;
    return to_main;
}

void APP_MenuOpen(void)
{
    bool first = true;
    for (;;) {
        if (!APP_NativeBegin(NATIVE_BOOT))
            return;
        const uint8_t slot = app_select(first);
        APP_NativeEnd();
        if (slot == UINT8_MAX)
            return;
        first = false;
        if (app_finished(APP_LaunchOverlay(slot)))
            return;
    }
}

#endif /* ENABLE_FEAT_F4HWN_OVERLAY_APPS */
