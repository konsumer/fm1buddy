// A flat desk stand for the M-VAVE FM-1 and fm1buddy, side by side, sunk into one low slab with rounded edges, so the
// top is one face. The FM-1 sits flush in its pocket; fm1buddy's board (no case) sits on posts in its own, under a top
// plate with a window just bigger than its screen's glass, the glass flush with the top. Along the back, under flush
// covers, a channel for the cables: the FM-1's ports (all on its back) open into it, and the board's USB-C and its
// OTG adapter (the power splitter) reach it, so the cable between them lies in there; holes in the back let the
// charger's and the audio cable out. Lift the FM-1's cover off for its power switch, fm1buddy's plate for the
// adapter and the SD card. Holes underneath push the FM-1 and the board (with the plate) up and out. Printed without
// supports, flat side down, in two parts that slide together on dovetails (or one, on a big enough bed), and the
// covers:
//
//   fm1     the FM-1's part
//   dock    fm1buddy's
//   whole   both in one piece (about 240 to 320 mm wide)
//   covers  the FM-1's channel cover and fm1buddy's plate (top side down)
//
//   side    where fm1buddy is: "right" or "left" of the FM-1
//   screen  "portrait" (its USB-C at the top, by the channel; the firmware's portrait mode) or "landscape" (USB-C
//           toward the FM-1, or the outside on the left)
//   plug    the plugs in the FM-1 (its USB-C and audio), which set how deep the channel behind it is: "straight"
//           (ordinary plugs), "right-angle" (L-shaped ones) or "flat" (the thin right-angle ones with a flat cable):
//           the smaller the plugs, the slimmer the strip along the back
//   adapter the OTG adapter in fm1buddy's USB-C: "straight" (most: a dongle or a short cable) or "right-angle"
//   hub     a USB hub's board, in a bay behind the channel: its size, across, front to back and tall, sockets and
//           all ([0, 0, 0]: none); the stand gets deeper by it. Its upstream cable goes through the channel to the
//           adapter, and the FM-1's into it (for recovery, move the FM-1's plug to the adapter: under the same cover)
//   hub_face where its sockets face: "back" (out of a slot in the back, to plug into from outside) or "inside" (into
//           the channel, under the cover: the plugs need the channel's room in front of them, so straight plugs, and
//           the cables go out the holes in the back)
//   board   the CYD-S3: "2.8", "3.5" or "4" (and battery: the case file's settings, its sizes too)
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
hub = [0, 0, 0];      // a USB hub's board, across, front to back, tall (0: none)
hub_face = "back";    // [back, inside]
fm = [161.5, 96.5];   // the FM-1, across and front to back
fm_t = 18;            // its body (without the knobs): measure yours, it sits flush
fm_fit = 0.5;         // around it
fm_proud = 0;         // how far it stands over the top (0: flush)
fm_depth = fm_t - fm_proud;
glass_proud = 0;      // how far the board's glass stands over the top (0: flush)
// how far a plug reaches out of its port, by kind: the cable channel along the back, behind the FM-1 (a longer dock
// leaves more in front of the FM-1, to rest a hand on), and past the board's USB-C end, for the adapter in it
PLUGS = [["straight", 30], ["right-angle", 16], ["flat", 11]];
plug_i = search([plug], PLUGS)[0];
adapter_i = search([adapter], PLUGS)[0];
channel = PLUGS[plug_i][1];
usb_room = PLUGS[adapter_i][1];

/* [Shape] */
rim = 7;         // around it all
between = 12;    // between the FM-1 and the board (the parts' seam is in the middle)
floor_b = 2.4;   // under the pockets and the channel, at least
round_r = 7;     // the corners
edge = 1.2;      // the top edges' chamfer
board_fit = 0.4; // around the board
win_fit = 0.3;   // around its glass, in the plate's window
cover_t = 2.5;   // the covers and the plate
ledge = 2.5;     // what they lie on
cover_fit = 0.2;
dove_fit = 0.2;
foot_d = 8.5;    // rubber feet under it (8 mm)
hole = [14, 9];  // the cables' holes out of the back
adapter_w = 24;  // the adapter's way from the board's USB-C to the channel
hub_fit = 0.5;   // around the hub's board
hub_wall = 2;    // in front of its sockets, out the back
hub_lip = 2.5;   // under the slot they come out of (its board stands on the floor, against it)

part = "none";  // (the case's: nothing of its own)

// -------------------------------------------------------------------------------------------- sizes ---
assert(side == "right" || side == "left", "side: \"right\" or \"left\"");
assert(screen == "portrait" || screen == "landscape", "screen: \"portrait\" or \"landscape\"");
assert(plug_i != [], "plug: \"straight\", \"right-angle\" or \"flat\"");
assert(adapter_i != [], "adapter: \"straight\" or \"right-angle\"");
assert(hub_face == "back" || hub_face == "inside", "hub_face: \"back\" or \"inside\"");
portrait = screen == "portrait";
has_hub = hub.x > 0 && hub.y > 0 && hub.z > 0;
right = side == "right";

// the board, from its glass's top down to its pocket's floor (under it: its tallest parts, and the battery)
B = S3 + [2, 2] * board_fit;
board_depth = S3_FRONT - glass_proud + PCB + s_bz;
H = max(fm_depth, board_depth) + floor_b;
pcb_top = H + glass_proud - S3_FRONT;
pcb_bot = pcb_top - PCB;
b_floor = pcb_bot - s_bz;
usb_z = pcb_bot - S3_USB.y / 2;
assert(S3_FRONT - glass_proud - cover_t >= clear + 0.6, "the plate is too thick for the glass");
assert(!has_hub || hub.z <= H - cover_t - floor_b, str("the hub is too tall: up to ", H - cover_t - floor_b, " mm"));

// across, from the left: the FM-1 and the dock (in landscape, the adapter's room at the board's USB-C end: its left)
FM = [fm.x + 2 * fm_fit, fm.y + 2 * fm_fit];
POCKET = portrait ? [B.y, B.x] : B;
dock_w = POCKET.x + (portrait ? 0 : usb_room);
fm_x = right ? rim : rim + dock_w + between;
dock_x = right ? rim + FM.x + between : rim;
seam = right ? dock_x - between / 2 : fm_x - between / 2;
W = 2 * rim + FM.x + between + dock_w;
case_x = dock_x + (portrait ? 0 : usb_room);

// front to back: the board's pocket from the front; the channel at the back, the FM-1 just in front of it
dock_len = POCKET.y + (portrait ? usb_room : channel);
inner = max(dock_len, FM.y + channel);
ch0 = rim + inner - channel;  // the channel's front (behind the dock)
ch1 = ch0 + channel;          // its back
// behind the channel: the hub's bay (open to the channel), and the back wall (thin, by its sockets out the back)
HUB = [hub.x + 2 * hub_fit, hub.y + 2 * hub_fit];
back = has_hub ? HUB.y + (hub_face == "back" ? hub_wall : rim) : rim;
D = ch1 + back;
fm_y = rim + inner - FM.y - channel;
fm_back = fm_y + FM.y;
case_y = rim;

// across: the hole for the FM-1's cables away from the dock, the hub between it and the FM-1's dock side
fm_hole = fm_x + FM.x * (right ? 0.25 : 0.75);
hub_room = FM.x * 0.75 - hole.x / 2 - 3;  // from beside that hole to the FM-1's other end
hub_x = right ? fm_hole + hole.x / 2 + 3 + (hub_room - HUB.x) / 2 : fm_hole - hole.x / 2 - 3 - (hub_room + HUB.x) / 2;
assert(!has_hub || HUB.x <= hub_room, str("the hub is too long: up to ", hub_room - 2 * hub_fit, " mm"));
hub_slot = HUB.x - 2 * (hub_fit + 1.5);  // its sockets' slot, out the back (a lip each side holds it)

// the board's own x, y on the stand. Landscape: as it is. Portrait: turned a quarter, its USB-C end (x = 0) at the
// back
o_board = [case_x + board_fit, portrait ? case_y + POCKET.y - board_fit : case_y + board_fit];
function on_board(p) = portrait ? [o_board.x + p.y, o_board.y - p.x] : o_board + p;
module board_at() {
  translate([o_board.x, o_board.y, 0]) rotate([0, 0, portrait ? -90 : 0]) children();
}
USB = on_board([0, S3_USB.x]);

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

// the SD card's notch, by its socket (a fingernail pushes the card): the board's own x, y
module sd_notch() {
  sd_side() translate([S3_SD - 8, S3.y - 1]) square([16, 1 + board_fit + 3]);
}

// the adapter's way, from the board's USB-C end to the channel
module adapter_way() {
  if (portrait) translate([USB.x - adapter_w / 2, case_y + POCKET.y - 1]) square([adapter_w, ch0 - case_y - POCKET.y + 2]);
  else translate([dock_x, USB.y - adapter_w / 2]) square([case_x - dock_x + 1, ch0 - USB.y + adapter_w / 2 + 1]);
}

module cuts() {
  // the FM-1, open at the back to the channel, and a hole underneath to push it up by
  pocket([fm_x, fm_y], [FM.x, ch0 + channel - fm_y], fm_depth, 4);
  translate([fm_x + FM.x / 2, fm_y + FM.y / 2, -1]) cylinder(d = 24, h = H);
  // the board, and a hole under it to push it up by (and the plate with it)
  pocket([case_x, case_y], POCKET, H - b_floor, 1);
  translate([case_x + POCKET.x / 2, case_y + POCKET.y / 2, -1]) cylinder(d = 16, h = H);
  // BOOT and RESET, for a paperclip from underneath
  if (button_holes) board_at() for (b = S3_BTN) translate([b.x + 0.4, b.y, -1]) cylinder(d = 2.4, h = H);
  // the SD card, from its socket's level up
  translate([0, 0, pcb_bot - 3]) linear_extrude(H) board_at() sd_notch();
  // the adapter's way, down to the USB-C's plug
  translate([0, 0, max(floor_b, usb_z - 5)]) linear_extrude(H) adapter_way();
  // the channel, across the back, and the covers' recess over it all
  translate([rim, ch0, floor_b]) linear_extrude(H) offset(2) offset(-2) square([W - 2 * rim, channel]);
  translate([0, 0, H - cover_t]) linear_extrude(H) cover_shape();
  // holes out of the back for the cables: behind the FM-1, and behind the dock
  for (x = [fm_hole, dock_x + dock_w / 2]) translate([x - hole.x / 2, ch1 - 1, floor_b]) rotate([90, 0, 0]) mirror([0, 0, 1]) linear_extrude(back + 2) slot(hole.x, hole.y, 2);
  // the hub's bay, and its sockets' slot out of the back (up through the top: the cover closes it)
  if (has_hub) {
    translate([hub_x, ch1 - 1, floor_b]) cube([HUB.x, HUB.y + 1, H]);
    if (hub_face == "back") translate([hub_x + (HUB.x - hub_slot) / 2, D - hub_wall - 1, floor_b + hub_lip]) cube([hub_slot, hub_wall + 2, H]);
  }
}

// what holds the hub back when its sockets are plugged into from the back: a post at each end of its bay's front
module hub_stops() {
  if (has_hub && hub_face == "back") for (x = [hub_x, hub_x + HUB.x - 3]) translate([x, ch1 - 3, floor_b - 1]) cube([3, 3, H - cover_t - floor_b + 1]);
}

// what the covers cover (with what they lie on around it): the channel, behind the FM-1, the adapter's way and the
// board; not the FM-1, which comes up to its edges
module cover_shape() {
  intersection() {
    square([W, D]);  // (over the hub's slot, it's the back's top edge)
    cover_area();
  }
}

module cover_area() {
  difference() {
    offset(ledge) union() {
      translate([rim, ch0]) square([W - 2 * rim, channel]);
      if (has_hub) translate([hub_x, ch1 - 1]) square([HUB.x, hub_face == "back" ? D - ch1 + 1 : HUB.y + 1]);
      translate([fm_x, fm_back]) square([FM.x, ch0 + channel - fm_back]);
      adapter_way();
      translate([case_x, case_y]) square(POCKET);
      board_at() sd_notch();
    }
    translate([fm_x, fm_y]) square([FM.x, FM.y]);
  }
}

// posts under the board, pegs in its holes
module board_posts() {
  board_at() translate([0, 0, b_floor - 1]) pegs(S3_HOLES, s_bz + 1, 5.4, 2.7, PCB - clear);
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
  hub_stops();
  board_posts();
}

// --------------------------------------------------------------------------------------------- parts ---
// dovetails across the seam, from the FM-1's part into the dock's: the dock goes down onto them from above (they're
// open underneath, closed at the top)
dove = [7, 10, 3.5];  // neck, flare, how far
dove_y = [max(fm_y, case_y) + 12, min(fm_back, ch0) - 12];
module dovetails(f = 0, h = H - cover_t - 1) {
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

// the covers, each side of the seam (where they meet, a gap), as they lie: the FM-1's, and fm1buddy's plate, with a
// window for the glass and posts that hold the board down at its holes
module covers_in() {
  for (fm_side = [true, false]) half_cover(fm_side) intersection() {
    slab();  // (the top's chamfer, where a cover reaches the back)
    difference() {
      union() {
        translate([0, 0, H - cover_t]) linear_extrude(cover_t) offset(-cover_fit) cover_shape();
        board_at() for (p = S3_HOLES) translate([p.x, p.y, pcb_top + clear]) cylinder(d = 4.6, h = H - cover_t - pcb_top - clear + eps);
      }
      board_at() translate([S3_GLASS[0] - win_fit, -win_fit, pcb_top]) cube([S3_GLASS[1] + 2 * win_fit, S3.y + 2 * win_fit, H]);
    }
  }
}

module half_cover(fm_side) {
  left_side = fm_side == right;
  intersection() {
    children();
    translate([left_side ? -1 : seam + cover_fit, -1, -1]) cube([left_side ? seam - cover_fit + 1 : W - seam, D + 2, H + 2]);
  }
}

// ------------------------------------------------------------------------------------------ previews ---
// a hub's board, its sockets out of the slot or into the channel
module hub_in() {
  if (has_hub) translate([hub_x + hub_fit, ch1 + hub_fit, floor_b]) {
    color("#1f5f3a") cube([hub.x, hub.y, 1.6]);
    color("#c9ccd2") for (i = [0:3]) translate([hub.x / 2 + (i - 1.5) * hub.x / 4 - 6.5, hub_face == "back" ? hub.y - 14 : 0, 1.6]) cube([13, 14, min(hub.z - 1.6, 6.5)]);
  }
}

module fm1() {
  translate([fm_x + fm_fit, fm_y + fm_fit, H - fm_depth]) {
    color("#1c1c1f") linear_extrude(fm_t) offset(4) offset(-4) square(fm);
    color("#2b2b30") for (i = [0:3]) translate([fm.x - 25 - i * 18.2, fm.y - 18, fm_t]) cylinder(d = 14, h = 10);
    color("#2b2b30") for (p = [[14, fm.y - 14], [31, fm.y - 14], [14, fm.y - 31], [31, fm.y - 31]]) translate([p.x, p.y, fm_t]) cylinder(d = 13, h = 10);
    color("#334") translate([47, fm.y - 48, fm_t - 0.5]) cube([38, 38, 1]);
  }
}

// the board in its pocket
module board_in() {
  board_at() translate([0, 0, b_floor]) stand_in();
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
  board_in();
  hub_in();
}
// the preview's pieces one at a time, for the installer page's 3D view
if (piece == "view_covers") covers_in();
if (piece == "view_fm1") fm1();
if (piece == "view_board") board_in();
if (piece == "view_hub") hub_in();
echo(stand = [W, D, H], fm1_part = right ? seam : W - seam, dock = right ? W - seam : seam);
