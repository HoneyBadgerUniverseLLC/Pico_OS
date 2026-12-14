# Satchel/OS 3.2 — Heritage Refinement

Development baseline: 25520d241c1caa0c6f3e92b928d3f6ffb0fd045b
(3.1.0 plus README refinements). Historical source: 88df321 (May 18, 2026,
Mellivora PicoCalc 2.4.0-dev). All 158 historical registry entries and 108
historical application dispatch aliases survived into 3.1. Preserve them.

## Milestones

1. Data integrity and compatibility: refuse partial, oversized, malformed
   legacy organizer files without overwriting them; test the actual parsers,
   input limits, FAT failure and reboot recovery. Keep formats compatible.
   Fix command discovery and registry consistency. No silent truncation.
2. Sprite studio: graphical indexed-color editing, keyboard navigation,
   palette, preview, undo within memory budget, validated import of legacy
   16x16 monochrome text, non-destructive BITE SDK asset export.
3. Tiny C: preserve existing syntax and programs; improve diagnostics,
   editing integration, examples, cancellation and bounded execution.
4. Organizer: accessible launcher for notes, tasks, planner, journal, habits
   and bookmarks. Unified daily dashboard, validated import/export and
   recovery. No cloud dependency or automatic conversion of existing data.
5. Polish legacy tools: dashboard, timer, stopwatch, keyboard navigation,
   readable consistent controls; keep the shell commands available.
6. Qualification: sanitized host tests, registry/docs/format/static analysis,
   firmware builds and resource budgets for all three boards; exact-byte
   PicoCalc hardware qualification on disposable SD fixtures. Verify legacy
   data and package compatibility and full reboot/power-cycle behavior.
   Release only after owner approval; don't change the 3.1.0 tag.

## Scope and constraints

Prioritize refinement over more commands. Preserve GPL-3.0-only, legacy MIT
grants, ABI and SD formats. Treat native code as trusted, not sandboxed.
Never flash or touch real user files as part of automated testing. Keep
VERSION at 3.1.0 until coordinated 3.2.0 candidate qualification.
