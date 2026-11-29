/* Akeno Gaming Hub - iconv for mkxp-z on the PS5, whose libc has none (akeno_mkxpz_text.c):
 * UTF-8, ASCII, ISO-8859-1 and WINDOWS-1252 to UTF-8, the charsets uchardet.h reports.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AKENO_ICONV_H
#define AKENO_ICONV_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void *iconv_t;
iconv_t iconv_open(const char *tocode, const char *fromcode);
size_t iconv(iconv_t cd, char **inbuf, size_t *inbytesleft, char **outbuf, size_t *outbytesleft);
int iconv_close(iconv_t cd);
#ifdef __cplusplus
}
#endif
#endif
