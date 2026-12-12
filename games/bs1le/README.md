# ZoomHold: BioShock (Legacy Edition)

ZoomHold for BioShock: Legacy Edition turns zoom into a hold rather than a toggle, for both mouse and controller.
Version 0.1.0.

- **Hold to zoom.** The game only toggles its zoom, so a binding that zooms on press and again on release falls out of
  step whenever a press is dropped or a weapon switch/reload drops the zoom. The mod watches `Hands`'s zoom state each
  frame and presses the game's own `ZoomCycle` until it matches the button.
- **Works with the game's own zoom binding or `ZoomHold`.** By default, `InterceptZoomCycle=1` turns any button bound
  to `ZoomCycle` (such as a key bound to Zoom in the in-game Controls menu) into a hold, with no `User.ini` edits
  needed. You can also bind any key or button to `ZoomHold` in `User.ini`.
- **Lightweight hooks.** Detours only the input command runner and the start of the window driver's per-frame input poll.
- **Made to outlast game updates.** Finds each piece by a short byte anchor and checks it by hash; if the game's code
  changes, the mod logs one line and leaves the game untouched.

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
