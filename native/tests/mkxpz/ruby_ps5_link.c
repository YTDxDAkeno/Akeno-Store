/* Akeno Gaming Hub - link check for the PS5 Ruby (native/tools/mkxpz.sh ps5-ruby): embeds the
 * interpreter the way mkxp-z does. Only linked and module-checked, never run on the build host.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <ruby.h>
void Init_ext(void) {} /* no statically linked extensions yet */
int main(int argc, char **argv)
{
    ruby_sysinit(&argc, &argv);
    RUBY_INIT_STACK;
    ruby_init();
    rb_eval_string("$akeno = (1..10).sum.to_s");
    return 0;
}
