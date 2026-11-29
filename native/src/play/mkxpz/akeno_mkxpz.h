/* Akeno Gaming Hub - the interface between Akeno's play mode and mkxp-z linked into the title.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * mkxp-z (GPL-2.0-or-later) is built by native/tools/mkxpz.sh ps5 with mkxp-z-akeno.patch and
 * merged into one object whose only global definitions are akeno_mkxpz_main and
 * akeno_mkxpz_version. Everything it needs from Akeno is declared here and defined in
 * src/play/mkxpz_backend.cpp. docs/runtimes/mkxp-z.md.
 */
#ifndef AKENO_MKXPZ_H
#define AKENO_MKXPZ_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Akeno -> mkxp-z ---- */
/* mkxp-z's main(): reads mkxp.json from the current directory (WORKDIR_CURRENT), runs the game,
 * returns when it ended. Never exits the process. Errors are reported via akeno_mkxpz_error. */
int akeno_mkxpz_main(int argc, char **argv);
const char *akeno_mkxpz_version(void);

/* ---- mkxp-z -> Akeno (any thread) ---- */
void akeno_mkxpz_log(const char *line);     /* one line into akeno.log ("[mkxp-z] ...") */
void akeno_mkxpz_stage(const char *stage);  /* start-up stage ("[mkxp-z] stage: ..."), last one kept */
void akeno_mkxpz_error(const char *message); /* an error the hub should show */
void akeno_mkxpz_message(const char *text); /* a message box of the game (no dialog on the console) */
int akeno_mkxpz_should_quit(void);          /* 1 once the return combination was held */
const char *akeno_mkxpz_saves_dir(void);    /* System.data_directory: the profile's saves folder */

/* exit/_exit/_Exit/abort inside the merged object are renamed to these (tools/mkxpz.sh): mkxp-z or
 * Ruby must never end the process; play mode returns to the hub instead. (lstat/access are handled
 * for the whole eboot by ps5/runtime/sandbox.c.) */
void akeno_mkxpz_exit(int code)
#ifdef __GNUC__
    __attribute__((noreturn))
#endif
    ;
void akeno_mkxpz_abort(void)
#ifdef __GNUC__
    __attribute__((noreturn))
#endif
    ;

#ifdef __cplusplus
}
#endif
#endif
