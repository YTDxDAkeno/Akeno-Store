# Akeno Gaming Hub - lets CPython 3.12's generated configure cross-build for x86_64-pc-freebsd13 (the PS5
# title's FreeBSD-derived libc), used by native/tools/renpy.sh ps5-python on a private copy of the source.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# configure limits cross builds to Linux, Cygwin, VxWorks and WASM in two `case "$host"` blocks (system
# name, then the platform tag). Both get a FreeBSD branch in front of the refusing `*)` branch.
import sys

path = sys.argv[1]
text = open(path).read()
refuse = '''	*)
		# for now, limit cross builds to known configurations
		MACHDEP="unknown"
		as_fn_error $? "cross build not supported for $host" "$LINENO" 5'''
if text.count(refuse) != 2:
    sys.exit('configure: expected the two cross-build refusals, found %d' % text.count(refuse))
first = text.index(refuse)
text = text[:first] + '''	*-*-freebsd*)
		ac_sys_system=FreeBSD
		;;
''' + text[first:]
second = text.index(refuse, first + len(refuse) + 40)
text = text[:second] + '''	*-*-freebsd*)
		_host_cpu=$host_cpu
		;;
''' + text[second:]
open(path, 'w').write(text)
