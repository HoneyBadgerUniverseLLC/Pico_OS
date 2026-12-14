# Satchel/OS 3.2.0

This is the first Satchel/OS release under the new name. The project was previously called Pico/OS.

- Run HB PILOT alongside BASIC, Tiny C and Forth.
- Edit indexed sprites, undo changes and export C assets.
- Open organizer reports from Home or Dashboard and dismiss them when finished.
- Start the shell before Wi-Fi connects. Use `kbdtest` to check the keyboard controller and battery.
- Copy files between the RAM disk and microSD card.

## Installation

Choose the UF2 for the board inside your PicoCalc. For a Pico 2 W use **SatchelOS_v3.2.0_pico2w.uf2**. Back up the card, hold BOOTSEL while connecting USB, then copy the UF2 to the mounted boot drive. The SD starter pack is optional. Preserve existing files when unpacking it.

## Verification and limitations

All three boards passed build and size checks. The host suite passed 4,243 checks. The Pico 2 W image was verified against flash on a PicoCalc. Seven Dashboard entries were exercised over USB. The Pico and Pico 2 builds have no physical verification for this release.

An intermittent keyboard and battery controller lockup remains under investigation. Extended physical typing and the sprite editor controls still need hardware testing. Save work regularly. If input stops, try `kbdtest` over USB serial and record the result.
