# Satchel/OS User Reference

This reference describes the detailed operation of RASH (Ratel Shell) and the built-in apps. New users should begin with the [User guide](USER_GUIDE.md), which includes installation and practical walkthroughs.

## 1. What Satchel/OS Is

Satchel/OS is a compact shell environment for PicoCalc-class hardware using RP2040 (Pico), RP2350 (Pico 2), and RP2350 + CYW43 (Pico 2W) boards. It is designed to make the device feel like a tiny portable workstation with:

- a text shell
- mirrored LCD and serial output
- an SD-card-backed filesystem
- built-in productivity tools
- lightweight creative tools and games
- small programming environments for BASIC and Tiny C

## 2. First Things to Know

When the firmware boots, you arrive at the command prompt.

Useful shell behavior:

- Up and Down browse history
- `Tab` completes command names and file paths; press it again to cycle
  through the candidates
- `Ctrl-U` clears the current line
- `Ctrl-L` redraws the screen
- `Ctrl-C` cancels the current line or exits many interactive tools
- `help` and `man` show built-in documentation
- `help -k KEYWORD` searches command names and groups

Advanced shell features:

- **Command chaining**: separate commands with `;` to run several on one line (e.g. `mount ; ls`)
- **Output redirection**: `cmd > FILE` writes output to a file, `cmd >> FILE` appends
- **Quoted arguments**: wrap an argument in double quotes to preserve spaces (e.g. `echo "hello world"`)
- **Alias expansion**: aliases expand automatically up to 8 levels deep
- **Key repeat**: holding a key generates repeated keystrokes after a short delay

## 3. Essential System Commands

| Command | What it does |
| --- | --- |
| `help` | Show the command overview |
| `man TOPIC` | Show a deeper help page |
| `history` | Show or replay recent commands |
| `alias` | Create a persistent shortcut command |
| `unalias` | Remove a saved alias |
| `uname` | Show platform details |
| `uptime` | Show time since boot |
| `sysinfo` | Show heap, stack high-water, open-handle, SD and battery diagnostics |
| `battery` | Report battery state when available |
| `backlight N` | Set keyboard backlight from 0 to 255 |
| `clear` | Clear the display and console |
| `echo TEXT` | Print text to the console |
| `reboot` | Restart the device |

## 4. Working with Files and Storage

Insert the microSD card before power-on. Satchel/OS attempts to mount it
automatically, retrying transient errors up to twice. Use `dmesg` to
see the attempt number and the last initialization step. If the card was
inserted after startup or the automatic mount failed, run:

```text
mount
```

`sdcheck` checks card initialization, sector 0 and mounted FAT geometry.
Use `sdcheck full` to read every file to its recorded size. A dot marks
progress every five seconds. Esc or Ctrl-C cancels the scan. Directories
deeper than 16 levels stop the scan with an error. `sdinfo`
shows mounted filesystem geometry and capacity. Neither command repairs or
writes to the card.

### Back up and restore user data

```text
backup create
backup list
backup restore
```

By default, backups are stored in `/BACKUP` as a directory snapshot. Choose
another directory to create a separate backup. A format marker identifies
the backup version. Restore adds only files missing from the root and never
replaces existing files. Copy the backup directory to another device for
protection against SD-card failure. Any legacy `/WIFI.CFG` is included and may contain readable credentials. The onboard vault is not included.

### Keep document snapshots

```text
snapshot save NOTES.TXT
snapshot list NOTES.TXT
snapshot restore NOTES.TXT 1 /NOTES-COPY.TXT
snapshot delete NOTES.TXT 1
```

Snapshots are kept under `/SNAPSHOTS` using the document path, for example
`/NOTES.TXT` versions live in `/SNAPSHOTS/NOTES.TXT/0001.SNP`. Each save is
compared byte-for-byte before it is kept. Restore copies a snapshot to a new
destination and refuses an existing destination; the snapshot itself stays
available. Up to 32 snapshots are kept per file. Directories, RAM files and
paths too long for the snapshot directory are refused.

Common file commands:

- `ls` or `dir` to list files
- `cd` to change directory
- `pwd` to print the current path
- `cat FILE` to display a text file
- `touch FILE` to create an empty file
- `write FILE TEXT` to replace a file with text
- `mkdir DIR` to create a directory
- `rm PATH` to remove a file or empty directory
- `cp [-r] SRC DST` to copy files or recursively copy directories. Long names
  are preserved, existing destinations are refused, and cancelling or failing
  a copy removes the partial destination.
- `trash FILE` moves one SD file into `/TRASH` with a free name (adding `~N`
  when needed), verifies the copy byte-for-byte, and only then removes the
  source. `restore NAME DEST` copies the trash entry to a new destination and
  removes the trash entry only after verification. Directories and the RAM
  volume are not supported; `ls /TRASH` shows stored entries.
- `snapshot save FILE`, `snapshot list FILE`, `snapshot restore FILE ID DEST`
  and `snapshot delete FILE ID` keep verified per-file copies under
  `/SNAPSHOTS`. Restore never overwrites an existing destination and the
  snapshot remains available; up to 32 snapshots are kept per file.
- `mv SRC DST` to move or rename files
- Add a `ram:` prefix to either side to use the in-memory disk: `cp /NOTES.TXT ram:NOTES.TXT`
  and `cp ram:NOTES.TXT /NOTES2.TXT` work in both directions. Existing destinations are
  never replaced; remove the destination first.
- `rename OLD NEW` to rename a file in the same directory
- `stat FILE` for quick file details
- `tree` for a recursive directory view
- `du` for directory size totals
- `df` for a quick capacity check. After about one second it stops between
  sector reads and reports only total capacity if the scan is incomplete.
- `df full` for exact used and free space. Progress appears once per second.
  Press Q, Esc or Ctrl+C to stop between reads.
- append `| more` to long output when you want paging on the LCD

Text processing commands:

- `grep [-n] [-e] PATTERN FILE` to search file contents (`-n` shows line numbers, `-e` forces regex)
- `sort [-r] [-n] FILE` to sort lines (`-r` reverse, `-n` numeric order)
- `find [PATH] [-name PATTERN] [-type f|d]` to find files or directories
- `head [-n NUM] FILE` to show the first N lines
- `tail [-n NUM] FILE` to show the last N lines
- `cut [-d CHAR] [-f NUM] FILE` to extract fields
- `wc FILE` for line, word, and byte counts
- `rev FILE` to reverse each line
- `seq N` to print numbers 1 through N
- `od FILE` for octal/hex dump
- `hexdump FILE` for hex + ASCII dump

## 5. Interactive File Tools

### System preferences

Run `prefs`. Move with the arrows or J and K. Enter cycles through the
choices for theme, backlight, editor line numbers, file preview, text
handling and recent documents. Choose **Save and close** to write the
settings to the SD card. Press Q or Esc to discard changes. The existing
`settings` command shows the saved options and paths.

### Editor recovery

In `prefs`, enable **SD draft copy** and choose **Save and close**.
It starts off. For one boot, `resume on` and `resume off` override the
saved preference. Reopen the full-screen editor after changing this option.

After five idle seconds with unsaved changes, the editor writes a checkpoint
to `/HBEDIT.SES`. The original stays untouched. The checkpoint contains
plaintext, the absolute path, cursor position and line ending style. Keep
recovery off for sensitive files. Use a trusted card. The checksum detects
corruption but cannot authenticate a card.

- `resume status` reports a draft or a saved position.
- `resume` opens the draft for review or reopens the last saved document at
  its cursor position. Check the path before Ctrl+S, especially if another
  device edited the original. Ctrl+X then Y discards the draft.
- `resume clear` removes the valid checkpoint, including any unsaved text.

Only one full-screen editor session is kept. A pending draft blocks another
document from taking its slot. Saving or closing a clean file records its
path and position. The shell announces a pending draft on boot. Edits after
the most recent checkpoint can be lost. Turning recovery off does not erase
a previous checkpoint.

### Clipboard and command search

**Ctrl+G** at the shell or `palette` opens command search. Type part of a
command, move with arrows or Ctrl+P and Ctrl+N, and press Enter to put the
name at the prompt. A selection replaces the current input. Review it and
add arguments before pressing Enter again. Esc cancels.

The clipboard holds 256 bytes in RAM. **Ctrl+Y** copies the command line
or current editor line. **Ctrl+K** cuts from the shell cursor to the end
or cuts an editor line. **Ctrl+V** pastes in the shell, the editor and
shared line prompts. Ctrl+U also pastes in the editor. Command-line paste
converts control characters to spaces and refuses an overlong insertion.
`clip` shows the length. Use `clip show`, `clip set TEXT` and `clip clear`
to inspect, replace or clear it. Shell commands can enter history.

### Power controls

Run `power` for battery, backlight and shell idle settings. The default
`power normal` dims after 60 seconds and starts the screensaver after 180.
`power save` uses 15 and 45 seconds. `power off` disables these timers
until another mode is selected or the board restarts. It leaves the board
running. Waking restores the previous brightness. The shell samples battery
level on the single-core configuration and warns at 15 percent or below
while unplugged. The idle timers apply at the shell prompt.

### Opening documents

Use `open /NOTES.TXT` or select a file in the browser and press Enter.
File bookmarks such as `bookmarks add notes /NOTES.TXT` use the same rules.
Use an absolute path to distinguish a file from an app command.
Opening a file never runs its contents. Press V in the browser for read-only
access regardless of the editor preference.

| Extensions | Default action |
| --- | --- |
| TXT, BAS, C, H, MD, CFG, INI, FTH, PIL, CSV, SH, LOG, JSON, ASM | Text reader. Use `settings set text edit` for the full-screen editor |
| BIN, MAPP, BITE, UF2, ELF, BMP, PNG, WAV, ZIP, JPG, JPEG, GIF, PDF, GZ | Read-only hex viewer |
| MP3, SMJ | Audio or silent MJPEG on Pico 2 and Pico 2 W. Use trusted files only. |
| Other names, including files without an extension | Text reader |

Use `settings set text read` to restore the reader. Files larger than the
editor buffer open in the reader. In the reader, Space advances a page,
A returns to the beginning, H switches between hex and text, and Q exits.
The reader displays printable ASCII and substitutes dots for other bytes.

### Recent documents

Run `recent` for the menu or `recent list` for numbered paths over serial.
Use `recent 1` to reopen the newest entry. The list holds up to six distinct
paths from the reader and full-screen editor. Existing files are recorded
when opened and new files after saving. Browser paths can use FAT aliases.
The list is held in RAM and resets on restart or settings reload.

Use `recent clear` to empty the list or `settings set recent off` to clear
and disable it. Use `settings set recent on` to enable it again. This option
does not change the shell's separate command history.

### File browser

Run:

```text
browse
```

Use it to move around the SD card, inspect files, and open content quickly.
Long file names are shown and preserved; the browser works with either the
long name or the generated 8.3 alias, so editing, viewing, and deleting
work with either name.

The lower pane previews the highlighted entry: a directory summary, or the
first few lines of a text file with name and size. Only a small bounded
read is performed, so large files open instantly. Keys are listed in the
footer bar.

Run `browse` for the current directory or `browse /apps` for a specific one.
The header shows the page number and total pages. Each page holds up to 64
entries in card order. Within a page, folders come first and names are sorted
alphabetically. Press **?** for the key list.

| Keys | Action |
| --- | --- |
| Up and Down or K and J | Move within the current page |
| Left and Right or [ and ] | Previous and next page |
| Enter or U | Open the selection or go up one directory |
| E or X | Open the text or hex editor |
| N or M | Create a file or folder |
| D | Request deletion with confirmation |
| P | Hide or show the preview for this session |
| R or Q | Refresh or quit |

Use `settings set preview off` to start with 18 rows and skip reading file
previews. Use `settings set preview on` to restore the 12-row list with a
preview. Both settings are stored on the SD card.

### Text editor

Use `edit -f /NOTES.TXT` to open the full-screen editor on the PicoCalc LCD.
In the file browser, highlight a text file and press **E**. Press **N** to
create an empty file. Existing names are refused. Use `edit /NOTES.TXT`
for the original line editor over serial or on the handheld.

| Keys | Action |
| --- | --- |
| Arrows, Ctrl+A, Ctrl+E | Move, start of line, end of line |
| Ctrl+S | Save to the current path |
| Ctrl+R | Run by file extension, then return to editing |
| Ctrl+X, Esc | Exit. Press Y to discard unsaved edits or N to return |
| Ctrl+W, Enter | Find text, wrapping at the end |
| Ctrl+G | Find next |
| Ctrl+K, Ctrl+U | Cut a line up to 256 bytes and paste it |
| Ctrl+Z | Undo the last edit. Press again to redo |
| Ctrl+O | Switch insert and overwrite modes |
| Ctrl+L | Toggle line numbers for this session |
| Ctrl+D | Delete the character under the cursor |

Use `settings set numbers off` or `settings set numbers on` to save the
line-number default. A star in the title marks unsaved changes. The cursor
position is shown as line and column. Long lines scroll horizontally.
Ctrl+R runs a copy of the buffer. Use `.bas` for BASIC, `.fth` or
`.forth` for Forth, `.pil` or `.pilot` for HB PILOT and `.tc` for Tiny C.
Other suffixes default to Tiny C. The editor writes the file only on save.

In the line editor, `list` colors numbers, quoted strings, common keywords,
PILOT command prefixes and comments. Run the buffer with `run basic`,
`run forth`, `run pilot` or `run tcc`. Plain `run` retains Tiny C.
Use `step` with the same language choices. At each pause press Enter to
advance, C then Enter to continue or Q then Enter to stop. BASIC stops at
program lines, PILOT at instructions, Forth at top-level words and Tiny C
at complete top-level statements or blocks. A dirty `quit` offers save,
discard or cancel. `quit!` discards edits immediately.

From RASH use `services on` to allow scheduled reminders, pending clock
synchronization and cooperative copies to advance while the editor waits
for input. This setting is off at boot. `services off` restores shell-only
polling. A save or automatic draft write can invalidate a pending copy.

The screen editor accepts ASCII text with tabs and consistent LF or CRLF
endings. Tabs occupy one cell. The saved file including line endings must
fit in 4 KiB on Pico or 8 KiB on Pico 2 and Pico 2 W. If a save fails,
the buffer stays open. The screen editor draws on the LCD only.

### Hex editor

Run:

```text
hexedit /FILE.BIN
```

Use it to inspect or patch files at the byte level. The `find` subcommand searches for hex byte sequences within the file.

## 6. Personal Productivity Apps

Satchel/OS includes several persistent apps backed by files on the SD card.

### Organizer dashboard

```text
organizer
```

Shows today's task and planner load, journal activity, habit completions
and saved bookmarks. Press N, T, P, J, U or M to open notes, tasks,
planner, journal, habits or bookmarks; Q returns to the shell.
`organizer tasks` (or planner, journal, habits, bookmarks, notes) opens
one app directly.

### Notes

```text
notes
```

Opens the default notes file in the built-in editor.

### Todo list

```text
todo
```

Use it to manage simple tasks and keep a portable to-do list.

### Planner

```text
planner
```

Stores dated agenda items and helps you review upcoming events.

`planner export [FILE]` writes `YYYY-MM-DD|TEXT` records, defaulting to
`/PLANNER-EXPORT.TXT`. `planner import FILE` validates and merges records
from that format, skips duplicates, and leaves existing entries intact.
Malformed records and overlong entries are rejected. When the clock has
been set or synchronized, today's entries are shown once at startup; use
`planner remind` to show them again.

### Journal

```text
journal
```

Keeps dated journal entries for logs, thoughts, or field notes.

### Habits

```text
habits
```

Tracks recurring routines and completion counts. The habits tracker maintains current and best streaks for consecutive daily completions.

### Bookmarks

```text
bookmarks
```

Saves favorite files, paths, and launch targets for quick access. Each bookmark stores the current working directory at creation time so relative paths work correctly when opened later.

### Settings

```text
settings
set backlight 180
```

Settings persist across boots and can control behavior such as defaults and startup preferences.

## 7. Launchers and Status Views

### Home launcher

```text
home
```

A simple menu for jumping into the most common tools.

### HB PILOT

Run `pilot -demo` for a built-in example, or open HB PILOT from Home.
At the `pilot` prompt enter one line at a time.

```text
T:WHAT IS YOUR NAME?
A:$A
T:HELLO $A
E:
/RUN
```

Use /LIST, /DROP, /NEW and /QUIT. Interactive programs live in RAM until
exit. Run an existing text file with `pilot FILE`. The native 1.0.1 dialect
supports 24 lines of 63 characters, numeric variables from 00 to 99,
14-character strings, 16 nested calls and 4,096 execution steps.

### Dashboard

```text
dashboard
```

Files and organizer apps appear on the left, tools and apps on the right.
Battery and uptime appear below the device name. Press the bracketed
letter to open an app directly, or use the arrows and Enter. Left and
Right switch columns on the same row. G opens a separate Games menu.
Use Up and Down with Enter or press 1 through 6. Esc, Ctrl-X or Q goes
back one level, from Games to the dashboard or from there to the shell.

Tasks, Planner, Journal, Habits, Bookmarks and Samples stay on screen.
At the MORE prompt, Space advances a page and Enter advances one line.
Press Q, Esc or Ctrl-X to return to the dashboard.

### System monitor

```text
sysmon
```

Shows battery state, charge, uptime, working directory and screen size.
R refreshes, D opens the dashboard and Q returns to the shell.

### Clock, stopwatch and timer

```text
clock
stopwatch
pomodoro [work] [break]
```

`clock` shows system time in 24-hour format with the weekday and date.
On Pico 2 W, press N to synchronize the system clock to UTC over Wi-Fi.
A saved time can be stale after power-off. Use Left/Right for hour offsets
and Up/Down for 15-minute adjustments. This display offset lasts until reboot.
C opens the displayed month. Q or Esc exits. Use `uptime` for elapsed time.
`stopwatch` (also `timer`) shows elapsed time; Space starts or stops,
L records a lap, R resets and Q quits. The last six laps stay on screen.
`pomodoro` alternates work and break phases (25 and 5 minutes by default),
shows the remaining time, flashes the backlight at each change and quits
on Q. These tools never modify files.

## 8. Creative and Fun Tools

### Paint

```text
paint
```

A 16-color pixel-art editor. On Pico 2 / Pico 2 W the canvas is 304 × 208 pixels. Arrows move the brush; Space toggles drawing; P cycles colors; + and - adjust brush size (1–15 pixels); E toggles the eraser; C clears; S saves; L loads; Q exits. Use a new filename when saving. Older monochrome and HBP16 drawings load into the canvas. Packed HBP4B drawings from the earlier 304 × 224 candidate are clipped at the bottom.

### Sprite editor

```text
sprite [FILE]
```

An indexed-colour 16x16 editor that shares the `paint` palette; index 0 is
the background. Use the arrow keys or W/A/S/D to move, Space to paint,
X to erase, and 0-9 or `[` `]` to choose a colour. U and Y undo and redo
(eight steps); C clears the canvas.

P saves and L loads. Leave the prompt blank to keep the current file
(default `/SPRITE.TXT`). A monochrome sprite is written as the legacy
16-line `#`/`.` text format; other canvases are saved with an `HBS1`
header and 16 hexadecimal rows. Both formats load, and an invalid file is
refused without changing the canvas.

E exports a C header for BITE SDK applications, by default `/SPRITE.H`,
containing the palette and 256 pixel indices. Exporting never overwrites
the sprite file itself.

### Terminal mode

```text
terminal
```

Switches into a raw terminal view for direct character interaction.

### Games pack

```text
games
snake
dice 2 6
coin 5
guess
```

These commands provide quick play sessions and simple demos. Snake maintains a persistent high score saved to the SD card.

## 9. Calculator and Scripting

### Calculator

```text
calc 2+2*8
```

Useful for quick arithmetic from the shell.

### Script runner

```text
script /AUTOEXEC.SH
. /AUTOEXEC.SH
```

Scripts run line by line through the normal shell parser, so variables,
aliases, `;`/`&&`/`||`, redirection, pipes, `$((...))`, and wildcards all
work. Lines beginning with `#` are comments, and script lines are not added
to the interactive history. Nested scripts are supported up to four levels.

Example `/DEMO.SH`:

```text
# comments and blank lines are ignored
set COUNT=3
echo "Count is $COUNT"
echo "2 + 3 * 4 = $((2+3*4))"
read -p "Your name: " NAME
echo "Hello, $NAME"
ls *.BAS
```

### Wildcards, `read`, and `which`

```text
rm *.TXT              # runs rm once per matching file
read -p "Name: " NAME # read a line into a variable
which ls              # shell/app/alias/file lookup
expr 6*7              # integer expression result
```

Only the first wildcard argument on a line is expanded; the directory part
may not contain wildcards. Matches are capped at 16 per command.

### Pipelines and text tools

```text
ls | grep TXT
cat /NOTES.TXT | wc
cat /NOTES.TXT | tr a-z A-Z
sed s/foo/bar/g /NOTES.TXT
md /README.MD
```

Pipeline stages exchange data through bounded 4 KB RAM buffers. `| more` keeps the streaming pager so large outputs
are not limited by that buffer. Commands that accept a file also accept `-`,
or no file argument, to read the upstream stage. `tr` supports ranges and
escapes (`tr a-z A-Z`, `tr -d \r`); `sed` supports literal substitution with
an optional `g` flag.

### Startup profile and prompt

Create `/PROFILE.CFG` to run commands at boot, before the first prompt:

```text
alias ll ls
set PROMPT='[%t %b%%] %c> '
```

`PROMPT` supports `%c` (current directory), `%t` (time), `%b` (battery
percent), `%w` (WiFi state), and `%%`. The default prompt shows the
working directory in the theme accent colour with a muted `>` separator,
and a red `!` marker when the previous command failed.

### Themes, status bar, and menus

`theme` lists the built-in palettes; `theme NAME` applies one and saves it:

```text
theme            # list palettes (current one marked *)
theme noir       # neutral dark, teal accent (default)
theme paper      # light background
theme green      # classic phosphor
```

Available: `noir`, `paper`, `green`, `amber`, `cyan`, `blue`, `matrix`,
`white`, `dark`, `high-contrast`.

Colours are semantic, so every screen follows the theme: text, muted
text, accent, success, warning, error, borders, panels, selection bar,
and the status bar. The status bar shows SD mount state, WiFi, an
eight-cell battery gauge with charge level (red under 15 %, green while
charging), the working directory (or a transient notification), and the
clock.

`home` opens a full-screen launcher driven by the same selection widget
(up/down move, Enter select, Esc back) used by other menus.

### Samples

```text
samples
```

Lists or writes bundled example programs for exploration and learning.

## 10. BASIC

Start BASIC with:

```text
basic
```

Or run a stored program:

```text
basic /HELLO.BAS
```

BASIC supports:

- line-numbered program editing
- `RUN`, `LIST`, and `NEW`
- `PRINT` with quoted text and expressions, joined by `;` (no gap) or
  `,` (one space); a trailing separator keeps the line open
- `LET`, `INPUT`, and single-letter integer variables
- `IF ... THEN ... ELSE`, including `THEN <line>` jumps
- `FOR ... NEXT`
- `GOSUB` and `RETURN`
- `CLS`, `GOTO`, `END`, and `STOP`
- `RANDOMIZE [seed]`, plus `RND` (0-32767) and `TIMER` (seconds) in
  expressions
- `WAIT MS` to pause, and the hardware statements `GPIO`, `PWM`, and
  `I2CDETECT` (see the Hardware Workbench section)

This BASIC is integer-only. It has no arrays, string variables or
floating-point values, so the bundled samples use single-letter integer
variables. Every bundled sample runs on the host test harness.

Example:

```text
10 FOR A = 1 TO 3
20 PRINT A
30 NEXT A
RUN
```

## 11. Tiny C

Start Tiny C with:

```text
tcc
```

Or run a saved file:

```text
tcc /TEST.TC
```

Tiny C supports integer-oriented experiments such as:

- variable declarations
- small arrays, including `a[i]` and `a[j + 1]` expressions
- arithmetic, bitwise, shift (`<<`, `>>`) and `~` operations
- `if` statements
- `while` and `for (init; cond; step)` loops
- braced `{ ... }` blocks, including nested blocks
- `break` and `continue`
- `print`, `puts`, `vars`, and `clear`

Example:

```text
int n = 5;
print(n);
n = n + 1;
vars
```

Separate several statements on one line with `;`; semicolons inside a
`for (...)` header, a braced block or a string literal are left alone.
Statements and braced blocks may span several lines. File diagnostics
name the failing line. A loop stops after 1024 iterations, and Ctrl-C
interrupts a running loop. Every bundled Tiny C sample runs on the host
test harness.

To try changes without saving, open the file in an editor and run the
buffer directly: `run` in the line editor, or Ctrl+R in the full-screen
editor. The buffer is executed in memory and the card copy is unchanged
until you save.

## 12. Network Commands (Pico 2W Only)

If you are running the Pico 2W firmware build, the following WiFi and network commands are available.
Saved networks use AES-256-GCM authenticated encryption in onboard flash, with the key stored on the same device. This reduces exposure through the SD card but does not protect against full flash extraction or untrusted native code. Legacy /WIFI.CFG is migrated when possible; old cards, deleted sectors and backups may still contain readable passwords.

### Connect to WiFi

```text
wifi scan
wifi connect
```

You will be prompted for the SSID and password. Use `wifi once` for an unsaved connection, `wifi saved` to list remembered networks, and `wifi vault-reset` to erase the vault after confirmation. Once connected, the device has a full TCP/IP stack.

`wifi diag on` enables a verbose connection trace on the serial console for troubleshooting. It is off by default and never prints the SSID, password, or saved credentials; use `wifi diag off` to quiet it again.

### Check connection status

```text
wifi status
ifconfig
```

### Useful network tools

| Command | What it does |
| --- | --- |
| `ping HOST` | Send ICMP echo requests to a host |
| `dns HOSTNAME` | Resolve a hostname to an IP address |
| `ntp` | Synchronise time from an NTP server |
| `fetch URL` | HTTP GET or verified HTTPS GET and display the response body |
| `wget URL FILE` | HTTP GET or verified HTTPS GET and save the response |
| `weather LOCATION` | Fetch weather data for a location |
| `irc` | Minimal IRC client |
| `telnet HOST [PORT]` | Minimal telnet client |
| `netstat` | Show network connection status |

### Disconnect

```text
wifi disconnect
```

### Install packages with mpkg

`mpkg` installs verified `.bite` modules, themes, and scripts from a
repository you trust. It needs a PEM certificate authority at `/CA.CRT` and a
valid clock, because every transfer is certificate-verified HTTPS.

```text
ntp                                        # set the clock first
mpkg repo https://example.org/index.json   # saved in /MPKG.CFG
mpkg update                                # cache the index in /apps/repo.json
mpkg list
mpkg info hello
mpkg install hello
mpkg upgrade --all
mpkg verify                                # re-hash everything installed
mpkg remove hello
```

In `mpkg list`, a `*` marks an installed package and `+` marks one with a
newer version available. Every artifact is checked against the SHA-256 in the
index before it is written, so a truncated or tampered download is rejected
and nothing is installed. The package manager is not present in the RP2040 or
plain Pico 2 images.

### User themes

Drop `NAME.thm` files into `/themes` and they appear in `theme` alongside the
built-in palettes:

```text
theme          # list everything available
theme ocean    # apply a card-loaded palette
```

A theme file is a list of `role = RRGGBB` lines. Roles are `bg`, `text`,
`muted`, `accent`, `success`, `warning`, `error`, `border`, `panel`,
`panel_text`, `select_bg`, `select_text`, `status_bg`, and `status_text`.
Omitted roles inherit from the `noir` palette. The starter pack includes
`OCEAN.THM` and `AMBER.THM` as examples.

## 13. Hardware Workbench

The workbench turns the PicoCalc into a pocket diagnostic tool. All of it is
available from the shell, and the pin tools are also callable from BASIC and
Forth.

### Serial terminal

```text
term                  # UART1 on GP4/GP5 at 115200 baud
term -b 9600 -e       # 9600 baud, local echo
term -p usb           # use the USB-CDC port instead
term -l /TERM.LOG     # append the raw session to the SD card
```

`term` is a real VT100/ANSI screen: cursor addressing, colours, scroll
regions, and full-screen apps from routers, switches, and Linux boxes render
correctly. Leave the terminal with **Shift+Esc (Brk)**, **Ctrl-X**, **Ctrl-]**, or **Esc then Enter**.
Press Esc twice to send a literal Escape, or Esc then Space to cancel.
With UART1 selected, Ctrl-X from the host console also exits.
Ctrl-C goes to the remote device. The dashboard enables local echo so
typed characters are visible. The shell command `term` defaults to echo off. The bottom row shows the
port, baud rate, and whether logging is on.

### Pin map and availability

```text
hw pins
```

This prints which driver owns each GPIO, the pins that are free, and where a
new UART, I2C, or SPI instance can be placed. On the base Pico and Pico 2 you
have GP2-GP5, GP8, GP9, GP20, GP21, GP24, GP25, GP28, and GP29 to play with;
Pico 2 W gives up GP24, GP25, and GP29 to the radio.

### GPIO, PWM, and I2C

```text
gpio list                # free pins
gpio mode 5 out          # claim GP5 as an output
gpio 5 high              # drive it high
gpio read 5              # sample any pin
gpio pull 9 up           # internal pull-up
gpio free 5              # release it again

pwm 5 1000 50            # 1 kHz square wave at 50% on GP5
pwm 5 10                 # change the duty cycle
pwm 5 off                # stop

i2cdetect                # scan I2C0 (GP8/GP9)
i2cdetect --bus 1 0x50-0x5f
```

Pins that belong to the display, storage, keyboard, audio, radio, or the
serial console are refused; add `--force` when you really mean it.

### File transfer

```text
xmodem recv /LOGS/ROUTER.CFG -p uart1
xmodem send /NOTES.TXT -p usb
ymodem send /CFG.BIN
ymodem recv
```

Both protocols stream directly to and from the card, so file size is limited
by the SD card rather than RAM. YMODEM carries the file name and size, so
`ymodem recv` needs no argument and does not leave block padding on the end.

### From BASIC and Forth

```basic
10 GPIO 5, 1
20 PRINT GPIO READ 5
30 PWM 5, 1000, 50
40 I2CDETECT
```

```forth
1 5 gpio!         \ value pin --
5 gpio@ .         \ pin -- value
50 1000 5 pwm!    \ duty freq pin --
i2cdetect
```

## 14. Additional Shell Commands

These smaller built-in commands are useful in scripts and day-to-day work:

| Command | What it does |
| --- | --- |
| `echo TEXT` | Print text to the console |
| `sleep N` | Pause for N seconds |
| `clock` | Show the current time |
| `cal` | Show a calendar |
| `id` | Show the current user identity |
| `basename PATH` | Print the filename part of a path |
| `dirname PATH` | Print the directory part of a path |
| `sdinfo` | Show SD card hardware status |
| `sdread LBA` | Read a raw SD block (debugging) |
| `sdcheck` | Check card and FAT geometry. Add `full` to read every file |
| `true` / `false` | Return success or failure (for scripts) |
| `read NAME` | Read a line into a shell variable |
| `which CMD` | Locate a command, alias, or file |
| `expr EXPR` | Evaluate an integer expression |

## 15. Suggested Daily Workflow

A practical device-first session often looks like this:

1. boot the device
2. run `mount`
3. check `dashboard`
4. open `notes`, `todo`, or `planner`
5. browse files with `browse`
6. edit scripts or text with `edit`
7. use `calc`, `basic`, or `tcc` for quick work

## 16. If Something Fails

- run `mount` again if storage commands stop working
- use `pwd` and `ls` to confirm your location
- use `help fs` or `man TOPIC` for syntax reminders
- reboot if an interactive tool becomes unresponsive

## 17. Current Limitations

- Utilities focus on compact embedded behavior rather than full desktop compatibility
- Interactive language support is integer-oriented and intentionally small
- Some commands do not yet support every flag found in larger Unix systems
- Long file names are readable, listed by `ls` and `browse`, usable in
  paths, and preserved when files are created, renamed, or replaced
  on-device. A unique 8.3 alias is generated alongside each long name.
- `edit` accepts files that fit its RAM buffer (8 KiB on RP2350, 4 KiB on
  RP2040) and lines up to 95 characters; larger files are refused rather
  than truncated
- `hexedit` opens files larger than its buffer view-only and disables saving
- `edit` and `paint` save by streaming, so the file size is not limited by
  the editor buffer
- Pipelines support up to 4 stages, and intermediate output is capped at
  4 KiB per stage
- Script lines are limited to 255 characters; longer lines are truncated
  with a warning
- Maximum file size for in-memory operations is limited by available RAM
- Interrupted SD writes can still leave unreferenced clusters or mismatched
  FAT copies in this firmware. A bounded before-image recovery-log prototype
  exists only in host tests and is not integrated into mount or file writes.
  Remove a card only when no write is in progress, and keep a second copy of
  important files.
- Document snapshots keep up to 32 copies per SD file under `/SNAPSHOTS`
  mirroring the source path. Directories, RAM files, paths too long for the
  snapshot store and restoring onto an existing destination are refused.

### Shell reminders

Enter `remind 300 Check tea` for a reminder in five minutes.
Use `jobs` or `ps` to see the remaining time and job number. To cancel
job 2, enter `kill 2`. The shell accepts eight pending reminders, each
with 1 to 86,400 seconds and up to 47 bytes of text.

Reminders appear on the display and serial console. Delivery waits until
the shell is polling and the previous notice has cleared. A running app
can delay a reminder. A reboot clears the queue.

## More on 4.0

At the RASH prompt type `startx`. Use B to browse files, H for the launcher, Tab for recent apps and Esc to return. The [4.0 test notes](release-4.0/RELEASE-NOTES.md) cover cooperative jobs, running editor buffers, media conversion, board compatibility, installation and rollback.
