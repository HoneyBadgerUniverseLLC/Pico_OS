# Satchel/OS 4.0.0 Golden qualification

Recorded December 17, 2026 (Central). Evidence is separated by host/build,
simulator, physical observation and unavailable tests. This record is not
a security certification.

## Exact release assets

Base source: `7c643460c0f7d648b74bff5b1f60c4f1d124b2b3`.
The Golden source changes remove the Alpha banner and exclude v4.0.0
from automatic release rebuilding. The latter preserves the exact tested
UF2 files. Generated report timestamp changes are not part of the release
source. Patched Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`,
Arm GNU 14.3.1 and LLVM 19 were used.

| Asset | SHA-256 |
| --- | --- |
| SatchelOS_v4.0.0_pico.uf2 | dae8a51a982ea69359cdb6105b63ae9189d5723550eea25e35972320c7eb4d6b |
| SatchelOS_v4.0.0_pico2.uf2 | a75e40b9f05375771b75eae333161e278d0a673191e7b25c59692f84cf830cae |
| SatchelOS_v4.0.0_pico2w.uf2 | 0dd71631abc446d63ef6bdd8a7e75aa44846a53a149e78b8afba5ae76bc23920 |
| sd_starter_pack.zip | 1d8213531d85fd5f5d5a0a1eefdcfdf55c2a4ed8652a986370e2bcf68791af28 |

All staged checksums passed. Independently reconverted UF2s matched their
ELFs, and the December 17 rebuild matched all three staged UF2s byte for
byte. Pico 2 W image ends at 0x10109400 exclusive, below the reserved range.

## Automated and simulated (PASS)

- 11,189 sanitized host checks, zero failures.
- All three firmware targets and committed flash/RAM/heap size gates.
- Quality, formatting, lint (warnings present), flasher, starter pack,
  document/command registry consistency. The lint run processed 37
  portable and 24 firmware translation units.
- Simulator, mdev and Hub checks.
- Base commit CI quality and static analysis passed:
  <https://github.com/HoneyBadgerUniverseLLC/Satchel_OS/actions/runs/49807153520>.

## Physical Pico 2 W

Earlier Alpha: owner reported all 43 selected tasks good, 10/10 cold
and 10/10 warm starts, an eight-hour passive monitor passed. On a spare
SD card the owner reported full scan and write/read persistence good.
These are not individually instrumented Golden results.

On December 16 the previous image was privately backed up. The matching
3.2.1 rollback UF2 was hash-verified, flashed and verified, and booted
with keyboard, FAT and spare-file contents intact. The exact Golden
Pico 2 W UF2 above was then flashed and independently verified. It
booted with the 4.0.0 banner, SD ready on the first attempt, FAT mounted,
no keyboard errors, and the spare file unchanged.

Golden passive endurance: December 16 16:47:44 to December 17 00:47:44.
All 481 minute samples were present with monotonically increasing
uptime (44 to 28,845 seconds), zero flagged samples and empty stderr.
All keyboard checks reported zero failed polls and recoveries. All
samples showed zero open handles. The 33 periodic SD checks were
unflagged, including verification of the synthetic spare-card file.
Minimum free heap 99,440 bytes; maximum stack high-water 6,600 of
16,384 bytes. Battery 100% at both endpoints.

Live December 17 follow-up: firmware reported 4.0.0, build timestamp
December 16 07:37:11, uptime 36,137 seconds, zero keyboard failed polls
and recoveries, battery 100%, 99,440 bytes free heap (same minimum),
5,600 of 16,384 bytes stack high-water and zero open handles. The quick
SD check found initialized media, valid boot signature and mounted FAT.
This is a separate live observation, not an extension of the logged
eight-hour run.

## Unavailable or limited

Original Pico and Pico 2 physical testing unavailable. The Golden
eight-hour test was passive; it does not prove continuous active
typing, real keypad wake, long playback, interrupted network
transfers, absent-card boot, repeated exact-Golden cold/warm boot
matrix or physical power cuts. The keyboard/battery issue did not
recur in the monitor, but its root cause is unresolved. No production
FAT journal is present; keep independent backups.

See [release notes](RELEASE-NOTES.md) and the historical
[development ledger](STATUS.md) for additional evidence, limits and
safe rollback steps.
