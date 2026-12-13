# 3.2 acceptance ledger

Baseline 25520d2; historical reference 88df321. Existing 3.1 host baseline:
3269 checks, zero failures, ASan/UBSan. All 158 historical registry names
and 108 historical dispatch aliases are present. The registry missed two
current aliases (packages and pkg) before the 3.2 correction.

| Gate | Status |
| --- | --- |
| Registry and command documentation | PASS: 201 names, zero missing docs |
| Bounded legacy file reads | PASS: 3285 host checks, zero failures (ASan/UBSan); 16 new checks |
| Full application parser and mutation regression coverage | Pending |
| Sprite studio | Pending |
| Tiny C refinement | Pending |
| Organizer and dashboard | Pending |
| Legacy tool polish | Pending |
| All-target builds and hardware acceptance | Pending |

December 13, 2026: `make test`, `make doc-consistency-check`,
`make command-registry-check`, `make format-check`, and
`git diff --check` passed on the Mac. Initial guards reject incomplete
reads, embedded NULs, oversized files, excess records and several malformed
or overlong fields. This is not complete parser/mutation qualification:
strict numeric parsing, comment preservation, date arithmetic, input limits
and end-to-end app testing remain open. No physical device or user data was
modified. Firmware compilation and hardware checks remain required.
