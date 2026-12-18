# Satchel/OS 4.0 User Guide

This is a guide for someone who has just unpacked a Clockwork PicoCalc
and wants to use it as a small computer. No programming experience, Linux
knowledge or build tools are required to follow the first few sections.

## What can I do with it?

Satchel/OS is a small operating system for the PicoCalc's keyboard, LCD
and Raspberry Pi Pico-family microcontroller. It starts in RASH (Ratel
Shell), a place to type commands. It also has built-in menus, a keyboard-driven
desktop called Burrows Micro, a text editor and several small applications.
It works offline; Wi-Fi is optional on the Pico 2 W.

A few ways to use the handheld:

| I want to… | Start with |
| --- | --- |
| Keep a notebook, shopping list or ideas | `notes` or `edit -f /IDEAS.TXT` |
| Keep track of errands and projects | `todo`, `planner`, `organizer` |
| Record field observations or a daily log | `journal` |
| Find or read files on an SD card | `browse`, `recent`, `open` |
| Do arithmetic or time a task | `calc 12*12`, `stopwatch`, `pomodoro` |
| Learn programming away from a larger computer | `basic`, `pilot -demo`, `samples` |
| Draw pixel art or take a break | `paint`, `sprite`, `games` |
| Use menus instead of remembering commands | `home`, `dashboard`, `startx` |

This is not a replacement for a desktop PC or smartphone. There is no
general-purpose web browser, office suite, cloud synchronization or
desktop-application compatibility. It is best suited to small text files,
personal organization, learning, simple calculation and experiments.
You can use it without an Internet connection or another computer once
the firmware and card are ready.

## Contents

- [1. Install Satchel/OS](#1-install-satchelos)
- [2. Find your way around](#2-find-your-way-around)
- [3. Write and save your first note](#3-write-and-save-your-first-note)
- [4. Make a daily organizer](#4-make-a-daily-organizer)
- [5. Work with files and folders](#5-work-with-files-and-folders)
- [6. Everyday tools and preferences](#6-everyday-tools-and-preferences)
- [7. Write your first program](#7-write-your-first-program)
- [8. Connect to Wi-Fi (Pico 2 W)](#8-connect-to-wi-fi-pico-2-w)
- [9. Keep your work safe](#9-keep-your-work-safe)
- [10. Solve common problems](#10-solve-common-problems)
- [Where to go next](#where-to-go-next)

## 1. Install Satchel/OS

If Satchel/OS 4.0.0 is already installed, skip to section 2.

You need the PicoCalc with a supported Raspberry Pi board, a data-capable
USB cable, and a computer to copy the firmware. An SD card is needed for
saved files and settings. Identify the board **inside** the PicoCalc
before downloading anything.

| Board inside the PicoCalc | Released firmware file | Wi-Fi |
| --- | --- | --- |
| Raspberry Pi Pico (RP2040) | `SatchelOS_v4.0.0_pico.uf2` | No |
| Raspberry Pi Pico 2 (RP2350) | `SatchelOS_v4.0.0_pico2.uf2` | No |
| Raspberry Pi Pico 2 W (RP2350) | `SatchelOS_v4.0.0_pico2w.uf2` | Yes |

The original Pico W is not one of these three targets. Do not choose a
file merely because its name looks similar.

1. Save any work in RAM, back up the card to your computer, and keep a copy
   of the firmware you are replacing. Flashing changes the board's firmware.
2. Open the [4.0.0 release page](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/tag/v4.0.0).
   Download the one UF2 file that matches your board, plus `SHA256SUMS`.
   Compare the SHA-256 of the downloaded file with its named entry in the
   manifest before copying it. On macOS, use `shasum -a 256 FILENAME.uf2`;
   on Linux, use `sha256sum FILENAME.uf2` (substitute the actual filename).
   Stop if the hashes differ. You do not need the source archive or a compiler.
3. Disconnect the PicoCalc from USB. Hold the Pico board's **BOOTSEL**
   button while connecting its USB data port to the computer. Release
   BOOTSEL when the removable boot drive appears.
4. Copy the matching UF2 onto that drive. Wait while it writes and the
   board restarts automatically. Do not erase the entire flash.
5. Prepare an SD card with a single FAT16 or FAT32 filesystem.
   **Formatting erases files**, so back it up first. exFAT is not supported.
   The optional `sd_starter_pack.zip` contains starter files; extract it
   separately on your computer and copy only the files you want, without
   replacing your own files. Safely eject the card from the computer.
6. With power off, insert the card and start the PicoCalc. At the shell,
   type `version` and press Enter. It should identify version 4.0.0.
   Enter `mount` and then `ls` to check storage. The card may already have
   mounted automatically.

The Pico 2 W release was checked on physical hardware, including flash and
rollback and an eight-hour passive monitor; Pico and Pico 2 passed build,
size and UF2 checks, not equivalent physical testing. Boot without a card
is designed to work, but was not separately qualified on the released image.
See the [release notes](release-4.0/RELEASE-NOTES.md) for limitations and
rollback, or [installation and development setup](INSTALL.md) for building
the firmware yourself.

## 2. Find your way around

On startup, the prompt ends in `>`. Type a command at this prompt and
press Enter. The system runs the command and usually returns to the
prompt. In the examples below, type each line separately; do not type
the surrounding code fences or the prompt itself. The examples assume
a mounted card with no files of the same name.

Try these commands:

```text
version
help
home
```

In Home, move the selection using the arrow keys, press Enter to open it,
and press Esc to go back. Try `dashboard` from the shell for an overview
of the device and common tools. Its games menu opens with G. Q or Esc
returns one level. For the desktop interface:

```text
startx
```

In Burrows Micro, use arrows and Enter to select, **B** to browse files,
**H** for the launcher, **Tab** to reopen a recent app, and **Esc** to
return to the shell. Reopening an app starts it again; it does not preserve
unsaved edits or arbitrary state. Save your work before leaving an app.

| At the shell | What it does |
| --- | --- |
| Up / Down | Recall previous commands |
| Tab | Complete a command or file path; press again to cycle |
| Ctrl+U | Clear the current command line |
| Ctrl+L | Redraw the display |
| Ctrl+C | Cancel the current command line or interrupt many tools |
| `palette` or Ctrl+G | Search for a command; select with Enter, then add any arguments and press Enter again |
| `help -k edit` | Search help for editing-related commands |
| `man TOPIC` | Read a help topic (replace TOPIC with the topic name) |

For interactive tools, follow the keys shown in the footer; not every
app uses the same exit key. If a list says MORE, Space advances a page.

## 3. Write and save your first note

Think of the PicoCalc as an electronic pocket notebook. Let's make a
file called IDEAS.TXT in the card's top-level directory (the root).

```text
edit -f /IDEAS.TXT
```

Type a few lines, for example:

```text
My PicoCalc notebook
Things to try: BASIC, a daily planner, and pixel art.
```

Press **Ctrl+S** to save, then **Ctrl+X** to exit. A star next to the
filename indicates unsaved changes. If you try to exit a changed file,
the editor asks whether to discard edits; choose N to return and save.

Back at the prompt:

```text
cat /IDEAS.TXT
recent
```

The first command prints your text and the second opens a list of
recently used documents. Choose the file with the arrow keys and Enter.
You can also type `open /IDEAS.TXT` to read it (Q exits the reader),
or `edit -f /IDEAS.TXT` to change it again. The ordinary `notes`
command opens the built-in note pad.

The full-screen editor is for the handheld LCD. Over USB serial use
the line editor, `edit /IDEAS.TXT`, and its displayed commands.
The full-screen editor supports ASCII text and files up to 4 KiB on
Pico or 8 KiB on Pico 2 and Pico 2 W. Keep larger notes divided into
several small files rather than one long document.

## 4. Make a daily organizer

These apps store their data on the SD card. Launch `organizer` to see
tasks, planner, journal, habits and bookmarks together. Press N, T, P,
J, U or M to open the corresponding app; Q returns to the shell.
Several of these tools are command-based: typing the app name lists
its recorded items and available subcommands.

### Keep a task list

```text
todo add Pick up batteries
todo add Water the plants
todo
```

The list shows numbered items and checkboxes. When you finish a task,
use `todo done N`, replacing N with its number in the current list
(for example, `todo done 1` if batteries is item 1). Run `todo` again
to check it. `todo undo N` marks a task incomplete, `todo next` shows
the next open task, and `todo del N` removes an item. Check item numbers
before changing anything.

### Set the clock and plan an appointment

The software clock may be wrong after power-off. Type `date` to check.
To set it manually, type the actual date and time in the format
`date YYYY-MM-DD HH:MM:SS`; for instance:

```text
date 2026-12-17 09:30:00
planner add 2026-12-17 Library visit
planner today
planner next
```

Replace the sample date and time with your own. On Pico 2 W you can
instead use `ntp` after connecting to Wi-Fi; network time is UTC.
Check the system date, especially around midnight. The clock screen's
display offset is temporary and is not a substitute for setting the
system clock. `planner` lists dated items and `planner remind` displays
today's entries when the clock is set; this is not a calendar alarm
service or synchronized calendar.

### Keep a journal and a habit

After checking the clock, try:

```text
journal add Tried the first Satchel notebook today
journal today
habits add Reading
habits done Reading
habits
```

The journal stores a dated entry. The habit tracker records daily
completions and streaks; repeat the completion command on the next day
after setting the correct clock. You can also supply a date explicitly
to the journal or habit completion command.

For a frequently used file, create a bookmark:

```text
bookmarks add ideas /IDEAS.TXT
bookmarks open ideas
```

That opens the note according to its file type. Use `bookmarks`
to see saved shortcuts. The organizer and bookmarks are local, not
encrypted personal databases; keep sensitive information elsewhere.

## 5. Work with files and folders

A folder groups related files. A path starting with `/` begins at the
root of the card; a path without it begins in your current folder.
Make a folder for experiments:

```text
mkdir /WORK
cd /WORK
pwd
edit -f HELLO.TXT
```

Type a short message, save with Ctrl+S and exit with Ctrl+X. Then try:

```text
ls
cp HELLO.TXT COPY.TXT
cat COPY.TXT
cd /
browse /WORK
```

If WORK or a destination already exists, choose a fresh name instead of
overwriting an existing document. The copy command refuses an existing
destination. In the browser, use the arrows to select a file, Enter to
open, E to edit text, N to create a new file, M to make a folder, and
Q to quit. Press ? for the browser's key list. V opens read-only.
A document such as a script or program is opened as data, not executed.

Use `trash /WORK/COPY.TXT` to move only your practice copy to the
trash, and `ls /TRASH` to inspect it. To restore it, use
`restore COPY.TXT /WORK/COPY.TXT` if COPY.TXT is the actual trash
entry name; use the name shown by the listing if it was renamed.
Unlike `rm`, trash provides a recovery path for an ordinary SD file.
It cannot trash directories or RAM files.

The `ram:` volume is temporary storage. Its contents disappear on
restart; copy anything important from it to the SD card before shutting
down. For larger files, use the reader rather than the in-memory editor.

## 6. Everyday tools and preferences

Try the calculator from the prompt:

```text
calc 12*12
```

It should display 144. `clock` shows the time, `stopwatch` measures
elapsed time (Space starts/stops, R resets, Q exits), and `pomodoro`
runs a 25-minute work period followed by a 5-minute break by default.

For a reminder in one minute, use `remind 60 Check tea`, then `jobs`
to see its status. Delivery waits for shell polling, so an active app
can delay it. Pending reminders disappear on reboot. Do not rely on
them for safety-critical alerts.

Enter `prefs` to adjust the backlight, editor line numbers, theme or
file preview. Arrow keys move, Enter cycles an option, and **Save and
close** writes the changes. Esc or Q discards them. To try a light
background, use `theme paper`. `sysmon` shows battery and uptime
(Q exits).

For something more creative, run `paint`: arrows move, Space toggles
drawing, P changes colour, S saves, Q exits. Give a new filename when
saving. Try `sprite` to draw small icons, or `games` for a break.

## 7. Write your first program

You can write a program directly on the handheld. Start with BASIC,
a small integer-based language. Open a **new** file:

```text
edit -f /WORK/COUNT.BAS
```

If you skipped section 5, create /WORK first. Type these lines in the
editor, including the line numbers:

```basic
10 PRINT "HELLO"
20 FOR A = 1 TO 5
30 PRINT A
40 NEXT A
50 END
```

Press Ctrl+S to save. Ctrl+R runs a copy of the editor buffer using the
language selected by the filename extension; return to editing after
the program finishes. You should see HELLO followed by 1 through 5.
Change 5 to 10 on line 20 and try Ctrl+R again. Save the change if you
want to keep it. Ctrl+X leaves the editor.

To run the saved program again from RASH:

```text
basic /WORK/COUNT.BAS
```

BASIC supports line numbers, variables, loops and simple decisions, but
is integer-only with single-letter numeric variables. It is not a full
desktop BASIC. `samples` lists or writes built-in sample programs;
`pilot -demo` tries HB PILOT. Satchel/OS also has Tiny C and Forth.
Use the [programming guide](PROGRAMMING_GUIDE.md) for language syntax,
interpreters, debugging and other experiments. `open` reads a program
without executing it; only run programs you understand and trust.

## 8. Connect to Wi-Fi (Pico 2 W)

This is optional, and applies only to the Pico 2 W build. You can use
the organizer, editor, games and programming tools without a network.

```text
wifi scan
wifi once
```

Choose your own network and supply the requested credentials. The
`once` option does not remember the network. Use `wifi connect` instead
to save a connection in the onboard vault. Then try:

```text
wifi status
ifconfig
ntp
date
```

A successful connection gives the device a local IP address; NTP attempts
to synchronize the clock to UTC. `dns example.com` tests name resolution.
Use `wifi disconnect` when done. For more networking commands, see the
[network section of the user reference](USER_REFERENCE.md#12-network-commands-pico-2w-only).

The network tools can fetch text and files, not render ordinary websites.
HTTPS and the package manager require a valid clock and suitable trusted
CA certificate; see the reference for setup. Do not bypass certificate
verification. Telnet and device relay/file-sharing tools should be used
only on trusted networks with non-sensitive data. Saved Wi-Fi credentials
are encrypted in flash, but the key is on the same device; this is not
protection against physical flash extraction or untrusted native programs.

## 9. Keep your work safe

Save often. FAT16/FAT32 storage is not journaled by the released firmware;
an interruption during a write can still leave damaged data.

- **Copy important files to another computer or card.** A backup folder
  on the same card will not protect against card failure or loss.
- Use `backup create` to make an on-card directory snapshot, then copy
  the backup off the card. `backup list` inspects it; `backup restore`
  adds missing files without overwriting existing ones. It does not
  back up the onboard Wi-Fi vault.
- Before editing a saved note, use `snapshot save /IDEAS.TXT`.
  `snapshot list /IDEAS.TXT` lists versions; for example,
  `snapshot restore /IDEAS.TXT 1 /IDEAS-OLD.TXT` restores version 1 to a
  new file if it exists. Snapshots are local to the card.
- Use `prefs` to opt in to SD draft recovery if useful. It saves a
  plaintext checkpoint after five idle seconds; some recent edits can
  still be lost. `resume` lets you review a pending draft before saving.
  Leave this disabled for sensitive files.
- Exit applications, save your files and copy any needed RAM files to SD.
  From the shell, use `shutdown` to flush state, blank the display and
  halt the CPU before switching power off. Remove the card only after
  writes have finished and it has been unmounted or the device shut down.

A practical daily routine is to check the clock and organizer, review
tasks, write a short note or journal entry, save, and shut down. Periodically
copy the card's important documents to another device.

## 10. Solve common problems

| Symptom | Try this |
| --- | --- |
| Firmware boot drive does not appear | Check the USB data cable and that BOOTSEL is held when connecting the board. |
| No prompt after flashing | Confirm the board model and matching UF2, then see the release rollback instructions. |
| Storage commands fail | Check card insertion, FAT16/FAT32 formatting and try `mount`. `sdcheck` checks SD geometry without writing; `sdcheck full` reads files without repairing them. Back up before attempting repairs elsewhere. |
| Can't find a saved file | Run `pwd`, `ls`, `recent list` or `browse /`; use absolute paths. |
| Editor refuses a file | Check its size; use the reader for larger files or divide text into smaller documents on another computer. |
| Editor or menu seems stuck | Follow the screen's exit instructions; try Ctrl+C at the shell or in an interruptible program. Save if possible before rebooting. |
| Display went dim | Press a key to wake it; check `power` and `prefs`. |
| Keys stop responding | The earlier intermittent keyboard issue has no established cause. If available, use the USB serial console to run `kbdtest` and `sysinfo`. Save work before restarting if possible. |
| Wi-Fi unavailable | Only Pico 2 W is supported; run `wifi status`, reconnect to your own network and check the clock for HTTPS. |
| Today's planner or habit date is wrong | Run `date` and set the clock or synchronize via NTP; network time is UTC. |

Report problems with your board model, `version`, what you were doing,
the error message, and storage/network state if relevant. Never include
Wi-Fi passwords or private document contents in a public issue.

## Where to go next

- [Technical guide](TECHNICAL_REFERENCE.md): firmware architecture, interfaces,
  build process, resource limits and qualification evidence.
- [User reference](USER_REFERENCE.md): file tools, settings, every built-in
  app, networking, serial transfer, hardware workbench and their limits.
- [Command reference](COMMANDS.md) and [quick reference](QUICK_REFERENCE.md):
  look up syntax once you know which tool you want.
- [Programming guide](PROGRAMMING_GUIDE.md): learn BASIC, Tiny C, Forth
  and HB PILOT.
- [Tutorial](TUTORIAL.md): additional hands-on exercises.
- [Release notes](release-4.0/RELEASE-NOTES.md): installation and rollback,
  hardware evidence and known limitations.
- [Installation and development setup](INSTALL.md): build firmware from source.
