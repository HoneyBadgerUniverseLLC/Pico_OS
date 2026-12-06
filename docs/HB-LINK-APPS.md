# HB Link applications

Pico/OS participates in the optional local HB Link room hosted by a Mac.
Use the relay documentation in the Gizmo_OS repository:
https://github.com/James-HoneyBadger/Gizmo_OS

The existing physical Pico 2 W 3.0.0 firmware can use fetch BASE/PATH
without replacement. A dedicated hblink HOST:PORT/h/ROOM PATH command
is included in this development branch. It accepts private IPv4 relay
addresses and bounded printable paths. No credential or flash writes.

Physical tests with the existing fetch command confirmed both directions
of messaging with Mac and Gizmo/OS (Mac relay), a three-node shared counter,
and a tic-tac-toe move with Gizmo/OS, observed from the Mac.
The new hblink command is build-tested for Pico 2 W only; not flashed.
Use only non-sensitive data on a trusted LAN. The room is ephemeral.
