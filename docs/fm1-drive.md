# The FM-1's drive

fm1buddy's SD card as a USB drive for the FM-1: firmware that has the **drive switches** reads files from it, which
gives the FM-1 far more storage than its 1 MB of flash. The method, the protocol and how to add it to a firmware are
in [FM1 DRIVE](https://github.com/konsumer/fm1drive), the example firmware.

> **Status: proof of concept, not yet tried on hardware.**

## Using it

1. Install a firmware that has the switches on the FM-1 (FM1 DRIVE, for now).
2. With the FM-1 on fm1buddy as usual, open **Manager**. **Share SD card** shows only if the firmware running now answers
   that it has the switches.
3. Connect the FM-1 **straight to fm1buddy's USB-C, with no hub**, through a **USB power splitter** (a Y cable with a
   power input, a charger on it): the FM-1 gives no power on its port, and the splitter powers both whichever is the
   host. fm1buddy's battery works too, if it has one.
4. **Share SD card > Share it**. fm1buddy tells the FM-1 to be a USB host, then restarts as a USB drive (its SD card).
   Its screen says when the FM-1 has it.
5. To end it, either eject on the FM-1 (REC in FM1 DRIVE) or tap **Stop** on fm1buddy. Both go back as they were: fm1buddy
   restarts as itself, and the FM-1 becomes a USB MIDI device again (on its own, within about half a second of the drive
   going).

The card is read-only for the FM-1 meanwhile, and nothing on fm1buddy touches it.

## How fm1buddy does it

- **Detection is live, every time** ([lib/fm1core/src/fm1.cpp](../lib/fm1core/src/fm1.cpp) `fm1::watch`): after the
  FM-1 says who it is, fm1buddy sends `F0 7D 66 6D 31 64 00 F7` ("fm1d", question). A firmware with the switches answers
  `F0 7D 66 6D 31 64 7F VV F7`. Nothing is remembered: the user may change firmware at any time.
- **The switch** (`fm1::driveHost`): `F0 7D 66 6D 31 64 01 F7`. Then `hal::diskModeSet(true, true)` restarts the board
  into USB disk mode, marked as the FM-1's ([src/app/page_disk.cpp](../src/app/page_disk.cpp)).
- **The way back**: USB disk mode already ends when the host ejects the disk. The FM-1's eject (SCSI START STOP UNIT,
  eject) does that, and Stop does it from this side. Either way, the board restarts as itself, so the USB port
  disappears from the FM-1, which is its signal to be a MIDI device again.
- Reads from the card are whole runs of sectors at a time (`lib/fm1s3/src/disk_s3.cpp`), for speed.

These are the same kind of switches fm1buddy has for itself (README, "Automation options"): a SysEx to change mode,
and ejecting a disk to come back. That lets a script, or an LLM, drive the real hardware through a test.
