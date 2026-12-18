![Satchel/OS](hb-classic-banner.svg)

# Satchel/OS

**Officially Awesome!** Satchel/OS is listed under its former name, Pico/OS, in [Awesome PicoCalc’s Community Projects](https://github.com/jblanked/awesome-pico-calc#community-projects).

Independent of ClockworkPi and Raspberry Pi.

Satchel/OS turns the Clockwork PicoCalc into a small, self-contained computer. You can write a BASIC program, edit notes, manage files and play games directly on the handheld. It boots into RASH (Ratel Shell), with output on both the LCD and the USB serial console.

[Download Satchel/OS](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/latest) · [Installation](docs/INSTALL.md) · [User guide](docs/USER_GUIDE.md) · [Programming guide](docs/PROGRAMMING_GUIDE.md)

[4.0.0 release notes and known limitations](docs/release-4.0/RELEASE-NOTES.md) · [3.2.1 notes](docs/release-3.2/3.2.1.md)

Version 4.0 is the final feature release. Future updates are limited to necessary corrections, reliability, compatibility and security fixes.

## What's included

- **Programming** — BASIC, Tiny C, Forth and HB PILOT, plus support for native applications.
- **Files and editing** — A full-screen text editor, a file browser that opens documents by type, and a list of the six most recent documents.
- **Shell** — Command history, tab completion, built-in help, cooperative jobs and reminders.
- **Burrows Micro** — Keyboard-operated desktop, launcher and file browser; type `startx` to open it.
- **Storage** — Cancellable directory copies and integrity checks, verified trash/restore and document snapshots.
- **Pico 2 W networking** — Wi-Fi, network time, HB Link and a remote shell.
- **RP2350 media** — MP3 audio and silent SMJ video playback on Pico 2 and Pico 2 W.

## Getting started

Download the UF2 that matches the Raspberry Pi board inside your PicoCalc. Choose the file ending in `_pico.uf2`, `_pico2.uf2` or `_pico2w.uf2`. Hold **BOOTSEL** while connecting USB, then copy the UF2 to the drive that appears. The board reboots automatically.

Satchel/OS boots without a microSD card. Use a FAT16 or FAT32 card to save files and settings. The release includes an optional [SD starter pack](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/latest/download/sd_starter_pack.zip).

## A first session

At the prompt, type `help` to list commands or `palette` to search by name. With a card installed, try `edit -f /NOTES.TXT`. Type a few lines, press **Ctrl+S** to save, then **Ctrl+X** to return to the shell. Use `recent` to reopen the note or `browse` to find it on the card.

Use `prefs` to change display and editor settings or enable [draft recovery](docs/CHANGELOG.md). If a session ends unexpectedly, use `resume` to review the draft before saving it.

[Command reference](docs/COMMANDS.md) · [PicoCalc boot checks](docs/qualification/3.1.0-sd-boot.md) · [Contributing](docs/CONTRIBUTING.md)

[GPL-3.0-only](LICENSE). Earlier MIT grants and third-party licenses remain in effect. See the [legacy license](LICENSE-MIT-LEGACY).
