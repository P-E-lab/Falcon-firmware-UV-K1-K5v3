/* Falcon messages: the messages received by FMessage, kept in the POCSAG
 * journal (app/pocsaglog.c, 4.1.0; 0x012000 is no longer used) as records of
 * type 'M', their session markers 's'. The MESSAGES page lists only these,
 * the POCSAG page only the pages: each keeps its own list, deletions and
 * CLEAR ALL. The old messages at 0x012000 are not carried over.
 *
 * A message's payload:
 *   0  arrival number of the message, 1..32 then 1 again (deleted messages
 *      keep theirs)
 *   1  sender callsign, 2 characters
 *   3  text, up to 64 characters */
#include <stddef.h>
#include <string.h>

#include "app/messages.h"
#include "app/pocsaglog.h"
#include "apps/app_overlay.h"
#include "driver/py25q16.h"

#define MSG_TYPE         'M'
#define MSG_TYPE_SESSION 's'
#define MSG_HEAD         3u  /* number, sender */
#define MSG_LOOK_BACK    64u /* records searched back for the last number */

static bool sessionPending = true; /* the first message since power-on is preceded by a marker */

/* App service: message points to the sender (2 characters) followed, four
 * bytes on, by the text; len is the text length. The first message since
 * power-on is preceded by a marker. The text is written straight from the
 * caller (no copy on the app's stack). */
void MSG_Save(const void *message, unsigned len)
{
    const char *m = message;
    if (len > MSG_TEXT_MAX)
        len = MSG_TEXT_MAX;
    uint8_t head[MSG_HEAD] = {1, (uint8_t)m[0], (uint8_t)m[1]};
    uint32_t a = 0;
    for (unsigned n = 0; n < MSG_LOOK_BACK && (a = PLOG_Prev(a)); n++) {
        uint8_t t[PLOG_PAYLOAD + 1]; /* the type byte, deleted messages included, then the number */
        PY25Q16_ReadPhysical(a, t, sizeof t);
        if (t[0] == MSG_TYPE) {
            head[0] = (uint8_t)(t[PLOG_PAYLOAD] % MSG_SHOWN_MAX + 1u);
            break;
        }
    }
    PLOG_AppendMessage(sessionPending, head, sizeof head, m + 4, len);
    sessionPending = false;
}

/* ---- native module: the MESSAGES page ---- */

/* The rows, newest first: deleted and incomplete records skipped, a marker
 * only between two messages, the list stops at 32 messages. */
NATIVE_CODE(messages) uint16_t MSG_Fetch(uint16_t first, MSG_Row_t *rows, uint8_t count, uint16_t selected,
                                         uint16_t *ordinal, uint16_t *messages)
{
    uint16_t row = 0, shown = 0;
    bool marker = false;
    for (uint32_t a = PLOG_Prev(0); a && shown < MSG_SHOWN_MAX; a = PLOG_Prev(a)) {
        uint16_t len;
        const uint8_t t = PLOG_Type(a, &len);
        if (t == MSG_TYPE_SESSION) {
            marker = shown != 0; /* never above the newest message */
            continue;
        }
        if (t != MSG_TYPE || len < MSG_HEAD)
            continue;
        for (uint8_t k = marker ? 2 : 1; k--;) {
            const bool isMarker = k == 1;
            if (row >= first && row - first < count) {
                MSG_Row_t *r = &rows[row - first];
                r->marker = isMarker;
                r->id = a;
                if (!isMarker) {
                    // "01-AB: " and the first 14 characters.
                    uint8_t h[MSG_HEAD];
                    char *s = r->line;
                    PY25Q16_ReadPhysical(a + PLOG_PAYLOAD, h, sizeof h);
                    if (h[0] && h[0] <= MSG_SHOWN_MAX)
                        s[0] = '0' + h[0] / 10u, s[1] = '0' + h[0] % 10u;
                    else
                        s[0] = s[1] = '-';
                    s[2] = '-', s[3] = (char)h[1], s[4] = (char)h[2], s[5] = ':', s[6] = ' ';
                    const unsigned n = len - MSG_HEAD < 14u ? len - MSG_HEAD : 14u;
                    PY25Q16_ReadPhysical(a + PLOG_PAYLOAD + MSG_HEAD, s + 7, n);
                    s[7 + n] = 0;
                }
            }
            if (!isMarker && row == selected && ordinal)
                *ordinal = shown + 1u;
            ++row;
        }
        marker = false;
        ++shown;
    }
    if (messages)
        *messages = shown;
    return row;
}

NATIVE_CODE(messages) uint8_t MSG_ReadText(uint32_t id, char *cs, char *text)
{
    uint16_t len = 0;
    if (PLOG_Type(id, &len) != MSG_TYPE || len < MSG_HEAD)
        len = MSG_HEAD;
    uint8_t h[MSG_HEAD];
    PY25Q16_ReadPhysical(id + PLOG_PAYLOAD, h, sizeof h);
    cs[0] = (char)h[1], cs[1] = (char)h[2];
    len -= MSG_HEAD;
    if (len > MSG_TEXT_MAX)
        len = MSG_TEXT_MAX;
    PY25Q16_ReadPhysical(id + PLOG_PAYLOAD + MSG_HEAD, text, len);
    text[len] = 0;
    return (uint8_t)len;
}

NATIVE_CODE(messages) void MSG_Delete(uint32_t id)
{
    PLOG_Delete(id);
}

NATIVE_CODE(messages) void MSG_Clear(void)
{
    PLOG_Clear(MSG_TYPE);
}
