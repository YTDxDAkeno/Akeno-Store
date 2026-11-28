// Akeno Gaming Hub - the Java runtime's play side: one JVM inside Akeno's own process.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only with AKENO_WITH_JAVA. The VM comes from
//   - the host:    <java home>/lib/server/libjvm.so, opened with dlopen (a test path: the JDK
//                  of this PC, AKENO_JAVA_HOME or the one the Makefile found);
//   - the console: JNI_CreateJavaVM linked into the eboot (AKENO_JAVA_EMBEDDED), the HotSpot of
//                  ps5-java25-homebrew, with its class library from the component "jvm".
// The game's System.out and System.err (and anything native code writes to fd 1 and 2) go to
// <saves>/java.log and Akeno's log, HotSpot's own messages too (the "vfprintf" hook).
#pragma once

#include "play/library.hpp"
#include "runtime/java.hpp"

#include <string>

namespace akeno::play
{

// Runs `plan` in a new JVM on a thread of its own (8 MiB stack) and destroys the VM once main()
// and every non-daemon thread have ended. Returns 0, 1 when main() threw, or -1 with `error`
// (German) when the VM could not start. `libjvm` "" means the embedded VM.
// System.exit() does not return here: the exit handler runs, then the VM ends the process.
int run_jvm(const java::Launch &plan, const std::string &libjvm, std::string &error);

// Called once with the code when the game calls System.exit(); the game's output is flushed
// before. nullptr (the default): the VM ends the process with that code.
void set_java_exit_handler(void (*handler)(int code));

// Play mode: the profile's game with the JVM of this build.
int run_java(const GameProfile &profile, std::string &error);

} // namespace akeno::play
