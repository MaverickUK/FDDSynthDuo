# 3D models

Printable parts for fitting FDD Synth Duo into a computer. Each model is parametric OpenSCAD (`.scad`), with a `.3mf` exported from it for the slicer. Change a parameter in OpenSCAD's customizer, then export the `.3mf` again:

```sh
/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD -o fddsynthduo_drive.3mf fddsynthduo_drive.scad
```

OpenSCAD's stable release (2021.01) no longer installs with Homebrew: it fails macOS Gatekeeper. Use the snapshot, `brew install --cask openscad@snapshot`. Both models render with it as one closed (manifold) solid.

| Folder | Model | Status |
|---|---|---|
| [drive-case/](drive-case/) | A body the size of a 3.5-inch floppy drive, with a face panel: the rev C board fits a 3.5-inch bay like the drive it emulates | First version, not printed yet |
| [bay-sled/](bay-sled/) | The first idea: an open sled (rails and a bezel) for the same bay, described in [docs/pcb-revc.md](../docs/pcb-revc.md#in-the-bay) | Not printed |

## The drive body

![The drive body, with the board and speaker shown in place](drive-case/preview.png)

[drive-case/fddsynthduo_drive.scad](drive-case/fddsynthduo_drive.scad), exported as [fddsynthduo_drive.3mf](drive-case/fddsynthduo_drive.3mf).

**Size:** 101.6 × 25.4 × 140 mm (width × height × depth), within SFF-8301's 147 mm maximum depth. The face panel is 3 mm thick with chamfered front edges; the top and the rear are open.

**What it has:**
- **The face panel:** a speaker grille. This version has no LED, display, controls or card slot: those come next.
- **The side walls:** full height, as a drive's case, with M3 holes where SFF-8301 puts a 3.5-inch drive's: two in each side, 6.35 mm up, the first 28.5 mm from the front and the second 101.6 mm behind it.
- **The bottom holes:** two each side, 3.18 mm in from the edges, 41.28 mm from the front and 44.45 mm apart.
- **Two side openings:** the microSD card goes in through the left wall and USB-C through the right. In a bay they face the case's side walls, so use them with the drive out, or with a right-angle USB-C cable.
- **The board:** it stands on four 3 mm standoffs at its M3 holes, 25 mm behind the face panel. The floor is open under the board, so only the standoffs touch it and the through-hole pins stay clear. The speaker sits on the board as on the MK5, its top 24.6 mm up, under the 25.4 mm top.
- **The rear:** open, for the floppy cable (J1) and the power lead (J8).

**Check before printing.** Floppy drives and cases don't always follow SFF-8301. Measure the hole positions on an old floppy drive or the case's bay, and change `side_hole_y`, `side_hole_z` and `bottom_hole_y` to match. To see the board and speaker in place, set `show_board = true`.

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

- An opening for the activity LED, or a light pipe to it.
- The OLED: a 0.96-inch module's board (27.3 mm) is too tall for the 25.4 mm panel; a 0.91-inch 128 × 32 one fits ([docs/pcb-revc.md](../docs/pcb-revc.md)).
- The encoder (an EC11's 7 mm bush) and the action button.
- A microSD card slot in the face panel, through a microSD extender.
