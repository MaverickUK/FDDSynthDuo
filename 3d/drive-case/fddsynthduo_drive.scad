// FDD Synth Duo rev C: a 3D-printable body the size of a 3.5-inch floppy drive, with a face panel,
// so the board fits a PC's 3.5-inch bay like the drive it emulates. 3d/README.md says how to print it.
//
// The face panel is moulded as a Sony MPF920's (measured from a photo): a recessed band with the
// disk slot and its flap (closed: it doesn't open), the notch below the slot's middle, the eject
// button standing proud (moulded: it doesn't move), and a hole for an access LED. Full-height side
// walls, the board on four standoffs, and screw holes where a real floppy drive has them. The OLED,
// controls and an SD card slot in the face panel come later.
//
// Axes, as the bay sled (3d/bay-sled): X across the drive (0 at the left, seen from the front),
// Y front to back (0 at the face panel's front), Z up (0 at the drive's underside). The board runs
// front to back: its speaker end faces the panel; J1 and the power header face the open rear.
//
// Print as modelled: underside on the bed, the face panel standing up. No supports: the side holes
// are 4 mm bores, which bridge. fddsynthduo_drive.3mf is this file exported by OpenSCAD:
//   openscad -o fddsynthduo_drive.3mf fddsynthduo_drive.scad
// Export it again after changing a parameter. Check the screw holes against your case (or an old
// floppy drive) before printing: floppy drives don't follow SFF-8301's hard-drive holes.

/* [Drive (SFF-8301)] */
drive_w = 101.6;        // A3: width
drive_h = 25.4;         // height (26.1 is SFF-8301's maximum)
drive_l = 140.0;        // depth, face panel included (147 is SFF-8301's maximum)
// The side holes are a real 3.5-inch floppy drive's (measured against a rule from a photo, so to
// about 1 mm: check them with calipers): three each side, low down. A bay made for floppy drives has holes
// to match. SFF-8301's hard-drive holes are side_hole_z = 6.35, side_hole_y = [28.5, 130.1].
side_hole_z = 4.5;      // side holes above the underside
side_hole_y = [24.3, 83.4, 112.8];  // from the face panel's front
bottom_hole_x = 3.18;   // A5: in from each side
bottom_hole_y = [41.28, 85.73];  // A7, and A6 (44.45) further back
bottom_holes = false;   // SFF-8301's bottom holes: off, as a floppy drive is held by its side
                        // screws, and the rear pair would meet the middle side holes' inserts

/* [Fixings] */
insert_d = 4.0;         // hole for an M3 heat-set insert (or 2.6 for a self-tapping M3)
insert_depth = 5.0;
board_screw_d = 2.6;    // M3 self-tapping into plastic, through the board's M3 holes

/* [Body] */
panel_t = 6.0;          // the face panel: deep enough for the slot's recesses
panel_chamfer = 0.8;    // softens the panel's front edges
wall_t = 2.4;           // the side walls
floor_t = 1.6;          // the floor round the board (none under it: see below)
block_t = 6.5;          // the wall's thickness round each screw hole, for the inserts
block_l = 14.0;         // each side hole's block, front to back
block_h = 12.0;
bottom_block_l = 10.0;  // each bottom hole's block, front to back
bottom_block_h = 6.0;

/* [The board (hardware/revc)] */
pcb_y0 = 22.0;          // the board's front edge, behind the face panel (28 mm from its front). It puts the microSD and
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

/* [Face panel: a Sony MPF920's] */
// Across from the left and up from the underside, in mm. Each recess's ceiling slopes back at 45
// degrees, so it prints standing up without supports and looks, from the front, like a square edge.
recess_depth = 2.5;     // the band round the slot and the notch below it, behind the face
band_inset = 2.6;       // the band's ends, in from the panel's sides
band_z = [12.0, 22.7];  // the band's bottom (the lower blocks' tops) and top
notch_w = 34.8;         // the notch below the slot's middle, between the two lower blocks
notch_z = 3.3;          // its bottom
slot_inset = 5.0;       // the slot's ends, in from the panel's sides
slot_z = [14.5, 20.0];  // its bottom and top
slot_mid = [31.0, 21.8, 2.0];  // the middle of the slot, taller: its width, its top, the ramp each side
slot_depth = 4.5;       // the dark of the slot, behind the face
flap_z = 18.2;          // the flap's top: below it the flap fills the slot, above it is dark
flap_depth = 3.2;       // the flap's face, a little behind the band's floor
under_flap_z = 12.0;    // in the notch, the dark gap under the flap goes down to here
eject = [14.5, 5.7];    // the eject button: width, height
eject_xz = [79.0, 5.5]; // its centre
eject_proud = 1.5;      // how far it stands out of the face
eject_gap = 0.4;        // the dark gap round it, in its opening
led_d = 3.64;           // the access LED (round): its measured width
led_clearance = 0.2;    // added to led_d: a push fit in PETG
led_xz = [24.1, 6.0];   // its centre, in the left block, where the MPF920's LED is
led_window = [7.0, 4.6, 0.4];  // the shallow window round it: width, height, depth
grille = false;         // slots in front of the speaker: off, so the face is a drive's

/* [Openings] */
side_windows = true;    // openings in the side walls: the microSD card (left) and USB-C (right)
window_x = [18.5, 37.5];  // along the board, board mm (the card's socket and USB-C are at 27)
window_z = [floor_t, 14.0];

$fn = 48;

// Board mm to drive coordinates: the board is centred across the drive, its front edge pcb_y0
// behind the face panel. The board's y runs across the drive, its x front to back.
pcb_x0 = (drive_w - pcb_w) / 2;
function bx(board_y) = pcb_x0 + board_y;
function by(board_x) = panel_t + pcb_y0 + board_x;

// A rounded rectangle in the panel's plane (centre cx across, cz up), from y0 to y1 into the panel.
module panel_rect(cx, cz, w, h, r, y0, y1) {
    hull() for (dx = [-1, 1], dz = [-1, 1])
        translate([cx + dx * (w / 2 - r), y0, cz + dz * (h / 2 - r)]) rotate([-90, 0, 0]) cylinder(r = r, h = y1 - y0);
}

// A recess from y0 back to y1, x0 to x1 across and z0 to z1 at its mouth. Its ceiling slopes down
// at 45 degrees as it goes back, so it needs no support.
module recess(x0, x1, z0, z1, y0, y1) {
    hull() {
        translate([x0, y0, z0]) cube([x1 - x0, 0.01, z1 - z0]);
        translate([x0, y1 - 0.01, z0]) cube([x1 - x0, 0.01, max(z1 - (y1 - y0), z0 + 0.01) - z0]);
    }
}

module face_panel() {
    cx = drive_w / 2;
    nx = [cx - notch_w / 2, cx + notch_w / 2];
    difference() {
        // A box with its front edges chamfered.
        hull() {
            translate([panel_chamfer, 0, panel_chamfer]) cube([drive_w - 2 * panel_chamfer, panel_t, drive_h - 2 * panel_chamfer]);
            translate([0, panel_chamfer, 0]) cube([drive_w, panel_t - panel_chamfer, drive_h]);
        }
        // The band across the face, and the notch below its middle, between the two lower blocks.
        recess(band_inset, drive_w - band_inset, band_z[0], band_z[1], -0.01, recess_depth);
        recess(nx[0], nx[1], notch_z, band_z[0] + recess_depth + 0.5, -0.01, recess_depth);
        // The slot, from the band's floor: its ends, and its taller middle with a ramp each side.
        recess(slot_inset, drive_w - slot_inset, slot_z[0], slot_z[1], recess_depth - 0.01, slot_depth);
        hull() {
            recess(cx - slot_mid[0] / 2 - slot_mid[2], cx + slot_mid[0] / 2 + slot_mid[2], slot_z[0], slot_z[1], recess_depth - 0.01, slot_depth);
            recess(cx - slot_mid[0] / 2, cx + slot_mid[0] / 2, slot_z[0], slot_mid[1], recess_depth - 0.01, slot_depth);
        }
        // In the notch, the dark under the flap.
        recess(nx[0], nx[1], under_flap_z, slot_z[0] + 0.01, recess_depth - 0.01, slot_depth);
        // The eject button's opening, the gap round the button.
        panel_rect(eject_xz[0], eject_xz[1], eject[0] + 2 * eject_gap, eject[1] + 2 * eject_gap, 0.8, -1, 2.0);
        // The access LED, in a shallow window.
        panel_rect(led_xz[0], led_xz[1], led_window[0], led_window[1], 0.4, -1, led_window[2]);
        translate([led_xz[0], -1, led_xz[1]]) rotate([-90, 0, 0]) cylinder(d = led_d + led_clearance, h = panel_t + 2);
        if (grille) {
            // Vertical slots in front of the speaker, which sits on top of the board.
            x0 = bx(speaker[1]) + 4;
            x1 = bx(speaker[3]) - 4;
            for (x = [x0 : 4 : x1])
                translate([x, -1, board_z + pcb_t + 3]) cube([2, panel_t + 2, drive_h - board_z - pcb_t - 7]);
        }
    }
    // The flap, filling the slot from its bottom to flap_z, its face at flap_depth.
    translate([slot_inset, flap_depth, slot_z[0]]) cube([drive_w - 2 * slot_inset, slot_depth - flap_depth + 0.01, flap_z - slot_z[0]]);
    // The eject button, standing out of its opening.
    panel_rect(eject_xz[0], eject_xz[1], eject[0], eject[1], 0.8, -eject_proud, 2.01);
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

// The bottom holes, from below. Cut from the whole body, so the floor doesn't close them.
module bottom_hole_cuts() {
    if (bottom_holes)
        for (x = [bottom_hole_x, drive_w - bottom_hole_x], y = bottom_hole_y)
            translate([x, y, -1]) cylinder(d = insert_d, h = insert_depth + 1);
}

module drive() {
    difference() {
        union() {
            face_panel();
            side_wall(true);
            side_wall(false);
            floor_and_standoffs();
        }
        bottom_hole_cuts();
    }
}

// The board and speaker, for checking fit (not printed): set show_board = true in the customizer.
show_board = false;
module board_ghost() {
    color("green", 0.5) translate([pcb_x0, by(0), board_z]) cube([pcb_w, pcb_l, pcb_t]);
    color("black", 0.5) translate([bx(speaker[1]), by(speaker[0]), board_z + pcb_t]) cube([40, 40, 20]);
}

drive();
if (show_board) board_ghost();
