# 3D models

Printable parts for fitting FDD Synth Duo into a computer. Each model is parametric OpenSCAD (`.scad`), with a `.3mf` exported from it for the slicer. Change a parameter in OpenSCAD's customizer, then export the `.3mf` again:

```sh
/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD -o fddsynthduo_drive.3mf fddsynthduo_drive.scad
```

On Windows, the portable zip of 2021.01 (files.openscad.org) needs no install: run its `openscad.com` the same way. OpenSCAD's stable release (2021.01) no longer installs with Homebrew: it fails macOS Gatekeeper. Use the snapshot, `brew install --cask openscad@snapshot`. Both models render with it as one closed (manifold) solid.

| Folder | Model | Status |
|---|---|---|
| [drive-case/](drive-case/) | A body the size of a 3.5-inch floppy drive, with a face panel: the rev C board fits a 3.5-inch bay like the drive it emulates | Second version: a floppy drive's face and side holes. The first, with SFF-8301's holes and a grille, was printed |
| [bay-sled/](bay-sled/) | The first idea: an open sled (rails and a bezel) for the same bay, described in [docs/pcb-revc.md](../docs/pcb-revc.md#in-the-bay) | Not printed |

## The drive body

![The drive body, with the board and speaker shown in place](drive-case/preview.png)

![The face panel, moulded as a Sony MPF920's](drive-case/face.png)

[drive-case/fddsynthduo_drive.scad](drive-case/fddsynthduo_drive.scad), exported as [fddsynthduo_drive.3mf](drive-case/fddsynthduo_drive.3mf).

**Size:** 101.6 × 25.4 × 140 mm (width × height × depth), within SFF-8301's 147 mm maximum depth. The face panel is 6 mm thick, deep enough for its recesses, with chamfered front edges; the top and the rear are open.

**What it has:**
- **The face panel:** moulded as a Sony MPF920's, measured from a photo, with no speaker grille ([face.png](drive-case/face.png)):
  - **The band and the slot:** a recessed band across the face holds the disk slot. The slot is taller in its middle, and its flap fills the slot's lower part, with the dark of the slot above it. The slot doesn't open.
  - **The notch:** below the slot's middle, the recess drops almost to the bottom, between two raised blocks.
  - **The eject button:** in the right block, standing 1.5 mm out of its opening, as on the real drive. It's moulded with the panel, so it doesn't move.
  - **The access LED:** in the left block, where the MPF920's is, inside a shallow window. The hole is 3.84 mm: a push fit for a round LED 3.64 mm wide (`led_d` plus `led_clearance`). Wire it to the board's activity LED.
  - **Printing:** each recess's ceiling slopes back at 45 degrees, so the face prints standing up without supports.
- **The side walls:** full height, as a drive's case, with M3 holes where a real 3.5-inch floppy drive has them. There are three in each side, 4.5 mm up, at 24.3, 83.4 and 112.8 mm from the front. They were measured from a photo of a floppy drive against a rule, to about 1 mm. SFF-8301's hard-drive holes (two each side, 6.35 mm up, at 28.5 and 130.1 mm) don't match a floppy drive's.
- **The bottom holes:** off (`bottom_holes = false`): a floppy drive is held by its side screws. SFF-8301's are two each side, 3.18 mm in from the edges, 41.28 mm from the front and 44.45 mm apart. If you turn them on, the rear pair meets the middle side holes' inserts.
- **Two side openings:** the microSD card goes in through the left wall and USB-C through the right. In a bay they face the case's side walls, so use them with the drive out, or with a right-angle USB-C cable.
- **The board:** it stands on four 3 mm standoffs at its M3 holes, its front edge 28 mm behind the face. The floor is open under the board, so only the standoffs touch it and the through-hole pins stay clear. The speaker sits on the board as on the MK5, its top 24.6 mm up, under the 25.4 mm top.
- **The rear:** open, for the floppy cable (J1) and the power lead (J8).

**Check before printing.** The side holes were measured from a photo. Check them with calipers on the floppy drive, or on the case's bay: each hole's centre from the front of the drive's bezel, and its height above the drive's underside. Change `side_hole_y` and `side_hole_z` to match. To see the board and speaker in place, set `show_board = true`.

## Printing on the Bambu A1

| Setting | Value | Why |
|---|---|---|
| Material | PETG | A PC case runs warm, and PLA can soften and sag over time |
| Orientation | As it loads: the underside on the bed, the face panel standing up | No supports needed: the side holes are 4 mm bores, which bridge |
| Supports | Off | |
| Layer height | 0.2 mm | |
| Walls | 3 | Strength round the screw holes |
| Infill | 15–20% | |
| Plate | Textured PEI | PETG can stick too well to smooth PEI |

The A1's 256 × 256 mm bed takes the 140 × 101.6 mm footprint easily.

**Fixings:**
- **The bay's screws:** M3 heat-set inserts in the side and bottom holes (4 mm holes, 5 mm deep). Push them in with a soldering iron at about 220 °C. For self-tapping M3 screws instead, set `insert_d = 2.6` and export again.
- **The board:** four M3 × 4 mm self-tapping screws, through the board's corner holes into the standoffs (2.6 mm holes). The board and a standoff are only 4.6 mm together, and the holes go right through, so a longer screw comes out of the underside.

## Next

- The OLED: a 0.96-inch module's board (27.3 mm) is too tall for the 25.4 mm panel; a 0.91-inch 128 × 32 one fits ([docs/pcb-revc.md](../docs/pcb-revc.md)).
- The encoder (an EC11's 7 mm bush) and the action button.
- A microSD card slot in the face panel, through a microSD extender.
