# Pico/OS 4.0 qualification record

This record accompanies [PICO_OS_4_MASTER_PLAN.md](PICO_OS_4_MASTER_PLAN.md)
and the running log in [release-4.0/STATUS.md](release-4.0/STATUS.md).

Evidence is kept in four classes and never merged:

- **A** — automated host tests and static gates.
- **S** — simulator or emulator.
- **P** — physical PicoCalc hardware.
- **N** — not run, blocked or unavailable.

A skipped or unavailable test is not a pass.

## Build and environment

| Item | Value |
| --- | --- |
| Baseline | `20feae1`; measured build follows the boot and `kbdtest` increments on `development/pico-4.0.0` |
| Compiler | Arm GNU Toolchain 14.3.Rel1 (`arm-none-eabi-gcc` 14.3.1) |
| Host analysis | Homebrew LLVM 19.1.7 (`clang-tidy`, `clang-format`) |
| CMake / Make | 4.1.0 / GNU Make 3.81, macOS |
| Pico SDK | 2.3.1, commit `079c6f39023649b154152db30f1d781e884879bc`, patched by the Makefile |
| Version file | `3.2.0` (intentionally unchanged until candidate) |
| Pico 2 W under test | board serial `63809708A57E4F05`, CDC `usbmodem112301` |
| Pico / Pico 2 hardware | not attached in this session |

## Automated baseline (A)

| Gate | Result |
| --- | --- |
| `make test` | PASS: 4200 checks, 0 failures, ASan + UBSan |
| `make all-targets` | PASS: Pico, Pico 2 and Pico 2 W ELF and UF2 |
| `make size-gate` | PASS: all targets within flash/RAM budgets and baseline tolerance |
| `make format-check` | PASS |
| `make doc-consistency-check` | PASS |
| `make command-registry-check` | PASS |
| `make quality-check` | PASS (baseline/doc/registry/size reports, host tests, simulator, mdev, Hub) |
| `make lint` | PARTIAL: `core/` clang-tidy pass clean; firmware pass cannot resolve newlib headers on the host. This affects untouched files and is environmental. |

The host suite covers FAT16, LFN, the in-memory card, the shell parser,
expression engine, editors, BASIC, Tiny C, Forth, HB PILOT, organizer,
sprite, graphics, mixer, package planning, themes, app images, VT100, XMODEM,
keyboard state machine and the SD/RAM volume interface.

## Firmware resources

Conventional `arm-none-eabi-size` figures:

| Board | text | data | bss | static RAM (data+bss) | link-time heap |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pico | 438204 | 0 | 183348 | 183348 | 74356 |
| Pico 2 | 444052 | 0 | 246976 | 246976 | 272280 |
| Pico 2 W | 1075356 | 0 | 334712 | 334712 | 183376 |

Programmed image extent from loadable sections (`picotool info` agrees):

| Board | Flash span | UF2 file | UF2 SHA-256 |
| --- | ---: | ---: | --- |
| Pico | 432064 | 864256 | `625b2c1dcd972fc402ace7cef918ce174ebb1a994be1e3b2dcf4f1972f1f262b` |
| Pico 2 | 437908 | 876032 | `90d01c0018f401f1d4a70d8b0793cea6b98917a10ed9675d211cf95fa759023a` |
| Pico 2 W | 1069212 | 2138624 | `04cdb860f6fd44df3577231cd13adea36c93c372e06b87d696d175e5a8aff3b9` |

The flash span excludes BSS and is smaller than the `size` text figure because
the linker metadata and alignment are counted differently. Both are recorded
so neither is mistaken for the other.

## Startup

Warm reboot measurement on the attached Pico 2 W. `reboot` was issued over
CDC; USB re-enumerated at about 0.97 s. The shell banner was used as the
prompt-ready marker.

| Run | USB enumerated | Shell banner |
| --- | ---: | ---: |
| 1 | 0.96 s | 16.09 s |
| 2 | 0.98 s | 21.29 s |
| 3 | 0.98 s | 22.68 s |

The delay was Wi-Fi association and DHCP (`NETDIAG` link-up at 11.3–17.9 s)
running before the banner. The repair removes the boot-time connection:
saved networks connect on the first command that needs the link, and NTP
syncs then if the clock is stale.

The repaired image (`04cdb860...`, built 17:15:54) was flashed and measured:

| Run | USB enumerated | Shell banner |
| --- | ---: | ---: |
| 1 | 0.23 s | 4.40 s |
| 2 | 0.94 s | 3.87 s |
| 3 | 0.98 s | 3.87 s |

No Wi-Fi log appears before the banner, and `wifi status` reports
`not connected`. Local commands remain responsive offline. Cold start
(true power cycle) is still **N**.

## Physical hardware evidence (P)

December 13, 2026, Pico 2 W:

- Repaired keyboard image flashed from `f2a8e901...`; device rebooted.
- Physical keypad input reached the shell (`ls`, PILOT commands and prompt
  editing observed over CDC).
- `battery` reported 100%.
- `sysinfo` at 84 s reported `Battery gauge: 100%` and
  `Keyboard: OK, 0 failed polls`.
- A separate independent 3.1.0 session at 15:11 recorded the failure this
  work targets: USB and the shell prompt were alive, the command line could
  not be typed into, and `battery` was unavailable. Its `i2cdetect` scanned
  i2c0 rather than the keyboard's i2c1.
- Boot-fix/`kbdtest` image flashed at 17:24: version built 17:15:54; banner
  at 3.87–4.40 s; `wifi status` not connected after boot; local commands
  responsive.
- Lazy connection: `ping 192.168.1.1` started the saved network, reached link
  up at +11.3 s, returned 4/4 packets, and `wifi status` then showed
  `192.168.1.232`. `ntp` set the RTC from `pool.ntp.org`.
- `kbdtest`: controller OK, key register `0x0000` (no key), battery 100%
  (raw `0x640B`), 0 failed polls, 0 recoveries.

Device verification at 17:23: the attached Pico 2 W runs v3.2.0 built
16:41:45, reports `Keyboard: OK, 0 failed polls`, battery 100%, heap
65544 used / 117832 free, and does not recognize `kbdtest`. This is the
earlier repair image; the boot-fix/`kbdtest` image has not been written.

The original intermittent keypad/battery lockup is **OPEN**. It has not been
explained or reproduced on the repaired image, and the endurance run is
mandatory before closing it.

## Qualification matrix

| Area | Class | Status | Evidence |
| --- | --- | --- | --- |
| Clean host build and tests | A | PASS | 4243 checks, 0 failures |
| All three firmware targets | A | PASS | ELF and UF2 built |
| Size and heap budgets | A | PASS | `make size-gate` |
| Formatting and docs | A | PASS | format/doc/registry checks |
| Static analysis | A | PARTIAL | core clean; firmware host-header limitation |
| Keyboard state machine | A | PASS | NACK, timeout, recovery, lost release, Ctrl/Break, tick wrap |
| Keyboard self-test command | A/P | PASS | controller OK, key 0x0000, battery 100%, 0 errors/recoveries |
| Keyboard smoke | P | PASS | keypad input, battery 100%, `Keyboard: OK` |
| Keyboard lockup endurance | P | OPEN | original 3.1.0 transcript; no endurance evidence |
| Warm startup | P | PASS | 3.87–4.40 s to banner on the flashed repair; pre-fix 16.09–22.68 s |
| Cold startup | P | N | power control not available |
| Boot without SD card | P | N | not run on 4.0 |
| Boot without Wi-Fi | P | PASS | no connection at boot; local commands responsive |
| Built-in app launch/exit matrix | A/P | PARTIAL | Virtual LCD covers six Dashboard and five Home reports. Full physical matrix pending. |
| BASIC / Tiny C / Forth / PILOT | A | PASS | inherited host suites |
| Program editing and save | A/P | PARTIAL | host tests; physical editor smoke only |
| FAT16 / LFN / in-memory card | A | PASS | host suites |
| SD removal, full card, power-loss recovery | A/P | PARTIAL | Host: FAT16/FAT32 cut fixtures at every write boundary, allocation integrity, full-card refusal, malformed/stale log cases and isolated before-image log recovery; no physical power-cut run |
| SD/RAM volume query and copy | A | PASS | `test_volume.c` |
| File associations, trash, snapshots, recovery log | A/P | PARTIAL | Associations, verified trash/restore, and verified per-document snapshots in `test_volume.c`; host-only bounded recovery-log prototype tested in `test_fat_recovery.c`; firmware recovery integration open |
| Wi-Fi association / DHCP | P | PASS | lazy connect on first link command, link up +11.3 s |
| Network reconnection and loss recovery | P | N | not qualified in 4.0 |
| HB Link interoperability | A/P | N | inherited code only; no 4.0 peer run |
| Preferences persistence | A/P | PARTIAL | inherited host tests; limited physical |
| Corrupt settings recovery | P | N | not run |
| Resource exhaustion | A/P | N | not run |
| Endurance (idle/wake, repeated jobs) | P | N | not run |
| Regression against 3.2 | A | PARTIAL | 4003 → 4243 host checks; physical 3.2 matrix not rerun |
| Release artifacts, checksums, rollback | A | N | no release candidate yet |

## Open defects and risks

1. NETDIAG/DHCP trace output remains noisy on the first connection.
2. Keyboard/battery lockup cause unresolved; endurance pending.
3. Core 1 is implemented but not launched; architecture documentation says it
   runs. Reconcile or enable with evidence.
4. `i2cdetect --bus 1` reaches the free GP2/GP3 mapping, not the keyboard GP6/GP7. `kbdtest` provides a safe keyboard-bus read and has been verified on hardware.
5. NETDIAG/DHCP trace output is release-noisy.
6. Recovery-log prototype is not integrated into firmware mount/write paths;
   physical power-cut behavior remains unqualified.
7. No full physical application launch/exit matrix, stack high-water or heap-fragmentation
   evidence for 4.0.
8. Pico and Pico 2 physical qualification is absent.
9. Committed size baselines still reflect the 3.2 worktree; refreshing them is
   an owner decision at candidate time.

## Reproducibility

All automated results above came from this worktree with:

```sh
export PATH="/Applications/ArmGNUToolchain/14.3.rel1/arm-none-eabi/bin:/opt/homebrew/opt/llvm@19/bin:$PATH"
make test
make all-targets
make size-gate
make quality-check
```

The SDK is fetched and patched by the root Makefile. Raw physical traces are
not committed; the facts and measurements are recorded here and in
`release-4.0/STATUS.md`.

## December 13, 2026 — menu and keyboard regression checks

The installed Pico 2 W image (version 3.2.0, build 17:15:54) completed
120 consecutive USB kbdtest commands in about 189 seconds. Each response
returned to the prompt with controller OK and zero reported failed polls
and recoveries. The old counters miss some recovery paths. This short
baseline does not qualify sustained physical typing or the revised image.

Home and Dashboard now share report dismissal, Games and Terminal handling.
Virtual LCD tests search for System Info, Settings, Hardware, Packages
and Todo, open each, dismiss it and exit Home. Fault injection covers Enter
held through two controller resets. Battery, backlight and self-test bus
recoveries now contribute to the recovery count.

Host tests passed 4243 checks. All three targets built and passed size-gate.
Quality checks passed. Pico 2 W UF2 SHA-256 before hardware testing is
`4d68b6b4c4864514bc0ff58de0a290dcac93eab8eb6758a107f78540d137cac3`.

On the revised image, hold Enter while opening each report, confirm it
stays visible, then release and press Enter again to return. Check Games,
Terminal and Clock from both menus and repeat while monitoring keyboard
and battery health. The intermittent lockup remains open.
