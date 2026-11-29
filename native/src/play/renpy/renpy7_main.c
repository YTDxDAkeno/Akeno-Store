/*
 * Akeno Gaming Hub - Ren'Py 7 (Python 2.7) embedded: the interpreter Ren'Py 6.99/7.x games run on.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Adapted from Dulcamara's src/core/renpy/python2.c (github.com/Oliv3rmoon/Dulcamara, GPL-3.0-or-later): CPython 2.7
 * linked in, its standard library <engine>/lib/python27.zip, Ren'Py's and pygame_sdl2's compiled modules built in
 * (inittab.c, written by native/tools/renpy7.sh), a small _akeno module for the boot script (renpy7_boot.py, shipped
 * as <engine>/akeno_boot.py). Unlike Dulcamara (a libretro core with its own clock, frames and SDL renames), Akeno
 * runs Ren'Py as a normal SDL program on Akeno's SDL2 port: pygame_sdl2 opens the window (GL through "ps5gl"),
 * reads the DualSense as an SDL game controller and plays sound through SDL audio.
 *
 * Ren'Py runs on a thread of its own with a 16 MiB stack (Python and Ren'Py recurse deeply); the calling thread
 * waits for it. A watcher thread turns Akeno's return-to-hub combination into an SDL_QUIT event.
 */
#include <Python.h>

#include <SDL.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

void akeno_renpy7_extend_inittab(void); /* inittab.c */

typedef int (*AkenoRenpy7Return)(void);
typedef void (*AkenoRenpy7Log)(const char *line);

static char engine_dir[1024], game_dir[1024], saves_dir[1024];
static AkenoRenpy7Return want_return;
static AkenoRenpy7Log log_line;
static int exit_status;
static volatile int renpy_running;

static void say(const char *format, ...)
{
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (log_line)
        log_line(text);
    else
        fprintf(stderr, "%s\n", text);
}

/* ---------------------------------------------------------------- _akeno */
static PyObject *py_log(PyObject *self, PyObject *args)
{
    (void)self;
    const char *text;
    if (!PyArg_ParseTuple(args, "s", &text))
        return NULL;
    say("[renpy7] %s", text);
    Py_RETURN_NONE;
}

static PyObject *py_should_return(PyObject *self, PyObject *unused)
{
    (void)self, (void)unused;
    return PyBool_FromLong(want_return ? want_return() : 0);
}

static PyMethodDef methods[] = {
    {"log", py_log, METH_VARARGS, "log(text): one line of Akeno's play log (UTF-8)."},
    {"should_return", py_should_return, METH_NOARGS, "Whether the player asked to return to the hub."},
    {NULL, NULL, 0, NULL},
};

static void init_akeno(void) { Py_InitModule("_akeno", methods); }

/* ---------------------------------------------------------------- Ren'Py's thread */
static void *renpy_thread(void *unused)
{
    (void)unused;
    static char boot[1100], home[1024], path[4200], name[] = "renpy", encoding[] = "utf-8";
    snprintf(boot, sizeof(boot), "%s/akeno_boot.py", engine_dir);
    snprintf(home, sizeof(home), "%s", engine_dir);
    snprintf(path, sizeof(path), "%s/lib/python27.zip:%s/lib/site-packages:%s", engine_dir, engine_dir, engine_dir);
    /* the game's folder as the working one: Ren'Py and games open relative paths */
    if (chdir(game_dir) != 0)
        say("[renpy7] chdir %s failed", game_dir);
#if defined(__PROSPERO__)
    /* Python copies every entry of environ into os.environ as it starts. On the console that is the system's
     * environment, which crashed Dulcamara 0.2.0's Ren'Py in a system library (src/core/renpy/ps5_libc.c): Python
     * reads a few own entries instead. Akeno's play mode needs none of the system's. */
    {
        extern char **environ;
        static char home_entry[1100], *own_environment[] = {home_entry, "LANG=C.UTF-8", NULL};
        snprintf(home_entry, sizeof(home_entry), "HOME=%s", saves_dir);
        environ = own_environment;
    }
#endif
    Py_NoSiteFlag = 1;
    Py_IgnoreEnvironmentFlag = 1;
    Py_DontWriteBytecodeFlag = 1;
    Py_NoUserSiteDirectory = 1;
    Py_FrozenFlag = 1;
    Py_FileSystemDefaultEncoding = encoding;
    Py_SetProgramName(name);
    Py_SetPythonHome(home);
    PyImport_AppendInittab("_akeno", init_akeno);
    akeno_renpy7_extend_inittab();
    Py_InitializeEx(0);
    PyEval_InitThreads();
    char *argv[] = {boot, engine_dir, game_dir, saves_dir};
    PySys_SetArgvEx(4, argv, 0);
    PySys_SetPath(path);
    say("[renpy7] Python %s started, boot %s", Py_GetVersion(), boot);

    PyObject *runpy = PyImport_ImportModule("runpy");
    PyObject *run_path = runpy ? PyObject_GetAttrString(runpy, "run_path") : NULL;
    PyObject *args = run_path ? Py_BuildValue("(s)", boot) : NULL;
    PyObject *kwargs = args ? Py_BuildValue("{s:s}", "run_name", "__main__") : NULL;
    PyObject *result = kwargs ? PyObject_Call(run_path, args, kwargs) : NULL;
    exit_status = result ? 0 : 1;
    if (!result && PyErr_Occurred())
    {
        if (PyErr_ExceptionMatches(PyExc_SystemExit))
        {
            PyObject *type, *value, *trace;
            PyErr_Fetch(&type, &value, &trace);
            PyObject *code = value && PyObject_HasAttrString(value, "code") ? PyObject_GetAttrString(value, "code") : NULL;
            exit_status = code && PyInt_Check(code) ? (int)PyInt_AsLong(code) : 0;
            Py_XDECREF(code);
            Py_XDECREF(type);
            Py_XDECREF(value);
            Py_XDECREF(trace);
        }
        else
            PyErr_Print(); /* to sys.stderr: the boot script sends it to Akeno's log */
    }
    Py_XDECREF(result);
    Py_XDECREF(kwargs);
    Py_XDECREF(args);
    Py_XDECREF(run_path);
    Py_XDECREF(runpy);
    /* A game thread still running (renpy.invoke_in_thread) can crash Python 2.7's finalisation: the process runs one
     * game and ends after it, so Python is only finalised when no other thread is left. */
    PyObject *threading = PyDict_GetItemString(PyImport_GetModuleDict(), "threading");
    PyObject *count = threading ? PyObject_CallMethod(threading, "active_count", NULL) : NULL;
    const long threads = count ? PyInt_AsLong(count) : 1;
    Py_XDECREF(count);
    PyErr_Clear();
    if (threads <= 1)
        Py_Finalize();
    renpy_running = 0;
    return NULL;
}

/* Akeno's return-to-hub combination becomes SDL_QUIT, which Ren'Py handles as the window's close button. */
static void *watch_return(void *unused)
{
    (void)unused;
    int sent = 0;
    while (renpy_running)
    {
        usleep(200 * 1000);
        if (want_return && want_return() && sent < 3)
        {
            SDL_Event quit;
            memset(&quit, 0, sizeof(quit));
            quit.type = SDL_QUIT;
            if (SDL_WasInit(SDL_INIT_EVENTS))
                SDL_PushEvent(&quit);
            ++sent;
            say("[renpy7] return to the hub requested: SDL_QUIT sent");
            sleep(2);
        }
    }
    return NULL;
}

static void absolute(const char *path, char *out, size_t size)
{
    char here[1024];
    if (path[0] == '/' || !getcwd(here, sizeof(here)))
        snprintf(out, size, "%s", path);
    else
        snprintf(out, size, "%s/%s", here, path);
}

int akeno_renpy7_main(const char *engine, const char *game, const char *saves, AkenoRenpy7Return should_return,
                      AkenoRenpy7Log log_fn)
{
    absolute(engine, engine_dir, sizeof(engine_dir)); /* Ren'Py's thread changes into the game's folder */
    absolute(game, game_dir, sizeof(game_dir));
    absolute(saves, saves_dir, sizeof(saves_dir));
    want_return = should_return;
    log_line = log_fn;
    exit_status = 1;
    renpy_running = 1;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 16u << 20);
    pthread_t thread, watcher;
    const int failed = pthread_create(&thread, &attributes, renpy_thread, NULL);
    pthread_attr_destroy(&attributes);
    if (failed)
    {
        say("[renpy7] Ren'Py's thread could not start (%d)", failed);
        return -1;
    }
    const int watching = pthread_create(&watcher, NULL, watch_return, NULL) == 0;
    pthread_join(thread, NULL);
    renpy_running = 0;
    if (watching)
        pthread_join(watcher, NULL);
    say("[renpy7] Ren'Py ended (%d)", exit_status);
    return exit_status;
}

#ifdef AKENO_RENPY7_TEST_MAIN
/* Host test: akeno-renpy7 <engine> <game folder> <saves> [Ren'Py command words via AKENO_RENPY_COMMAND] */
int main(int argc, char **argv)
{
    if (argc < 4)
    {
        fprintf(stderr, "usage: %s <engine folder> <game folder> <saves folder>\n", argv[0]);
        return 2;
    }
    return akeno_renpy7_main(argv[1], argv[2], argv[3], NULL, NULL);
}
#endif
