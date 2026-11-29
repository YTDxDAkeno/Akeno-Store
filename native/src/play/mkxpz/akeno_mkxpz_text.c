/* Akeno Gaming Hub - stand-ins for uchardet and iconv inside the PS5 mkxp-z object.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * mkxp-z guesses the encoding of mkxp.json and of the Game.ini title with uchardet and converts
 * them to UTF-8 with iconv. The console's libc has no iconv, and uchardet's tables are not worth
 * their size for two strings: ASCII and valid UTF-8 are reported as such, everything else as
 * WINDOWS-1252 (the RPG Maker default outside Japan), converted here. Shift-JIS titles come out
 * garbled, which only affects the (invisible) window title. Symbols stay inside the object
 * (tools/mkxpz.sh localizes them).
 */
#include "iconv.h"
#include "uchardet.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

struct uchardet
{
    int ascii, utf8; /* still possible */
    int pending;     /* UTF-8 continuation bytes expected */
};

uchardet_t uchardet_new(void)
{
    uchardet_t ud = calloc(1, sizeof(*ud));
    if (ud)
        uchardet_reset(ud);
    return ud;
}

void uchardet_delete(uchardet_t ud) { free(ud); }

void uchardet_reset(uchardet_t ud)
{
    ud->ascii = ud->utf8 = 1;
    ud->pending = 0;
}

int uchardet_handle_data(uchardet_t ud, const char *data, size_t len)
{
    for (size_t i = 0; i < len; ++i)
    {
        const unsigned char c = (unsigned char)data[i];
        if (c >= 0x80)
            ud->ascii = 0;
        if (!ud->utf8)
            continue;
        if (ud->pending)
        {
            if ((c & 0xC0) != 0x80)
                ud->utf8 = 0;
            else
                --ud->pending;
        }
        else if (c >= 0xF0 && c <= 0xF4)
            ud->pending = 3;
        else if (c >= 0xE0)
            ud->pending = c <= 0xEF ? 2 : (ud->utf8 = 0);
        else if (c >= 0xC2)
            ud->pending = 1;
        else if (c >= 0x80)
            ud->utf8 = 0;
    }
    return 0;
}

void uchardet_data_end(uchardet_t ud)
{
    if (ud->pending)
        ud->utf8 = 0;
}

const char *uchardet_get_charset(uchardet_t ud)
{
    return ud->ascii ? "ASCII" : ud->utf8 ? "UTF-8" : "WINDOWS-1252";
}

/* ---- iconv: to UTF-8 only ---- */
enum { FROM_UTF8 = 1, FROM_LATIN1 = 2, FROM_CP1252 = 3 };

/* WINDOWS-1252 0x80..0x9F (0 = undefined, taken as the C1 control code) */
static const unsigned short cp1252[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};

static int is(const char *a, const char *b) { return strcasecmp(a, b) == 0; }

iconv_t iconv_open(const char *tocode, const char *fromcode)
{
    long kind = 0;
    if (!is(tocode, "UTF-8") && !is(tocode, "UTF8"))
        kind = 0;
    else if (is(fromcode, "UTF-8") || is(fromcode, "UTF8") || is(fromcode, "ASCII") || is(fromcode, "US-ASCII"))
        kind = FROM_UTF8;
    else if (is(fromcode, "ISO-8859-1") || is(fromcode, "LATIN1"))
        kind = FROM_LATIN1;
    else if (is(fromcode, "WINDOWS-1252") || is(fromcode, "CP1252"))
        kind = FROM_CP1252;
    if (!kind)
    {
        errno = EINVAL;
        return (iconv_t)-1;
    }
    return (iconv_t)kind;
}

int iconv_close(iconv_t cd)
{
    (void)cd;
    return 0;
}

size_t iconv(iconv_t cd, char **inbuf, size_t *inleft, char **outbuf, size_t *outleft)
{
    const long kind = (long)cd;
    if (kind < FROM_UTF8 || kind > FROM_CP1252)
    {
        errno = EBADF;
        return (size_t)-1;
    }
    if (!inbuf || !*inbuf)
        return 0;
    while (*inleft)
    {
        const unsigned char c = (unsigned char)**inbuf;
        unsigned cp = c;
        if (kind == FROM_UTF8)
            cp = 0x110000; /* copy bytes */
        else if (kind == FROM_CP1252 && c >= 0x80 && c < 0xA0 && cp1252[c - 0x80])
            cp = cp1252[c - 0x80];
        char tmp[3];
        size_t n = 0;
        if (cp == 0x110000)
            tmp[n++] = (char)c;
        else if (cp < 0x80)
            tmp[n++] = (char)cp;
        else if (cp < 0x800)
        {
            tmp[n++] = (char)(0xC0 | (cp >> 6));
            tmp[n++] = (char)(0x80 | (cp & 0x3F));
        }
        else
        {
            tmp[n++] = (char)(0xE0 | (cp >> 12));
            tmp[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            tmp[n++] = (char)(0x80 | (cp & 0x3F));
        }
        if (*outleft < n)
        {
            errno = E2BIG;
            return (size_t)-1;
        }
        memcpy(*outbuf, tmp, n);
        *outbuf += n;
        *outleft -= n;
        ++*inbuf;
        --*inleft;
    }
    return 0;
}
