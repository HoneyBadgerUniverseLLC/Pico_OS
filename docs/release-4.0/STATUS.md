# Pico/OS 4.0 status

Baseline source: `2314311` on `development/pico-4.0.0` (the 3.2 tip
`f158365` plus the 4.0 workspace and Copilot master prompt). All work stays in
`/Users/daddy/Developer/Pico-OS-4.0`; no other worktree, publication, tag or
physical device was changed.

Toolchain for every firmware figure below:

- Arm GNU Toolchain 14.3.Rel1 (Build arm-14.174), `arm-none-eabi-gcc` 14.3.1
- Homebrew LLVM 19.1.7 (`clang-tidy`, `clang-format`)
- CMake 4.1.0, GNU Make 3.81, macOS
- Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`, patched by the
  root Makefile in this worktree

The version file remains `3.2.0` until candidate qualification.

## Milestones

| Milestone | Status | Evidence |
| --- | --- | --- |
| Baseline host tests | PASS | `make test` at `2314311`: 4003 checks, 0 failures (ASan/UBSan) |
| Baseline all-target build | PASS | `make all-targets` at `2314311`: three ELFs and UF2s; sizes recorded below |
| Baseline size gate | PASS | `make size-gate` at `2314311`: all targets within budget and baseline tolerance |
| 3.3 keyboard reliability, host | PARTIAL | Fault-injection suite added; 4096 checks, 0 failures |
| 3.3 keyboard reliability, physical | UNTESTED | No PicoCalc attached; controller lockup not yet reproduced or cleared without a power cycle |
| 3.4 storage | UNTESTED | Not started |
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

## Validation log

All commands were run in this worktree.

| Command | Result |
| --- | --- |
| `make test` (baseline `2314311`) | PASS: 4003 checks, 0 failures |
| `make all-targets` (baseline `2314311`) | PASS: Pico, Pico 2 and Pico 2 W ELF and UF2 produced |
| `make size-gate` (baseline `2314311`) | PASS: all targets `ok` |
| `make test` (after repair) | PASS: 4096 checks, 0 failures |
| `make all-targets` (after repair) | PASS: three ELFs and UF2s rebuilt |
| `make size-gate` (after repair) | PASS: Pico 434356/183348, Pico 2 440308/246976, Pico 2 W 1071164/334712 |
| `make format-check` | PASS |
| `make doc-consistency-check` | PASS |
| `make command-registry-check` | PASS |
| `git diff --check` | PASS |
| `make lint` | PARTIAL: the `core/` clang-tidy pass includes `kbd_core.c` and reports no findings; the firmware pass fails before analysis because host clang cannot resolve newlib headers (`ctype.h`, `string.h` not found). The same failure affects untouched files such as `pipe.c`, so it is environmental and pre-existing. |

Repair cost: +928 text / +24 bss (Pico), +976 / +24 (Pico 2),
+880 / +20 (Pico 2 W) against the `2314311` build.

## Next actions

1. Flash the Pico 2 W image and repeat the physical keyboard/battery check;
   keep the failure open until it recovers without a power cycle.
2. Exercise Ctrl, Shift, Break, held keys and backlight changes on hardware;
   watch for phantom input or a stuck repeat.
3. Continue with the 3.4 storage interface while physical testing is pending.
4. Add `ps`, `jobs`, `fg`, `bg` and `kill` on the existing service queues for
   3.5 once storage work is coherent.
