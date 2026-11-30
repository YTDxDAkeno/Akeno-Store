// Akeno Gaming Hub - cooperative one-shot PS5-Lapy-JB-Daemon elevation client.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Adapted from BlackBearReloaded's ps5-native-app-boilerplate elevation client (src/platform/elevation/elevation.cpp,
// GPL-3.0-or-later) in the SwanStationPS5/Dulcamara shape (no resident phase): stream the packaged upstream Lapy
// helper ELF to the local ELF loader on 127.0.0.1:9021 and complete Lapy's request/prepare/prepared/response
// exchange on that connection. Only the running Akeno process is elevated for this one launch (the same scope as
// etaHEN's jailbreak command); nothing on the system is changed. drakmor's boilerplate (pinned at 470695e, the one
// Akeno builds with) ships no elevation helper, so the helper comes from upstream Lapy (MIT) built for PPSA90410 by
// ps5/tools/build-lapy-helper.py and shipped as /app0/assets/payload/lapy.elf.
#pragma once

#include "platform/elevation/protocol.hpp"

namespace akeno::elevation
{

// Ask the loaded helper to let this process use /data. Call once, single-threaded, during start-up, after the
// etaHEN/request-file routes have been tried. Returns Status::ok only once /data both lists and lstat()s (the
// full rights the hub has). The host build returns Status::unavailable.
Status request(Capability capability, const char *helper_path) noexcept;

// The route the last request() took, for the log: "existing", "helper" or "none".
const char *route() noexcept;

// A short English phrase for a Status, used in the "[akeno] /data access:" line.
const char *describe(Status status) noexcept;

} // namespace akeno::elevation
