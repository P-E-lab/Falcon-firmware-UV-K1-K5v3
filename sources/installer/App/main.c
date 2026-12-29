/* Falcon temporary first-boot installer.
 *
 * Written to a firmware slot (UV Studio "Firmware Slots") or to Main (DFU),
 * it runs once from the internal flash and:
 *   1. finds the firmware slot it was started from;
 *   2. moves the Apps' pages found in the slot's store bank to free pages of
 *      the pool (refused, nothing erased, when it is too full for that);
 *   3. writes the Falcon runtime into that slot and the bank of its external
 *      store (store_layout.h), decompressing its embedded payload;
 *   4. verifies everything, then lets multiboot restore the slot into the
 *      internal flash. The installer is gone after this restore.
 *
 * The rest of the store, the slot's asset zone, is not its business: UV Studio
 * writes it, before this runs (Firmware Slots) or once Falcon has started (DFU).
 *
 * A journal in the slot's bank lets a reset during step 3 or 4 resume
 * into the same slot. Configuration, calibration, Main (when installing into
 * a user slot) are never touched; Apps keep their number, order and settings. */
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "driver/gpio.h"
#include "driver/mb_flash.h"
#include "driver/py25q16.h"
#include "driver/st7565.h"
#include "driver/systick.h"
#include "apps/app_overlay.h"
#include "pack_lzma.h"
#include "py32f0xx.h"
#include "store_layout.h"

/* ------------------------------------------------------------------------ */
/* Screen: title, progress gauge and one status line, with a tiny font.      */

static volatile uint8_t install_stage;
static uint8_t install_percent;
static uint8_t install_missing; /* pool pages to free, with INS_ERR_APPS */

static const char install_chars[] = " !.0123456789ABCDEFLNOPSUacefghilnoprstuvw";
static const uint8_t install_font[][6] = {
    {0, 0, 0, 0, 0, 0},        {0, 0, 94, 0, 0, 0},       {0, 0, 96, 96, 0, 0},
    {62, 65, 65, 65, 65, 62},  {0, 64, 66, 127, 64, 64},  {98, 81, 81, 73, 73, 70},
    {34, 65, 73, 73, 73, 54},  {24, 20, 18, 17, 127, 16}, {39, 69, 69, 69, 69, 57},
    {62, 73, 73, 73, 73, 50},  {1, 1, 113, 9, 5, 3},      {54, 73, 73, 73, 73, 54},
    {70, 73, 73, 73, 41, 30},  {126, 9, 9, 9, 9, 126},    {127, 73, 73, 73, 73, 54},
    {62, 65, 65, 65, 65, 34},  {127, 65, 65, 65, 65, 62}, {127, 73, 73, 73, 73, 65},
    {127, 9, 9, 9, 9, 1},      {127, 64, 64, 64, 64, 64}, {127, 2, 4, 8, 16, 127},
    {62, 65, 65, 65, 65, 62},  {127, 17, 17, 17, 17, 14}, {38, 73, 73, 73, 73, 50},
    {63, 64, 64, 64, 64, 63},  {124, 18, 18, 18, 124, 0}, {60, 66, 66, 66, 36, 0},
    {126, 74, 74, 74, 66, 0},  {126, 10, 10, 10, 2, 0},   {60, 66, 82, 82, 52, 0},
    {126, 8, 8, 8, 126, 0},    {0, 0, 66, 126, 66, 0},    {126, 64, 64, 64, 64, 0},
    {126, 4, 8, 16, 126, 0},   {60, 66, 66, 66, 60, 0},   {126, 18, 18, 18, 12, 0},
    {126, 18, 18, 18, 108, 0}, {76, 82, 82, 82, 34, 0},   {2, 2, 126, 2, 2, 0},
    {62, 64, 64, 64, 62, 0},   {14, 48, 64, 48, 14, 0},   {62, 64, 32, 64, 62, 0},
};

static const uint8_t *install_glyph(char c)
{
    const char *p = strchr(install_chars, c);
    return p ? install_font[p - install_chars] : NULL;
}

static void install_pixel(unsigned x, unsigned y)
{
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT)
        return;
    if (y < 8)
        gStatusLine[x] |= 1u << y;
    else
        gFrameBuffer[y / 8 - 1][x] |= 1u << (y & 7);
}

/* Columns [*left, *right) of a glyph holding ink. */
static void install_ink(const uint8_t *g, unsigned *left, unsigned *right)
{
    unsigned l = 0, r = 6;
    while (l < r && !g[l])
        ++l;
    while (r > l && !g[r - 1])
        --r;
    *left = l;
    *right = r;
}

static unsigned install_advance(char c)
{
    const uint8_t *g = install_glyph(c);
    if (c == ' ' || !g)
        return 4;
    unsigned l, r;
    install_ink(g, &l, &r);
    return r - l + 1;
}

static void install_text(const char *s, unsigned y)
{
    unsigned width = 0;
    for (const char *p = s; *p; ++p)
        width += install_advance(*p);
    if (width)
        --width;
    unsigned x = (LCD_WIDTH - width) / 2;
    for (; *s; ++s) {
        const uint8_t *g = install_glyph(*s);
        if (*s == ' ' || !g) {
            x += 4;
            continue;
        }
        unsigned l, r;
        install_ink(g, &l, &r);
        for (unsigned c = l; c < r; ++c)
            for (unsigned row = 0; row < 7; ++row)
                if (g[c] & (1u << row))
                    install_pixel(x + c - l, y + row);
        x += r - l + 1;
    }
}

#define INS_ERR_APPS 0x10u /* no room in the app pool for the Apps in the bank */

static void install_render(uint8_t error)
{
    memset(gFrameBuffer, 0, sizeof gFrameBuffer);
    memset(gStatusLine, 0, sizeof gStatusLine);
    install_text("FALCON v" VERSION_STRING_2, 16);

    /* Gauge: rounded ends, filled part 0x2d, empty part 0x21. */
    const unsigned left = 10, right = 117, cols = right - left - 3;
    const unsigned filled = install_percent * cols / 100;
    for (unsigned x = left; x <= right; ++x) {
        const uint8_t bits = x == left || x == right           ? 0x0c
                             : x == left + 1 || x == right - 1 ? 0x12
                             : x - left - 2 < filled           ? 0x2d
                                                               : 0x21;
        for (unsigned y = 0; y < 6; ++y)
            if (bits & (1u << y))
                install_pixel(x, 29 + y);
    }

    if (error == INS_ERR_APPS) {
        char msg[] = "Free    pages";
        msg[5] = install_missing > 9 ? (char)('0' + install_missing / 10) : ' ';
        msg[6] = (char)('0' + install_missing % 10);
        install_text("Apps full", 41);
        install_text(msg, 51);
    } else if (error) {
        static const char hex[] = "0123456789ABCDEF";
        char msg[] = "S 00 E 00";
        msg[2] = hex[install_stage >> 4];
        msg[3] = hex[install_stage & 15];
        msg[7] = hex[error >> 4];
        msg[8] = hex[error & 15];
        install_text(msg, 41);
    } else {
        install_text(install_stage >= 8 ? "Punch it !" : "Powering Up", 41);
    }
    ST7565_BlitFullScreen();
}

static void install_update(uint8_t percent)
{
    if (percent >= install_percent + 2) {
        install_percent = percent;
        install_render(0);
    }
}

static void progress(uint8_t stage, uint8_t error)
{
    static const uint8_t percent_at_stage[] = {0, 0, 1, 2, 3, 5, 95, 97, 100, 100};
    install_stage = stage;
    if (!error && stage < sizeof percent_at_stage)
        install_percent = percent_at_stage[stage];
    install_render(error);
}

/* ------------------------------------------------------------------------ */
/* Installation.                                                            */

#define JOURNAL_SIZE 20u

typedef struct {
    uint32_t magic;         /* INSTALL_JOURNAL_MAGIC                      */
    uint32_t installer_crc; /* this installer image                       */
    uint32_t installer_size;
    uint32_t slot;
    uint32_t crc; /* of the four words above                    */
} journal_t;

extern uint8_t _eflash_used;
extern const uint32_t install_meta[8];
extern const uint8_t install_payload[];

enum {
    META_MAGIC,
    META_FW_SIZE,
    META_FW_CRC,
    META_STORE_SIZE,
    META_STORE_CRC,
    META_PACKED_SIZE,
    META_RAW_CRC,
    META_PACKED_CRC
};
#define INSTALL_MAGIC 0x31534946u /* "FIS1", see tools/build_payload.py */

static fp_lzma decoder;
static uint8_t page[256];
#define HEAD_SIZE (STORE_DATA_OFFSET - STORE_HEADER_OFFSET)
static uint8_t store_head[HEAD_SIZE]; /* written last */
static uint32_t ip, op, page_start, page_len;
static uint32_t fwlen, storelen, slot; /* storelen: bytes of the bank */
/* The payload holds Thumb BL offsets as absolute targets (thumb_filter in
 * tools/build_payload.py). Inflate produces that filtered stream up to `op`;
 * bytes from `wp` on wait in `pend` until their BL, if any, is complete. */
static uint8_t pend[4];
static uint32_t wp;
static uint8_t cache[16]; /* raw bytes read back from flash */
static uint32_t cache_pos, cache_len;

static uint32_t crc_update(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--) {
        c ^= *p++;
        for (unsigned j = 0; j < 8; j++)
            c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
    }
    return c;
}

static uint32_t slot_image(void)
{
    return MB_SLOT0_EXT_BASE + slot * MB_SLOT_STRIDE + MB_SLOT_IMG_OFFSET;
}

/* Physical address of payload position `pos` (runtime image, then store). */
static uint32_t address(uint32_t pos)
{
    return pos < fwlen ? slot_image() + pos : STORE_Physical((uint8_t)slot, STORE_HEADER_OFFSET + pos - fwlen);
}

static bool in_store_head(uint32_t pos)
{
    return pos >= fwlen && pos < fwlen + HEAD_SIZE;
}

/* Payload bytes from `pos` that map to one contiguous physical run. */
static uint32_t run_length(uint32_t pos, uint32_t n)
{
    const uint32_t end = pos < fwlen ? fwlen : in_store_head(pos) ? fwlen + HEAD_SIZE : fwlen + storelen;
    return end - pos < n ? end - pos : n;
}

/* zlib CRC state over `n` payload bytes from `pos`, read back from flash. */
static uint32_t crc_at(uint32_t pos, uint32_t n, uint32_t c)
{
    uint8_t buf[128];
    while (n) {
        const uint32_t k = run_length(pos, n < sizeof buf ? n : sizeof buf);
        if (in_store_head(pos))
            memcpy(buf, &store_head[pos - fwlen], k);
        else if (INS_Read(address(pos), buf, k))
            return 0;
        c = crc_update(c, buf, k);
        pos += k;
        n -= k;
    }
    return c;
}

static int input(void *unused)
{
    (void)unused;
    return ip < install_meta[META_PACKED_SIZE] ? install_payload[ip++] : -1;
}

static bool flush_page(void)
{
    if (!page_len)
        return true;
    const bool ok = !INS_Write(address(page_start), page, page_len);
    page_len = 0;
    return ok;
}

/* Writes the raw byte of position `wp`. */
static bool emit(uint8_t b)
{
    const uint32_t total = fwlen + storelen;
    if (in_store_head(wp)) {
        store_head[wp - fwlen] = b;
    } else {
        if (!page_len)
            page_start = wp;
        page[page_len++] = b;
        /* A page ends at a physical 256-byte boundary or at a part end. */
        if ((address(wp) & 255u) == 255u || wp + 1 == fwlen || wp + 1 == total) {
            if (!flush_page())
                return false;
            install_update(5u + (wp + 1u) * 90u / total);
        }
    }
    wp++;
    return true;
}

/* Raw byte of an already written position. */
static bool raw_at(uint32_t at, uint8_t *b)
{
    if (in_store_head(at)) {
        *b = store_head[at - fwlen];
    } else if (page_len && at >= page_start) {
        *b = page[at - page_start];
    } else {
        if (at - cache_pos >= cache_len) {
            /* Only flushed bytes, which never change, are cached. */
            const uint32_t limit = (page_len ? page_start : wp) - at;
            cache_pos = at;
            cache_len = run_length(at, limit < sizeof cache ? limit : sizeof cache);
            if (INS_Read(address(at), cache, cache_len))
                return false;
        }
        *b = cache[at - cache_pos];
    }
    return true;
}

static bool bl_start(uint8_t second, uint8_t fourth)
{
    return (second & 0xF8u) == 0xF0u && (fourth & 0xF8u) == 0xF8u;
}

/* BL at even position `pos`: absolute target <-> relative offset. */
static void bl_convert(uint8_t *g, uint32_t pos, bool to_absolute)
{
    uint32_t v = (g[1] & 7u) << 19 | (uint32_t)g[0] << 11 | (g[3] & 7u) << 8 | g[2];
    v = to_absolute ? v + ((pos + 4u) >> 1) : v - ((pos + 4u) >> 1);
    g[0] = (uint8_t)(v >> 11);
    g[1] = (uint8_t)(0xF0u | (v >> 19 & 7u));
    g[2] = (uint8_t)v;
    g[3] = (uint8_t)(0xF8u | (v >> 8 & 7u));
}

/* Filtered byte of position `at` < op, as inflate wrote it. */
static bool filtered_at(uint32_t at, uint8_t *b)
{
    if (at >= wp) {
        *b = pend[at & 3u];
        return true;
    }
    /* The BL holding `at` starts at `at` & ~1 or 2 bytes before; a converted
     * BL was written whole, so it ends before wp. */
    const uint32_t even = at & ~1u;
    for (uint32_t i = 0; i < 2u && 2u * i <= even; i++) {
        const uint32_t g = even - 2u * i;
        uint8_t q[4];
        if (g + 3u >= wp)
            continue;
        for (unsigned k = 0; k < 4; k++)
            if (!raw_at(g + k, &q[k]))
                return false;
        if (bl_start(q[1], q[3])) {
            bl_convert(q, g, true);
            *b = q[at - g];
            return true;
        }
    }
    return raw_at(at, b);
}

/* Writes the pending bytes whose BL, if any, is complete (all at `end`). */
static bool drain(bool end)
{
    while (wp < op) {
        const uint32_t n = op - wp;
        if (!(wp & 1u) && !end && n < 2u)
            return true; /* its second byte tells whether a BL starts here */
        if (!(wp & 1u) && n >= 2u && (pend[(wp + 1u) & 3u] & 0xF8u) == 0xF0u) {
            if (n < 4u) {
                if (!end)
                    return true;
            } else if ((pend[(wp + 3u) & 3u] & 0xF8u) == 0xF8u) {
                uint8_t g[4];
                for (unsigned k = 0; k < 4; k++)
                    g[k] = pend[(wp + k) & 3u];
                bl_convert(g, wp, false);
                for (unsigned k = 0; k < 4; k++)
                    if (!emit(g[k]))
                        return false;
                continue;
            }
        }
        if (!emit(pend[wp & 3u]))
            return false;
    }
    return true;
}

/* Decoder output: literal (distance 0) or copy from `distance` bytes back. */
static bool output(void *unused, unsigned distance, unsigned count, uint8_t literal)
{
    (void)unused;
    const uint32_t total = fwlen + storelen;
    if (distance > op || count > total - op)
        return false;
    while (count--) {
        uint8_t b = literal;
        if (distance && !filtered_at(op - distance, &b))
            return false;
        pend[op++ & 3u] = b;
        if (!drain(false))
            return false;
    }
    return true;
}

/* The byte `distance` back from what the decoder produced. */
static bool byte_at(void *unused, unsigned distance, uint8_t *b)
{
    (void)unused;
    return distance && distance <= op && filtered_at(op - distance, b);
}

static uint32_t journal_crc(const journal_t *j)
{
    return MB_Crc32Bytes((const uint8_t *)j, JOURNAL_SIZE - 4);
}

static bool journal_read(uint32_t s, journal_t *j, uint32_t own_crc, uint32_t own_size)
{
    return !INS_Read(STORE_Physical((uint8_t)s, STORE_JOURNAL), j, sizeof *j) &&
           j->magic == INSTALL_JOURNAL_MAGIC && j->installer_crc == own_crc &&
           j->installer_size == own_size && j->slot == s && journal_crc(j) == j->crc;
}

/* ------------------------------------------------------------------------ */
/* The bank is 12 pages of the app pool (apps/app_overlay.h), and a host fills
 * the pool without knowing Falcon until its first start declares the bank. An
 * App found there keeps its header page (its number, order and settings) and
 * gets its other pages elsewhere: they are copied, then its map is rewritten.
 *
 * Power cuts: the copies are orphans until the map lists them. The header page
 * has to be erased for the new map, so its new content waits in a free page,
 * sealed by a move_t: the next run finds it and writes the header page again. */

#define MOVE_MAGIC  0x31564D46u /* "FMV1" */
#define MOVE_OFFSET 0xE8u       /* reserved bytes of a header page, erased */
#define MOVE_SPARE  24u
_Static_assert(APP_MAP_OFFSET + sizeof(app_map_t) == MOVE_OFFSET, "the seal follows the map");

typedef struct {
    uint32_t magic;
    uint32_t home; /* header page this content belongs to  */
    uint32_t crc;  /* of the page, the seal's bytes erased */
} move_t;

static uint32_t pool_used[(APP_POOL_PAGES + 31u) / 32u];

static void pool_mark(uint32_t p)
{
    if (p < APP_POOL_PAGES)
        pool_used[p / 32u] |= 1u << (p % 32u);
}

static bool page_in_bank(uint32_t p, uint32_t s)
{
    return p < APP_POOL_PAGES &&
           APP_PAGE_BASE(p) - STORE_Physical((uint8_t)s, STORE_HEADER_OFFSET) < STORE_BANK_SIZE;
}

/* A free page, not marked, in the order hosts take them; or APP_POOL_PAGES. */
static uint32_t pool_free(void)
{
    for (uint32_t i = 0; i < APP_POOL_PAGES; i++) {
        const uint32_t p = i < APP_POOL_PAGES - APP_SLOT_COUNT ? APP_SLOT_COUNT + i : APP_POOL_PAGES - 1u - i;
        if (!(pool_used[p / 32u] & (1u << (p % 32u))))
            return p;
    }
    return APP_POOL_PAGES;
}

/* zlib CRC state of a page; `header`: with the seal's bytes read as erased. */
static bool page_crc(uint32_t from, bool header, uint32_t *crc)
{
    uint32_t c = ~0u;
    for (uint32_t off = 0; off < APP_SECTOR_SIZE; off += sizeof page) {
        if (INS_Read(from + off, page, sizeof page))
            return false;
        if (header && !off)
            memset(page + MOVE_OFFSET, 0xFF, MOVE_SPARE);
        c = crc_update(c, page, sizeof page);
    }
    *crc = c;
    return true;
}

/* Copy a page and check the copy. A header page loses its seal and, with
 * `map`, takes that map. */
static bool page_copy(uint32_t from, uint32_t to, bool header, const app_map_t *map, uint32_t *crc)
{
    uint32_t c = ~0u;
    if (INS_Erase(to, APP_SECTOR_SIZE))
        return false;
    for (uint32_t off = 0; off < APP_SECTOR_SIZE; off += sizeof page) {
        if (INS_Read(from + off, page, sizeof page))
            return false;
        if (header && !off) {
            memset(page + MOVE_OFFSET, 0xFF, MOVE_SPARE);
            if (map)
                memcpy(page + APP_MAP_OFFSET, map, sizeof *map);
        }
        c = crc_update(c, page, sizeof page);
        if (INS_Write(to + off, page, sizeof page))
            return false;
    }
    return page_crc(to, false, crc) && *crc == c;
}

/* The pages of the App whose header page is `app`; false when it holds none. */
static bool app_read(uint32_t app, app_header_t *h, app_map_t *m, uint8_t *error)
{
    if (INS_Read(APP_PAGE_BASE(app), h, sizeof *h) || INS_Read(APP_PAGE_BASE(app) + APP_MAP_OFFSET, m, sizeof *m)) {
        *error = MB_ERR_SPI;
        return false;
    }
    return h->magic == APP_MAGIC && h->hdr_version == APP_HDR_VERSION && m->count <= APP_MAP_MAX &&
           m->crc == (uint16_t)MB_Crc32Bytes(&m->count, 2u + 2u * m->count);
}

static uint8_t free_bank(void)
{
    app_header_t h;
    app_map_t m;
    uint32_t crc, need = 0, room = 0;
    uint8_t error = MB_OK;

    /* A header page left half written by a power cut. */
    for (uint32_t p = 0; p < APP_POOL_PAGES; p++) {
        move_t seal;
        if (INS_Read(APP_PAGE_BASE(p) + MOVE_OFFSET, &seal, sizeof seal))
            return MB_ERR_SPI;
        if (seal.magic != MOVE_MAGIC || seal.home >= APP_SLOT_COUNT || seal.home == p)
            continue;
        if (!page_crc(APP_PAGE_BASE(p), true, &crc))
            return MB_ERR_SPI;
        if (crc == seal.crc && (!page_copy(APP_PAGE_BASE(p), APP_PAGE_BASE(seal.home), true, NULL, &crc) ||
                                INS_Erase(APP_PAGE_BASE(p), APP_SECTOR_SIZE)))
            return MB_ERR_SPI;
    }

    /* Pages taken: the Apps' (a Falcon store's declaration is one of them),
     * the fixed 8 KiB slots of F4HWN v7, the banks of the Falcon slots. */
    memset(pool_used, 0, sizeof pool_used);
    for (uint32_t p = 0; p < APP_POOL_LOW_PAGES; p++) {
        const bool pooled = app_read(p, &h, &m, &error);
        if (error)
            return error;
        if (h.magic != APP_MAGIC)
            continue;
        if (h.hdr_version == 1u && !(p & 1u)) {
            pool_mark(p);
            pool_mark(p + 1u);
        } else if (p < APP_SLOT_COUNT) {
            pool_mark(p);
            for (uint32_t i = 0; pooled && i < m.count; i++) {
                pool_mark(m.page[i]);
                need += !(h.required_caps & APP_CAP_NATIVE) && page_in_bank(m.page[i], slot);
            }
        }
    }
    if (!need)
        return MB_OK;
    for (uint32_t s = 0; s < STORE_SLOTS; s++) {
        mb_slot_header_t fw;
        if (s == slot || (MB_SlotInfo((uint8_t)s, &fw) == MB_OK && !memcmp(fw.name, "Falcon", 6)))
            for (uint32_t p = APP_POOL_LOW_PAGES; p < APP_POOL_PAGES; p++)
                if (page_in_bank(p, s))
                    pool_mark(p);
    }
    for (uint32_t p = 0; p < APP_POOL_PAGES; p++)
        room += !(pool_used[p / 32u] & (1u << (p % 32u)));
    need++; /* where a header page waits */
    if (need > room) {
        install_missing = (uint8_t)(need - room);
        return INS_ERR_APPS;
    }

    for (uint32_t app = 0; app < APP_SLOT_COUNT; app++) {
        const uint32_t home = APP_PAGE_BASE(app);
        bool moved = false;
        if (!app_read(app, &h, &m, &error)) {
            if (error)
                return error;
            continue;
        }
        if (h.required_caps & APP_CAP_NATIVE)
            continue;
        for (uint32_t i = 0; i < m.count; i++) {
            if (!page_in_bank(m.page[i], slot))
                continue;
            const uint32_t to = pool_free();
            if (to >= APP_POOL_PAGES || !page_copy(APP_PAGE_BASE(m.page[i]), APP_PAGE_BASE(to), false, NULL, &crc))
                return MB_ERR_SPI;
            pool_mark(to);
            m.page[i] = (uint16_t)to;
            moved = true;
        }
        if (!moved)
            continue;
        m.crc = (uint16_t)MB_Crc32Bytes(&m.count, 2u + 2u * m.count);
        const uint32_t to = pool_free();
        if (to >= APP_POOL_PAGES || !page_copy(home, APP_PAGE_BASE(to), true, &m, &crc))
            return MB_ERR_SPI;
        const move_t seal = {MOVE_MAGIC, app, crc};
        if (INS_Write(APP_PAGE_BASE(to) + MOVE_OFFSET, &seal, sizeof seal) ||
            !page_copy(APP_PAGE_BASE(to), home, true, NULL, &crc) || INS_Erase(APP_PAGE_BASE(to), APP_SECTOR_SIZE))
            return MB_ERR_SPI;
    }
    return MB_OK;
}

/* Returns only on error (or under emulation); success resets the radio. */
__attribute__((noinline)) uint8_t INS_Run(void)
{
    progress(2, 0);
    if (install_meta[META_MAGIC] != INSTALL_MAGIC)
        return MB_ERR_MAGIC;
    fwlen = install_meta[META_FW_SIZE];
    storelen = install_meta[META_STORE_SIZE];
    if (!fwlen || fwlen > MB_INT_APP_SIZE || storelen < HEAD_SIZE || storelen > STORE_JOURNAL - STORE_HEADER_OFFSET)
        return MB_ERR_SIZE;
    /* A damaged installer image is refused before anything is erased. */
    if (~crc_update(~0u, install_payload, install_meta[META_PACKED_SIZE]) != install_meta[META_PACKED_CRC])
        return MB_ERR_CRC;

    /* 1. Which slot are we installing? */
    const uint32_t own_size = (uint32_t)&_eflash_used - MB_INT_APP_BASE;
    const uint32_t own_crc = MB_Crc32Bytes((const uint8_t *)MB_INT_APP_BASE, own_size);
    progress(3, 0);
    mb_state_t state;
    journal_t j;
    const mb_mark_status_t ms = MB_ReadActiveState(&state);
    bool from_journal = false;
    if (ms == MB_MARK_VALID && MB_InternalMatchesState(&state)) {
        slot = state.firmware_slot;
    } else {
        slot = 0;
        for (uint32_t s = 0; s < STORE_SLOTS; s++)
            if (journal_read(s, &j, own_crc, own_size)) {
                slot = s;
                from_journal = true;
                break;
            }
        /* A corrupt marker with no Main in slot 0 (a DFU over a firmware without multiboot left data
         * there: S3 E6): nothing to protect, Main installed, as the runtime's boot adopts it */
        if (!from_journal && ms != MB_MARK_MISSING && ms != MB_MARK_VALID && ms != MB_MARK_LEGACY) {
            const uint8_t main = MB_SlotInfo(MB_SLOT_BACKUP, NULL);
            if (ms != MB_MARK_CORRUPT || (main != MB_ERR_MAGIC && main != MB_ERR_NOT_COMMITTED))
                return MB_ERR_SPI;
        }
    }
    if (slot >= MB_SLOT_COUNT)
        return MB_ERR_SLOT;

    /* 2. The Apps leave the bank. */
    progress(4, 0);
    const uint8_t apps = free_bank();
    if (apps)
        return apps;

    /* 3. Erase the bank, journal, erase the slot, then decompress. */
    const uint32_t bank = STORE_Physical((uint8_t)slot, STORE_HEADER_OFFSET);
    if (INS_Erase(bank, STORE_BANK_SIZE))
        return MB_ERR_SPI;
    j = (journal_t){INSTALL_JOURNAL_MAGIC, own_crc, own_size, slot, 0};
    j.crc = journal_crc(&j);
    if (INS_Write(STORE_Physical((uint8_t)slot, STORE_JOURNAL), &j, sizeof j) ||
        INS_Erase(MB_SLOT0_EXT_BASE + slot * MB_SLOT_STRIDE, MB_SLOT_STRIDE))
        return MB_ERR_SPI;

    progress(5, 0);
    ip = op = wp = page_len = cache_len = 0;
    memset(&decoder, 0, sizeof decoder);
    decoder.input = input;
    decoder.output = output;
    decoder.byte_at = byte_at;
    decoder.total = fwlen + storelen;
    /* the stream may end with bytes the decoder does not need (its end
     * marker): the packed CRC checked them all above */
    if (!FP_Lzma(&decoder) || !drain(true) || op != fwlen + storelen || wp != op ||
        ip > install_meta[META_PACKED_SIZE])
        return MB_ERR_CRC;

    /* 4. Verify, then commit the store header and the slot header. */
    progress(6, 0);
    const uint32_t fw_state = crc_at(0, fwlen, ~0u);
    if (~fw_state != install_meta[META_FW_CRC] ||
        ~crc_at(fwlen, storelen, fw_state) != install_meta[META_RAW_CRC] ||
        ~crc_at(fwlen, storelen, ~0u) != install_meta[META_STORE_CRC])
        return MB_ERR_CRC;
    if (INS_Write(bank, store_head, sizeof store_head))
        return MB_ERR_SPI;

    mb_slot_header_t h;
    memset(&h, 0, sizeof h);
    h.magic = MB_SLOT_MAGIC;
    h.hdr_version = MB_HDR_VERSION;
    h.flags = MB_FLAG_COMMITTED;
    h.image_size = fwlen;
    h.image_crc32 = install_meta[META_FW_CRC];
    _Static_assert(sizeof(INSTALL_EDITION) <= sizeof h.name, "slot name");
    memcpy(h.name, INSTALL_EDITION, sizeof(INSTALL_EDITION) - 1);
    memcpy(h.fw_version, "v" VERSION_STRING_2, sizeof("v" VERSION_STRING_2));
    if (INS_Write(MB_SLOT0_EXT_BASE + slot * MB_SLOT_STRIDE, &h, sizeof h))
        return MB_ERR_SPI;
    if (MB_ValidateSlot((uint8_t)slot, &h, NULL) != MB_OK || h.image_size != fwlen ||
        h.image_crc32 != install_meta[META_FW_CRC])
        return MB_ERR_CRC;

    progress(8, 0);
    return MB_RestoreSlot((uint8_t)slot, NULL);
}

__attribute__((noinline)) void Main(void)
{
    BOARD_GPIO_Init();
    GPIOF->BSRR = 1u << 8;
    GPIOA->BRR = 1u << 8;
    SYSTICK_Init();
    ST7565_Init();
    progress(1, 0);
    PY25Q16_Init();
    const uint8_t status = INS_Run();
    progress(install_stage, status);
    for (;;) {
        /* After an error, PTT restores Main (slot 0). */
        if (GPIO_IsPttPressed())
            progress(9, MB_RestoreSlot(0, NULL));
        __WFI();
    }
}

void _putchar(char c)
{
    (void)c;
}

/* No native module ever runs in the temporary installer. */
void APP_InvalidateNative(void) {}
bool APP_NativeActive(void)
{
    return false;
}
void APP_NativeResume(void) {}
