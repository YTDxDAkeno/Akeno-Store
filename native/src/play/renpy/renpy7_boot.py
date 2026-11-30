# -*- coding: utf-8 -*-
# Akeno Gaming Hub - starts Ren'Py 7 (Python 2.7) for a Ren'Py 6.99/7.x game. renpy7_main.c runs this file, shipped as
# <engine>/akeno_boot.py, as __main__ with sys.argv = [this file, engine folder, game folder, saves folder].
# Adapted from Dulcamara's src/core/renpy/boot2.py (github.com/Oliv3rmoon/Dulcamara, GPL-3.0-or-later), without its
# libretro clock: Ren'Py runs on Akeno's SDL2 port as on a desktop.
# SPDX-License-Identifier: GPL-3.0-or-later
"""What the site.py of Ren'Py 7's own Python does (renpy-build's runtime/site2.py), as there is no site module here:
UTF-8 as the default encoding, the built-in modules with dotted names importable, queue as Queue. Then Ren'Py's
renpy.py with the game folder, its saves in Akeno's profile folder and its output in Akeno's play log.

Robust in Akeno's restricted play-mode process (console tests 01.006.005): the game folder lives under /data, which a
title started by sceSystemServiceLoadExec may open and write but not always list (chdir, os.listdir, os.access, lstat
and realpath can fail with EPERM until an enabler elevates the process, native/src/platform/ps5_unlock.cpp). So this
boot never depends on the working directory, pins Ren'Py's base and game folders by absolute path, keeps stdout/stderr
and Ren'Py's own log.txt/traceback.txt flowing into akeno.log, and on any error returns to the hub with the message
instead of letting the process die silently. Each step is announced with "[renpy7] stage: ..." so a console log shows
exactly how far the start got."""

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
# Absolute from here on: the process may not be in the game folder (chdir can fail under a restricted /data).
engine = os.path.abspath(engine)
game = os.path.abspath(game)
saves = os.path.abspath(saves)


def emit_line(text):
    """One line into Akeno's play log, whatever Ren'Py has since done to sys.stdout/stderr."""
    if isinstance(text, unicode):  # noqa: F821 (Python 2.7)
        text = text.encode("utf-8")
    if _akeno is not None:
        _akeno.log(text)
    else:
        sys.__stderr__.write("[renpy7] " + text + "\n")
        sys.__stderr__.flush()


def stage(name):
    """One line per boot step, so a console log pinpoints where a start stopped."""
    emit_line(u"stage: " + name)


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


def mirror_renpy_logs():
    """Ren'Py writes its own log.txt (and traceback.txt on an error) into the base or save folder, and may replace
    sys.stdout/stderr with its own log objects so nothing more reaches Akeno's log. Read those files back, line by
    line, into akeno.log, so a console test needs only akeno.log. Opening and reading files under /data works even
    while the folder cannot be listed, so this does not depend on elevation."""
    seen = set()
    for folder in (game, saves, engine):
        for name in ("log.txt", "traceback.txt", "errors.txt"):
            path = os.path.join(folder, name)
            if path in seen:
                continue
            seen.add(path)
            try:
                handle = open(path, "rb")
            except (IOError, OSError):
                continue
            try:
                data = handle.read()
            except (IOError, OSError):
                data = b""
            finally:
                handle.close()
            if not data:
                continue
            stage("ren'py %s:" % name)
            for raw in data.decode("utf-8", "replace").replace(u"\r\n", u"\n").split(u"\n"):
                if raw.strip():
                    emit_line(u"%s| %s" % (name[:-4], raw))


def sanitise_gl_requests():
    """Make Ren'Py ask pygame_sdl2 for exactly the OpenGL context ps5-opengl's SDL driver ("ps5gl", the frozen G19
    EGL contract) accepts: one unshared context, default flags, no debug/robust/no-error, release-on-flush, 3.3-4.6
    Core or Compatibility up to 4.6, double-buffered RGBA8 without MSAA/stereo/accumulation/sRGB
    (integration/SDL2/SDL_ps5g19.c). Ren'Py and its renderers otherwise try debug contexts, GLES or odd versions that
    the driver rejects, which is why a console start got no further than the first SwapWindow. Only on the console
    (where _akeno is present); on the Linux host the GL driver takes any of these, so the game's own choice stands."""
    if _akeno is None:
        return
    try:
        import pygame_sdl2.display as display
    except ImportError:
        stage("pygame_sdl2.display not importable, GL request left as the game asks")
        return
    original = display.gl_set_attribute
    # SDL_GLattr values (SDL_video.h) and the SDL_GLprofile masks (CORE=1, COMPATIBILITY=2, ES=4).
    MULTISAMPLEBUFFERS, MULTISAMPLESAMPLES = 13, 14
    CONTEXT_MAJOR, CONTEXT_MINOR, CONTEXT_FLAGS, CONTEXT_PROFILE = 17, 18, 20, 21
    SHARE_WITH_CURRENT, FRAMEBUFFER_SRGB = 22, 23
    CONTEXT_RELEASE_BEHAVIOR, CONTEXT_RESET_NOTIFICATION, CONTEXT_NO_ERROR = 24, 25, 26
    RELEASE_BEHAVIOR_FLUSH = 1
    state = {"major": 3}

    def clamp(attr, value):
        if attr in (CONTEXT_FLAGS, SHARE_WITH_CURRENT, FRAMEBUFFER_SRGB, CONTEXT_RESET_NOTIFICATION,
                    CONTEXT_NO_ERROR, MULTISAMPLEBUFFERS, MULTISAMPLESAMPLES):
            return 0
        if attr == CONTEXT_RELEASE_BEHAVIOR:
            return RELEASE_BEHAVIOR_FLUSH
        if attr == CONTEXT_PROFILE:
            return 2 if value not in (1, 2) else value  # ES or unset -> Compatibility
        if attr == CONTEXT_MAJOR:
            value = min(max(value, 1), 4)
            state["major"] = value
            return value
        if attr == CONTEXT_MINOR:
            return min(max(value, 0), 6) if state["major"] >= 4 else max(value, 0)
        return value

    def guarded(attr, value):
        fixed = clamp(attr, value)
        if fixed != value:
            stage("GL attr %d: %d -> %d for ps5gl" % (attr, value, fixed))
        return original(attr, fixed)

    display.gl_set_attribute = guarded
    stage("GL requests constrained to the ps5gl (G19) contract")


if not os.path.isdir(saves):
    try:
        os.makedirs(saves)
    except OSError:
        pass
os.environ["RENPY_PATH_TO_SAVES"] = saves
os.environ["HOME"] = saves  # MultiPersistent data (~/.renpy) stays with the saves
# gl2 (Ren'Py 7.4+'s renderer, as Ren'Py 8's only one): never Ren'Py 7's older gl renderer, which saved preferences
# of old 6.99 games may name.
os.environ.setdefault("RENPY_RENDERER", "gl2")
# A fresh process under a restricted /data must not have a GL debug context forced on by a leftover developer flag.
os.environ.pop("RENPY_GL_DEBUG", None)
# AKENO_RENPY_COMMAND: a Ren'Py command instead of the game (e.g. "compile" or "test <case>" for the host checks)
sys.argv = [os.path.join(engine, "renpy.py"), "--savedir", saves, game] + \
    os.environ.get("AKENO_RENPY_COMMAND", "").split()

stage("boot script in, engine=%s" % engine)
sanitise_gl_requests()
print("Ren'Py 7 starting: engine %s, game %s, saves %s" % (engine, game, saves))
stage("handing control to renpy.py")
status = 0
try:
    runpy.run_path(sys.argv[0], run_name="__main__")
    stage("renpy.py returned")
except SystemExit as e:
    status = e.code if isinstance(e.code, int) else 0
    stage("renpy.py exited with %r" % (e.code,))
except BaseException:
    import traceback

    status = 1
    text = traceback.format_exc()
    stage("renpy.py raised; returning to the hub")
    sys.stderr.write(text)
finally:
    sys.stdout.flush()
    sys.stderr.flush()
    try:
        mirror_renpy_logs()
    except BaseException:
        pass
# A non-zero status returns to the hub (renpy7_main.c -> run_renpy): the hub shows the message, it does not crash.
if status:
    raise SystemExit(status)
