# M5 S3 + S4: body checklist (about 50 minutes)

Purpose: the first run of the darkroom worker on the sacrificial body (docs/m5-queue.md, S3). It answers the yield check (does a queue of photos being developed slow a burst?) and the four open questions of section 15.3: the battery scale below full, live view and movie signals, whether free space is refreshed after **our own** writes, and whether the 0.2-0.5 s queue rewrites delay a capture. It develops real photos in the background for the first time on this body, so read "If anything goes wrong" first.

Build: `AUTOEXEC.BIN` from the card build Lady hands over. The overlay on the shooting screen shows **t3i-film <version>**; the version must be the one in Lady's hand-off, otherwise it is the wrong file. (The S4 menu rows, "Develop now" and the status line, are not in this build: the Trash menu is the M4 one. Do not use its last row, "Develop newest JPEG (test)", during this checklist; it refuses politely while the worker is busy but it muddies the timings.)

Needs: the sacrificial body only (never mbito's own T3i), a card with this `AUTOEXEC.BIN`, a `T3IFILM/` folder and **no `SAFE` file**, a stopwatch (phone is fine), and a second, empty-of-ours copy of the card or just the same card with a `T3IFILM/SAFE` file for step 2 (see there). Set quality to **RAW+JPEG L**. Auto power off: **4 min**. If you can, use a battery that is not full (half charged is ideal for step 4); note the bars.

What you will see: nothing new on screen. The worker is silent: you can only tell it is developing from the card LED (it flickers every few seconds while a photo is being worked on) and afterwards from `T3IFILM/DEV/<folder>/T3I_nnnn.JPG` files and `LOG.TXT`. Each photo takes about 26-30 s.

## 1. Boot (2 minutes)

1. Note the battery bars and the Auto power off value. Power on. Expect two LED blinks and the overlay with the version.
2. **Press any button once** (for example half-press the shutter and release). Reason: on the probe, Canon's GUI state stayed at 1 after power-on until the first user action, and the worker treats state 1 as "playback or menu" and waits. If your first photo is never developed without a button press, that is a finding; note it. (S4: the Trash menu's status line says **Darkroom: waiting for first button** until then; check it in section 6 step 1.)
3. Leave the camera alone for 30 s.

## 2. Yield check: burst with and without a queue (15 minutes)

The pass bar (docs/m5-queue.md 11.3): frame count and burst duration within 5 % of the baseline, no Canon "busy" message, the shutter fires on every press.

**Baseline (worker off).** Power off. Put an empty file named `SAFE` into `T3IFILM/` on the card (no worker task is created with SAFE present). Power on, wait 10 s, set continuous shooting, hold the shutter for **exactly 10 shots** worth of time: start the stopwatch at the first shot and stop at the last, and count the frames (the burst counter in the viewfinder; the file numbers on the card afterwards are the proof). Do it twice. Write down frames and seconds for each.

**With the queue.** Power off, **remove `SAFE`**, power on, press a button once, wait 5 s. Then:

1. Shoot **5 single JPEG+RAW photos**, 3-5 s apart. Wait **15 s** after the last one (the worker starts about 2 s after the last capture; 15 s later it is well inside pass 2 of the first photo, the longest part).
2. Now, with the worker busy, shoot the same 10-shot burst, stopwatch as before. Do it twice, writing the frames and seconds.
3. Watch for any Canon message ("Busy", "Err"), a shutter that does not fire, or a longer lag than the baseline. Write it down even if it is small.
4. Wait until the card LED has been off for 60 s (the queue then holds about 20 developed photos and is empty). Power off with the **power switch**.

LOG.TXT carries the rest: `gate pause (...): worker quiet within N ms of the last RUN check` (target: typically under 50 ms, maximum under 100 ms; this is the develop's card I/O only), and `queue rewrite N ms (...)` lines, which are the slow card calls (typical 30-70 ms, outliers 0.2-0.5 s). If a burst is slower than the baseline, tell Forge which burst and when you started it (seconds after the 5th photo): the rewrite lines and gate lines have timestamps (`t=` in ms since power-on) that line up with the stopwatch.

## 3. Battery scale (while you do the rest; no extra steps)

The worker logs every change of the battery property (`prop BATTERY_POWER n=... w0=...`, with the time). Provisional rule in this build: the worker develops while the value is 2 or more and pauses at 1 or 0. A full battery reads 2 (probe).

- Write down the bars before and after each step of this checklist, and the clock time when a bar disappears.
- If the battery is half charged and the worker pauses, that is useful: the status shows nothing, but the LOG says `guard: battery low` and the card LED stops flickering. Do not change the battery then; carry on with the other steps. Put the time in your notes.
- A full battery that never leaves 2 during the 40 minutes is also a result (the property then never reported the lower levels; say so).

## 4. Live view and movie signals (8 minutes)

With a few photos queued (shoot 3 JPEGs, then within 10 s do the following; the worker should be developing or about to):

1. Press the live view button. Wait 5 s. Half-press the shutter in live view, release, take one photo in live view. Press the live view button again to leave. Write down what the screen did and whether the worker kept going (card LED flicker during the live view) or stopped.
2. Turn the mode dial to **movie**. Wait 3 s. Press the live view/record button to start recording, record **5 s**, stop. Turn the dial back to a stills mode. Write down the dial position you used.
3. Wait for the LED to settle again, power off with the switch.

LOG shows `prop LV_ACTION`, `prop MVR_REC_START` and `prop SHOOTING_MODE` deliveries (values and the time) and, if the worker reacted, `gate pause (live view)` or `gate pause (movie mode)`. Open question: in this build "live view" means LV_ACTION is anything but 1 (1 was the boot value); the log shows whether that guess is right.

## 5. Free-space refresh after our own writes (5 minutes)

The worker keeps a running count of what it wrote and subtracts it from Canon's free-space figure; it logs `own writes since the last free-space delivery: N KB, Canon's figure fell by/rose by M KB` whenever Canon delivers a new figure (a shot alone makes it fall by about 8 MB). To see whether Canon's figure ever includes our files:

1. With the queue empty (LED off for a minute), note the card's free space from Canon's menu (Format screen shows it, or the shooting screen's remaining-shots count) **before**.
2. Shoot 3 JPEGs, wait until the LED has been off for a minute (they are developed: about 3 x 6.5 MB added by the developed files), then shoot **1 more** photo (Canon then delivers a fresh free-space value) and wait 10 s.
3. Power off with the switch. In LOG.TXT the `prop FREE_SPACE` lines before and after the developing, plus the `own writes since ...` line, answer it. Please also note the free space or remaining-shots count Canon shows after.

## 6. The menu (S4, 10 minutes)

Do this with a few photos waiting: first put the darkroom in Manual (step 3), shoot 3 JPEGs, then come back. Write down what each line says.

1. Right after power-on (before any button), press **Trash** (it counts as the first button, so look fast). If you can, note the status line at the bottom of the menu: it should read **Darkroom: waiting for first button** until a key has been pressed, then change to a waiting line. If Canon's state never was 1, note that too.
2. Menu rows after the recipes: **Develop now (N waiting)** and **Darkroom: Auto** (or Manual). The status line shows the darkroom (**Darkroom: N waiting**, **Developing 2 of 5: IMG_9840 (64%)**, **Darkroom paused: ...** with the reason, **Darkroom: Manual, N waiting**). Picking a recipe shows that recipe's line instead until you close and reopen the menu.
3. Highlight **Darkroom: Auto** and press **SET**. It flips to **Manual**; the status line says **Darkroom: Manual, N waiting**. Shoot 3 JPEGs, wait 30 s: nothing is developed (card LED stays quiet).
4. Highlight **Develop now (3 waiting)** and press **SET**. The row becomes **Stop developing**. Close the menu (Trash): the card LED works and the overlay under the version says **Developing 1 of 3 (x%)**. The menu itself stays responsive while it works (no freeze, the arrows still move). Wait for **Darkroom: all developed** (the row then returns to **Develop now (0 waiting)** and does nothing).
5. Stop, in **Auto** and then in **Manual**: with photos waiting, **Develop now** (or just let Auto develop), wait for the percentage to move, open the menu and SET on **Stop developing**. The row changes at once to **Stopping... (finishing this photo)** and the status line to **Stopping: finishing IMG_nnnn (p%)**; a second SET on it does nothing. The photo in progress finishes (Stop never cuts a develop short; only the Canon gate does), then the darkroom is **held** in either mode: the row reads **Develop now (N waiting)**, the status line and overlay **Darkroom: stopped, N waiting**, and the card LED stays quiet even in Auto. **Develop now** releases it. Power off and on: the hold is gone and Auto resumes by itself. LOG.TXT shows `menu: stop requested`, `menu: stop completed, N waiting, held` and the rest.
6. Overlay counter on the shooting screen: **Darkroom: N waiting** whenever photos are queued, **Developing i of n (p%)** while working, **Darkroom: all developed** once the queue emptied. Check that no old text is left over after the numbers change.
7. Power off with the switch; keep LOG.TXT and QUEUE.DAT as in the finish below (the queue's `MODE` line must match the last choice you made).

## 7. Finish

Power off with the **power switch**, take the card out, and **copy** (never move) `T3IFILM/LOG.TXT` and `T3IFILM/QUEUE.DAT` to the PC (the developed files can stay on the card; Lady reads the card, you do not have to copy them). Send both files with your notes:

- battery bars before and after each step; any bar change with the time,
- frames and seconds of the four bursts,
- anything odd (a Canon message, a missed shot, lag, the card LED behaviour, a photo that was never developed),
- the live view and movie observations from step 4,
- the menu observations from section 6 (every status line you saw, whether the first-button line appeared, whether the menu stayed responsive while developing).

## If anything goes wrong

Pull the battery (a pull mid-develop is safe: only a `.PRT` is left, the original stays intact and the next boot removes the leftover), take the card out, and put a `SAFE` file in `T3IFILM/` before using it again. Nothing the worker does touches DCIM except reading, and it never writes a Canon setting. If a Canon file looks wrong, **do not delete anything**: hand the card to Lady as it is.
