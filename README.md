# BioShock Aiming Tweaks

Standalone ASI mods for BioShock: Legacy Edition (`BS1LE_AimingTweaks`) and BioShock 2: Legacy Edition
(`BS2LE_AimingTweaks`):

- **Hold to zoom (ADS):** turns toggle zoom into a hold for both keyboard-and-mouse and controller, tracking the
  weapon's live zoom state each frame and working with the normal in-game Controls menu (`InterceptZoomCycle=1`) with
  no `User.ini` edits required on keyboard and mouse.
- **Zoomed-reticle bug fix (BioShock 1):** keeps the hip-fire crosshair from reappearing over iron sights on the Pistol
  and Machine Gun when interact prompts or other HUD updates fire (`HideZoomedReticle=1`).
- **Optional crosshair scaling:** scales ranged-weapon crosshairs in percent (`ReticleScale`, off at `100` by default)
  at runtime with no `.swf` file edits, leaving the Research Camera viewfinder, Wrench/Drill, and Plasmids at `100%`.

See each game's README for installation, settings, and how hold-to-zoom differs from `User.ini` `onRelease` aliases or
macros:

- **BioShock: Legacy Edition:** [games/bs1le/README.md](games/bs1le/README.md) (`BS1LE_AimingTweaks.asi`)
- **BioShock 2: Legacy Edition:** [games/bs2le/README.md](games/bs2le/README.md) (`BS2LE_AimingTweaks.asi`)

## Build and test

Requires C++20 with llvm-mingw 20261117 (UCRT, 32-bit):

    python3 build.py <i686-w64-mingw32-clang++>
    python3 tests/run.py <i686-w64-mingw32-clang++> [--wine <wine>] [--bs1le-exe <BioshockHD.exe>] [--bs2le-exe <Bioshock2HD.exe> ...]
