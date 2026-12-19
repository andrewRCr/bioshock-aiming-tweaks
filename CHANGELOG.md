# Changelog

## 1.1.3 (2026-12-19)

- **BioShock 2: Legacy Edition:** fixed the Epic Games Store build (`PE timestamp 6b1b2546`) failing the startup
  input-poll signature check. Both Steam and Epic builds are now supported.

## 1.1.2 (2026-12-14)

- **BioShock 2: Legacy Edition:** added per-process named events (`Local\AimingTweaks.ZoomHold.<pid>` and, when
  `ReticleScale` is not `100`, `Local\AimingTweaks.ReticleScale.<pid>`) published once hooks are installed, so other
  mods loaded in the same process can detect which features are active.

## 1.1.1 (2026-12-13)

- **Both games:** fixed reloading while zoomed leaving zoom stuck on (or briefly blending back into ADS when the reload
  finished) after releasing the zoom button. The mod now cancels the queued post-reload `WeaponZoomingIn` transition in
  `Hands` / `RightHand`'s `CurrentTransitionSequence` so the weapon transitions straight into hip-fire `WeaponIdling`
  when the button is up, while preserving smooth native re-zoom (without mid-reload `ZoomCycle` retries) when you keep
  holding zoom through the reload.
- **Both games:** kept hold-to-zoom active across long animations when `InterceptZoomCycle=1`, removed the retry give-up
  cap on unzooming a zoomed weapon, and measured the `InterceptZoomCycle=0` release linger window (`6 s`) from button
  release (yielding immediately if a separate `ZoomCycle` toggle key is pressed).

## 1.1.0 (2026-12-12)

- **Renamed from `ZoomHold` to `AimingTweaks`** (`BS1LE_AimingTweaks.asi` and `BS2LE_AimingTweaks.asi`, config
  section `[AimingTweaks]`) to reflect the expanded scope beyond hold-to-zoom.
- **Upgrading from 1.0.0:** delete `BS1LE_ZoomHold.asi`, `BS1LE_ZoomHold.ini`, and `BS1LE_ZoomHold.log` (or
  `BS2LE_ZoomHold.*` for BioShock 2) from `Build/Final/` before installing `1.1.0` so both versions are not loaded at
  once. Copy any customized `.ini` values into the new `BS1LE_AimingTweaks.ini` / `BS2LE_AimingTweaks.ini` under
  `[AimingTweaks]`. Your existing `dinput8.dll` (ASI loader), `User.ini` (`ZoomHold`) bindings, and Steam Input
  settings do not need to be changed.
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
