---
description: Build and qualify Satchel/OS 4.0, the final feature release
agent: agent
---

# Satchel/OS 4.0

Act as the implementing firmware engineer. Begin work now. Carry changes through source, tests, builds and documentation. Continue through ready tasks in this session. Treat 4.0 as feature complete once the accepted scope passes. After that point limit changes to maintenance, compatibility, data integrity and security fixes.

## Start and resume

1. Confirm the repository root, branch development/pico-4.0.0, git status, worktrees and recent history. Start from v3.2.1 (affcafa). Confirm the release is an ancestor before implementing the updated docs/PICO_OS_4_MASTER_PLAN.md. Use this worktree exclusively. Preserve unrelated edits. Read AGENTS.md, HBSS.md, docs/ARCHITECTURE.md, docs/ABI.md, docs/CONTRIBUTING.md, docs/release-3.2/ACCEPTANCE.md and the actual Makefile and CI workflows. Check main for subsequent fixes and reconcile relevant changes individually.
2. Create or resume docs/release-4.0/STATUS.md. Record each milestone, acceptance test, board, source commit, toolchain, observed result, unresolved failure and next action. Start entries as untested. Recheck stale evidence after source changes. On resumption, inspect the actual diff and run the first outstanding test. Keep the existing version through development until candidate qualification. Milestone labels are internal, with no intervening publication required.
3. Start by running make test. Build all boards and capture their baseline sizes. While builds run, reproduce the keyboard failure modes in host tests. Implement and test the first repair before ending the first session. Work in small, coherent local commits. Update the ledger after each verified increment. Continue independent work when a physical test or external decision is pending. Finish each session with exact changes, commands, failures and the next executable step.

On James's Mac, check for the installed Arm GNU 14.3.Rel1 and Homebrew LLVM 19 before building. Use this session-local command when those directories exist.

```sh
export PATH="/Applications/ArmGNUToolchain/14.3.rel1/arm-none-eabi/bin:/opt/homebrew/opt/llvm@19/bin:$PATH"
```

Check arm-none-eabi-gcc --version and clang-tidy --version. The original worktree used a patched SDK 2.3.1. Let the Makefile prepare this worktree's own SDK. An external PICO_SDK_PATH bypasses automatic patching, so verify any external SDK before using it.

## 3.2 carryover and 3.3 reliability

- Read picocalc/src/kbd.c, main.c, core1.c and the HAL. The physical keypad and battery queries once stopped together while USB stayed alive. A Pico reboot failed to recover them. A complete power cycle restored both. Treat the cause as unresolved. Test controller NACK, timeout, bus contention, held keys, missing release, Ctrl and Shift variants, backlight changes, sleep and wake. Inject faults into the real driver through host doubles. Verify bounded retries, no infinite repeat, no phantom input, watchdog servicing, sane error reporting, and USB availability. Preserve the last usable brightness and avoid repeated controller resets. Keep the failure open if the controller still needs a physical reset.
- Verify dashboard navigation, separate Games screen, persistent reports, calendar, changing clock digits, network time, stale saved time, terminal echo and exit, unsaved editor prompts and SD draft recovery. Use the actual display size of 40 by 20 cells. Exercise the four language interpreters and the built-in PILOT demo. Keep shell and app behavior compatible.
- Compare linker maps and size-sorted symbols for Pico, Pico 2 and Pico 2 W. Measure stack high-water marks, heap minima and fragmentation during editing, network traffic, application launch and recovery. Investigate the organizer union, editor storage, graphics buffers, network buffers and pipe storage. Share only proven mutually exclusive lifetimes. Account for nested launches, callbacks and both cores. Preserve dirty buffers and clipboard data. Treat 60–100 KiB saved as an exploratory goal. Report measured savings and runtime costs separately. Test allocation failure, cancellation and repeated launch/exit cycles.

## 3.4 storage

Extend ramdisk.c, FAT, syscall wrappers and the existing path helpers. Provide a common interface for SD and RAM with explicit capacity, mount status, errors and cross-volume copy. Retain existing paths and aliases. Implement file associations, cancellable copy, trash/restore, document snapshots and a read-only integrity check. Prototype a bounded recovery log for interrupted metadata updates on disposable images. Test FAT16/32, long names, full disks, malformed paths, removal, remount, short writes and power interruption at each commit boundary. Verify recovery returns the original or complete replacement using byte comparisons. Expose any limitations in the guide.

## 3.5 execution and services

Build a bounded cooperative job model using existing service queues, timers and core ownership. Add keyboard, timer, storage and network events, device status and an opt-in service registry. Implement ps, jobs, fg, bg and kill for cooperative jobs. Start with copies, reminders and time sync. Preserve a responsive shell during long operations. Enforce a single foreground input/display owner. Release files, locks and buffers on cancel. Exercise queue overflow, starvation, timer wrap, repeated cancellation, SD removal and Wi-Fi loss. Document which operations can yield. Keep trusted native code explicitly identified.

## 3.6 connectivity

Extend HB Link for status, directory browsing, verified transfers, remote file access and optional print spooling. Keep local operations available offline. Qualify interrupted transfers, reconnects and integrity checks on synthetic fixtures. Evaluate an SSH client, FTP interoperability and a compact text browser against RAM, licensing and maintenance costs. Use maintained implementations and verified peers. Keep services opt-in, restrict file access to approved roots, protect credentials, and keep plaintext protocols away from sensitive data. Provide capability messages on boards without radios. Record measured obstacles and bring scope decisions to James before dropping a requested capability.

## 3.7 development and retro computing

Extend the current editors and SDK with language selection, syntax highlighting, diagnostics linked to source lines, run/cancel, samples and source-level stepping where supported. Cover BASIC, Tiny C, Forth and built-in HB PILOT. Keep unsaved text safe during run, cancel and errors. Exercise existing BITE and MAPP binaries, ABI probes, packaging and on-device package workflows. Evaluate assembler, disassembler, 6502 and Z80 emulation, virtual KIM-1, FREDDIE PILOT, CP/M and Apple-1-style monitor as optional loadable applications. Use original, compatible or user-supplied materials. Prove CPU behavior with test vectors and document supported peripherals. Keep optional modules outside the boot-critical path.

## 3.8 Burrows Micro

Keep RASH available at boot. Implement startx as a reversible entry to a lightweight keyboard-driven desktop. Reuse the UI theme roles, dashboard, launcher, file browser, status bar and focus management. Provide icons with readable labels, a task switcher, battery, time and network indicators. Start with one focused view and retained state for suspended jobs. Draw changed regions only. Test both light and dark themes, long filenames, keyboard-only access, consistent Esc/back navigation and recovery to the shell after errors. Verify no stale overlays, clipped hints, flashing, lost drafts or accidental exits on physical hardware.

## 3.9 stabilization and 4.0 finish

Freeze the agreed feature set. Exercise upgrade and recovery from 3.1 and 3.2 using copies of legacy fixtures. Verify safe boot, corrupt configuration recovery, missing SD, offline startup, low memory, repeated idle/wake, concurrent jobs, interrupted transfers and an overnight endurance run. Track results separately for each board and each exact image. Document every unresolved requirement or explicitly approved deferral. Require working recovery and no open data-loss, input-lockup or boot-blocking defects before recommending release.

For each candidate run make test, make all-targets, make size-gate, make quality-check, make format-check, make lint and make flasher-check. Check that clang-tidy actually ran. Run SDK and starter-pack checks from current repository instructions. Use the pinned, patched SDK and a consistent compiler. Keep the existing size gates, stack reserve and Pico 2 W credential sectors at 0x3fd000 through 0x3fffff protected. Check the actual ELF end address. Verify UF2 target, checksum and reproducibility. Record host, simulator, CI and physical results independently. Do not convert a skipped test to a pass.

Use synthetic data, isolated builds and disposable fixtures. Keep secrets and personal files out of logs. Preserve GPL-3.0-only and legacy notices. Obtain owner authorization for flashing, physical media changes, destructive recovery, pushing, merging, tagging and publishing. Prepare concise release notes, install and rollback instructions, compatibility matrix, verified artifacts and SHA-256 manifest. End the feature roadmap at 4.0.
