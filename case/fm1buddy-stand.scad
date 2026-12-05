// A flat desk stand for the M-VAVE FM-1 and fm1buddy, side by side: both sunk into one low slab with rounded edges,
// flush with its top, fm1buddy in its case (portrait or landscape), so the top is one face. Along the back, under
// flush covers, a channel for the cables: the FM-1's ports (all on its back) open into it, and fm1buddy's USB-C and
// its OTG adapter (the power splitter) reach it, so the cable between them lies in there; holes in the back let the
// charger's and the audio cable out. Lift the FM-1's cover off for its power switch. A hole underneath pushes the FM-1
// up and out. Printed without supports, flat side down, in two parts that slide together on dovetails (or one, on a
// big enough bed), and the covers:
//
//   fm1     the FM-1's part
//   dock    fm1buddy's
//   whole   both in one piece (about 250 to 340 mm wide)
//   covers  the channel's two covers (top side down)
//
//   side    where fm1buddy is: "right" or "left" of the FM-1
//   screen  "portrait" (its USB-C at the top, by the channel; the firmware's portrait mode) or "landscape" (USB-C
//           toward the FM-1, or the outside on the left)
//   plug    the plugs in the FM-1 (its USB-C and audio), which set how deep the channel behind it is: "straight"
//           (ordinary plugs), "right-angle" (L-shaped ones) or "flat" (the thin right-angle ones with a flat cable):
//           the smaller the plugs, the slimmer the strip along the back
//   adapter the OTG adapter in fm1buddy's USB-C: "straight" (most: a dongle or a short cable) or "right-angle"
//   board   the CYD-S3: "2.8", "3.5" or "4" (and battery, as for the case: the case's own settings)
//
// openscad -D 'board="4"' -D 'side="left"' -D 'piece="dock"' -o dock.stl fm1buddy-stand.scad
//
// The FM-1 is 161.5 x 96.5 mm. x across, y from the front to the back, z up.

include <fm1buddy-case.scad>

/* [Stand] */
piece = "preview";    // [preview, fm1, dock, whole, covers]
side = "right";       // [right, left]
screen = "portrait";  // [portrait, landscape]
plug = "right-angle"; // [straight, right-angle, flat]
adapter = "straight"; // [straight, right-angle]
fm = [161.5, 96.5];   // the FM-1, across and front to back
fm_t = 18;            // its body (without the knobs): measure yours, it sits flush
fm_fit = 0.6;         // around it
fm_proud = 0;         // how far it stands over the top (0: flush)
fm_depth = fm_t - fm_proud;
// how far a plug reaches out of its port, by kind: the cable channel along the back, behind the FM-1 (a longer dock
// leaves more in front of the FM-1, to rest a hand on), and past the case's USB-C end, for the adapter in it
PLUGS = [["straight", 30], ["right-angle", 16], ["flat", 11]];
plug_i = search([plug], PLUGS)[0];
adapter_i = search([adapter], PLUGS)[0];
channel = PLUGS[plug_i][1];
usb_room = PLUGS[adapter_i][1];
channel_max = channel;

/* [Shape] */
rim = 9;       // around it all
between = 16;  // between the FM-1 and the case (the parts' seam is in the middle)
floor_b = 2.4; // under the pockets and the channel, at least
round_r = 10;  // the corners
edge = 1.5;    // the top edges' chamfer
panel_fit = 0.25;  // around the case
proud = 0;     // the case over the top (0: flush)
cover_t = 3;   // the covers
ledge = 2.5;   // what they lie on
cover_fit = 0.2;
dove_fit = 0.2;
foot_d = 8.5;  // rubber feet under it (8 mm)
hole = [14, 9];  // the cables' holes out of the back

part = "none";  // (the case's: nothing of its own)

// -------------------------------------------------------------------------------------------- sizes ---
assert(side == "right" || side == "left", "side: \"right\" or \"left\"");
assert(screen == "portrait" || screen == "landscape", "screen: \"portrait\" or \"landscape\"");
assert(plug_i != [], "plug: \"straight\", \"right-angle\" or \"flat\"");
assert(adapter_i != [], "adapter: \"straight\" or \"right-angle\"");
portrait = screen == "portrait";
right = side == "right";

// the case (the case's own sizes): outside, and how high
CASE0 = [sc0.x - wall, sc0.y - wall];
CASE = [sc1.x - sc0.x + 2 * wall, sc1.y - sc0.y + 2 * wall];
CASE_H = floor_t + s_inner_h + lid_t;
pocket_d = CASE_H - proud;
H = max(fm_depth + floor_b, pocket_d + floor_b);

// across, from the left: the FM-1 and the dock (in landscape, the adapter's room at the case's USB-C end: its left)
FM = [fm.x + 2 * fm_fit, fm.y + 2 * fm_fit];
POCKET = (portrait ? [CASE.y, CASE.x] : CASE) + [2, 2] * panel_fit;
dock_w = POCKET.x + (portrait ? 0 : usb_room);
fm_x = right ? rim : rim + dock_w + between;
dock_x = right ? rim + FM.x + between : rim;
seam = right ? dock_x - between / 2 : fm_x - between / 2;
W = 2 * rim + FM.x + between + dock_w;
case_x = dock_x + (portrait ? 0 : usb_room);

// front to back: the dock's pocket from the front; the channel at the back, the FM-1 just in front of it (moved
// back from the front only if the channel behind it would be wider than channel_max)
dock_len = POCKET.y + (portrait ? usb_room : channel);
inner = max(dock_len, FM.y + channel);
D = 2 * rim + inner;
ch0 = D - rim - channel;  // the channel's front (behind the dock)
fm_y = rim + max(0, inner - FM.y - channel_max);
fm_back = fm_y + FM.y;
case_y = rim;

// a point on the case (its own x, y) on the stand. Landscape: as it is. Portrait: turned a quarter, its USB-C end
// (x = 0) at the back
function on_case(p) = portrait ? [case_x + panel_fit + (p.y - CASE0.y), case_y + POCKET.y - panel_fit - (p.x - CASE0.x)] : [case_x + panel_fit + (p.x - CASE0.x), case_y + panel_fit + (p.y - CASE0.y)];
USB = on_case([CASE0.x, S3_USB.x]);
// the SD card's side (2.8", 4": the y = S3.y edge; 3.5": the other)
SD = on_case([S3_SD, S3_SD_NEAR ? CASE0.y : CASE0.y + CASE.y]);

// ---------------------------------------------------------------------------------------------- body ---
module slab() {
  hull() {
    linear_extrude(H - edge) offset(round_r) offset(-round_r) square([W, D]);
    linear_extrude(H) translate([edge, edge]) offset(round_r - edge) offset(-round_r + edge) square([W - 2 * edge, D - 2 * edge]);
  }
}

module pocket(p0, size, depth, r = 3) {
  translate([p0.x, p0.y, H - depth]) linear_extrude(depth + 1) offset(r) offset(-r) square(size);
}

module cuts() {
  // the FM-1, open at the back to the channel
  pocket([fm_x, fm_y], [FM.x, ch0 + channel - fm_y], fm_depth, 4);
  // a hole underneath to push it up by
  translate([fm_x + FM.x / 2, fm_y + FM.y / 2, -1]) cylinder(d = 24, h = H);
  // the case
  pocket([case_x, case_y], POCKET, pocket_d, 3.2);
  // a notch to lift it out by, at its SD card's side
  translate([SD.x, SD.y, H - pocket_d + 2]) cylinder(r = 9, h = pocket_d);
  // the adapter, out of its USB-C end, into the channel
  if (portrait) translate([USB.x - 14, case_y + POCKET.y - 1, H - pocket_d]) cube([28, ch0 - case_y - POCKET.y + 2, pocket_d + 1]);
  else translate([dock_x, USB.y - 14, H - pocket_d]) cube([usb_room + 1, ch0 - USB.y + 15, pocket_d + 1]);
  // the channel, across the back, and the covers' recess over it
  translate([rim, ch0, floor_b]) linear_extrude(H) offset(2) offset(-2) square([W - 2 * rim, channel]);
  translate([0, 0, H - cover_t]) linear_extrude(H) cover_shape();
  // holes out of the back for the cables: behind the FM-1, and behind the dock
  for (x = [fm_x + FM.x * (right ? 0.25 : 0.75), dock_x + dock_w / 2]) translate([x - hole.x / 2, D - rim - 1, floor_b]) rotate([90, 0, 0]) mirror([0, 0, 1]) linear_extrude(rim + 2) slot(hole.x, hole.y, 2);
}

// what the covers cover (with what they lie on around it): the channel, behind the FM-1, and the adapter's way to it;
// not the FM-1 or the case, which come up to their edges
module cover_shape() {
  difference() {
    offset(ledge) union() {
      translate([rim, ch0]) square([W - 2 * rim, channel]);
      translate([fm_x, fm_back]) square([FM.x, ch0 + channel - fm_back]);
      if (portrait) translate([USB.x - 14, case_y + POCKET.y]) square([28, ch0 - case_y - POCKET.y + 1]);
      else translate([dock_x, USB.y - 14]) square([usb_room, ch0 - USB.y + 15]);
    }
    translate([fm_x, fm_y]) square([FM.x, FM.y]);
    translate([case_x, case_y]) square(POCKET);
  }
}

// the FM-1's back corners: what stops it (its ports are between them)
module stops() {
  for (x = [fm_x, fm_x + FM.x - 14]) translate([x, fm_back, floor_b - 1]) cube([14, 3, H - cover_t - floor_b + 1]);
}

module feet(x0, x1) {
  for (x = [x0 + 14, x1 - 14], y = [14, D - 14]) translate([x, y, -1]) cylinder(d = foot_d + 0.4, h = 1 + 1.2);
}

module whole() {
  difference() {
    slab();
    cuts();
    feet(0, W);
  }
  stops();
}

// --------------------------------------------------------------------------------------------- parts ---
// dovetails across the seam, from the FM-1's part into the dock's: the dock goes down onto them from above (they're
// open underneath, closed at the top)
dove = [8, 12, 5];  // neck, flare, how far
dove_y = [max(fm_y, case_y) + 14, min(fm_back, ch0) - 14];
module dovetails(f = 0, h = H - 2.5) {
  for (y = dove_y) translate([seam, y, -1]) mirror([right ? 0 : 1, 0, 0]) linear_extrude(h + 1 + f) polygon([[-1, -dove[0] / 2 - f], [dove[2] + f, -dove[1] / 2 - f], [dove[2] + f, dove[1] / 2 + f], [-1, dove[0] / 2 + f]]);
}

// the FM-1's side of the seam, or the dock's
module half(fm_side) {
  left_side = fm_side == right;
  intersection() {
    children();
    translate([left_side ? -1 : seam, -1, -1]) cube([left_side ? seam + 1 : W - seam + 1, D + 2, H + 2]);
  }
}

module fm1_part() {
  difference() {
    union() {
      half(true) whole();
      intersection() {
        dovetails();
        slab();
      }
    }
    feet(right ? 0 : seam, right ? seam : W);
  }
}

module dock_part() {
  difference() {
    half(false) whole();
    dovetails(dove_fit);
    feet(right ? seam : 0, right ? W : seam);
  }
}

// the covers, each side of the seam (where they meet, a gap): as they lie, or (flat) top side down
module covers_in() {
  for (fm_side = [true, false]) half_cover(fm_side) translate([0, 0, H - cover_t]) linear_extrude(cover_t) offset(-cover_fit) cover_shape();
}

module half_cover(fm_side) {
  left_side = fm_side == right;
  intersection() {
    children();
    translate([left_side ? -1 : seam + cover_fit, -1, -1]) cube([left_side ? seam - cover_fit + 1 : W - seam, D + 2, H + 2]);
  }
}

// ------------------------------------------------------------------------------------------ previews ---
module fm1() {
  translate([fm_x + fm_fit, fm_y + fm_fit, H - fm_depth]) {
    color("#1c1c1f") linear_extrude(fm_t) offset(4) offset(-4) square(fm);
    color("#2b2b30") for (i = [0:3]) translate([fm.x - 25 - i * 18.2, fm.y - 18, fm_t]) cylinder(d = 14, h = 10);
    color("#2b2b30") for (p = [[14, fm.y - 14], [31, fm.y - 14], [14, fm.y - 31], [31, fm.y - 31]]) translate([p.x, p.y, fm_t]) cylinder(d = 13, h = 10);
    color("#334") translate([47, fm.y - 48, fm_t - 0.5]) cube([38, 38, 1]);
  }
}

// the case in its pocket (the case's own coordinates)
module case_in() {
  p = on_case([0, 0]);
  translate([p.x, p.y, H - pocket_d + floor_t]) rotate([0, 0, portrait ? -90 : 0]) children();
}

COLOR = "#7d818b";
if (piece == "fm1") fm1_part();
if (piece == "dock") dock_part();
if (piece == "whole") whole();
if (piece == "covers") translate([0, 0, H]) mirror([0, 0, 1]) covers_in();  // (top side down)
if (piece == "preview") {
  color(COLOR) fm1_part();
  color(COLOR) dock_part();
  color(COLOR) covers_in();
  fm1();
  case_in() {
    color(BASE_COLOR) s3_base();
    stand_in();
    color(LID_COLOR) translate([0, 0, s_inner_h]) s3_lid();
  }
}
// the preview's pieces one at a time, for the installer page's 3D view
if (piece == "view_covers") covers_in();
if (piece == "view_fm1") fm1();
if (piece == "view_case") case_in() {
  s3_base();
  translate([0, 0, s_inner_h]) s3_lid();
}
if (piece == "view_board") case_in() stand_in();
echo(stand = [W, D, H], fm1_part = right ? seam : W - seam, dock = right ? W - seam : seam);
