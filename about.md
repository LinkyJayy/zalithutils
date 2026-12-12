# ZalithUtils

Handy tools for the **level editor**.

## Onion Skin
Toggle with **O** (PC) or the onion skin button (mobile).

Select one or more objects and see translucent ghosts of where they end up after every
**Move**, **Rotate** and **Scale** trigger that targets their groups, in trigger order,
plus the path they travel.

An **animated copy** also plays the triggers on the selected objects: each trigger starts when it would
fire (from its X position, or right after the previous one if it's spawn/touch triggered), runs for its
**duration** with its **easing**, and the preview loops. The *Onion Skin Mode* setting picks ghosts,
animation, or both.

## Flood Fill
Use **K** (PC) or the flood fill button (mobile).

Select **2 of the same object** and Flood Fill fills the rectangle between them with copies
of that object (colors, groups, rotation and scale are kept). One undo removes the whole fill.

## D-Pad
Changes GD's own edit tab **D-Pad** (from the mod settings, applied straight away):
- **Edit Tab Style**:
  - **Default**: GD's D-Pad.
  - **BetterEdit D-Pad**: GD's D-Pad with BetterEdit-style blue move buttons as arrows.
  - **BetterEdit Move Menu**: BetterEdit's whole move menu: every move size (small, normal, big, tiny,
    1/2, 1/4, 1/8, custom) as a little D-Pad, 4 per page, with the other edit buttons underneath.
- **Swap D-Pad and Movement Types**: puts the D-Pad in the middle and the movement type buttons on the left.

## Rotate Action preview
**Edit Special** on a sawblade (or other rotating object) shows the object spinning at the speed you set.

## Focus & Select Filter
- **Focus** moves the camera to the selected objects.
- **Select Filter** selects objects by **scale**, **HSV**, **group ID**, **Z order** and **Z layer**
  (in the whole level or only in the current selection).

## Object Groups
In the **build tab**, picking an object shows a panel with every object in its group (for example all
sizes of a sawblade, or your own *Cross Blocks* group), so you can pick a variant. Tap the same build
button again to close it.

The **Obj Groups** button opens a list of object groups: sets of object types like *Spikes* or *Orbs*.
**Select** selects every object of those types in the level (or in the current selection). Built-in
presets: Spikes, Sawblades, Orbs, Pads, Portals, Coins, Start Positions and Triggers. Make your own
with **New Group** (from the selected objects, plus all similar objects), then **Edit** or delete it.
Presets can be **copied** into your own group.

## Edit mixed values
With several objects selected, a value box that shows **Num** or **Mixed** (because the objects have
different values) can be tapped to edit them all at once: **= + − × ÷** with a modifier, an optional
per-object increment and rounding. Works in trigger popups and Edit Group (Z order, editor layers).

## Level Trash
Deleting one of your levels moves it to the **Trash** instead of deleting it right away, like the Recycle Bin
on Windows. Open it with the trash button in **My Levels** to **restore** a level or **delete it for good**.
Levels are emptied automatically after 30 days (change it, or turn the Trash off, in the settings).

## Color Picker
GD's color wheel is replaced by a **saturation/brightness square**, a **hue bar** and **H / S / V** boxes,
in every color popup. The rainbow gear button switches back to GD's wheel (and back again).

You can show the Onion Skin / Flood Fill buttons on PC too in the mod settings.
