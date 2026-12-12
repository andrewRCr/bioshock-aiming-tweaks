# BioShock Zoom Hold

Standalone ASI mods for BioShock: Legacy Edition (`BS1LE_ZoomHold`) and BioShock 2: Legacy Edition (`BS2LE_ZoomHold`)
that turn toggle/stepped zoom into hold-to-zoom for both mouse and controller.

- **BioShock: Legacy Edition:** [games/bs1le/README.md](games/bs1le/README.md) (`BS1LE_ZoomHold.asi`)
- **BioShock 2: Legacy Edition:** [games/bs2le/README.md](games/bs2le/README.md) (`BS2LE_ZoomHold.asi`)

Both mods run standalone.

## How this differs from a `User.ini` alias or macro

An `onRelease` alias in `User.ini` (such as `ZoomCycle | onRelease ZoomCycle`) or an external macro (such as
AutoHotkey) works in simple cases without an ASI loader, so it can be a reasonable quick option if you prefer not to
install a DLL. The trade-offs are why these mods exist:

- **Tracks live zoom state instead of toggling blind.** An alias or macro sends `ZoomCycle` on press and again on
  release without knowing whether the weapon actually zoomed. These mods check the weapon's current zoom state and
  transition each frame, and only send `ZoomCycle` when the weapon disagrees with the button.
- **Avoids desync and inversion.** Blind press/release toggles can get stuck or inverted when a press is ignored
  mid-fade or during a reload, when a weapon switch or menu drops zoom on its own (causing release to zoom back in), or
  on weapons with multiple zoom levels (where a single release steps deeper instead of zooming out). Tracking live state
  keeps zoom aligned with the button without needing to save and reload from the main menu.
- **No `User.ini` edits or broken in-game rebinding.** The alias workaround requires adding an alias and editing
  multiple input sections in `User.ini`, and the in-game Controls menu stops rebinding that key unless matching
  `ReplaceableAction` lines are maintained. With `InterceptZoomCycle=1` (the default), you bind Zoom in the normal
  in-game Controls menu and leave `User.ini` untouched.
