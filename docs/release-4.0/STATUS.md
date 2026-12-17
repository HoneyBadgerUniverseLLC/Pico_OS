# Satchel/OS 4.0 status

## Worktree and baseline

- Repository: `HoneyBadgerUniverseLLC/Satchel_OS`
- Worktree: `/Users/daddy/Developer/Satchel-4-Ultimate` (the only worktree modified)
- Branch: `development/pico-4.0.0`
- Starting commit: `69b48de` ("Plan Satchel/OS 4.0 Ultimate from the verified
  3.2.1 baseline")
- Verified ancestry: `v3.2.1` (`affcafa`) is an ancestor of `69b48de`;
  `origin/main` points at `affcafa` with no later commits.
- VERSION supplies numeric 4.0.0 for the loader. The development firmware
  displays Satchel/OS v4.0.0 Alpha. Physical testing began on December 15.
- 4.0 is the final feature release. Subsequent work is limited to bug fixes
  and necessary corrections. The alpha remains under qualification.

The previous revision of this ledger carried measurements from an earlier
worktree (`/Users/daddy/Developer/Pico-OS-4.0`) and commits not present in this
history. Those notes are superseded by the evidence below. The 3.2.1 baseline
already contains the `core/kbd_core.c` and `core/volume.c` work referenced
there; all new figures and commits here belong to this worktree.

### Toolchain

- Arm GNU Toolchain 14.3.Rel1 (Build arm-14.174), `arm-none-eabi-gcc` 14.3.1
- Homebrew LLVM 19.1.7 (`clang-tidy`, `clang-format`)
- Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`, fetched and
  patched by this worktree's root Makefile
- macOS, GNU Make

## Local commits

| Commit | Change |
| --- | --- |
| `71e01ea` | Test SD driver protocol engine against scripted card |
| `bd7692b` | Bound SD CMD55 recovery and watchdog servicing |
| `8b1614d` | Share keyboard battery and backlight recovery with host tests |
| `3f03d4a` | Make network diagnostics opt-in and reconcile Core 1 docs |
| `a77e82c` | Add repeated app launch/exit lifecycle host coverage |
| `eead8a2` | Add cancellable directory copy and read-only integrity walk |
| `ecdeccf` | Add verified SD trash and restore commands |
| `038daa6` | Honor document associations in file bookmarks and extend viewer coverage |
| `814b6ee` | Add Satchel/OS 4.0 Ultimate VS Code workspace and verification tasks |
| `c710062` | Instrument runtime heap, stack and handle diagnostics |
| `77a4390` | Exercise FAT16 and FAT32 replacement cuts and bounded host rollback |
| `7ac98aa` | Add isolated FAT before-image recovery log prototype |
| `f98a8da` | Add verified user document snapshots and shell surface |

The evidence-ledger update is committed with the current increment.

## Milestones

| Milestone | Status | Evidence |
| --- | --- | --- |
| Baseline host tests | PASS | `make test` at `69b48de`: 4245 checks, 0 failures (ASan/UBSan) |
| Baseline all-target build | PASS | `make all-targets` at `69b48de`: three ELFs and UF2s produced |
| Baseline size gate | PASS | `make size-gate` at `69b48de`: all targets within budget and tolerance |
| 3.3 SD driver host tests | PASS | `test_sd_core.c`: actual protocol engine driven by byte-level fake card |
| 3.3 SD CMD55 bounded repair | PASS (host) | Post-repair host suite: 4375 checks, 0 failures |
| 3.3 keyboard/battery/backlight fault injection | PASS (host) | Current suite: 4498 checks, 0 failures |
| 3.3 shell usability with absent/failing SD | PARTIAL | Host driver returns bounded; boot path inspected; physical shell not run |
| 3.3 startup scripts never rerun on recovery | PASS (code path) | Boot scripts run once after the boot loop; manual `mount` only mounts |
| 3.3 physical boot matrix (10 cold, 10 warm, absent card) | UNTESTED | No flashing or physical access in this session |
| 3.3 keyboard lockup root cause and endurance | OPEN | Cause unexplained; physical sleep/wake and 8-hour run not performed |
| 3.3 application launch/exit matrix | PARTIAL | Host: 25 launch/exit cycles for 13 app paths with fd, pipe and ASan allocation checks; physical sprite controls pending |
| 3.3 runtime resource instrumentation | PASS (host/build) | `sysinfo` reports heap minimum/fragmentation, stack high-water and syscall/mapp open handles; on-device readings pending |
| 3.3 network diagnostic noise | PASS (build/inspection) | `NETDIAG` and raw UART markers are opt-in through `wifi diag on`; off by default; no SSID/password logged |
| 3.3 Core 1 documentation reconciliation | PASS | Architecture/ABI now match disabled Core 1; `core1_call()` runs inline on Core 0 |
| 3.4 storage surface | PARTIAL | Added cancellable recursive SD copy, integrity walk, verified SD trash/restore, document associations, FAT16/FAT32 interruption-cut fixtures, an isolated bounded before-image recovery-log prototype with allocation, malformed-log and full-media tests, and verified per-document snapshots with a shell surface. FAT full-card allocation bound fixed. Production recovery integration and physical power-cut checks remain open |
| 3.4 document snapshots | PASS (host/build) | Verified `/SNAPSHOTS/<path>/NNNN.SNP` save/list/restore/delete, byte comparisons, long names, cancellation cleanup and 32-snapshot cap in `test_volume.c`; physical checks pending |
| 3.5 execution and services | PARTIAL | Shell reminders, jobs, ps and kill built. Foreground ownership, copies, time sync and service registry pending. |
| 3.6 connectivity | UNTESTED | Not started |
| 3.7 development and retro computing | UNTESTED | Not started |
| 3.8 Burrows Micro | UNTESTED | Not started |
| 3.9 stabilization and finish | UNTESTED | Depends on feature milestones |

## Firmware sizes

`arm-none-eabi-size` on the three ELFs, all with `data = 0`:

| Stage | Board | text | bss | heap | status |
| --- | --- | ---: | ---: | ---: | --- |
| Baseline `69b48de` | Pico | 438212 | 183348 | 74356 | ok |
| Baseline `69b48de` | Pico 2 | 444476 | 246976 | 272280 | ok |
| Baseline `69b48de` | Pico 2 W | 1076036 | 334712 | 183376 | ok |
| After SD extraction `71e01ea` | Pico | 439020 | 183372 | 74332 | ok |
| After SD extraction `71e01ea` | Pico 2 | 445220 | 247000 | 272256 | ok |
| After SD extraction `71e01ea` | Pico 2 W | 1076788 | 334740 | 183348 | ok |
| After SD repair `bd7692b` | Pico | 440724 | 183372 | 74332 | ok |
| After SD repair `bd7692b` | Pico 2 | 446924 | 247000 | 272256 | ok |
| After SD repair `bd7692b` | Pico 2 W | 1078492 | 334740 | 183348 | ok |
| After keyboard work `8b1614d` | Pico | 441228 | 183372 | 74332 | ok |
| After keyboard work `8b1614d` | Pico 2 | 447396 | 247000 | 272256 | ok |
| After keyboard work `8b1614d` | Pico 2 W | 1078964 | 334740 | 183348 | ok |
| After network/app work `a77e82c` | Pico | 441124 | 183372 | 74332 | ok |
| After network/app work `a77e82c` | Pico 2 | 447324 | 247000 | 272256 | ok |
| After network/app work `a77e82c` | Pico 2 W | 1079116 | 334740 | 183348 | ok |
| After storage increment `eead8a2` | Pico | 443228 | 182852 | 74852 | ok |
| After storage increment `eead8a2` | Pico 2 | 449148 | 245968 | 273288 | ok |
| After storage increment `eead8a2` | Pico 2 W | 1080876 | 333708 | 184380 | ok |
| After trash/restore `ecdeccf` | Pico | 445988 | 182852 | 74852 | ok |
| After trash/restore `ecdeccf` | Pico 2 | 451516 | 245968 | 273288 | ok |
| After trash/restore `ecdeccf` | Pico 2 W | 1083044 | 333708 | 184380 | ok |
| After runtime diagnostics `c710062` | Pico | 446924 | 185076 | 72628 | ok |
| After runtime diagnostics `c710062` | Pico 2 | 452388 | 248192 | 271064 | ok |
| After runtime diagnostics `c710062` | Pico 2 W | 1083908 | 335932 | 182156 | ok |
| After recovery-log prototype `7ac98aa` | Pico | 446972 | 185076 | 72628 | ok |
| After recovery-log prototype `7ac98aa` | Pico 2 | 452420 | 248192 | 271064 | ok |
| After recovery-log prototype `7ac98aa` | Pico 2 W | 1083940 | 335932 | 182156 | ok |
| After document snapshots `f98a8da` | Pico | 450948 | 185076 | 72628 | ok |
| After document snapshots `f98a8da` | Pico 2 | 456180 | 248192 | 271064 | ok |
| After document snapshots `f98a8da` | Pico 2 W | 1087620 | 335932 | 182156 | ok |

Final change against baseline: Pico `+12736` text / `+1728` bss, Pico 2
`+11704` text / `+1216` bss, Pico 2 W `+11584` text / `+1220` bss. The
storage increment removed the shell's static recursive-copy context from BSS;
the runtime-diagnostics increment adds small static counters and reporting
code. All targets remain well inside flash/RAM budgets and the `5% + 2 KiB`
size-gate tolerance. The recovery-log prototype is host-only; the only
firmware change in `7ac98aa` is the FAT cluster-allocation bound fix
(+48/+32/+32 text bytes on Pico/Pico 2/Pico 2 W). The document-snapshot
increment adds the `/SNAPSHOTS` API and `snapshot` shell surface
(+3976/+3760/+3680 text bytes, unchanged RAM and heap). Committed size
baselines were not rewritten.

## 3.3 SD reliability

### Host-testable real driver

`sd.c` is now only the PicoCalc transport and metrics adapter. The actual SD
command state machine moved to `core/sd_core.c`, which is linked by both the
firmware and the host suite. `test_sd_core.c` drives that engine through a
byte-level SPI SD card model with command decode, R1/R7/OCR responses, data
tokens, CRC16, write-data phases, busy (MISO low) intervals, card-detect and
removal.

### Baseline capture before retry changes

Commit `71e01ea` reproduced the first 3.2.1 boot condition: the scripted card
answered CMD0 and CMD8 but withheld every CMD55 reply (`R1 = 0xFF`). Before the
retry repair, each `sd_core_init` attempt:

- returned `SD_TIMEOUT` with stage `CMD55 no reply`;
- sent one CMD0/CMD8 cycle and more than 50 CMD55 commands;
- consumed 1.9-2.2 scripted seconds (virtual transport time);
- performed no card writes.

Three consecutive boot attempts therefore reproduced three CMD55 no-reply
timeouts with three card resets from the boot loop.

### Bounded repair (`bd7692b`)

- At most three consecutive CMD55 failures before a full CMD0/CMD8
  reinitialization; at most two reinitializations per `sd_init` attempt, with
  the existing two-second overall deadline still enforced.
- CMD55 busy/readiness timeout is distinguished from a withheld reply
  (`CMD55 busy` vs `CMD55 no reply`); rejected replies remain
  `CMD55 rejected`.
- Persistent no-reply still returns `SD_TIMEOUT` with stage `CMD55 no reply`,
  bounded to 9 CMD55 commands and 3 CMD0/CMD8 cycles in under 0.3 scripted
  seconds.
- One withheld CMD55 reply is retried without restarting the card; three missed
  replies trigger one full reset and recover; transient rejection is bounded.
- Delayed readiness before CMD0 and after CMD8 is waited out; persistent busy
  selection times out within the poll bound and feeds the watchdog.
- Card removal during initialization returns `SD_NOCARD` with stage
  `card removed` instead of spinning to a timeout.
- Removal after initialization makes read and write return `SD_NOCARD` with no
  CMD24/data write; absent media returns `SD_NOCARD` and performs no writes.
- Write failures clear the initialized state; long readiness and read-token
  loops feed the watchdog; a card that never supplies a read token returns
  `SD_TIMEOUT` after the bounded retry count.
- Legacy v1, v2/SDHC, CRC retry, read/write round-trip, delayed readiness,
  removal, absent media and persistent no-token cases are covered.

### Shell and startup-script checks

`main.c` remains in the boot loop after any SD failure, so initialization
failure does not block the shell. `PROFILE.CFG`, autorun and planner hooks are
guarded by `_fat_mounted` and appear once after the boot loop; the shell
`mount` command only remounts the filesystem and does not rerun them. This was
verified by code inspection plus the driver's bounded/no-write tests; no
physical shell check was possible.

## 3.3 keyboard, battery and backlight reliability

The keyboard controller state machine remains in `core/kbd_core.c` and is now
also responsible for battery reading, register writes, backlight application
and the bounded self-test. `kbd.c` supplies only the I2C transport, mutex and
hardware bus recovery callback.

Implemented and host-tested behavior:

- Key, battery and backlight transfers share one 250 ms controller-reset
  throttle, so a failing battery or backlight operation cannot cause repeated
  controller resets.
- Battery read retries twice before a reset; after a successful reset it
  retries the read and reports charging correctly; failure clears the charging
  flag and returns unavailable.
- Battery decode clamps percentages above 100 and extracts the charging bit.
- Backlight application clamps the LCD value (0 or 16..240), still writes the
  keyboard backlight register, and updates the reported brightness only when
  the LCD write succeeded. Failed writes preserve the last accepted value.
- Self-test reads key and battery registers, performs at most one throttled
  reset, retries only failed reads, and reports controller health and counters.
- Existing keyboard coverage remains: NACK/timeout retry, recovery throttling,
  held-key resync, lost release stops repeat, hold-window repeat gating,
  Ctrl via legacy events and `0xA5` including status 2, upper-case/Shift key
  codes and scripted Break/Esc/arrow mapping.

Unresolved on hardware: the original keypad+battery lockup cause remains
unknown. Real I2C contention, 50 sleep/wake cycles, backlight changes with a
physical panel, long uptime and the eight-hour run were not performed. The
failure remains open until physical evidence shows recovery without a power
cycle or that the condition no longer reproduces. USB is untouched by these
changes, but USB availability during a physical fault was not re-observed.

## 3.3 application lifecycle and exit paths

`test_app_lifecycle.c` runs 25 launch/exit cycles per app path for Dashboard
(including Games submenu and a persistent report), Home launcher, Clock, System
monitor, Stopwatch, Pomodoro, Calendar, Paint, Sprite studio, Games menu,
Terminal, line editor, and the built-in HB PILOT demo. After every cycle it
checks that scripted input was fully consumed, fullscreen and more-mode
ownership returned, and no report remained active. Paint and Sprite also verify
that the LCD cursor state is restored and that a standalone Esc exits without
blocking for or consuming the next keypad key.

`app_games.c` is now compiled into the host suite so Sprite studio and the
Games menu are exercised directly. The Escape fix uses a serial-only
continuation check (`sys_escape_key`) so physical keypad arrows still arrive as
single codes and a standalone Esc never waits for another key. The lifecycle
test covers allocation/free of the Paint canvas through repeated cycles under
ASan/UBSan. Every cycle now also checks that the syscall descriptor table and
pipe input/capture state are clean and, under ASan, that live allocated bytes
return to the pre-cycle baseline. `test_open_handle_accounting` verifies the
descriptor count through `sys_open`/`sys_close`.

`core/runstats.c` supplies the shared stack-paint/scan and heap low-water
helpers, covered by `test_runstats.c`. `metrics_init()` paints the unused
Core 0 stack region at boot; heap free bytes are sampled at boot, around
command dispatch and at bounded intervals while polling input. `sysinfo`
reports heap minimum/fragmentation, stack high-water bytes used/total, and
open handles for the syscall and `.mapp` tables. These figures are host/build
verified only: no on-device heap or stack readings were captured, Core 1 is
disabled so its stack is unmeasured, and physical sprite controls remain part
of the hardware matrix.

## 3.3 routine diagnostics and documentation reconciliation

Network connection tracing is silent by default. `wifi diag on` enables the
existing `NETDIAG` timing/state trace and raw UART markers on demand;
`wifi diag off` silences them again. The trace never prints the password and
now logs the SSID length rather than the network name. The user guide, command
reference and quick reference document the control.

The Core 1 documentation now matches the implementation: Core 1 is compiled
but not launched, `sysinfo` reports `Core 1: disabled`, and `core1_call()`
executes inline on Core 0. `docs/ARCHITECTURE.md` and `docs/ABI.md` were
updated; enabling Core 1 remains deferred until measured work justifies it.

## 3.4 storage: directory copy and integrity increment

`core/volume.c` now provides:

- `volume_copy_tree()` for recursive SD -> SD directory copies. It snapshots
  one directory entry at a time through `fat_ls_ex`, preserves VFAT long names,
  creates the destination root and subdirectories, refuses an existing
  destination or a destination inside the source, checks cancellation between
  entries and during file chunks, and removes the partial destination tree on
  cancellation or failure without modifying the source. RAM directory copy is
  explicitly unsupported because the RAM volume is flat. The shell `cp [-r]`
  path now uses this shared implementation instead of a private short-name-only
  recursive copy.
- `volume_integrity_check()` for a read-only walk of the SD filesystem that
  lists every directory and reads every file to its recorded size, reporting
  file and byte counts; it is cancellable and never writes. RAM entries are
  checked for consistent size and pointer availability. `sdcheck full` prints the
  summary after the existing sector-0 and geometry checks.

Host coverage in `test_volume.c` adds nested and long-named directory copy,
byte comparison of copied files, long-name preservation, destination conflict,
invalid/nested/missing paths, unsupported RAM-tree rejection, cancellation
cleanup (partial destination removed, source intact), integrity counts on empty
and populated volumes, RAM integrity, invalid volume and injected read failure.

## 3.4 storage: verified trash and restore increment

`core/volume.c` now provides `volume_trash()` and `volume_restore()` for SD
files:

- `volume_trash()` moves a source into `/TRASH`, creating the directory when
  needed and choosing the original name or a `~N` suffix (1-99) on collision.
  It copies the file, compares the copy byte-for-byte in cancellable chunks,
  and unlinks the source only after the comparison succeeds. A copy,
  comparison, unlink failure or cancellation removes the trash copy and leaves
  the source intact.
- `volume_restore()` validates a simple trash entry name, refuses an existing
  destination, copies `/TRASH/<name>` to a new destination, byte-compares it,
  and removes the trash entry only after verification. Failure or cancellation
  removes the partial destination and preserves the trash entry.
- The shell exposes `trash <path>` and `restore <name> <dest>`; help, command
  reference, user guide, quick reference and generated command registry were
  updated. Directories, `/TRASH` itself and the flat RAM volume are explicitly
  unsupported.

Host coverage in `test_volume.c` adds successful trash/restore with byte
comparison, collision suffix selection, existing-destination refusal that
keeps the trash entry, missing trash entry, invalid `..` trash name, RAM
rejection, `/TRASH` source rejection, directory rejection, and cancellation
during both trash and restore with source/trash preservation. The full host
suite is 6709 checks, 0 failures.

### Document associations

File bookmarks now use the document handler shared by the browser and
`open`. Existing app command shortcuts still dispatch as commands. The
built-in table recognizes 14 text and 15 binary extensions. Binary files
use the hex viewer. No external handlers or automatic execution were added.

Host tests link the firmware document reader and exercise the in-memory
FAT card and virtual LCD. They cover hex output, unchanged file bytes,
editor selection, forced reading and oversized text fallback. The suite
passed 6,745 checks. All targets built and passed size limits. Physical
bookmark and viewer checks remain pending.

Still open for 3.4: production recovery-log integration and physical
power-cut validation. FAT32 image variants, full-disk and boundary tests
are covered by the host recovery fixtures added later in this ledger.

## Validation log

All commands were run in this worktree with Arm GNU 14.3.Rel1 and LLVM 19 first
in `PATH`.

| Command | Result |
| --- | --- |
| `make test` (baseline `69b48de`) | PASS: 4245 checks, 0 failures |
| `make all-targets` (baseline) | PASS: three ELFs/UF2s; sizes above |
| `make size-gate` (baseline) | PASS: all targets ok |
| `make test` (after SD extraction `71e01ea`) | PASS: 4342 checks, 0 failures |
| `make all-targets` (after SD extraction) | PASS: sizes above |
| `make size-gate` (after SD extraction) | PASS: all targets ok |
| `make format-check` (after SD extraction) | PASS |
| `make test` (after SD repair `bd7692b`) | PASS: 4375 checks, 0 failures |
| `make all-targets` (after SD repair) | PASS: sizes above |
| `make size-gate` (after SD repair) | PASS: all targets ok |
| `make test` (after keyboard work `8b1614d`) | PASS: 4498 checks, 0 failures |
| `make all-targets` (after keyboard work) | PASS: sizes above |
| `make size-gate` (after keyboard work) | PASS: all targets ok |
| `make test` (after network/docs `3f03d4a` and lifecycle `a77e82c`) | PASS: 6633 checks, 0 failures |
| `make all-targets` (after `a77e82c`) | PASS: sizes above |
| `make size-gate` (after `a77e82c`) | PASS: all targets ok |
| `make test` (after storage `eead8a2`) | PASS: 6676 checks, 0 failures |
| `make all-targets` (after storage `eead8a2`) | PASS: sizes above |
| `make size-gate` (after storage `eead8a2`) | PASS: all targets ok |
| `make test` (after trash/restore `ecdeccf`) | PASS: 6709 checks, 0 failures |
| `make all-targets` (after trash/restore `ecdeccf`) | PASS: sizes above |
| `make size-gate` (after trash/restore `ecdeccf`) | PASS: all targets ok |
| `make test` (after document associations `038daa6`) | PASS: 6745 checks, 0 failures |
| `make test` (after runtime diagnostics `c710062`) | PASS: 8345 checks, 0 failures (ASan/UBSan) |
| `make test SANITIZE=0` (after `c710062`) | PASS: 7969 checks, 0 failures |
| `make all-targets` (after `c710062`) | PASS: sizes above |
| `make size-gate` (after `c710062`) | PASS: all targets ok |
| `make quality-check` (after `c710062`) | PASS: includes host tests, simulator, mdev and Hub checks |
| `make format-check` | PASS |
| `make lint` | PASS (exit 0): core and firmware passes completed with generated warning counts; no analyzer failure reported |
| `make doc-consistency-check` | PASS |
| `make command-registry-check` | PASS |
| `make flasher-check` | PASS |
| `git diff --check` | PASS |
| `make test` (after recovery-log prototype `7ac98aa`) | PASS: 10,626 checks, 0 failures (ASan/UBSan) |
| `make test SANITIZE=0` (after `7ac98aa`) | PASS: 10,250 checks, 0 failures |
| `make all-targets` (after `7ac98aa`) | PASS: three ELFs and UF2s produced |
| `make size-gate` (after `7ac98aa`) | PASS: Pico 446972/185076/72628, Pico 2 452420/248192/271064, Pico 2 W 1083940/335932/182156 |
| `make format-check` (after `7ac98aa`) | PASS |
| `make lint` (after `7ac98aa`) | PASS (exit 0): `core/recovery_log.c` processed by clang-tidy |
| `make quality-check` (after `7ac98aa`) | PASS: host tests, simulator, mdev and Hub checks |
| `make doc-consistency-check` (after `7ac98aa`) | PASS |
| `make command-registry-check` (after `7ac98aa`) | PASS |
| `make flasher-check` (after `7ac98aa`) | PASS |
| `make test` (after document snapshots `f98a8da`) | PASS: 10,786 checks, 0 failures (ASan/UBSan) |
| `make test SANITIZE=0` (after `f98a8da`) | PASS: 10,410 checks, 0 failures |
| `make all-targets` (after `f98a8da`) | PASS: three ELFs and UF2s produced |
| `make size-gate` (after `f98a8da`) | PASS: Pico 450948/185076/72628, Pico 2 456180/248192/271064, Pico 2 W 1087620/335932/182156 |
| `make format-check` (after `f98a8da`) | PASS |
| `make lint` (after `f98a8da`) | PASS (exit 0): core and firmware passes completed |
| `make quality-check` (after `f98a8da`) | PASS: host tests, simulator, mdev and Hub checks |
| `make doc-consistency-check` (after `f98a8da`) | PASS |
| `make command-registry-check` (after `f98a8da`) | PASS: command registry updated with `snapshot` |
| `make flasher-check` (after `f98a8da`) | PASS |

No physical, flashed or endurance result is claimed.

## 3.4 host interruption study (December 15, 2026)

Source 77a4390. The initial host suite passed 8,345 checks. A new
fault-injection fixture replaced a 513-byte long-name file with 1,025
bytes. On each of FAT16 and FAT32 the operation issued 18 sector writes.
Before recovery, 7 interrupted states per format had divergent FAT copies.
The initial rollback expectations failed 144 assertions across both formats
and repeated mounts. These are repeated checks, not 144 distinct defects.

The host-only model records up to eight distinct old sectors outside the
test volume. It assumes a durable log and commit decision. Before replay,
the real driver's visible file was byte-checked against its return status.
The model rolls incomplete operations back even if the new directory entry
was already visible. The test interrupts rollback, retries, remounts twice
and checks file contents, both FAT copies and free space. Invalid counts,
addresses, duplicate entries and log exhaustion are covered.

On macOS with LLVM 19 and Arm GNU 14.3.Rel1 in the build path, make test
passed 9,525 checks. make format-check, make all-targets, make size-gate
and make quality-check passed. No firmware behavior changed. This does
not establish crash safety on real cards. Torn sectors, durable commit
markers and persistent replay are still open.

## 3.4 serialized recovery-log prototype (December 15, 2026)

Source `7ac98aa`. The prototype is isolated: `core/recovery_log.c/.h` is
compiled by the host test Makefile only and is not listed in
`picocalc/CMakeLists.txt`, so firmware behavior is unchanged by the log itself.
The full-disk fixture exposed one existing FAT defect, fixed in the same
commit: `alloc_cluster()` scanned FAT padding entries beyond
`_cluster_count + 1`. On a full card it returned an out-of-media cluster and
`fat_write_atomic()` failed with `FAT_ERR_IO` instead of `FAT_ERR_NOSPC`.
Allocation is now bounded to the computed data clusters.

On-disk prototype format:

- The caller supplies the log sector region; tests place it in FAT reserved
  sectors 16..31 of a 32-sector reserved area. The BPB, both FAT copies,
  root directory and data layout stay standard and the existing driver mounts
  the image before and after recovery.
- A 512-byte header carries magic, version, explicit state (`CLEAR`, `ACTIVE`
  or `COMMITTED`), volume identity, generation, log/media geometry, record
  count and up to 20 target-sector descriptors (LBA and payload CRC32), with a
  header CRC32. Capacity is `min(log_sectors - 1, 20)` and `log_sectors` is
  bounded to 2..64.
- `recovery_log_format/begin/stage/arm/commit/clear/recover` use a sector
  read/write callback. `ACTIVE` recovery verifies every payload CRC before
  writing any target, restores all before-images, then clears. `COMMITTED`
  clears without modifying targets. Malformed, truncated, stale-volume,
  geometry-mismatched, duplicate, out-of-range or inside-log targets and CRC
  failures fail closed with zero writes. A failed rollback leaves `ACTIVE`
  intact for bounded retry.

Host coverage in `test_fat_recovery.c` uses disposable FAT16 (6,000 sectors,
32 reserved) and FAT32 (66,582 sectors, 65,526 clusters, 32 reserved) images
with a 513-byte long-name file replaced by 1,025 bytes. Each fixture runs the
real `fat_write_atomic()` once to derive all changed sectors (FAT1/FAT2, root
directory and data), then cuts power after every sector write of the logged
transaction: before-image publication, header arm, target apply, commit and
clear. Every cut is snapshotted, reloaded from bytes with fresh recovery and
mount state, and checked for a byte-exact old or new file, full non-log image
equality, allocation integrity (both FAT copies identical, no unreachable,
cross-linked, bad or overlong chains), a second recovery pass (CLEAN, zero
writes, unchanged bytes) and a second remount. The complete new image stays
writable by the driver. Additional cases cover stale volume identity on both
`ACTIVE` and `COMMITTED` logs, 15 malformed/truncated/payload-corrupt header
classes, full-log capacity and staging write failure, full-media FAT16/FAT32
refusal with byte-unchanged media and original preserved, and interrupted
rollback with retry.

Observed results on macOS with Arm GNU 14.3.Rel1 and LLVM 19:

- `make test`: PASS, 10,626 checks, 0 failures (ASan/UBSan).
- `make test SANITIZE=0`: PASS, 10,250 checks, 0 failures.
- `make all-targets`: PASS; three ELFs and UF2s built.
- `make size-gate`: PASS; Pico 446,972 flash / 185,076 RAM / 72,628 heap,
  Pico 2 452,420 / 248,192 / 271,064, Pico 2 W 1,083,940 / 335,932 / 182,156.
- `make format-check`, `make lint` (exit 0), `make quality-check`,
  `make doc-consistency-check`, `make command-registry-check`,
  `make flasher-check`, `git diff --check`: PASS.

Limitations: nothing in the firmware creates, publishes or recovers this log
yet. The fixture applies a final-image sector diff rather than intercepting
live FAT write calls, and sector writes are modeled as atomic. Torn sectors,
removal during header rewrite, real media wear and power-cut behavior are not
qualified. Production log placement, ownership of the reserved region and
mount-time recovery reporting remain open decisions.

## 3.4 document snapshots (December 15, 2026)

Source `f98a8da`. `core/volume.c` adds a verified per-document snapshot
surface for SD files:

- `volume_snapshot_save()` copies an SD file to
  `/SNAPSHOTS/<source-path>/NNNN.SNP`, creates the mirrored directory
  hierarchy as needed, compares the copy byte-for-byte with the source, and
  removes the copy on mismatch or cancellation. Up to
  `VOLUME_SNAPSHOT_LIMIT` (32) snapshots are kept per document; a save chooses
  the next id after the highest existing snapshot.
- `volume_snapshot_list()` returns ids and sizes in ascending order, treating
  missing history as empty and supporting count-only calls.
- `volume_snapshot_restore()` copies a snapshot to a new destination, verifies
  the restored bytes against the snapshot, refuses existing destinations and
  preserves the snapshot entry.
- `volume_snapshot_delete()` removes one snapshot entry without touching the
  source document.

The shell exposes `snapshot save FILE`, `snapshot list FILE`,
`snapshot restore FILE ID DEST` and `snapshot delete FILE ID`. Paths are
canonicalised by the shell; the volume API rejects directories, the RAM
volume, relative or `..` paths, paths inside `/SNAPSHOTS` (case-insensitively),
existing restore destinations, ids outside 1..9999 and snapshot-store paths
that overflow the bounded path buffer. Existing file paths are unchanged.

Host coverage in `test_volume.c` checks save/list/restore/delete, exact file
bytes, nested long names with spaces, empty files, destination refusal,
missing/invalid ids, path/volume validation, cancellation during save with
partial-copy cleanup, cancellation during restore/list/delete, the snapshot
limit and id continuation after deleting a snapshot. The full host suite
passes 10,786 checks with ASan/UBSan and 10,410 without sanitizers. All three
boards build and pass the size gate. These are host/build results; physical
shell and snapshot checks remain pending.

Limitations: snapshots are plain byte copies under the SD volume (no checksum,
metadata or automatic pruning), directories and RAM files are unsupported,
deleting the last snapshot leaves its mirrored directory in place, and very
long source paths that would exceed the bounded snapshot path buffer are
refused. The `snapshot` shell parser uses whitespace-separated tokens like
other multi-argument commands.

## Next actions

1. With owner authorization, flash the Pico 2 W image and run the 3.3 physical
   matrix: ten cold starts, ten warm starts, absent-card startup, and a cold
   start with the old CMD55 condition; record reset cause, time to prompt,
   mount attempts, stage/result and whether the shell stays interactive.
2. Run the keyboard/battery endurance check on that image: 50 sleep/wake
   cycles, backlight changes, modifier and held-key checks, idle and network
   activity, then the eight-hour run while watching `kbdtest`, `sysinfo` and
   `battery`; keep the original lockup open until explained.
3. With owner authorization, capture on-device `sysinfo` heap minimum, stack
   high-water and open-handle readings before and after each app in the 3.3
   physical lifecycle matrix, and exercise physical sprite controls. Core 1
   stack figures remain unavailable while Core 1 is disabled.
4. Before firmware integration of the recovery log, decide the production
   recovery-log region and torn-sector policy, add a mount-time recovery call
   before FAT use, route FAT metadata writes through the transaction hook, and
   report corrupt/unrecovered logs without writes. Snapshot refinements
   (checksums, pruning or browser integration) remain optional follow-ups.
   Then rerun the host suite and all-targets before any physical power-cut
   test.

## Interrupted rollback on FAT16 and FAT32 (2026-12-15)

Local changes on 86073f02 exercise every write boundary during recovery,
including failure to clear the log after all target writes. Each case retries
from the saved image, checks the old file and volume integrity, and requires
zero writes on the next clean boot. The host suite passed 10,960 checks.
`make quality-check` and `make format-check` passed with LLVM 19.1.7.
These tests simulate whole-sector failures in memory. Torn writes, physical
power cuts and firmware integration remain open. A separate unsanitized build passed 10,584 checks.

## PicoCalc alpha check, December 15, 2026

Pico 2 W build 11:33:56, UF2 SHA-256
`e5ec7dc27c25d75d4c42dcd6ca14c06d07da709b22a120dacff8521910afc39c`.
Flash verification passed. Boot and version both showed v4.0.0 Alpha.
At four seconds the battery gauge showed 100% and stack use was 5,544
of 16,384 bytes. After cancelling the full scan it was 6,040 bytes.
The keyboard controller reported zero failed polls. The quick SD check
took 1.59 seconds. Ctrl-C interrupted the full scan and echo READY passed.
The preceding build showed progress for five minutes without completing
the full scan. Whole-card integrity remains unverified.

All three builds passed the size gate. Host tests passed 10,981 checks.
Quality, lint and formatting passed with Arm GNU 14.3 and LLVM 19.

## Development after the alpha flash

Based on 86073f0 with local changes. These changes are absent from the
endurance image. All three targets built and passed size limits. Host
checks reached 11,042 with zero failures after the recovery tests.

- 3.4 read-only log inspection validates the header and payloads without a
  write callback. FAT16 and FAT32 fixtures verify active and committed
  states, stale identity rejection and unchanged disk bytes. Production
  mount integration and torn-sector handling remain open.
- 3.5 shell reminders use eight slots on Core 0. Tests exercise full queues,
  ID collision after wrap, timer wrap, cancellation and slot fairness.
  Delivery waits for the shell. No preemption or background file writes.
- Next run make test before extending cooperative file copies. Verify
  byte equality, input ownership, cancellation cleanup and SD removal.
  Repeat hardware tests on a separate candidate after endurance completes.

## December 15, 2026 — qualification update

The owner ended the earlier Pico 2 W Alpha run after 4 h 24 min.
From 11:35 to 15:59 Central, 265 samples included 18 quick SD checks
and zero flagged samples. No eight-hour pass or wake cycles are claimed.

A separate build of 86073f0 plus local changes including reminders passed
all three size gates, 11,042 sanitized host checks, quality, formatting,
lint (warnings emitted) and flasher checks. Pico 2 W UF2 data ends at
0x10109000 exclusive, below the reserved range. SHA-256
`defd92b529c4e9870d18bc79b81bda84461dbd7b60c23ae5493e187c8195889c`.

This newer Alpha passed physical flash verification, boot, keyboard
diagnostics, quick SD check, scan cancellation and return to prompt.
Reminders were listed, cancelled and delivered. A 13-byte SD snapshot
was listed and restored to another path. Readback matched the test text.
The snapshot and both test files were removed.

Open items include real keystrokes after wake, repeated boot and app
cycles, storage interruption and rollback on expendable media, and the
unfinished roadmap above. Full card scan incomplete. No release tag.

### Hands-on testing — December 15, 2026

James Temple reported “A-OK” after using the PicoCalc with the newer
Pico 2 W Alpha identified above (SHA-256 prefix `defd92b529c4`).
General hands-on testing passed. Individual scenarios and cycle counts
were unspecified, so the outstanding checks above remain open.

## December 15, 2026 — firmware 299976e

This entry supersedes earlier milestone status for the areas exercised below.
The Pico 2 W image SHA-256 is
`b7ea5a986c7137f3dfb222a2577dd49d87dc575ed5f55bf72df37a072a52dcca`.
The staged UF2 matched the flashed file byte for byte. Earlier acceptance
and endurance records apply only to the builds named in those entries.

### Automated and simulated results

* Arm GNU 14.3.1, LLVM 19.1.7, patched SDK 2.3.1. The local build used
  make test, all-targets, size-gate, quality-check, format-check, lint,
  flasher-check and starter-pack. All passed. Clang-tidy ran and emitted
  warnings. Host tests passed 11,163 checks with zero failures, including
  FAT16/32 cut points, offline reads, cancellation, settings fixtures,
  NTP replies, editor runs and virtual display navigation. The settings
  inputs were synthetic examples of 3.1 and 3.2 formats.
* Simulator, eight mdev and fourteen Hub scenarios passed. The SDK built
  five BITE samples including ABI probes and the hello MAPP. These are
  build results. The binaries were not executed on all three boards.
* The HB Link relay file test passed all twelve directions on the host.
  The optional print queue passed interrupted, changed, duplicate and
  retry tests. No print job was sent. The PicoCalc had Wi-Fi offline.
* The media harness passed synthetic audio and video, truncated input,
  failed reads and cancellation with sanitizers. The decoder frame routine
  uses 352 bytes of stack per compiler report after moving scratch data
  into the playback allocation. This figure excludes nested calls.
* tools/quality/stage_alpha.py verified ELF bounds, UF2 block sequence,
  target family, reserved range and byte-identical reconversion from each
  ELF. Independent source rebuild reproducibility is still open. The Pico
  2 W UF2 ends at 0x10108f00 exclusive, below 0x103fd000.

### Physical PicoCalc with Pico 2 W

* Flash verification and post-flash prompt passed. The quick SD check,
  full scan cancellation, kbdtest, battery and READY passed. Five serial
  startx cycles entered the desktop and returned to RASH via Esc.
* USB triggered 50 sleep/wake cycles. Controller checks every five
  cycles reported zero failed polls. Final stack high-water was 7,532 of
  16,384 bytes, minimum free heap 63,736 bytes and open handles zero.
* An initial build failed cold audio startup. Its successor lost audio
  ticks and missed all six video frame deadlines. With lazy audio init,
  buffering, band rendering and read-ahead, the current build reported
  zero between-sample underruns for a 0.7 s synthetic tone. All six
  160 by 120 solid-color frames met 100 ms, maximum 58 ms. The test sent
  Space and Esc and verified return to the shell. Visual and acoustic
  quality were not measured.
* Downloaded the background copy via YMODEM and compared all 2,420 bytes
  with the source on the Mac. Removed all four temporary SD files and
  confirmed absence. No personal documents were used.

### Remaining work and decisions

* 3.3–3.4. Cold boots, absent-card boot, physical keypad wake and original
  lockup diagnosis remain open. Verify recoverability on disposable cards
  and rehearse a physical rollback. No power was cut on the owner's card.
* 3.5–3.6. Cooperative copies advance in RASH and pause during applications.
  One short copy is supported. Service inspection and explicit network
  jobs exist. A general service registry and event delivery while editing
  remain open. Test real Wi-Fi reconnect, DNS, clock synchronization,
  HB Link interruption and remote shell on a controlled network.
* 3.7–3.8. Four languages run from the line editor. Complete highlighting,
  stepping and diagnostic navigation where supported. Tab reopens recent
  apps. It does not suspend arbitrary application state. Exercise both
  themes, draft recovery, real keystrokes and display transitions.
* 3.9–4.0. Original Pico and Pico 2 hardware were unavailable. Repeat
  physical checks on those boards and test sustained media on RP2350.
  Unverified optional work includes retro modules and additional network
  clients. No owner deferrals are implied. The new images remain Alpha.
  Remote CI, final approval, push, merge, tag and publication are pending.

## December 15, 2026 — editor revision 7c957f3

The current ALPHA-SHA256SUMS identifies this source revision. The prior
physical media checks correspond to 299976e-SHA256SUMS.

Host and simulator checks passed. The sanitized suite reached 11,189
checks with zero failures. All three builds, size, quality, formatting,
lint, flasher, starter pack, media, SDK sample and packaging checks passed.
Lint emitted warnings. UF2 reconversion was byte-identical for each ELF.
The Pico 2 W image ends at 0x10109500 exclusive. A synthetic sealed TXT
offer passed through a local HB Link relay into an isolated print queue
and matched the source bytes. No printer or external peer was contacted.

The line editor now highlights listings and steps BASIC lines, Tiny C
statements or blocks, PILOT instructions and top-level Forth words.
Host tests cover stopping before execution, preserving source and Tiny C
line positions across blank lines. Ctrl+R uses filename associations in the
full-screen editor. The optional editor service hook polls pending copy,
reminder and network jobs at input waits. These changes supersede the
corresponding earlier limitations. Recent apps still reopen from entry.
Physical editor, keypad, network and other board checks remain open.

## December 15, 2026 — owner acceptance of fresh Alpha

Source HEAD 56b6bfc. Fresh host suite: 11,189 checks, zero failures;
quality checks, all three firmware builds and size gates passed.
Pico 2 W UF2 SHA-256:
`a5c00a06afea0e5dcbe5ca1aa5498e6069f42454498c5516e1e98ae0dfafe723`.
Picotool write and verification completed successfully, USB returned,
and the four serial smoke checks passed. James reported all checklist
items good (43 of 43 selected). This is owner-reported acceptance, not
independent per-scenario instrumentation. Eight-hour endurance on this
exact image remains independently unverified. Physical original Pico
and Pico 2 qualification remains unavailable. No release tag yet.


## December 17, 2026 — exact Golden candidate

The no-Alpha 4.0.0 Golden image was independently flash-verified and
completed the eight-hour passive monitor. All 481 samples were
unflagged; subsequent live diagnostics passed. The 3.2.1 rollback
rehearsal and restoration of the Golden image passed with the spare
card test file intact. Host/build checks and byte-identical UF2 rebuild
were verified separately. See [Golden qualification](GOLDEN-QUALIFICATION.md)
for exact checksums, distinctions and remaining limitations. Earlier
Alpha notes are historical and are not asserted for the final binary.
