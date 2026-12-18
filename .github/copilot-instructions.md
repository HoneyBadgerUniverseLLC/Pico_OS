<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Satchel/OS 4.0 Ultimate

Read AGENTS.md, HBSS.md, docs/PICO_OS_4_MASTER_PLAN.md, the latest
docs/release-4.0/STATUS.md and .github/prompts/pico-4-master.prompt.md.
Check the actual branch, log, worktrees and local changes before editing.
Use development/pico-4.0.0 in this workspace. Preserve other worktrees,
unpublished commits, the release branch and the existing version metadata.

## Resume an interrupted session

Find the first unfinished, independently testable item in the ledger.
Check existing diffs and test results before repeating work. Run make test.
Implement a small change with a reproducer and verify it. Continue through
available work when a physical check is pending. Record the precise next
command, source revision, observed failures and limitations before stopping.

## Protect the device and data

While a hardware endurance run is active, leave its serial port, network
session, firmware, USB connection, power and SD card alone. Use disposable
in-memory media for recovery tests. Never run destructive tests on user
storage. Keep Wi-Fi credentials, private flash images and raw logs out of Git.
Separate host, simulator and board evidence by tested image. A prior board
run cannot qualify a later firmware build.

## Verify changes

Keep recovery bounded and error states visible. Compare exact file bytes,
directory entries, allocation state and free space after remount. Preserve
the only good copy and fail closed on unrecognized metadata. Test resource
exhaustion, interrupted writes, rollback and repeated recovery.
Run focused tests, make test, make all-targets, make size-gate and relevant
quality checks. Report skipped or failed checks explicitly. Do not publish
or tag a development milestone.
