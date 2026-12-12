# ZoomHold: BioShock (Legacy Edition)

ZoomHold for BioShock: Legacy Edition turns zoom into a hold rather than a toggle, for both mouse and controller.
Version 0.1.0.

- **Hold to zoom.** Watches the game's live zoom state each frame and sends `ZoomCycle` only when it disagrees with the
  button.
- **Works with the in-game Zoom binding or `ZoomHold`.** By default, `InterceptZoomCycle=1` turns any key or button
  bound to `ZoomCycle` in the in-game Controls menu into a hold, with no `User.ini` edits needed. You can also bind any
  key or button to `ZoomHold` in `User.ini`.
- **Standalone ASI mod.** Runs directly through Ultimate ASI Loader.
- **Safe across game updates.** Verifies the target code by byte anchor and hash before patching; if an update changes
  it, the mod logs one line and leaves the game untouched.

## How this differs from a `User.ini` alias or macro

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
- An ASI loader in `Build/Final/`, beside `BioshockHD.exe`, such as Ultimate ASI Loader as `dinput8.dll`.

## Install and remove

With the game closed, copy `BS1LE_ZoomHold.asi` and `BS1LE_ZoomHold.ini` into `Build/Final/`, beside `BioshockHD.exe`.
To remove it, delete `BS1LE_ZoomHold.asi`, `BS1LE_ZoomHold.ini` and `BS1LE_ZoomHold.log`.

## Settings

`BS1LE_ZoomHold.ini`, section `[ZoomHold]`. A missing line or file uses the default.

| Setting | Default | Values | What it does |
| --- | --- | --- | --- |
| `Enabled` | 1 | 0 or 1 | 0 leaves the game untouched. |
| `InterceptZoomCycle` | 1 | 0 or 1 | 1 also treats bindings of `ZoomCycle` as a hold; 0 acts only on `ZoomHold` bindings so `ZoomCycle` stays a toggle. |

## Tested with

Version 0.1.0, on Steam build 27327739 on Windows 11, loaded by Ultimate ASI Loader 10.1.2, with Zoom bound to
Right Mouse in the in-game Controls menu (`InterceptZoomCycle=1`, no `User.ini` edits). Not yet tested: SteamOS
(Proton).

## Build

C++20 with llvm-mingw 20261117 (UCRT), 32-bit:

    WINEPREFIX=<throwaway prefix> python3 tests/run.py i686-w64-mingw32-clang++ --exe <BioshockHD.exe> ...
