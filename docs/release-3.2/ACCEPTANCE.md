# 3.2 acceptance ledger

Baseline 25520d2; historical reference 88df321. Existing 3.1 host baseline:
3269 checks, zero failures, ASan/UBSan. All 158 historical registry names
and 108 historical dispatch aliases are present. The registry missed two
current aliases (packages and pkg) before the 3.2 correction.

| Gate | Status |
| --- | --- |
| Registry and command documentation | PASS: 201 names, zero missing docs |
| Bounded legacy file reads | PASS: 3285 host checks, zero failures (ASan/UBSan); 16 new checks |
| Full application parser and mutation regression coverage | PARTIAL: all five parsers and serializers covered on the host; shell command paths pending |
| Sprite studio | Pending |
| Tiny C refinement | Pending |
| Organizer and dashboard | Pending |
| Legacy tool polish | Pending |
| All-target builds and hardware acceptance | Pending |

December 13, 2026: `make test`, `make doc-consistency-check`,
`make command-registry-check`, `make format-check`, and
`git diff --check` passed on the Mac. The five organizer parsers and
serializers now live in `core/organizer.c` and are exercised directly by
`test_organizer.c`: strict numeric fields, record and field limits,
malformed records, and comment retention across rewrites. Habit dates use
real calendar arithmetic; a rewritable document whose comments exceed the
preservation pool is refused instead of overwriting the file. All 3399 host
checks pass under ASan/UBSan. The shell command paths themselves are not yet
driven end-to-end: they remain covered through the shared helpers only. No
physical device or user data was modified. Firmware compilation and hardware
checks remain required.
