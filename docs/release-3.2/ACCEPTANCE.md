# 3.2 acceptance ledger

Baseline 25520d2; historical reference 88df321. Existing 3.1 host baseline:
3269 checks, zero failures, ASan/UBSan. All 158 historical registry names
and 108 historical dispatch aliases are present. The registry missed two
current aliases (packages and pkg) before the 3.2 correction.

| Gate | Status |
| --- | --- |
| Registry and command documentation | PASS: 201 names, zero missing docs |
| Bounded legacy file reads | PASS: 3285 host checks, zero failures (ASan/UBSan); 16 new checks |
| Full application parser and mutation regression coverage | PASS (host, organizer scope): parsers plus command-level mutations on the mock card |
| Sprite studio | PARTIAL: indexed canvas, formats, bounded import and undo host-tested; graphical UI needs hardware |
| Tiny C refinement | PASS (host): blocks, arrays, shifts, diagnostics, cancellation, all bundled samples and line-editor run; full-screen Ctrl+R is build-verified, hardware pending |
| BASIC programs | PASS (host): every bundled BASIC sample runs through the real interpreter |
| Forth programs | PASS (host): stack, arithmetic, definitions, comparison, emit, comments and bye |
| Organizer and dashboard | PARTIAL: daily dashboard, launcher and shared scratch arena host-tested; hardware verification pending |
| Legacy tool polish | PASS (host): keyed dashboard menu, live clock, stopwatch with laps and pomodoro countdown share the UI chrome; hardware visuals pending |
| All-target builds and hardware acceptance | PARTIAL: all three targets build from the 3.2 tree; PicoCalc hardware qualification pending |

December 13, 2026: `make test`, `make doc-consistency-check`,
`make command-registry-check`, `make format-check`, and
`git diff --check` passed on the Mac. The five organizer parsers and
serializers now live in `core/organizer.c` and are exercised directly by
`test_organizer.c`: strict numeric fields, record and field limits,
malformed records, and comment retention across rewrites. Habit dates use
real calendar arithmetic; a rewritable document whose comments exceed the
preservation pool is refused instead of overwriting the file. All 3961 host
checks pass under ASan/UBSan. `test_apps_organizer.c` drives each organizer
command through its real entry point against the in-memory FAT card: add,
complete, undo, delete and purge mutations; comment retention; field limits;
malformed input; a root-directory read failure; a refused write; and a
remount after commit. Mock SDK headers keep the firmware application source
in the host build. The sprite core is also covered: legacy and indexed
formats, bounded import, C asset export and an eight-step undo/redo ring.
The sprite studio's graphical controls have not been exercised on hardware.
Tiny C now splits top-level statements without touching semicolons inside
`for (...)` headers, braces or strings; accepts multi-line braced blocks,
array indexes such as `a[j + 1]`, shifts and unary `~`; names the source
line in file diagnostics; and stops interrupted or over-limit loops.
`test_tinyc.c` executes all eight bundled Tiny C samples through the real
interpreter. The line editor's `run`/`tcc` command and the full-screen
editor's Ctrl+R execute the current buffer through the same
`app_tinyc_source()` entry point without writing the card.
`test_app_editor.c` drives the line editor end to end, including an
unsaved append; the full-screen key path is build-verified only. The
organizer apps share one union scratch arena instead of multi-kilobyte
stack frames, and a daily dashboard summarizes tasks, planner, journal,
habits and bookmarks and launches each app. Other application modules are
not yet covered this way.

Milestone 5 polishes the legacy tools. `core/clockface.c` formats uptime,
stopwatch, countdown and battery readouts with bounded output;
`test_clockface.c` covers minute, hour and 24-hour boundaries plus small
buffers. `ui_menu_accel()` keeps arrow and Enter navigation while letting a
letter select a row, so the dashboard retains its historical shortcut keys.
The dashboard, clock, system monitor, stopwatch and pomodoro share the same
header/footer chrome and non-blocking key polling, and the stopwatch keeps
its last six laps on screen. The host suite now compiles the real
`ui/ui.c` and `app_system.c` against a virtual text LCD, so
`test_app_system.c` asserts the drawn header, live readout, lap rows and
accelerator dispatch. Visual appearance on the PicoCalc LCD is still
unverified.

BASIC qualification runs every bundled program through the real interpreter
(`test_basic.c`). Multi-part `PRINT` (quoted text and integer expressions
joined by `;` or `,`, with a trailing separator continuing the line) and
`IF ... THEN ... ELSE` were added. The four samples that relied on arrays,
string variables or floating point now use integer-only equivalents with the
same purpose. All fifteen bundled programs run without a diagnostic; the
guessing game consumes a scripted answer.

Forth qualification compiles `app_tools.c` into the host suite and runs
source files through the real interpreter (`test_forth.c`): stack operators,
arithmetic and modulus, comparison flags, colon definitions with nested
calls, `emit`, backslash comments, `bye` termination and unknown-word
reporting.

Hardware feedback after the first flash found the editors hard to leave.
Tiny C loops ran without the shell line reader and could not see Ctrl-C, the
full-screen editor ignored Esc, and a dirty line-editor `quit` required
`quit!`. Tiny C now polls the console and keypad in its loop guards, Esc
exits the screen editor with the usual discard confirmation, and `quit`
offers S save, D discard or C cancel. `test_app_editor.c` covers the three
choices and `test_tinyc.c` covers the Ctrl-C path.

On December 13, 2026 the official Arm GNU Toolchain 16.2.Rel1 built all
three firmware targets from this tree: pico 419640 text / 181072 bss,
pico2 433448 / 244700 and pico2w 1065744 / 332440. All fit the flash and
RAM budgets. `make size-gate` still reports a relative text regression for
pico2 and pico2w against the committed Mellivora-era baselines
(`reports/size-baseline-*.txt`); refreshing those baselines is an owner
decision at release candidate time. No physical device or user data was
modified. Hardware acceptance remains required.

After the Tiny C editor integration and the legacy-tool polish, the
installed official Arm GNU Toolchain 14.3.Rel1 rebuilt all three targets and
produced each UF2: pico 428020 text / 181072 bss, pico2 433628 / 244700 and
pico2w 1061604 / 332440. BSS matches the 16.2.Rel1 figures, so these changes
add no static RAM; the text difference includes the compiler change. The
16.2.Rel1 toolchain is no longer present in this environment, so the text
figures are not a like-for-like comparison. With this build `make size-gate`
flags text regressions for pico and pico2 against the committed
Mellivora-era baselines and passes pico2w; the committed size baselines
still await an owner decision.

## 3.2.0 candidate f6a9fc0

Earlier development images reported 3.1.0 and the external SDK path
bypassed patch application. Both builds below used Arm GNU 14.3.Rel1
and the same patched Pico SDK 2.3.1.

| Board | 3.1.0 text | 3.2.0 text | 3.1.0 BSS | 3.2.0 BSS |
| --- | ---: | ---: | ---: | ---: |
| Pico | 410508 | 427908 | 157180 | 181072 |
| Pico 2 | 414620 | 432692 | 204424 | 244700 |
| Pico 2 W | 1045372 | 1063460 | 292164 | 332440 |

All three fit absolute budgets and exceeded old text baselines.
The owner approved recording these 3.2.0 sizes on December 13, 2026.
All targets passed make size-gate with the existing 5% plus 2 KiB rule.
The Pico 2 W organizer union occupies 33536 bytes of BSS. The shared
file buffer replaces nine stack buffers. The alternate heap design
is archived separately.

Host checks passed (3961), as did quality-check, formatting, flasher
validation and clang-tidy 19 (warnings generated, exit 0).
Pico 2 W UF2 SHA-256
`c84002e53cd7b49c3a744a4bc9f186899762012086a464a17f87d0656fcc633c`.
Hardware testing remains open for this image. Use a disposable card for
cold boot, organizer write and reopen, legacy import, Sprite Studio,
Tiny C execution and exit controls, package loading and power cycling.
