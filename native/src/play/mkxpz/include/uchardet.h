/* Akeno Gaming Hub - the part of uchardet's API mkxp-z uses (src/util/encoding.h), answered by
 * akeno_mkxpz_text.c: ASCII, UTF-8 or else WINDOWS-1252. mkxp-z only converts mkxp.json and the
 * Game.ini title with it; a wrong guess there costs a garbled window title, nothing more.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AKENO_UCHARDET_H
#define AKENO_UCHARDET_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct uchardet *uchardet_t;
uchardet_t uchardet_new(void);
void uchardet_delete(uchardet_t ud);
int uchardet_handle_data(uchardet_t ud, const char *data, size_t len);
void uchardet_data_end(uchardet_t ud);
void uchardet_reset(uchardet_t ud);
const char *uchardet_get_charset(uchardet_t ud);
#ifdef __cplusplus
}
#endif
#endif
