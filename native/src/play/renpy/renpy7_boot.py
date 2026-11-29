# -*- coding: utf-8 -*-
# Akeno Gaming Hub - starts Ren'Py 7 (Python 2.7) for a Ren'Py 6.99/7.x game. renpy7_main.c runs this file, shipped as
# <engine>/akeno_boot.py, as __main__ with sys.argv = [this file, engine folder, game folder, saves folder].
# Adapted from Dulcamara's src/core/renpy/boot2.py (github.com/Oliv3rmoon/Dulcamara, GPL-3.0-or-later), without its
# libretro clock: Ren'Py runs on Akeno's SDL2 port as on a desktop.
# SPDX-License-Identifier: GPL-3.0-or-later
"""What the site.py of Ren'Py 7's own Python does (renpy-build's runtime/site2.py), as there is no site module here:
UTF-8 as the default encoding, the built-in modules with dotted names importable, queue as Queue. Then Ren'Py's
renpy.py with the game folder, its saves in Akeno's profile folder and its output in Akeno's play log."""

import imp
import locale
import os
import runpy
import sys

import Queue

sys.setdefaultencoding("utf-8")  # still there: site.py, which deletes it, did not run
locale.getpreferredencoding = lambda do_setlocale=True: "utf-8"


class BuiltinSubmodules(object):
    """Ren'Py's and pygame_sdl2's compiled modules are built in (inittab.c) under their dotted names, which Python 2
    looks for among the built-in modules only for top-level names."""

    def find_module(self, name, path=None):
        if path is not None and "." in name and name in sys.builtin_module_names:
            return self
        return None

    def load_module(self, name):
        if name in sys.modules:
            return sys.modules[name]
        return imp.load_module(name, *imp.find_module(name, None))


sys.meta_path.append(BuiltinSubmodules())
sys.modules["queue"] = Queue
site = imp.new_module("site")
site.__doc__ = "Akeno's: akeno_boot.py did its work."
sys.modules["site"] = site

try:
    import _akeno
except ImportError:  # not embedded (a check with a plain python2.7)
    _akeno = None

engine, game, saves = sys.argv[1:4]


class Log(object):
    """sys.stdout and sys.stderr: each line to Akeno's play log (no console on the PS5)."""

    encoding = "utf-8"

    def __init__(self, prefix, fallback):
        self.prefix = prefix
        self.fallback = fallback
        self.pending = u""

    def write(self, text):
        if isinstance(text, str):
            text = text.decode("utf-8", "replace")
        self.pending += text
        lines = self.pending.split(u"\n")
        self.pending = lines.pop()
        for line in lines:
            self.emit(line)

    def emit(self, line):
        line = (self.prefix + line).encode("utf-8")
        if _akeno is not None:
            _akeno.log(line)
        else:
            self.fallback.write(line + "\n")

    def flush(self):
        if self.pending:
            self.emit(self.pending)
            self.pending = u""

    def isatty(self):
        return False


sys.stdout = Log("", sys.__stdout__)
sys.stderr = Log("stderr: ", sys.__stderr__)

if not os.path.isdir(saves):
    os.makedirs(saves)
os.environ["RENPY_PATH_TO_SAVES"] = saves
os.environ["HOME"] = saves  # MultiPersistent data (~/.renpy) stays with the saves
# gl2 (Ren'Py 7.4+'s renderer, as Ren'Py 8's only one): never Ren'Py 7's older gl renderer, which saved preferences
# of old 6.99 games may name.
os.environ.setdefault("RENPY_RENDERER", "gl2")
# AKENO_RENPY_COMMAND: a Ren'Py command instead of the game (e.g. "compile" or "test <case>" for the host checks)
sys.argv = [os.path.join(engine, "renpy.py"), game, "--savedir", saves] + \
    os.environ.get("AKENO_RENPY_COMMAND", "").split()
print("Ren'Py 7 starting: engine %s, game %s, saves %s" % (engine, game, saves))
status = 0
try:
    runpy.run_path(sys.argv[0], run_name="__main__")
except SystemExit as e:
    status = e.code if isinstance(e.code, int) else 0
except BaseException:
    import traceback

    sys.stderr.write(traceback.format_exc())
    status = 1
finally:
    sys.stdout.flush()
    sys.stderr.flush()
if status:
    raise SystemExit(status)
