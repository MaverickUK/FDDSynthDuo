// FDD Synth Duo rev C: a 3D-printable body the size of a 3.5-inch floppy drive, with a face panel,
// so the board fits a PC's 3.5-inch bay like the drive it emulates. 3d/README.md says how to print it.
//
// This is the first, simple version: a face panel with a speaker grille, full-height side walls, the
// board on four standoffs, and the bay's screw holes. The LED, OLED, controls and an SD card slot in
// the face panel come later.
//
// Axes, as the bay sled (3d/bay-sled): X across the drive (0 at the left, seen from the front),
// Y front to back (0 at the face panel's front), Z up (0 at the drive's underside). The board runs
// front to back: its speaker end faces the panel; J1 and the power header face the open rear.
//
// Print as modelled: underside on the bed, the face panel standing up. No supports: the side holes
// are 4 mm bores, which bridge. fddsynthduo_drive.3mf is this file exported by OpenSCAD:
//   openscad -o fddsynthduo_drive.3mf fddsynthduo_drive.scad
// Export it again after changing a parameter. Check the screw holes against your case (or an old
// floppy drive) before printing: floppy drives don't always follow SFF-8301.

/* [Drive (SFF-8301)] */
drive_w = 101.6;        // A3: width
drive_h = 25.4;         // height (26.1 is SFF-8301's maximum)
drive_l = 140.0;        // depth, face panel included (147 is SFF-8301's maximum)
side_hole_z = 6.35;     // A10: side holes above the underside
side_hole_y = [28.5, 130.1];  // A8 from the front, then A9 (101.6) further back
bottom_hole_x = 3.18;   // A5: in from each side
bottom_hole_y = [41.28, 85.73];  // A7, and A6 (44.45) further back
bottom_holes = true;

/* [Fixings] */
insert_d = 4.0;         // hole for an M3 heat-set insert (or 2.6 for a self-tapping M3)
insert_depth = 5.0;
board_screw_d = 2.6;    // M3 self-tapping into plastic, through the board's M3 holes

/* [Body] */
panel_t = 3.0;          // the face panel
panel_chamfer = 0.8;    // softens the panel's front edges
wall_t = 2.4;           // the side walls
floor_t = 1.6;          // the floor round the board (none under it: see below)
block_t = 6.5;          // the wall's thickness round each screw hole, for the inserts
block_l = 14.0;         // each side hole's block, front to back
block_h = 12.0;
bottom_block_l = 10.0;  // each bottom hole's block, front to back
bottom_block_h = 6.0;

/* [The board (hardware/revc)] */
pcb_y0 = 25.0;          // the board's front edge, behind the face panel. It puts the microSD and
                        // USB-C openings between the front bottom hole and the rear one, clear of
                        // both holes' blocks (at 15 mm, the front bottom block sat in the card's path)
board_z = 3.0;          // the board's underside: clears its through-hole pins
boss_d = 7.0;           // the board's standoffs, on its four M3 holes
pcb_l = 100.33;         // front to back
pcb_w = 69.914;         // across
pcb_t = 1.6;
pcb_holes = [[9.76, 4.124], [86.36, 4.124], [9.76, 65.844], [86.36, 65.844]];  // MK5 M3 holes, board mm
speaker = [0.0, 20.3, 41.0, 59.95];   // board mm: x0, y0, x1, y1 (on top, 20 mm tall)
board_margin = 1.0;     // clearance round the board in the floor's opening

/* [Openings] */
grille = true;          // slots in the face panel, in front of the speaker
side_windows = true;    // openings in the side walls: the microSD card (left) and USB-C (right)
window_x = [18.5, 37.5];  // along the board, board mm (the card's socket and USB-C are at 27)
window_z = [floor_t, 14.0];

$fn = 48;

// Board mm to drive coordinates: the board is centred across the drive, its front edge pcb_y0
// behind the face panel. The board's y runs across the drive, its x front to back.
pcb_x0 = (drive_w - pcb_w) / 2;
function bx(board_y) = pcb_x0 + board_y;
function by(board_x) = panel_t + pcb_y0 + board_x;

module face_panel() {
    difference() {
        // A box with its front edges chamfered.
        hull() {
            translate([panel_chamfer, 0, panel_chamfer]) cube([drive_w - 2 * panel_chamfer, panel_t, drive_h - 2 * panel_chamfer]);
            translate([0, panel_chamfer, 0]) cube([drive_w, panel_t - panel_chamfer, drive_h]);
        }
        if (grille) {
            // Vertical slots in front of the speaker, which sits on top of the board.
            x0 = bx(speaker[1]) + 4;
            x1 = bx(speaker[3]) - 4;
            for (x = [x0 : 4 : x1])
                translate([x, -1, board_z + pcb_t + 3]) cube([2, panel_t + 2, drive_h - board_z - pcb_t - 7]);
        }
    }
}

// One side wall, full height and length, thickened round its screw holes.
module side_wall(left) {
    x_out = left ? 0 : drive_w;          // the wall's outer face
    dir = left ? 1 : -1;                 // inwards
    difference() {
        union() {
            translate([left ? 0 : drive_w - wall_t, 0, 0]) cube([wall_t, drive_l, drive_h]);
            for (y = side_hole_y)
                translate([left ? 0 : drive_w - block_t, y - block_l / 2, 0]) cube([block_t, block_l, block_h]);
            if (bottom_holes)
                for (y = bottom_hole_y)
                    translate([left ? 0 : drive_w - block_t, y - bottom_block_l / 2, 0]) cube([block_t, bottom_block_l, bottom_block_h]);
        }
        // Side holes, from the outside, for heat-set inserts.
        for (y = side_hole_y)
            translate([x_out - dir, y, side_hole_z]) rotate([0, 90 * dir, 0]) cylinder(d = insert_d, h = insert_depth + 1);
        // Bottom holes, from below.
        if (bottom_holes)
            for (y = bottom_hole_y)
                translate([x_out + dir * bottom_hole_x, y, -1]) cylinder(d = insert_d, h = insert_depth + 1);
        if (side_windows)
            translate([left ? -1 : drive_w - block_t - 1, by(window_x[0]), window_z[0]])
                cube([block_t + 2, window_x[1] - window_x[0], window_z[1] - window_z[0]]);
    }
}

// The floor: everywhere but under the board, so nothing touches the board's underside except its
// four standoffs and its through-hole pins stay clear. Arms carry the standoffs from the walls.
module floor_and_standoffs() {
    difference() {
        union() {
            difference() {
                translate([0, 0, 0]) cube([drive_w, drive_l, floor_t]);
                translate([pcb_x0 - board_margin, by(0) - board_margin, -1])
                    cube([pcb_w + 2 * board_margin, pcb_l + 2 * board_margin, floor_t + 2]);
            }
            for (h = pcb_holes) {
                left = h[1] < pcb_w / 2;
                translate([bx(h[1]), by(h[0]), 0]) cylinder(d = boss_d, h = board_z);
                translate([left ? 0 : bx(h[1]), by(h[0]) - boss_d / 2, 0])
                    cube([left ? bx(h[1]) : drive_w - bx(h[1]), boss_d, floor_t]);
            }
        }
        for (h = pcb_holes)
            translate([bx(h[1]), by(h[0]), -1]) cylinder(d = board_screw_d, h = board_z + 2);
    }
}

module drive() {
    face_panel();
    side_wall(true);
    side_wall(false);
    floor_and_standoffs();
}

// The board and speaker, for checking fit (not printed): set show_board = true in the customizer.
show_board = false;
module board_ghost() {
    color("green", 0.5) translate([pcb_x0, by(0), board_z]) cube([pcb_w, pcb_l, pcb_t]);
    color("black", 0.5) translate([bx(speaker[1]), by(speaker[0]), board_z + pcb_t]) cube([40, 40, 20]);
}

drive();
if (show_board) board_ghost();
