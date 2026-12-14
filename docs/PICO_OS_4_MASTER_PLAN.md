# Satchel/OS 4.0 master plan

This plan follows the definitive 4.0 directive. It supersedes the earlier
internal milestone labels; the running evidence log remains
[STATUS.md](release-4.0/STATUS.md) and the qualification record is
[PICO_OS_4_QUALIFICATION.md](PICO_OS_4_QUALIFICATION.md).

## Authority and scope

- Repository: `HoneyBadgerUniverseLLC/Satchel_OS`
- Branch: `development/pico-4.0.0`
- Target: 4.0.0, the final major feature release
- License: GPL-3.0-only with the existing historical grants preserved
- Version file: stays at `3.2.0` until candidate qualification

4.0 is complete only when the acceptance criteria in section 20 of the
directive are satisfied with evidence. Feature count, version labels and
subjective percentages are not completion evidence.

## Mission

Satchel/OS is a complete miniature personal computer, not a collection of demos.
A user must be able to power on the PicoCalc and immediately have a useful,
dependable environment without another computer.

Governing principles, in priority order:

1. Reliability before complexity.
2. Efficiency before unnecessary abstraction.
3. Consistency before feature proliferation.
4. Simplicity without losing capability.
5. Preserve everything that already works.
6. No unfinished or decorative functionality presented as complete.

## Current baseline

Baseline `20feae1`; current work is on `development/pico-4.0.0`. The measured build in the qualification record includes the boot and `kbdtest` increments.

- Host tests: 4200 checks, 0 failures under ASan/UBSan.
- Warm boot: 3.87–4.40 s to the shell banner with no Wi-Fi connection.
- All three firmware targets build with Arm GNU 14.3.Rel1 and patched Pico
  SDK 2.3.1.
- Keyboard state machine is host-tested and was flashed to the Pico 2 W;
  the repaired image reports `Keyboard: OK, 0 failed polls` and 100% battery.
- SD/RAM volume view and cross-volume copy are host-tested and exposed through
  `df`, `cp` and `mv`.
- The inherited 3.2 history is an ancestor; no post-`f158365` 3.2 fix is
  outstanding.

Exact sizes, startup timings and the physical evidence are in the
qualification record.

## Assessment summary

Strengths to preserve:

- Small, direct C11 firmware with a portable `core/` host-test surface.
- Working shell, editors, four languages, dashboard, games, FAT and HB Link.
- Existing size budgets, stack reserve and Pico 2 W credential protection.
- Reproducible build path with a pinned, patched SDK.

Defects and gaps found in the initial review:

- **Boot was blocked by Wi-Fi.** Warm reboot reached the shell banner only
  after 16–23 s because saved-network association and DHCP ran before the
  shell. The deferred-connection repair now reaches the banner in 3.87–4.40 s
  and boots offline.
- **Keyboard lockup is unresolved.** An independent 3.1.0 session reproduced
  the keypad+battery stop while USB stayed alive. The repaired image passes a
  smoke test, but the original condition has not been explained or endured.
- Core 1 exists in `_core1_entry` but is not launched; `sysinfo` reports
  `Core 1: disabled`. The architecture document claims otherwise, so the
  documentation and the implementation must be reconciled or core 1 enabled
  with evidence.
- `i2cdetect --bus 1` uses the free GP2/GP3 mapping rather than the keyboard
  GP6/GP7, which limited the independent lockup diagnosis. A bounded
  `kbdtest` now reads the keyboard and battery registers under the driver
  mutex; physical validation is pending.
- NETDIAG/DHCP trace output is verbose on the first lazy connection. It is
  useful during bring-up but is not release-quality console output.
- Storage copy refuses existing destinations and has no file associations,
  directory copy, trash/restore, snapshots or metadata recovery log yet.
- No repeatable application launch/exit matrix, stack high-water or heap
  profiling evidence exists for 4.0.
- Cold-start (power-cycle) timing, Pico and Pico 2 physical qualification, and
  offline-without-SD startup are unmeasured in this branch.

## Workstreams

Work is ordered so defects are resolved before optional features.

### A. Boot and responsiveness (first)

- Remove the boot-time dependency on Wi-Fi. (Verified: 3.87–4.40 s banner.)
- Keep the shell usable while the radio is down. (Verified offline.)
- Measure warm and cold startup separately.
- Bound every network operation that can block the input loop.

Exit criteria: banner and prompt within a documented budget with and without
saved Wi-Fi; no network failure prevents local commands.

### B. Input and application lifecycle

- Keep the keyboard state machine and recovery behavior tested.
- Use `kbdtest` for raw controller diagnostics when input misbehaves.
- Audit every built-in app for a documented exit path, input ownership and
  resource release.
- Add an automated launch/exit matrix where the host mocks allow it.

Exit criteria: no application can trap the user; repeated launch/exit cycles
pass; the keyboard lockup endurance run is recorded.

### C. Storage reliability

- Exercise FAT16/FAT32, long names, full cards, removal and interrupted writes.
- Add the remaining 4.0 storage surface incrementally: associations,
  cancellable directory copy, trash/restore, snapshots, integrity check and a
  bounded recovery log on disposable images.
- Keep existing paths and aliases compatible.

Exit criteria: byte-verified recovery, documented limits, no silent data loss.

### D. Languages and native applications

- Preserve BASIC, Tiny C, Forth and built-in HB PILOT.
- Keep diagnostics tied to source lines and cancellation safe.
- Keep the ABI and `.bite` documentation accurate; keep optional retro
  modules outside the boot-critical path.

### E. Personal computing surface

- Refine the dashboard, launcher, editor, file manager, settings and clock.
- Remove clipping, stale overlays, flashing and overlapping entries.
- Keep keyboard-only navigation and consistent Esc/back behavior.

### F. Networking and HB Universe

- Qualify reconnection, DNS, NTP, remote shell and HB Link on Pico 2 W.
- Keep insecure protocols documented and opt-in.
- Never embed credentials or private configuration.
- Keep offline operation useful.

### G. Resources and release engineering

- Record firmware text/data/BSS, UF2 size, programmed span, heap, stack
  headroom, startup and launch times for every milestone.
- Keep `make test`, `make all-targets`, `make size-gate`,
  `make quality-check`, `make format-check`, `make lint` and
  `make flasher-check` honest.
- Do not refresh committed size baselines without owner approval.

## Milestones

These are checkpoints, not publication requirements.

| Milestone | Scope | Exit criteria |
| --- | --- | --- |
| 3.2 Foundation | Inherited 3.2 work, application regressions, keyboard/display/storage stability, resource baselines | Baseline evidence recorded; no known trap in the tested scope |
| 3.3 Programming | BASIC, Tiny C, Forth, HB PILOT, SDK and ABI documentation | All bundled programs run; diagnostics and cancellation covered |
| 3.4 Personal computing | Dashboard/Burrows, productivity apps, keyboard conventions | All included apps launch, exit and release resources |
| 3.5 System integration | Networking, HB Link, preferences, hardware abstraction and diagnostics | Offline and connected operation qualified on supported boards |
| 3.6 Reliability | Extended storage, failure recovery, memory and resource defects | Endurance and failure-injection evidence recorded |
| 4.0 Alpha | Feature-complete candidate | Scope freeze; no known critical defect |
| 4.0 Beta | Defect, performance and usability fixes; emulator and hardware qualification | Reproducible candidate images and per-board results |
| 4.0 RC | Interface, documentation and configuration freeze | Full release qualification, checksums, rollback |
| 4.0 Final | Owner-approved release | All mandatory criteria satisfied |

## Sequencing and blockers

1. Fix boot responsiveness; qualify it without Wi-Fi and with Wi-Fi.
2. Close the keyboard lockup question with an endurance run.
3. Reconcile core 1 and the NETDIAG output.
4. Continue storage reliability and the application lifecycle matrix.
5. Qualify networking and HB Link.
6. Freeze scope and run the full acceptance matrix.

Decisions that need the owner or hardware:

- Authorization for each physical flash or destructive media operation.
- Whether core 1 should be enabled on Pico 2 W or the documentation corrected.
- Whether committed size baselines should be refreshed at candidate time.
- Any deferral of a directive requirement.

## Definition of done

The section 20 criteria govern. Evidence must be separable into automated,
simulated and physical results. A skipped test is not a pass, and a compiled
image is not a hardware qualification.
