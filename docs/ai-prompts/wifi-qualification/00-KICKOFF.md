# Pico/OS Wi-Fi qualification — kickoff
Act as lead firmware engineer for Honey Badger Universe LLC. Diagnose and fix Pico 2 W Wi-Fi before adding features. Inspect existing uncommitted changes first; preserve RASH branding and Pico/OS screensaver.

## Hardware evidence
Physical Pico 2 W previously connected to the same network with standard firmware. Pico/OS scans WPA2 successfully. Inline credentials return -7 (authentication rejected); interactive entry causes reboot. dmesg confirms watchdog timeout. Prior asynchronous connection/poll watchdog patch failed to eliminate reset. Host tests: 1689 checks, zero failures before diagnostic additions. Do not treat compilation as hardware qualification.

## Work
Compare CYW43/lwIP initialization, join, polling, clocks, pin assignments, stack and power handling against known-working standard PicoCalc firmware. Capture precise driver stage and reset cause; investigate differing credential input paths. Fix credential handling, cancellation and secret exposure in history/serial logs; never print or retrieve actual passwords. Audit blocking network calls. Preserve watchdog protection; do not blindly increase stack beyond linker region. Build Pico 2 W, then Pico/Pico 2 regression builds and host tests. Verify actual fresh UF2 and checksum. With owner supervision, test scan, authentication, DHCP, DNS, ping, NTP, HTTP/HTTPS, downloads and reconnection. Document evidence and limitations. No release or tag without owner approval; tentative target 2.9.2.

## Environment
Workspace ~/PicoOS; SDK picocalc/pico-sdk; build picocalc/build-pico2w; fresh output PicoOS.uf2 (NOT stale PicoOS_pico2w.uf2). Enumerate serial devices; do not touch separate RP6502 console. Preserve SD data; no automatic flashing without owner approval. Existing local RASH commit and uncommitted diagnostics must be reviewed, not discarded. Start with source audit and reproducible test plan, then implement and validate.
