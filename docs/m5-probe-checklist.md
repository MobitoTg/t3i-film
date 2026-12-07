# M5 S0: body probe checklist (about 10 minutes)

Purpose: find out what the 600D actually delivers for free card space, cluster size, battery level and auto power-off, how the half-shutter flag behaves, and how long a DCIM folder listing and a small atomic file write take. The result decides the guards and the timing budget of the darkroom queue (docs/m5-queue.md, S3). Nothing here develops, changes or writes any Canon setting: the probe only listens, plus it writes `T3IFILM/PROBE.TXT` and a short-lived `T3IFILM/PROBE.DAT` (4 KB, removed again).

Build: `AUTOEXEC.BIN` from `make probe-build` (a camera build, not the emulator one). It shows **t3i-film <hash>-probe** in the overlay, which tells you it is the right one. It is a separate build from the normal firmware; the normal build contains no probe code.

Needs: the sacrificial body, a card with this `AUTOEXEC.BIN`, `T3IFILM/` and no `SAFE` file, a charged battery (any level is fine, note which bars show). mbito copies `AUTOEXEC.BIN` himself. Set quality to **RAW+JPEG L** if you have it, else JPEG L. Auto power off: write down its current value, then set it to **4 min** (the M5 recommendation; it also keeps the camera awake for the test).

1. Note before: battery bars (full / 2 bars / ...) and the Auto power off setting in Canon's menu (the value from before you changed it). Close the menu.
2. Power on. Expect two LED blinks and the overlay "t3i-film <hash>-probe". Leave the camera alone for **30 seconds** (the probe times the card at rest and lists what never reports).
3. **Shoot 3 photos**, a few seconds apart, and wait for the card LED to go off after each. (The probe times the DCIM listing again about 3 s after each shot's card job, for the first three shots.)
4. **Half-press the shutter**, hold about 3 seconds, release. Do this twice. Do not take a photo on these.
5. Press **MENU**, wait 3 seconds, press MENU again to leave. Then press **PLAY**, wait 3 seconds, press PLAY to leave.
6. Optional, 1 minute, only if you like: press the live view button, wait 3 seconds, press it again.
7. **Power off with the power switch.** (Not the battery.) Note anything odd: a Canon error message, a missed shot, a lag you noticed. If nothing, write "nothing".
8. Take the card out the usual way and **copy** (never move) `T3IFILM/PROBE.TXT` and `T3IFILM/LOG.TXT` to the PC. Send both back, plus your notes from steps 1 and 7 (battery bars before, Auto power off value, anything odd).

What Forge reads from it: which of the candidate properties delivered anything, with what length and value (free space, cluster size, battery bars and report, auto power-off), whether a shot changes free space and whether Canon delivers the new value or we must count our own bytes, the half-shutter flag against button events 0x48/0x49, and the listing and 4 KB write times on a real card (the guess to check is 50 to 150 ms each).

If anything makes the camera hang or misbehave: pull the battery, remove the card, and use a card without our files; nothing is written to the camera itself. The probe never writes a property and never touches DCIM.
