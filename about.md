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
    1/2, 1/4, 1/8, pixel) as a little D-Pad, 4 per page, with the other edit buttons underneath.
- **Swap D-Pad and Movement Types**: puts the D-Pad in the middle and the movement type buttons on the left.

## Color Picker
GD's color wheel is replaced by a **saturation/brightness square**, a **hue bar** and **H / S / V** boxes,
in every color popup. The rainbow gear button switches back to GD's wheel (and back again).

You can show the Onion Skin / Flood Fill buttons on PC too in the mod settings.
