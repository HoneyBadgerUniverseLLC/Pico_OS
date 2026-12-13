# Pico/OS 4.0 status

Baseline source: `2314311` on `development/pico-4.0.0` (the 3.2 tip
`f158365` plus the 4.0 workspace and Copilot master prompt). The keyboard
repair is local commit `7d0151f`; the volume increment is `6843dfe`. All work
stays in `/Users/daddy/Developer/Pico-OS-4.0`; no other worktree, publication,
tag or physical device was changed.

Toolchain for every firmware figure below:

- Arm GNU Toolchain 14.3.Rel1 (Build arm-14.174), `arm-none-eabi-gcc` 14.3.1
- Homebrew LLVM 19.1.7 (`clang-tidy`, `clang-format`)
- CMake 4.1.0, GNU Make 3.81, macOS
- Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`, patched by the
  root Makefile in this worktree

The version file remains `3.2.0` until candidate qualification.

The branch was published to `origin/development/pico-4.0.0` on December 13,
2026 at `491d259`; the ledger and repair commits above are included.

## Milestones

| Milestone | Status | Evidence |
| --- | --- | --- |
| Baseline host tests | PASS | `make test` at `2314311`: 4003 checks, 0 failures (ASan/UBSan) |
| Baseline all-target build | PASS | `make all-targets` at `2314311`: three ELFs and UF2s; sizes recorded below |
| Baseline size gate | PASS | `make size-gate` at `2314311`: all targets within budget and baseline tolerance |
| 3.3 keyboard reliability, host | PARTIAL | Fault-injection suite added; 4096 checks, 0 failures |
| 3.3 keyboard reliability, physical | PARTIAL | Repaired image flashed December 13; keypad input observed, battery 100%, `Keyboard: OK, 0 failed polls`; lockup endurance still open |
| 3.4 storage, volume view and copy | PARTIAL | `core/volume.c` host-tested; cross-volume `cp`/`mv` and RAM usage in `df`; no file associations, trash or recovery log yet |
| 3.5 execution and services | UNTESTED | Not started |
| 3.6 connectivity | UNTESTED | Not started |
| 3.7 development and retro | UNTESTED | Not started |
| 3.8 Burrows Micro | UNTESTED | Not started |
| 3.9 stabilization and finish | UNTESTED | Depends on the feature milestones |

## Baseline firmware size

`arm-none-eabi-size` on the `.elf` files built at `2314311`:

| Board | text | data | bss | flash (text+data) | static RAM (data+bss) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pico | 433428 | 0 | 183324 | 433428 | 183324 |
| Pico 2 | 439332 | 0 | 246952 | 439332 | 246952 |
| Pico 2 W | 1070284 | 0 | 334692 | 1070284 | 334692 |

These exceed the committed Mellivora-era text baselines but remain inside the
absolute flash/RAM budgets and the 5% + 2 KiB regression tolerance enforced by
`make size-gate`. The committed `reports/size-baseline-*.txt` files point at the
3.2 worktree build and were not rewritten; refreshing them is an owner decision
at release candidate time.

## 3.2 carryover reconciliation

The independently developed 3.2 work is already in this branch's history.
`git merge-base --is-ancestor development/pico-3.2.0 HEAD` succeeds, and
`git log f158365..development/pico-3.2.0` is empty, so no post-`f158365` 3.2
fix is waiting to be merged. The independent builds archived outside the
repository in `PicoOS-releases/3.2-hardware-test` show the progression:

| Independent build | Host checks | Feature |
| --- | ---: | --- |
| candidate | 3961 | pre-dashboard 3.2 baseline |
| `32e55c8` | 3968 | dashboard tools in two columns |
| `8704698` | 3973 | Games screen and terminal exit keys |
| `fb798b2` | 3977 | STM32 Esc, Break and Ctrl events |
| `1f94075` | 3993 | persistent dashboard reports and wrapped output |
| `5fc2468` | 3993 | incremental clock digits and Calendar hold |
| `b8c4e1a` | 3998 | wall clock and adjustable offset |
| `f158365` | 4003 | built-in HB PILOT |

### Independent branches reviewed

- `development/pico-3.2-sprite` (`107629f`) adds an opt-in `sprite -g`
  studio on the older monochrome editor. It is based on `e90133c`, which is
  in this history, but it predates and overlaps `1750cda` (12:56), the
  indexed-colour studio already present here with palette, `HBS1`
  import/export and `test_sprite.c` coverage. It was not merged: it would add
  a competing editor and a second save format that the SDK cannot consume
  directly.
- `integration/pico-3.2-heritage` (`5d99ad3`) preserves an alternate
  organizer allocation experiment explicitly for comparison. It was not
  merged.
- Other refs with commits outside this history are older release or
  maintenance lines (2.7.0, `develop/picocalc-next`, the CYW43 review).
  None is a subsequent 3.2 fix.

At `f158365`, the independent `pilot-build.log` reports 4003 host checks,
Pico 433428/183324, Pico 2 439332/246952 and Pico 2 W 1070284/334692. Those
figures match this worktree's baseline exactly, confirming the same source and
toolchain. The archived UF2s and their SHA-256 manifests are 3.2 artifacts;
they were not used for 4.0 testing. The pre-repair device image replaced on
December 13 belongs to this `f158365` family.

## Boot responsiveness

Warm reboots on the Pico 2 W reached the shell banner at 16.09, 21.29 and
22.68 s; USB re-enumerated at about 0.97 s. Wi-Fi association and DHCP ran
before the banner, so local operation depended on the radio.

Repair: saved networks now connect on the first command that needs the link
(`ping`, `ntp`, `dns`, `fetch`/`wget`, `weather`, `irc`, `telnet`, HB Link and
`mpkg`). NTP runs after a successful lazy connection when the clock is stale.
Boot no longer waits for the radio. The deferred path is compiled for all
targets; the Pico 2 W text grows by 584 bytes to 1,074,204 with unchanged BSS.
`make test` remains 4193 checks, 0 failures and `make size-gate` passes.
The image was flashed and measured: warm reboots reached the banner at
4.40, 3.87 and 3.87 s (USB at 0.23–0.98 s), with `wifi status` reporting
`not connected`. `ping 192.168.1.1` started the saved network, reached link
up at +11.3 s, returned 4/4 packets, and `wifi status` then showed
`192.168.1.232`. `ntp` set the RTC. Cold start remains untested.

## Keyboard self-test

`kbdtest` performs a bounded controller probe through the same mutex and
10 kHz bus as normal input. It reads the key and battery registers, reports
raw values and charging, and prints failed-poll and recovery counts. The
transport-health note added to `core/kbd_core.c` is covered by the host
suite. On the flashed image it reports: controller OK, key register `0x0000`
(no key), battery 100% (raw `0x640B`), 0 failed polls, 0 recoveries.

## 3.3 keyboard reliability

Reported failure: the physical keypad and battery queries stop together while
USB stays alive; a Pico reboot does not recover them; only a power cycle does.
The cause remains unproven.

The first repair moves all hardware-independent keyboard behavior out of
`kbd.c` into `core/kbd_core.c`, so the real state machine runs in the host
suite behind a fault-injecting transport double.

Implemented behavior:

- A successful controller read of zero now clears edge/repeat state. The
  controller repeats the held keycode, so a lost release event previously left
  `kbd_get_repeat()` typing forever.
- Repeat requires the controller to have confirmed the same key within
  300 ms. A dead controller or a long polling gap pauses repeat instead of
  synthesizing keystrokes.
- Each poll makes at most two transport attempts before treating the bus as
  faulted; `kbd_controller_ok()` and `kbd_controller_errors()` expose the
  result, and `sysinfo` prints it.
- Bus recovery is throttled to one attempt per 250 ms across keyboard and
  battery transfers, re-initializes the peripheral, and runs a full register
  exchange before reporting success.
- Recovery remembers the key that was down and swallows its first reports
  until a release or zero read arrives, so a reset cannot replay a keystroke.
- A failed battery read clears the charging flag instead of leaving stale
  state.
- `kbd_backlight()` reports only a brightness the panel accepted.

Host fault modes exercised by `test_kbd_core.c`: NACK, timeout, retry success,
persistent failure, throttled recovery, recovery success and failure, held
keys, lost release, zero reads, Ctrl hold/release and keycode 0xA5 events,
Ctrl+letter and Ctrl+], Esc, Break in shell and terminal modes, arrow
normalization, unsupported keycodes, long polling gaps and 32-bit tick wrap.

Not yet exercised: real I2C bus contention, watchdog servicing during a
physical lockup, backlight changes across sleep/wake, and whether the repair
clears the reported lockup. Those need the PicoCalc and a power-cycle
baseline; the failure stays open until a physical run recovers without one.

Independent 3.2 session evidence, December 13: session `76b3768c` worked in
`Pico-OS-3.2` from 13:34 to 15:12. At 15:11 its serial transcript on a
Pico 2 W running v3.1.0 (built 14:02:06) showed USB alive and the shell
prompt present, but the command line could not be typed into; `battery`
reported `Battery info unavailable`, matching the reported keypad+battery
lockup. Its `i2cdetect` scanned i2c0 (GP8/GP9), not the keyboard's i2c1
(GP6/GP7), so that scan did not exercise the failing bus. The session was
interrupted before it diagnosed the cause. Its editor and Tiny C fixes are
committed in `f158365` and already inherited here; no code from that session
is missing.

Owner report, December 13, 2026: the keyboard functions properly on hardware.

Attached-device check, same day: `/dev/cu.usbmodem112301` is a Pico 2 W
(Raspberry Pi VID 0x2e8a, RP2350 CDC PID 0x0009, serial `63809708A57E4F05`).
Before flashing, `sysinfo` reported Pico/OS v3.2.0, RP2350 + CYW43, uptime
1975 s and no `Keyboard:` health line, so that report covered the pre-repair
image.

The owner's `ok` to the proposed flash step was taken as authorization.
The repaired `PicoOS_pico2w.uf2` (SHA-256
`f2a8e901455c0d2e308569de32194905dcd5133597e433a667a780791cdb62ff`) was
written through the RP2350 BOOTSEL volume on December 13. After reboot:

- Physical keypad input reached the shell (`ls`, PILOT commands and prompt
  editing were observed over the console).
- `battery` reported 100%.
- `sysinfo` at 84 s reported `Battery gauge: 100%` and
  `Keyboard: OK, 0 failed polls`.

This clears the basic keypad and battery smoke check on the repaired image.
The original intermittent keypad/battery lockup is not explained and has not
been reproduced; repeated idle/wake, long uptime, backlight changes and
network activity still need an endurance run. The failure stays open until
that evidence exists or the original condition is shown to be gone.

## 3.4 storage: first increment

`core/volume.c` gives the SD card and RAM disk one shape: mount status,
writability, capacity, known/unknown usage and an explicit error. SD free
space stays unknown in the fast query because it needs a full FAT scan; `df`
already performs that scan. `ramdisk_init()` failure reports the RAM volume as
not mounted.

`volume_copy_file()` copies between any two volumes. SD destinations stream in
512-byte chunks, RAM destinations are buffered up to the source size, and a
destination that already exists is refused rather than replaced. Failures and
cancellation remove the partial destination. FAT errors map to volume errors
so callers do not need to know which filesystem is involved.

Shell wiring: `df` prints RAM usage, and `cp`/`mv` accept `ram:NAME` on either
side. Plain SD-to-SD `cp` keeps its previous behavior and code path. `mv`
removes the source only after a successful copy.

`test_volume.c` covers SD and RAM queries, scheme parsing, all four copy
directions, existing destinations, missing sources, invalid RAM names, tick
cancellation with partial-file cleanup, no-space, zero-length files and
injected card read/write failures.

Not yet started for 3.4: file associations, cancellable directory copy,
trash/restore, document snapshots, integrity checking and the interrupted
metadata recovery log.

## Validation log

All commands were run in this worktree.

| Command | Result |
| --- | --- |
| `make test` (baseline `2314311`) | PASS: 4003 checks, 0 failures |
| `make all-targets` (baseline `2314311`) | PASS: Pico, Pico 2 and Pico 2 W ELF and UF2 produced |
| `make size-gate` (baseline `2314311`) | PASS: all targets `ok` |
| `make test` (after keyboard repair) | PASS: 4096 checks, 0 failures |
| `make test` (after volume increment) | PASS: 4193 checks, 0 failures |
| `make all-targets` (after repair) | PASS: three ELFs and UF2s rebuilt |
| `make size-gate` (after keyboard repair) | PASS: Pico 434356/183348, Pico 2 440308/246976, Pico 2 W 1071164/334712 |
| `make size-gate` (after volume increment) | PASS: Pico 436852/183348, Pico 2 442756/246976, Pico 2 W 1073612/334712 |
| `make format-check` | PASS |
| `make doc-consistency-check` | PASS |
| `make command-registry-check` | PASS |
| `make quality-check` (after volume increment) | PASS: baseline/doc/registry/size reports, 4193 host checks, simulator, mdev and Hub tests |
| `make all-targets` (boot repair) | PASS: all three targets; Pico 2 W text 1074204, BSS 334712 |
| `make test` (boot repair) | PASS: 4193 checks, 0 failures |
| `make test` (kbdtest) | PASS: 4200 checks, 0 failures |
| `make all-targets` (kbdtest) | PASS: Pico 438204, Pico 2 444052, Pico 2 W 1075356 text; BSS unchanged |
| Device verification, 17:23 | Pico 2 W runs v3.2.0 built 16:41:45; `Keyboard: OK, 0 failed polls`, battery 100%, heap 65544/117832, `kbdtest` unknown. The boot-fix/kbdtest image is not flashed. |
| Boot-fix/kbdtest flash, 17:24 | PASS: image `04cdb860...`, built 17:15:54; banner 3.87–4.40 s; offline status; lazy connect +11.3 s, ping 4/4; `kbdtest` OK |
| `make size-gate` (boot repair) | PASS: all targets within budget |
| Physical keyboard smoke (owner report) | PASS: keyboard functions properly; image identity and lockup endurance not recorded |
| Independent 3.2 session review | Found session `76b3768c`; its v3.1.0 transcript records the keypad+battery lockup; its code is in `f158365` |
| Independent sprite branch review | NOT MERGED: `107629f` overlaps the newer indexed studio `1750cda` already in HEAD |
| Attached-device identity | Pico 2 W, serial `63809708A57E4F05`; pre-repair image identified by the missing `Keyboard:` line |
| Flash repaired Pico 2 W UF2 | PASS: SHA-256 `f2a8e901455c0d2e308569de32194905dcd5133597e433a667a780791cdb62ff` written via BOOTSEL; device rebooted |
| Post-flash physical smoke | PASS: keypad input observed; `battery` 100%; `sysinfo` at 84 s shows `Keyboard: OK, 0 failed polls` |
| `git diff --check` | PASS |
| `git push -u origin development/pico-4.0.0` | PASS: new remote branch at `491d259` |
| `make lint` | PARTIAL: the `core/` clang-tidy pass includes `kbd_core.c` and reports no findings; the firmware pass fails before analysis because host clang cannot resolve newlib headers (`ctype.h`, `string.h` not found). The same failure affects untouched files such as `pipe.c`, so it is environmental and pre-existing. |

Keyboard repair cost: +928 text / +24 bss (Pico), +976 / +24 (Pico 2),
+880 / +20 (Pico 2 W) against the `2314311` build. The volume increment adds
+2496 text (Pico), +2440 (Pico 2) and +2448 (Pico 2 W) with no additional BSS.

## Next actions

1. Run the endurance check on the flashed image: repeated idle/wake,
   long uptime, application launch/exit, backlight changes and network
   traffic while watching `Keyboard:` and battery. Keep the original lockup
   open until it is explained or no longer reproduces.
2. Exercise Ctrl, Shift, Break, held keys and sleep/wake on hardware; watch
   for phantom input or a stuck repeat.
3. Continue 3.4: file associations, cancellable directory copy and
   trash/restore on top of the volume interface. Exercise `cp ram:NAME`
   and `df` on the physical device when it is next connected.
4. Add `ps`, `jobs`, `fg`, `bg` and `kill` on the existing service queues for
   3.5 once storage work is coherent.
