// A desk stand for the M-VAVE FM-1 and fm1buddy: the FM-1 in a tray at the front, tilted toward you, and fm1buddy (in
// its case) up behind it on a panel, like a heads-up display. Under the panel, a closed bay for the cables: the FM-1's
// ports (all on its back) open into it, and so does fm1buddy's USB-C, so the OTG adapter (the power splitter) and the
// hub live in there, out of sight; cables leave through the back. Two parts, printed without supports:
//
//   base   the tray, the bay and the panel's side walls (as it stands)
//   panel  fm1buddy's panel (face up): it slides down into the grooves in the side walls
//
//   hud    where fm1buddy is along the panel: "left", "center" or "right"
//   board  the CYD-S3: "2.8", "3.5" or "4" (and battery, as for the case: the case's own settings)
//
// openscad -D 'board="4"' -D 'hud="left"' -D 'piece="panel"' -o panel.stl fm1buddy-stand.scad
//
// The FM-1 is 161.5 x 96.5 mm; its body's thickness (fm_t, without the knobs) decides how high the panel starts.
// x across, y from the front to the back, z up.

include <fm1buddy-case.scad>

/* [Stand] */
piece = "preview";  // [preview, base, panel]
hud = "center";     // [left, center, right]
fm = [161.5, 96.5];  // the FM-1, across and front to back
fm_t = 18;           // its body (the keys' top, not the knobs')
fm_fit = 0.6;        // around it
tilt = 8;            // the FM-1's angle
lean = 30;           // the panel's, back from upright
fm_depth = 12;       // how deep it sits in its tray
usb_room = 32;       // beside the case, for the OTG adapter in its USB-C (straight; a right-angle one needs less)
reach = 14;          // the gap behind the FM-1, to reach its power switch and plug things in
fm_feet = 0;         // its rubber feet, under its body (the tray is that much deeper)

/* [Shape] */
side = 8;     // the side walls
front = 8;    // in front of the FM-1
front_h = 18; // the front's height
floor_b = 3;  // the bay's floor
back = 3;     // the back wall
bezel = 2;    // how far the side walls stand over the panel
groove = 4;   // how far the panel goes into them
panel_fit = 0.25;
panel_rim = 6;  // around the case on the panel
skin = 2;       // over the adapter's window, on the panel's face
proud = 1;      // the case over the panel's face
foot_d = 8.5;   // rubber feet under the stand (8 mm)

part = "none";  // (the case's: nothing of its own)

// -------------------------------------------------------------------------------------------- sizes ---
assert(hud == "left" || hud == "center" || hud == "right", "hud: \"left\", \"center\" or \"right\"");
W = 2 * side + fm.x + 2 * fm_fit;
x_in = [side, W - side];                     // between the side walls
Ld = front + fm.y + 2 * fm_fit;              // the tray, along its slope
yd = Ld * cos(tilt);                         // its back edge
function deck(y) = front_h + y * tan(tilt);  // the top in front of it
fm_floor = deck(yd) - (fm_depth + fm_feet) / cos(tilt);  // under the FM-1's back edge
yh = yd + reach;                             // the panel's front bottom edge
zh = fm_floor + fm_feet + fm_t + 4;

// the case (the case's own sizes): outside, and how high
CASE0 = [sc0.x - wall, sc0.y - wall];
CASE = [sc1.x - sc0.x + 2 * wall, sc1.y - sc0.y + 2 * wall];
CASE_H = floor_t + s_inner_h + lid_t;
pocket_d = CASE_H - proud;
T = pocket_d + 2.4;                          // the panel's thickness
L = CASE.y + 2 * panel_fit + 2 * panel_rim;  // and its length, up its face
// across: the adapter's room, then the case; where hud says
block = usb_room + CASE.x + 2 * panel_fit;
assert(block <= x_in[1] - x_in[0] - 2, "the case and the adapter's room don't fit across");
bx = hud == "left" ? x_in[0] + 6 : hud == "right" ? x_in[1] - 6 - block : (W - block) / 2;
px = bx + usb_room;  // the case's pocket
py = panel_rim;

// the panel's frame: x, up its face, out of it (origin: its front bottom edge, at x = 0)
U = [0, sin(lean), cos(lean)];
N = [0, -cos(lean), sin(lean)];
module on_panel() {
  translate([0, yh, zh]) rotate([90 - lean, 0, 0]) children();
}
function panel_pt(u, n) = [yh, zh] + u * [U.y, U.z] + n * [N.y, N.z];
P0 = panel_pt(0, bezel);
P1 = panel_pt(L, bezel);
P2 = panel_pt(L, -T - 1);
D = max(P2.x, panel_pt(L, -T).x + 1) + back;
H = P1.y;

// ---------------------------------------------------------------------------------------------- base ---
module base_profile() {
  polygon([[0, 0], [0, front_h - 2], [2, front_h], [yd, deck(yd)], P0, P1, [P2.x, P1.y], [D, P1.y], [D, 0]]);
}

// the FM-1's tray: along its slope, from the front
module on_deck() {
  translate([0, 0, front_h]) rotate([tilt, 0, 0]) children();
}

module base() {
  difference() {
    intersection() {
      rotate([90, 0, 90]) linear_extrude(W) base_profile();
      translate([0, 0, -1]) linear_extrude(H + 2) offset(6) offset(-6) square([W, D]);
    }
    // the FM-1, open at the back (to the bay)
    on_deck() translate([side, front, -fm_depth - fm_feet]) linear_extrude(60) offset(4) offset(-4) square([fm.x + 2 * fm_fit, fm.y + 2 * fm_fit + 20]);
    // a scoop each side to lift it out by
    for (x = [side - 1, W - side + 1]) on_deck() translate([x, front + fm.y / 2, 20 - fm_depth + 5]) rotate([0, 90, 0]) cylinder(r = 20, h = 2 * side + 4, center = true, $fn = 96);
    // a hole underneath to push it up by
    on_deck() translate([W / 2, front + fm.y / 2, 0]) rotate([-tilt, 0, 0]) translate([0, 0, -80]) cylinder(d = 24, h = 80);
    // the bay: behind the FM-1 and under the panel
    translate([x_in[0], yd - 1, floor_b]) cube([x_in[1] - x_in[0], D - back - yd + 1, H]);
    // the grooves the panel slides into
    on_panel() for (x = [x_in[0] - groove - panel_fit, x_in[1] - panel_fit]) translate([x, 0, -T - panel_fit]) cube([groove + 2 * panel_fit, L + 60, T + 2 * panel_fit]);
    // cables out of the back, at the bottom
    for (x = [W * 0.3, W * 0.7]) translate([x - 9, D - back - 1, -1]) cube([18, back + 2, floor_b + 10]);
    // rubber feet
    for (x = [14, W - 14], y = [14, D - 14]) translate([x, y, -1]) cylinder(d = foot_d + 0.4, h = 1 + 1.2);
  }
  // stops at the FM-1's back corners (its ports are between them)
  stop = fm_floor + fm_feet + 8;
  for (x = [x_in[0], x_in[1] - 16]) translate([x, yd + fm_depth * sin(tilt) + 0.3, 0]) cube([16, 4, stop]);
}

// --------------------------------------------------------------------------------------------- panel ---
// the case's USB-C, along the panel's face
usb_u = py + panel_fit + S3_USB.x - CASE0.y;
// the case's SD card goes in at the top edge on the 2.8" and the 4", the bottom one on the 3.5"
sd_u = S3_SD_NEAR ? py : py + CASE.y + 2 * panel_fit;
sd_x = px + panel_fit + S3_SD - CASE0.x;

module panel() {
  difference() {
    translate([x_in[0] - groove + panel_fit, 0, -T]) cube([x_in[1] - x_in[0] + 2 * groove - 2 * panel_fit, L, T]);
    // the case
    translate([px, py, -pocket_d]) linear_extrude(pocket_d + 1) offset(3.2) offset(-3) square([CASE.x + 2 * panel_fit, CASE.y + 2 * panel_fit]);
    // the adapter's window, from the back, beside the case's USB-C end: the cables go back into the bay
    translate([bx, usb_u - 14, -T - 1]) cube([usb_room + 1, 28, T + 1 - skin]);
    // a notch to lift the case out by (at its SD card's side)
    translate([sd_x, sd_u, -pocket_d + 2]) cylinder(r = 9, h = pocket_d + 2);
  }
}

// ------------------------------------------------------------------------------------------ previews ---
module fm1() {
  on_deck() translate([side + fm_fit, front + fm_fit, -fm_depth]) {
    color("#1c1c1f") linear_extrude(fm_t) offset(4) offset(-4) square(fm);
    color("#2b2b30") for (i = [0:3]) translate([fm.x - 25 - i * 18.2, fm.y - 18, fm_t]) cylinder(d = 14, h = 10);
    color("#2b2b30") for (p = [[14, fm.y - 14], [31, fm.y - 14], [14, fm.y - 31], [31, fm.y - 31]]) translate([p.x, p.y, fm_t]) cylinder(d = 13, h = 10);
    color("#334") translate([fm.x / 2 - 19, fm.y - 48, fm_t - 0.5]) cube([38, 38, 1]);
  }
}

module case_in() {
  on_panel() translate([px + panel_fit - CASE0.x, py + panel_fit - CASE0.y, -pocket_d + floor_t]) children();
}

if (piece == "base") base();
if (piece == "panel") translate([0, 0, T]) panel();
if (piece == "preview") {
  color("#7d818b") base();
  color("#8b8f99") on_panel() panel();
  fm1();
  case_in() {
    color(BASE_COLOR) s3_base();
    stand_in();
    color(LID_COLOR) translate([0, 0, s_inner_h]) s3_lid();
  }
}
// the preview's pieces one at a time, for the installer page's 3D view
if (piece == "view_panel") on_panel() panel();
if (piece == "view_fm1") fm1();
if (piece == "view_case") case_in() {
  s3_base();
  translate([0, 0, s_inner_h]) s3_lid();
}
if (piece == "view_board") case_in() stand_in();
echo(stand = [W, D, H], panel = [x_in[1] - x_in[0] + 2 * groove, L, T]);
