# Changelog

## 1.0.0 (2026-12-12)

- First release for BioShock: Legacy Edition (`BS1LE_ZoomHold`) and BioShock 2: Legacy Edition (`BS2LE_ZoomHold`),
  making zoom (aiming down sights) a hold instead of a toggle for both keyboard-and-mouse and controller.
- Intercepts `ZoomCycle` by default (`InterceptZoomCycle=1`), so any key or button bound to Zoom works as a hold
  without editing `User.ini`; also provides a `ZoomHold` binding for custom setups.
- Bundles Ultimate ASI Loader v10.1.2 (32-bit, as `dinput8.dll`) for single-step installation; no game files replaced.
