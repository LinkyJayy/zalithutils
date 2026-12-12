# ZalithUtils

A [Geode](https://geode-sdk.org) mod for Geometry Dash 2.2091 (Windows and Android64) that adds two editor tools:

| Feature | PC | Mobile |
| --- | --- | --- |
| **Onion Skin**: ghosts showing where selected objects end up after the Move, Rotate and Scale triggers that target their groups | `O` | Onion skin button |
| **Flood Fill**: select 2 of the same object and fill the rectangle between them | `K` | Flood fill button |

**D-Pad**: options for GD's built-in edit tab D-Pad: *Edit Tab Style* (Default / BetterEdit D-Pad / BetterEdit Move Menu) and
*Swap D-Pad and Movement Types*.

**Color Picker**: GD's color wheel is replaced by a saturation/brightness square, a hue bar and H/S/V boxes.
The rainbow gear button (or the *New Color Picker* setting) switches back to GD's wheel.

## Building
Every push builds the mod for Windows and Android64 with GitHub Actions. The `.geode` file is in
the run's **Build Output** artifact, and builds from the default branch are published to the `latest` release.

Locally: `geode build` (needs the Geode SDK and CLI).

## Notes
- Onion Skin previews the selected objects. Move triggers in "Move to target" mode are supported;
  rotate triggers in aim/follow mode, and triggers that follow the player or camera, depend on the game state and are skipped or approximated.
- Flood Fill spaces copies by the object's size (rounded to the editor grid) and skips spots that already hold the same object.
