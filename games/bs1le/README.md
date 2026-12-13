# Aiming Tweaks: BioShock (Legacy Edition)

Aiming Tweaks for BioShock: Legacy Edition makes zoom (aiming down sights) a hold instead of a toggle for both mouse
and controller, fixes a base-game HUD bug that makes the hip-fire crosshair reappear over iron sights, and adds
optional runtime crosshair scaling. Version 1.1.1.

- **Hold to zoom.** Watches the game's live zoom state each frame and sends `ZoomCycle` only when it disagrees with the
  button.
- **Works with the in-game Zoom binding or `ZoomHold`.** By default, `InterceptZoomCycle=1` turns any key or button
  bound to `ZoomCycle` in the in-game Controls menu into a hold, with no `User.ini` edits needed. You can also bind any
  key or button to `ZoomHold` in `User.ini`.
- **Keeps the hip-fire reticle hidden while zoomed.** By default, `HideZoomedReticle=1` works around a base-game HUD
  bug where interact prompts or other HUD updates can make the hip-fire crosshair reappear over iron sights on the
  Pistol and Machine Gun. Weapons that keep their reticle while zoomed (such as the Crossbow) are unaffected.
- **Optional reticle scaling.** `ReticleScale` (off at `100` by default; e.g. `60`–`75` for smaller crosshairs) scales
  ranged-weapon reticles at runtime through the Flash HUD with no `.swf` file replacements, staying compatible with HUD
  mods and leaving the Research Camera viewfinder, Wrench, and Plasmids at `100%`.
- **Safe across game updates.** Verifies the target code by byte anchor and hash before patching; if an update changes
  it, the mod logs one line and leaves the game untouched.

## How hold-to-zoom differs from a `User.ini` alias or macro

An `onRelease` alias in `User.ini` (such as `ZoomCycle | onRelease ZoomCycle`) or an external macro (such as
AutoHotkey) works in simple cases without an ASI loader, so it can be a reasonable quick option if you prefer not to
install a DLL. The differences are:

- **Tracks live zoom state instead of toggling blind.** An alias or macro fires `ZoomCycle` on press and release without
  knowing whether the weapon actually zoomed. This mod checks the live zoom state and transition each frame and only
  toggles when the weapon disagrees with the button.
- **Avoids desync and inversion.** Blind press/release toggles can get stuck or inverted when a press is ignored
  mid-fade or during a reload, or when a weapon switch or menu drops zoom on its own (causing release to zoom back in).
  Tracking live state keeps zoom aligned with the button without needing to save and reload from the main menu.
- **No `User.ini` edits or broken in-game rebinding.** The alias workaround requires adding an alias and editing
  multiple input sections in `User.ini`, and the in-game Controls menu stops rebinding that key unless matching
  `ReplaceableAction` lines are maintained. With `InterceptZoomCycle=1` (the default), you keep using the normal in-game
  Controls menu and leave `User.ini` untouched.

## Requirements

- BioShock: Legacy Edition (`Build/Final/BioshockHD.exe`), on Windows or Linux through Proton. Tests check Steam build
  27327739.
- Ultimate ASI Loader (32-bit), bundled as `dinput8.dll` in the release zip.

## Install and remove

With the game closed, extract the zip into the game's folder (the folder containing `Build/Final/BioshockHD.exe`). It
places `BS1LE_AimingTweaks.asi`, `BS1LE_AimingTweaks.ini`, and Ultimate ASI Loader (`dinput8.dll`) into `Build/Final/`.

- **Already have an ASI loader?** If `Build/Final/` already has Ultimate ASI Loader (as `dinput8.dll` or another DLL
  name), skip `dinput8.dll` and extract only `BS1LE_AimingTweaks.asi` and `BS1LE_AimingTweaks.ini` — one ASI loader
  loads all `.asi` mods together.
- **Already have a different `dinput8.dll`?** Only one file can use that name. If another mod already uses
  `dinput8.dll`, rename the bundled `dinput8.dll` to another name Ultimate ASI Loader supports (such as `version.dll`
  or `winmm.dll`) that isn't already in `Build/Final/`.
- **Upgrading from 1.0.0 (`BS1LE_ZoomHold`)?** Delete `BS1LE_ZoomHold.asi`, `BS1LE_ZoomHold.ini`, and
  `BS1LE_ZoomHold.log` from `Build/Final/` before installing `BS1LE_AimingTweaks` so both versions are not loaded at
  once, and copy any custom settings into `BS1LE_AimingTweaks.ini`. Your existing `dinput8.dll`, `User.ini`
  (`ZoomHold`) bindings, and Steam Input settings stay as they are.
- **SteamOS / Linux (Proton):** Add `WINEDLLOVERRIDES="dinput8=n,b" %command%` to the game's Steam Launch Options so
  Proton loads the bundled `dinput8.dll` (replace `dinput8` if you renamed it).

To remove it, delete `BS1LE_AimingTweaks.asi`, `BS1LE_AimingTweaks.ini`, and `BS1LE_AimingTweaks.log` from
`Build/Final/` (and `dinput8.dll` if no other `.asi` mod uses it).

## Settings

`BS1LE_AimingTweaks.ini`, section `[AimingTweaks]`. A missing line or file uses the default.

| Setting | Default | Values | What it does |
| --- | --- | --- | --- |
| `Enabled` | 1 | 0 or 1 | 0 leaves the game untouched. |
| `InterceptZoomCycle` | 1 | 0 or 1 | 1 also treats bindings of `ZoomCycle` as a hold; 0 acts only on `ZoomHold` bindings so `ZoomCycle` stays a toggle. |
| `HideZoomedReticle` | 1 | 0 or 1 | 1 keeps the hip-fire reticle hidden while zoomed on the Pistol and Machine Gun (leaves Crossbow and other weapons untouched); 0 leaves reticle visibility to the base game. |
| `ReticleScale` | 100 | 25 to 200 | Scales ranged-weapon crosshairs in percent (`100` = vanilla size, off; e.g. `60`–`75` for smaller crosshairs). Leaves the Research Camera viewfinder, Wrench, and Plasmids at `100%`. |

## Tested with

Version 1.1.1, on Steam build 27327739, loaded by Ultimate ASI Loader 10.1.2:

- Windows 11, with Zoom bound to Right Mouse in the in-game Controls menu (`InterceptZoomCycle=1`, no `User.ini` edits),
  `HideZoomedReticle=1`, and `ReticleScale=60`.
- SteamOS (Proton), with Left Trigger bound to `ZoomHold` in `User.ini`, `HideZoomedReticle=1`, and `ReticleScale=60`.

## Build

C++20 with llvm-mingw 20261117 (UCRT), 32-bit:

    WINEPREFIX=<throwaway prefix> python3 tests/run.py i686-w64-mingw32-clang++ --exe <BioshockHD.exe> ...
