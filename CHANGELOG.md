# Changelog

## 1.1.0 (2026-12-12)

- Renamed the project and mods from `ZoomHold` to `AimingTweaks` (`BS1LE_AimingTweaks.asi` and `BS2LE_AimingTweaks.asi`,
  section `[AimingTweaks]`). If upgrading from `1.0.0`, delete the old `BS1LE_ZoomHold.*` / `BS2LE_ZoomHold.*` files
  from `Build/Final/`.
- **BioShock: Legacy Edition:** added `HideZoomedReticle=1` (on by default) to work around a base-game HUD bug where
  interact prompts or other HUD updates can make the hip-fire crosshair reappear over iron sights on the Pistol and
  Machine Gun, while leaving the Crossbow, Research Camera, and cutscene reticle hides untouched.
- **Both games:** added optional `ReticleScale` (default `100`, off; range `25`–`200`) to scale ranged-weapon
  crosshairs at runtime through the Flash HUD with no `.swf` file edits, leaving the Research Camera viewfinder,
  Wrench/Drill, and Plasmids at `100%`.

## 1.0.0 (2026-12-12)

- First release for BioShock: Legacy Edition (`BS1LE_ZoomHold`) and BioShock 2: Legacy Edition (`BS2LE_ZoomHold`),
  making zoom (aiming down sights) a hold instead of a toggle for both keyboard-and-mouse and controller.
- Intercepts `ZoomCycle` by default (`InterceptZoomCycle=1`), so any key or button bound to Zoom works as a hold
  without editing `User.ini`; also provides a `ZoomHold` binding for custom setups.
- Bundles Ultimate ASI Loader v10.1.2 (32-bit, as `dinput8.dll`) for single-step installation; no game files replaced.
