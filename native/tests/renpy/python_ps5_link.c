/* Akeno Gaming Hub - link check for the PS5 CPython (native/tools/renpy.sh ps5-python): embeds the
 * interpreter the way Ren'Py's launcher does (PyConfig, Py_InitializeFromConfig, run a string).
 * Only linked and module-checked on the build host, never run there; at run time the standard
 * library has to come from a ZIP or folder (PYTHONHOME), see docs/runtimes/renpy.md.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define PY_SSIZE_T_CLEAN
#include <Python.h>

int main(int argc, char **argv)
{
    PyConfig config;
    PyConfig_InitIsolatedConfig(&config);
    PyStatus status = PyConfig_SetBytesArgv(&config, argc, argv);
    if (!PyStatus_Exception(status))
        status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status))
        return 1;
    const int rc = PyRun_SimpleString("assert sum(range(11)) == 55");
    return Py_FinalizeEx() < 0 || rc != 0 ? 2 : 0;
}
