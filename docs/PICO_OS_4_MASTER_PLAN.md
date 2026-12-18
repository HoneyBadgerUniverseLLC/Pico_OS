# Satchel/OS 4.0 Ultimate — master plan

This plan follows the definitive 4.0 directive. It supersedes the earlier
internal milestone labels; the running evidence log remains
[STATUS.md](release-4.0/STATUS.md) and the qualification record is
[PICO_OS_4_QUALIFICATION.md](PICO_OS_4_QUALIFICATION.md).

## Authority and scope

- Repository: `HoneyBadgerUniverseLLC/Satchel_OS`
- Branch: `development/pico-4.0.0`
- Target: 4.0.0, the final major feature release
- License: GPL-3.0-only with the existing historical grants preserved
- Version file: stays at `3.2.1` until candidate qualification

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

## The trip away from the desk

Start offline at RASH. Open a note from Burrows Micro, edit a PILOT lesson,
run it, fix a highlighted error and return to the same editor position.
Copy the lesson to microSD while a reminder runs. Disconnect the network
mid-transfer, keep working, then send a verified copy to the Mac with HB Link.
Return to RASH without losing the open document. This is the end-to-end
acceptance exercise for Pico 2 W. Use local export on non-wireless boards.

## Release baseline

Start from v3.2.1 (affcafa). At planning time the remote development branch
was eleven commits behind with no unique commits. Recheck ancestry and local
work before integration. Preserve uncommitted work and use a fast-forward
only if the branch still permits it. Keep the development version at 3.2.1
until candidate qualification. Earlier measurements remain historical.

The release passed 4,245 sanitized host checks and five PR checks.
The local size gate reported these byte counts. Heap figures are build
estimates, not runtime allocations available to a decoder.

| Board | Flash | Static RAM | Heap estimate | Physical evidence |
| --- | ---: | ---: | ---: | --- |
| Pico | 438,212 | 183,348 | 74,356 | Build only |
| Pico 2 | 444,476 | 246,976 | 272,280 | Build only |
| Pico 2 W | 1,076,028 | 334,712 | 183,376 | Flash verified, serial checks |

The [3.2.1 release](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/releases/tag/v3.2.1)
records the exact tested image. After flashing, three CMD55 timeouts left
the card unmounted. Manual mount and a small RAM–SD–RAM text copy passed.
One warm reboot mounted on the first attempt. Repeated keyboard diagnostics
reported zero failed polls or recoveries. Neither intermittent issue is closed.

## Assessment summary

Strengths to preserve:

- Small, direct C11 firmware with a portable `core/` host-test surface.
- Working shell, editors, four languages, dashboard, games, FAT and HB Link.
- Existing size budgets, stack reserve and Pico 2 W credential protection.
- Reproducible build path with a pinned, patched SDK.

Defects and gaps found in the initial review, updated for 3.2.1:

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
  mutex. Physical smoke checks passed, endurance remains open.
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

- Remove the boot-time dependency on Wi-Fi. (Earlier build measured a 3.87–4.40 s banner.)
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

## Internal milestones

Follow the [implementation brief](../.github/prompts/pico-4-master.prompt.md).
These checkpoints do not require public releases. Targets below are proposed
acceptance tests. Record actual outcomes separately.

| Stage | Deliverable | Demonstration required to advance |
| --- | --- | --- |
| 3.3 Reliability | Dependable boot, input and exits | Pass the startup and controller matrix below. Every app returns input and display ownership. |
| 3.4 Storage | Unified file manager, associations, cancellable folder copy, trash, snapshots and integrity checks | On disposable FAT16/32 images interrupt every metadata transition. Compare bytes after remount. Preserve originals on failed moves and destination conflicts. |
| 3.5 Jobs | Cooperative services, reminders and background copies with `ps`, `jobs`, `fg`, `bg`, `kill` | Cancel a copy, deliver a reminder and resume editing. No orphaned handles, stuck keys or duplicate foreground owners. |
| 3.6 Connectivity | HB Link browsing, verified transfer, reconnect and optional print queue | Drop the connection mid-file. Preserve the prior file and local shell, retry and compare hashes. Keep remote access opt-in. |
| 3.7 Development | Edit, run, stop and diagnose BASIC, Tiny C, Forth and HB PILOT. Support stepping where feasible. | Run bundled examples and existing BITE/MAPP fixtures. Verify error location, cancellation and preservation of unsaved edits. |
| 3.8 Burrows Micro | Reversible `startx`, task switcher, readable light and dark themes, status indicators and shared file browser | Complete the trip above by keyboard alone. Restore cursor, scroll and focus. Exit to a working RASH prompt. |
| 3.9 Stabilization | Freeze features, rehearse upgrades and rollback | Verify copied 3.1 and 3.2 profiles, low memory, corrupted settings, offline use, interrupted operations and overnight operation for each supported image. |
| 4.0 Ultimate | Alpha scope freeze, beta hardware trials, RC artifact freeze and final approval | Repeat the full matrix on the exact candidate. Attach separate board results, hashes, recovery instructions and remaining limitations. |

### First engineering cycle — 3.3

1. Reproduce CMD55 loss using the actual SD driver with scripted transport
   responses. Cover delayed readiness, no reply, removal and absent media.
   Check that the shell remains usable, an absent card causes no writes,
   and recovery never runs startup scripts twice. Capture timing and response
   codes before changing retry policy.
2. On Pico 2 W run ten cold starts, ten warm starts and a post-flash start.
   Include offline, unavailable saved Wi-Fi and absent-card cases. Record
   reset cause, time to usable prompt, mount attempts and result per run.
   Proposed healthy-card target is five seconds to an interactive prompt.
   Record degraded boot separately and require bounded fallback.
3. Inject keyboard NACK, timeout, contention and lost release events. Then
   exercise modifiers, held keys, battery polling, backlight, networking
   and 50 sleep/wake cycles during an eight-hour hardware run. Capture
   `kbdtest` counters and verify real keystrokes after wake.
4. Run each app through 25 launch/exit cycles where automation permits.
   Compare heap, stack high-water marks, open handles and input ownership
   before and after. Include sprite controls on real hardware.
5. Keep core 1 disabled until measured work justifies it. Correct stale
   architecture claims, keep routine networking quiet and retain diagnostic
   detail on demand. Do not change size limits to make a failing build pass.

### Satchel Media — RP2350

Track [issue #11](https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/issues/11).
Prototype after 3.5 and integrate the same transport controls into RASH,
the browser and Burrows Micro by 3.8. Keep the RP2040 build fully usable
without the decoders.

- Stream MP3 from SD into a bounded PCM ring and resample to the existing
  16 kHz PWM path. Keep decoding and file reads outside interrupts.
- Start video at 160×120 MJPEG, 10 fps, with tiled rendering and a host
  conversion tool. Measure dropped frames, audio drift and input latency.
  Try 320×240 or 15 fps only with measured headroom.
- Run synthetic fixtures for 30 minutes on each RP2350 target. Record peak
  memory, stack margin, underruns, pause, removal, malformed streams and
  clean exit. Require no writes to media files and no regressions to input,
  boot, Wi-Fi or system sounds. Review decoder licenses before inclusion.
- Evaluate general MP4 support, retro CPU emulation, assembler tools, SSH,
  FTP and text browsing separately. Document costs, compatibility and owner
  decisions before expanding scope.

### Candidate handoff

Run the full build and quality commands in the implementation brief. Confirm
static analysis actually ran. Check ELF and UF2 placement against the Pico
2 W reserved flash range 0x3fd000–0x3fffff. Verify rollback on test media.
Match the published UF2 hashes to the qualified images. Keep automated,
simulated, physical and unavailable results separate. Block release on
known data loss, input lockup or boot blockers. Record owner decisions on
any proposed deferral. After 4.0, limit work to maintenance, compatibility,
security and data integrity.

## Definition of done

The section 20 criteria govern. Evidence must be separable into automated,
simulated and physical results. A skipped test is not a pass, and a compiled
image is not a hardware qualification.
