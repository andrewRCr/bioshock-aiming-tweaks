# Zoom Hold

Standalone ASI mods for BioShock: Legacy Edition (`BS1LE_ZoomHold`) and BioShock 2: Legacy Edition (`BS2LE_ZoomHold`)
that make zoom (aiming down sights) a hold instead of a toggle, for both mouse and controller.

- **BioShock: Legacy Edition:** [games/bs1le/README.md](games/bs1le/README.md) (`BS1LE_ZoomHold.asi`)
- **BioShock 2: Legacy Edition:** [games/bs2le/README.md](games/bs2le/README.md) (`BS2LE_ZoomHold.asi`)

Both mods track the weapon's live zoom state each frame rather than blindly toggling on press and release, and work
with the game's normal Controls menu (`InterceptZoomCycle=1`) with no `User.ini` edits required on keyboard and mouse.
See each game's README for installation, settings, and how this differs from `User.ini` `onRelease` aliases or macros.

## Build and test

Requires C++20 with llvm-mingw 20261117 (UCRT, 32-bit):

    python3 build.py <i686-w64-mingw32-clang++>
    python3 tests/run.py <i686-w64-mingw32-clang++> [--wine <wine>] [--bs1le-exe <BioshockHD.exe>] [--bs2le-exe <Bioshock2HD.exe> ...]
