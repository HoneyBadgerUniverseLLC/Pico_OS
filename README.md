![Satchel/OS](hb-classic-banner.svg)

# Satchel/OS 4.0.0

Released December 17, 2026. Independent of ClockworkPi and Raspberry Pi.

Satchel/OS turns the Clockwork PicoCalc into a small, self-contained computer. You can write a BASIC program, edit notes, manage files and play games directly on the handheld. It boots into RASH (Ratel Shell), with output on both the LCD and the USB serial console.

[Download 4.0.0](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/tag/v4.0.0) · [Start here: User guide](docs/USER_GUIDE.md) · [Installation and development](docs/INSTALL.md) · [Programming guide](docs/PROGRAMMING_GUIDE.md) · [Technical guide](docs/TECHNICAL_REFERENCE.md)

[Release notes and known limitations](docs/release-4.0/RELEASE-NOTES.md) · [Qualification results](docs/release-4.0/GOLDEN-QUALIFICATION.md) · [Previous 3.2.1 release](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/tag/v3.2.1)

Satchel/OS is now in maintenance mode. Future updates are limited to bug fixes and necessary reliability, compatibility and security corrections. The released Pico 2 W firmware passed physical flash, rollback and an eight-hour passive hardware monitor; Pico and Pico 2 passed build, size and UF2 checks only.

## What's included

- **Programming** — BASIC, Tiny C, Forth and HB PILOT, plus support for native applications.
- **Files and editing** — A full-screen text editor, a file browser that opens documents by type, and a list of the six most recent documents.
- **Shell** — Command history, tab completion, built-in help, cooperative jobs and reminders.
- **Burrows Micro** — Keyboard-operated desktop, launcher and file browser; type `startx` to open it.
- **Storage** — Cancellable directory copies and integrity checks, verified trash/restore and document snapshots.
- **Pico 2 W networking** — Wi-Fi, network time, HB Link and a remote shell.
- **RP2350 media** — MP3 audio and silent SMJ video playback on Pico 2 and Pico 2 W.

## Getting started

New to PicoCalc? The [user guide](docs/USER_GUIDE.md) walks through installing the firmware, writing and saving a note, using the organizer, managing files, programming in BASIC and protecting your work. The [user reference](docs/USER_REFERENCE.md) covers detailed commands, apps and limitations.

Download the UF2 that matches the Raspberry Pi board inside your PicoCalc. Choose the file ending in `_pico.uf2`, `_pico2.uf2` or `_pico2w.uf2`. Hold **BOOTSEL** while connecting USB, then copy the UF2 to the drive that appears. The board reboots automatically.

Satchel/OS is designed to boot without a microSD card; this was not separately qualified on the released image. Use a FAT16 or FAT32 card to save files and settings. The release includes an optional [SD starter pack](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/download/v4.0.0/sd_starter_pack.zip).

## A first session

At the prompt, type `help` to list commands or `palette` to search by name. With a card installed, try `edit -f /NOTES.TXT`. Type a few lines, press **Ctrl+S** to save, then **Ctrl+X** to return to the shell. Use `recent` to reopen the note or `browse` to find it on the card.

Use `prefs` to change display and editor settings or enable [draft recovery](docs/CHANGELOG.md). If a session ends unexpectedly, use `resume` to review the draft before saving it.

[Command reference](docs/COMMANDS.md) · [PicoCalc boot checks](docs/qualification/3.1.0-sd-boot.md) · [Contributing](docs/CONTRIBUTING.md)

Listed under its former name, Pico/OS, in [Awesome PicoCalc](https://github.com/jblanked/awesome-pico-calc#community-projects).

Original Satchel/OS code is [GPL-3.0-only](LICENSE). Earlier MIT grants and third-party licenses remain in effect. See the [legacy license](LICENSE-MIT-LEGACY) and the separate [minimp3 CC0 notice](picocalc/src/media/LICENSE.minimp3). Firmware dependency terms remain applicable.
