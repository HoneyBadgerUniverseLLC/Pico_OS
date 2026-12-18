# Satchel/OS 4.0.0

The final feature release of Satchel/OS. RASH remains the default shell.
Future work is restricted to bug fixes and necessary reliability, security
and compatibility corrections. This release is based on 7c64346 with
the release version-label and packaging changes; the distributed UF2 files
are the exact tested release images, not a tag-triggered rebuild.

See [Qualification results](GOLDEN-QUALIFICATION.md) for evidence and limitations.

## Getting started

RASH remains the default shell. Type `startx` to open Burrows Micro. Use arrows and Enter, B for the file browser, H for the launcher, Tab to reopen recent apps and Esc to leave the desktop. Tab reopens an app from its entry point. Save edits before leaving an app. The dashboard retains its selection while an app owns the screen.

Use `services` for device status and `jobs` or `ps` for pending work. Try `remind 60 Check tea` and cancel by number with `kill ID`. A reminder is delivered when the shell regains control.

Run `bg cp /A.TXT /B.TXT` for a new file of up to 16 KiB. One SD copy can run at a time. Reads progress at the shell or while the editor waits for input after you enable `services on`. An SD write or remount invalidates an unfinished copy. The final create is synchronous. Use `fg copy` to wait, Esc to pause, `bg copy` to resume or `kill copy` to cancel before the create. For important files retain an independent backup.

The line editor runs the unsaved buffer with `run basic`, `run forth`, `run pilot` or `run tcc`. Plain `run` keeps the Tiny C default. Use `step` with the same language arguments. Enter advances, C continues and Q stops. The full-screen editor chooses BASIC, Forth, PILOT or Tiny C by filename. Use `services on` to poll jobs while waiting for editor input. Interpreter limits apply.

## Boards and measurements

| Board | Firmware text bytes | Static RAM bytes | Evidence |
| --- | ---: | ---: | --- |
| Pico | 444,676 | 185,832 | Build, size and UF2 checks |
| Pico 2 | 451,084 | 248,956 | Build, size and UF2 checks |
| Pico 2 W | 1,104,892 | 336,716 | Build, size, UF2, physical flash and eight-hour passive monitor |

On Pico 2 and Pico 2 W, open a trusted MP3 or SMJ file from the browser or use `open /DEMO.MP3`. Space pauses or resumes and Esc stops. SMJ is silent 160 × 120 MJPEG at 10 frames per second. Convert a local video with `python3 tools/media/convert.py input.mp4 DEMO.SMJ` and FFmpeg. The converter uses temporary JPEG frames and refuses to overwrite an existing output. The player does not decode MP4 containers.

On Pico 2 W, connect to Wi-Fi before `bg ntp IPv4`. Use `fg ntp` or `kill ntp`. On a trusted LAN, `hbdir HOST:PORT/h/ROOM mac` shows the Mac offer for the Pico. Use `hbget` with a separately checked digest. Use only non-sensitive files. A relay digest alone cannot authenticate a peer. The optional host queue is documented in docs/HB-LINK-APPS.md.

## Install and rollback

1. Save RAM files, back up the SD card and keep the previous matching UF2. Use a spare FAT16 or FAT32 card for tests. Preserve the original settings, documents, themes and startup files.
2. From the unpacked directory run `shasum -a 256 -c SHA256SUMS` on macOS or `sha256sum -c SHA256SUMS` on Linux. Stop on a mismatch.
3. Match the suffix to the board inside the PicoCalc. Hold BOOTSEL while connecting USB. Copy only the matching UF2 to the boot volume. Wait for the restart. Do not erase the entire flash.
4. Check `version`, `kbdtest`, `sysinfo` and `sdcheck`. Extract the optional starter pack separately and copy only wanted files. XMODEM and YMODEM receive now require an unused destination.
5. To roll back, shut down, remove the test card and repeat BOOTSEL with the previous matching firmware. Restore the corresponding SD backup before testing the prior configuration. Firmware replacement cannot recover lost SD data.

## Known limitations

- Pico 2 W ran the exact release image for an eight-hour read-only monitored
  session. The keyboard/battery issue did not recur in that session; its
  original cause is not established. Save regularly and use USB serial
  `kbdtest` if input stops.
- Original Pico and Pico 2 firmware passed build, size and UF2 checks;
  equivalent physical hardware testing was unavailable. These are not
  hardware-qualified to the same degree as Pico 2 W.
- The FAT recovery log is a disposable-image host prototype, not integrated
  into firmware. Power loss during writes can still damage data. Back up
  cards independently. Do not use irreplaceable data for fault tests.
- Eight-hour monitoring was passive, not continuous physical typing or
  repeated real-key wake. Cold/warm boot matrices were owner-observed on
  the Alpha; release image boot, flash, rollback and endurance were checked,
  but a full repeated release-image boot matrix was not instrumented.
- Extended media playback, physical keypad wake, absent-card startup,
  wireless interruption and reconnect, and physical power-cut behavior
  were not exhaustively qualified. The short synthetic media tests apply
  to an earlier Alpha. Video is silent SMJ, not native MP4 playback.
- Recent apps reopen from their entry points rather than suspending
  arbitrary state. Core 1 remains disabled.

Preserve the independent backup and previous matching 3.2.1 image.
