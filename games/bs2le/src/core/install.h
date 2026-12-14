// SPDX-License-Identifier: MIT

// install.h: which process is the game, finding the zoom hold's code in its build, and installing its detours

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "features/zoom_hold.h"

/// the executable's file name starts with "Bioshock2HD", in any case: the game and renamed copies. any other program
/// the loader is loaded into is left alone.
bool is_game(const wchar_t *exe_path);

/// the zoom hold's code as find_zoom found it
struct ZoomFound {
    uint8_t *tick;           ///< the per-frame input poll, which the zoom hold detours
    uint8_t *runner;         ///< the command runner, which the zoom hold detours
    uint8_t *flash_display;  ///< gameswf::movie_root::display, detoured only when ReticleScale != 100
    ZoomCode code;           ///< what the zoom hold calls and reads
};

/// find the zoom hold's code in the image at base: each piece by its anchor, the input poll, runner and field opcode
/// checked by their hashes, and every offset read twice where the code holds it twice
/// @param why on failure, what wasn't found or didn't check out, for the log
/// @return false if any piece is missing, found more than once or changed; out is then incomplete
bool find_zoom(const uint8_t *base, ZoomFound *out, char *why, size_t n);

/// what install did
struct Installed {
    uint32_t timestamp;        ///< the image's PE timestamp
    bool found;                ///< find_zoom found and verified every piece
    bool installed;            ///< all needed detours are in place and active
    bool intercept_zoom_cycle; ///< ZoomCycle bindings are intercepted as holds too
    int reticle_scale;         ///< weapon crosshair scale in percent (100 = vanilla, off)
    uint32_t find_ms;          ///< how long finding it took, in milliseconds
    char why[160];             ///< why not, if !installed
};

/// find and verify the game's code in base, then detour the input poll and command runner (and Flash display if scaled)
/// @param intercept_zoom_cycle also treat bindings of ZoomCycle as holds
/// @param reticle_scale weapon crosshair scale in percent (100 leaves reticles untouched)
Installed install(uint8_t *base, bool intercept_zoom_cycle, int reticle_scale = 100);

/// write install's outcome to the log
void log_installed(const Installed &in);

/// per-process named event handles advertising which features are active
struct ActiveEvents {
    void *zoom_hold;     ///< manual-reset event Local\AimingTweaks.ZoomHold.<pid>, or null
    void *reticle_scale; ///< manual-reset event Local\AimingTweaks.ReticleScale.<pid>, or null
};

/// create signaled per-process named events for the features that install activated. returns null handles when
/// !in.installed, and leaves reticle_scale null when reticle scaling is off (100).
ActiveEvents publish_active(const Installed &in);
