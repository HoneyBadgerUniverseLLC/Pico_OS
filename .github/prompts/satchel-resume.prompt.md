y---
description: Resume Satchel/OS 4 development from the latest verified milestone
agent: agent
---

Use the current Satchel-4-Ultimate checkout only. Read the workspace
instructions and pico-4-master prompt. Check git status and the latest
ledger. Resume implementation now. Do not repeat completed milestones.

At the 86cd970 handoff the next independent work is 3.4 storage. Start
with picocalc/tests/test_fat.c and picocalc/src/fat.c. Build a disposable
FAT16 and FAT32 fixture with sector-write interruption at each metadata
commit boundary. Remount from saved bytes with no retained driver state.
Check for the complete old file or complete new file, never a mixture.
Check allocation integrity and a second recovery pass. Record the baseline
failure before implementing a bounded recovery-log prototype. Include
full-media and malformed-log cases. Keep the prototype isolated until the
on-disk compatibility and failure tests justify integration.

Run host tests and all board builds. Update the ledger with the exact
commands, observed outcomes, remaining limitations and next executable
step. Continue independent work per the master plan. No hardware access,
flashing, external publication or changes to other worktrees.
