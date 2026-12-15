# HB Link applications

Satchel/OS participates in the optional local HB Link room hosted by a Mac.
Use the relay documentation in the HB Link repository:
https://github.com/James-HoneyBadger/HB_Link

The existing physical Pico 2 W 3.0.0 firmware can use fetch BASE/PATH
without replacement. A dedicated hblink HOST:PORT/h/ROOM PATH command
is included in this development branch. It accepts private IPv4 relay
addresses and bounded printable paths. No credential or flash writes.

Physical tests with the existing fetch command confirmed both directions
of messaging with Mac and Gizmo/OS (Mac relay), a three-node shared counter,
and a tic-tac-toe move with Gizmo/OS, observed from the Mac.
The new hblink command is build-tested for Pico 2 W only; not flashed.
Use only non-sensitive data on a trusted LAN. The room is ephemeral.

## Native file exchange (development candidate)

The optional HB Link room now supports binary offers up to 4096 bytes:

    hbput HOST:PORT/h/ROOM TO ROOTFILE
    hbget HOST:PORT/h/ROOM FROM ID SIZE SHA256 NEWNAME

Use mac or gizmo as the other node and a root-level 8.3 filename. hbput
reads the selected file and compares its locally calculated SHA-256
with the relay's sealed digest. hbget requires the expected size and
digest explicitly, rejects existing destinations, checks the payload
before creating a file, then checks the saved file by reading it back.
If readback fails, inspect the destination; it is not silently removed.
Interrupted uploads leave a staged offer for explicit inspection or
discard. No automatic retries or execution of received files.

This is a private-LAN, non-sensitive data protocol, not encrypted
per-device authentication. Do not use it for passwords or private files.
The Pico 2 W candidate compiles; 1692 existing host checks pass.
The two new native commands have not been physically qualified.

## Distributed Life worker

    hblife HEXROWS
    hblifework HOST:PORT/h/ROOM

The local command accepts 3 to 10 packed bytes (8 columns, bit 0 at
x=0), with input halo rows at the top and bottom. It computes interior
rows using fixed-edge Conway B3/S23 and prints HBLIFE followed by the
packed result. The network command fetches one job and submits its
locally computed result over Wi-Fi, then returns to the shell.
No automatic background worker, firmware changes or external services.
Compiled Pico 2 W candidate; 1700 host checks pass. Physical testing
of these new commands remains pending.

## Satchel/OS 4.0 Alpha

Use `hbdir HOST:PORT/h/ROOM mac` or replace mac with gizmo to inspect the incoming offer. The relay shares one staged offer per directed peer pair. It does not expose a remote disk. A dropped connection leaves the prior local file untouched. Retry with the same ID, length and trusted digest after reconnecting. Use a new destination for each completed download.

For an optional local print queue, send a plain ASCII TXT file with `hbput HOST:PORT/h/ROOM mac NOTE.TXT`. On the relay host set HB_LINK_ROOM to the room identifier and run `python3 tools/hb-link/print_queue.py ./pending --host LOCAL_IPV4 --port 8766`. Use the actual bind address and port. Review the text before printing it. The utility only stages a verified text copy, leaves the offer intact and refuses duplicate jobs. It never contacts a printer.
