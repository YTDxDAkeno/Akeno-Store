# Akeno Gaming Hub - Ren'Py 7 test case for "The Question" (native/tests/renpy7/run.sh copies it into game/).
# Start, advance to the choice, pick "To ask her later.", advance through the ending back to the main menu, write a
# marker into the saves folder, quit. Simulated clicks (Ren'Py's own test runner), not a person.
# SPDX-License-Identifier: GPL-3.0-or-later

testcase default:
    "Start"
    click until "To ask her later."
    "To ask her later."
    click until "Start"
    python:
        import os
        with open(os.path.join(renpy.config.savedir, "akeno-test-passed.txt"), "w") as f:
            f.write("ending reached, back in the main menu\n")
    run Quit(confirm=False)
