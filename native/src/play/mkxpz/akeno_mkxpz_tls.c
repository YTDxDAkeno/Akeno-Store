/* Akeno Gaming Hub - a TLS init function OpenAL Soft refers to but never defines.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * alc/context.h declares `static thread_local ALCcontext *sLocalContext;`, defined with a constant
 * (nullptr) in context.cpp, so no TU emits its dynamic-init function _ZTH...; the others still
 * refer to it weakly. The PS5 module converter refuses unresolved symbols, weak ones included,
 * so the mkxp-z object carries this empty one (nothing needs initialising). Local to the object.
 */
void akeno_openal_local_context_init(void) __asm__("_ZTHN10ALCcontext13sLocalContextE");
void akeno_openal_local_context_init(void) {}
