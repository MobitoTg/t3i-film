# M5: the darkroom queue (design)

Author: Ada, 2026-12-06. Status: design, not built. Base: master 95e530a (M4 closed).
Epic: `sidecar-hq/design/t3i-film/milestones.md`, "Epic M5". Builds on `docs/m4-codec.md` (the develop) and `docs/architecture.md` sections 4.4, 6, 7 and 11. Where this document and architecture section 6 disagree, this document wins (section 6 predates M4's facts: rewrite-in-place and `IMG_nnnn.TMP` are gone, outputs live in `T3IFILM/DEV`).

## 0. Recommendation in brief

A separate low-priority task, `tf_dark`, finds new JPEGs by scanning the newest DCIM folder whenever Canon's job state goes back to idle. It keeps a small ASCII `T3IFILM/QUEUE.DAT`, which it rewrites atomically with the M3 helper. It develops one photo at a time with the M4 code. Before every card call and every 64 MCUs it checks a gate. The gate **pauses in place** for short busy states (half-press, capture, card write, review, Q, recent buttons), holding the files open and keeping all the RAM state. It **abandons the photo**, closing every file and deleting the `.PRT`, when Canon opens PLAY or MENU (where files can be erased or the card formatted), when a guard trips, or after 30 s paused. The photo then restarts from scratch later. Power-off also means restart from scratch. There is no on-card checkpoint: a lost develop costs at most about 30 s, and checkpointing the codec would cost far more complexity than it saves.

The eight answers, one line each:
1. **Idle** = Canon's state is known, job state 0, no half-press, Canon's GUI idle (our own menu counts as idle), not in movie mode or live view, and 2 s with no user button. The worker stops issuing card I/O within about 10 ms of compute plus one in-flight card call (at most about 15 ms). CPU is given back at once by priority.
2. **Capture**: the trigger is a change in the job-state delivery count, then 2 s of quiet. The truth is a directory scan of the newest folder (and the mark's folder) for `IMG_`/`_MG_` JPEGs numbered above a high-water mark. CR2s and MOVs are ignored. RAW-only shots are not queued and do not count as "waiting".
3. **Queue**: ASCII `QUEUE.DAT` with a checksummed `END` line. It is replaced whole through `plat_file_write_atomic` and repaired at boot by `plat_file_recover`. It is rewritten at enqueue, at start (attempts+1) and at done/skip. Boot sweeps every `*.PRT` in `DEV`. Dedupe comes from the mark plus "output already exists = done".
4. **Pause in place, restart on abort.** There is no serialization. Halation plane reuse makes a restart skip pass 1 when it is the same photo in the same session.
5. **Guards** are checked between photos. Card: start only if free space minus 1.6 x the source size stays at or above 512 MB. Battery: pause at Canon's low level and below. Both show as one status line, "Darkroom paused: ...".
6. **"Develop now (n waiting)"** replaces the M4 test row in the Trash menu. It waives the quiet timer and runs while the menu shows live progress. One more row, "Darkroom: Auto/Manual", is the first thing to cut.
7. **Tests**: host tests for the queue, gate and power cuts at every step; QEMU for real ARM code on a card image, including a kill mid-develop and fsck; then the body soak. "Done" means zero changed or undecodable originals, every developed file byte-identical to the host tool, no leftovers after a reboot, and a clean fsck apart from lost clusters from pulls.
8. **Seven slices**, about 2.5-3 Forge sessions, plus one mbito body probe (S0) and the soak. The cut list is in section 8.

---

## 1. Goal and constraints

- Develop every new photo's JPEG in the background (about 26-30 s each on the body), with no lag in shooting and no lost or corrupted file. "Corrupted" covers Canon's files, ours, and the FAT.
- Facts from M4 body tests, taken as given:
  - 26-30 s per photo. Pass 0 (headers), pass 1 (analysis, about 6 s) and pass 2 (develop and write, about 18 s) read the source three times.
  - Working memory: about 330 KB from Canon's heap, kept for the session, plus card buffers.
  - Reads go through the uncached DMA staging buffer in 16 KB requests. There is one automatic retry on a bad end check.
  - Write `.PRT`, check it, then rename. A battery pull leaves only a `.PRT`, and the source stays intact.
  - Outputs go to `T3IFILM/DEV`, outside DCIM. Canon playback never lists them (decided by mbito).
- Platform rules:
  - Never write in DCIM, and never open a Canon file for writing.
  - Never consume the shutter.
  - No new Canon stubs unless a slice says so (M5 needs none).
  - Honour `T3IFILM/SAFE`: no worker task is created at all.
- Test rig: QEMU on the t440 (no capture, cache, timing, battery or LV behaviour) and the sacrificial body. mbito's own T3i never runs this.

## 2. Current state (verified in the repo at 95e530a)

| Piece | Where | Relevance to M5 |
|---|---|---|
| Develop of the newest JPEG, blocking, in `tf_ui` | `src/app/develop.c` `tf_dev_run()` | Becomes `tf_dev_job()`. It must stop picking its own source, and it must stop running in the UI task. |
| Card reads through 16 KB requests, 64 KB write-behind, `plat_fflush` | `src/plat/plat_file.c`, `fio_buf.h` | Unchanged. Pause and abort hook in above it, in develop's `rd_cb`/`wr_cb`. |
| Atomic small-file replace and boot repair | `plat_file_write_atomic`, `plat_file_recover` (`fio_atomic.h`, body-proven by STATE/ORIG in M3) | Reused for `QUEUE.DAT`. |
| Checksummed ASCII frame (`END xxxxxxxx`) | `src/app/cfg.c` (`cfg_finish`, frame parse) | Reused. Forge factors the frame helpers out so `dq.c` can share them. |
| Property watch with seqlock slots | `src/plat/plat_gui.c` (`watch_ids[]`, `watch[i].seq`) | JOB_STATE, GUI_STATE, MVR_REC, SHOOTING_MODE and LV_ACTION are already watched. Add `plat_prop_seq(id)` and the guard properties. |
| Busy rule for property writes | `plat_prop_busy()` in `plat_prop.c` | It is too coarse for the worker (it logs on every refusal and counts review as busy). The worker gets its own pure predicate (section 3). |
| Half-shutter RAM flag | `platform/600D.102/consts.h`: `HALFSHUTTER_PRESSED (*(int*)0x1bdc)` | Not yet used. Also visible as button event 0x48/0x49 in our hook. |
| Button hook (runs in Canon's GUI task) | `plat_on_button`, `tf_ui_button` in `ui.c` | It stamps "last user input" (one volatile write). |
| Trash menu: recipes plus "Develop newest JPEG (test)" | `src/app/ui.c` (`draw_row`, `pick_req`) | The test row becomes "Develop now". |
| Recipe keys `grain=` / `halation=` | `src/app/recipe.c` | **Accepted but not acted on.** M5 uses the fixed M4 look and stores it per entry (section 4.3). |
| Log append | `plat_log_append` (open, seek end, write, close) | **Not safe from two tasks at once** (two appends can land at the same end offset). M5 adds a lock. |
| Free-space, battery and auto-power-off access | none (no stubs, no watched IDs) | Probe slice S0. |
| Log rotation | none | The soak writes about 2 lines per photo, about 60 KB in all, so this is acceptable. Rotation is out of scope. |

## 3. Point 1: when the camera counts as idle, and how the worker yields

### Options
- **A. Reuse `plat_prop_busy()`.** It already exists. But it treats quick review as busy (so every shot would abandon the current develop), knows nothing of half-press or recent buttons, and writes a LOG line on every refusal. Rejected.
- **B. Timer-only ("no button for N s").** Simple, but blind to self-timer, remote shots and long card writes. Rejected.
- **C. (Recommended) a snapshot plus a pure three-way decision.** The worker fills a struct from cheap reads and calls `tf_dark_decide(&snap)`, which returns RUN, PAUSE or ABORT. It is host-tested as a truth table.

### The decision (`src/app/dark_gate.c`, pure C, no plat calls)

Snapshot fields:
- `known`: GUI_STATE, JOB_STATE and MVR_REC have all been delivered.
- `job`, `gui_state`, `gui_mode`, `rec`, `movie_mode`, `lv`.
- `half`: `HALFSHUTTER_PRESSED`, or a 0x48 seen without its 0x49.
- `ms_since_input`: from the hook's stamp.
- `forced`: "Develop now" is active.
- `paused_ms`: how long the current photo has been paused.

| Condition | Decision |
|---|---|
| `!known` | PAUSE (ABORT after 30 s) |
| `gui_mode` is PLAY (1) or MENU (2), `gui_state` is 1 (PLAY/MENU) or 2, or `gui_mode` is any value not on the table below | **ABORT now**: these are the screens where Canon can erase a file or format the card |
| `rec != 0` or movie mode | PAUSE (ABORT after 30 s). Nothing starts in movie mode. |
| `lv` (live view on) | PAUSE (ABORT after 30 s). Nothing starts in LV, even when forced. See open question Q4. |
| `job != 0` (capture or Canon writing) | PAUSE |
| `half` | PAUSE |
| `gui_state` 3 or 12 (quick review), `gui_mode` 0x10 (quick review, seen on the body with gui_state 3), `gui_mode` 0x1F (Q) or a settings dialog | PAUSE. Review can only delete the photo just shot, and that photo is never the one being developed (it is not queued until 2 s after the capture settles). |
| `ms_since_input < 2000` and not `forced` | PAUSE. While our own menu is open, our menu keys do not count as input. |
| `paused_ms > 30000` | ABORT (do not hold open files for long) |
| otherwise | RUN |

### Where the gate is checked, and how fast the camera gets back
- In develop's `rd_cb` (before every 16 KB read), in `wr_cb` (before every write) and in `combo_mcu` every 64 MCUs (about 8 ms of pass-2 compute). The pass-1 decode only reads, about every 16 ms.
- **PAUSE**: `plat_sleep(50)` in a loop inside the callback, re-checking each time. Files stay open and the codec state stays in RAM.
- **ABORT**: the next `rd_cb` returns a distinct `TF_DARK_ABORT` (negative). The codec unwinds as an I/O error, and develop maps it to "aborted": no error log, `.PRT` removed, entry left pending with its attempt **not** counted (section 5).
  - No codec change is needed. The MCU callback only sets a flag. Abort latency is at most one 16 KB window, about 55 ms of compute.
- CPU: DryOS is preemptive by priority, so any Canon task that becomes ready runs at once. The gate only decides when **we** stop issuing card I/O. The worst case is the compute up to the next check (about 8 ms) plus one in-flight card call (a 64 KB write-behind flush, about 12 ms on the body, 1.1 s / about 90 writes in m4-body-3). The target is under 50 ms from busy onset to worker quiet, measured on the body (S3).
  - This does not slow capture: Canon captures into its own RAM buffer, and its card write simply waits behind our call for at most about 15 ms.
- Priorities: `tf_dark` at 0x1F, and `tf_ui` moves to 0x1E so the menu stays responsive while a develop runs. It only sleeps on 100 ms ticks, and is still far below Canon's GUI tasks (0x10-0x1A).
  - The worker also sleeps 20 ms after every about 500 ms of compute (4 % cost), so any Canon task at 0x1F or below is never starved. M4 ran 26 s straight at 0x1F without visible harm, so this is cheap insurance, not a known need.
- Idle worker: it polls the snapshot every 250 ms and does **no card I/O at all** while nothing is pending. It must never keep the card LED flickering.

### Self-timer, remote, flash
A self-timer countdown has no input for 10 s, so the worker may run during it. That is accepted: the release is driven by higher-priority Canon tasks, and capture does not need the card. The burst and self-timer items of the regression checklist verify it on the body.

## 4. Point 2: capture detection

### Options
- **A. Hook the capture path.** Rejected by the architecture: it changes Canon's shooting path, which is a brick and lag risk.
- **B. Property-only: compute names from FILE_NUMBER/FOLDER_NUMBER.** The IDs are unverified on this body, and the scheme needs special cases for the 9999 to new-folder wrap, manual reset, RAW-only and movies (which share the counter). A missed delivery loses a photo.
- **C. (Recommended) property as the trigger, directory scan as the truth.** The card itself says what exists, so wrap, reset, RAW-only, deletions and missed events all reduce to "what is on the card above the mark".

### How it works
1. `plat_gui.c` gains `unsigned plat_prop_seq(unsigned id)`, the existing seqlock counter of a watched property. The worker remembers the JOB_STATE seq. When it changes, a capture (or another Canon card job) happened, and `scan_due` is set.
2. The scan runs when `scan_due` is set, the gate says RUN, and job state has been 0 for 2 s. It also runs once at boot.
   - It lists `B:/DCIM` subfolders and takes the mark's folder plus every folder numbered higher (normally just one).
   - In each, it lists the files and collects `IMG_nnnn.JPG` and `_MG_nnnn.JPG` (Adobe RGB) whose (folder number, file number) is above the mark.
   - It enqueues them in ascending order and advances the mark to the last one enqueued.
3. Then one queue rewrite. A burst of 10 gives one scan and one rewrite after it settles.
4. The pending list is capped at 256 entries (about 2 h of developing). If the cap is reached, the mark stops at the last enqueued file, and later scans pick up the rest. Nothing is ever lost from the card's point of view.

### Formats and edge cases
- **RAW+JPEG**: queue the JPEG. The CR2 is never opened.
- **RAW-only**: nothing to develop (in-camera RAW develop is out of scope, see the architecture). These shots are not queued and not counted. The scan still advances the mark past them, because the mark comes from JPEG names only and a later JPEG moves it on.
- **JPEG M/S/S2/S3**: queued. The codec handles any baseline size, and smaller images need less memory.
- **Movies (MVI_)**: ignored.
- **Folder wrap**: Canon moves to 101CANON after IMG_9999. The sacrificial body was at about IMG_98xx in M4, so **the soak will cross the wrap**. That is a useful natural test, and a hazard for the output names, see 4.2.
- **Source deleted before its turn** (from PLAY): open fails, so the entry is skipped with reason `G` (gone). That is not an error.
- **Source still being written**: impossible by construction (job state 0 plus 2 s). If the codec reports a damaged source, the entry is retried once more later before it is skipped (attempt rules in section 5).

### 4.1 First enable and a lost queue
- No valid `QUEUE.DAT` (first run on a card, or both copies damaged): set the mark to the newest JPEG on the card **now** and enqueue nothing. Old photos are not backfilled (open question Q5).
- A damaged queue file is renamed `QUEUE.BAD` (kept for diagnosis) and LOG says so.
  - Effect: photos that were pending at that moment stay undeveloped (still on the card, untouched). That is rare and safe.

### 4.2 Output names must include the folder (change to the M4 layout, mbito to confirm: Q1)
M4 writes `T3IFILM/DEV/T3I_nnnn.JPG` and replaces an older file of the same name. Once numbers repeat (the 9999 wrap, a manual reset, two folders), **a new develop would silently replace the developed version of a different photo.**

Recommendation: `T3IFILM/DEV/<DCIM folder>/T3I_nnnn.JPG`, for example `T3IFILM/DEV/100CANON/T3I_9839.JPG`. The subfolder is created on first use (existence checked first, because Canon's mkdir duplicates entries). `_MG_` sources get `T3I_` too: the folder and number are unique per Canon object.

Fallback if mbito wants the flat folder: never replace an existing `T3I_` in the queue path. Skip with reason `N` (name taken) instead. That is safe, but photos after a wrap are not developed. The M4 test files in flat `DEV/` are left alone.

### 4.3 Which look
The recipe parser accepts `grain=`/`halation=` but ignores them. M5 develops with the M4 look (halation 0.6/200/24 px, grain 2.0/1.5, seed = file number) and **stores the parameters in each queue entry**. When recipes gain grain and halation (a later slice), an entry made under one recipe still develops with that recipe's look, even if the user switches before it runs. "Stock" or a recipe with neither effect then enqueues nothing. Until recipes carry these keys, every new JPEG is queued in Auto mode.

## 5. Point 3: the queue file, atomic rewrite, resume

### Options
- **A. Fixed 32-byte binary records updated in place** (architecture section 6). Needs a seek-and-overwrite inside a file, which Canon FIO has never been proven to do safely. A torn record is ambiguous. Rejected.
- **B. Append-only journal plus compaction.** Appends are cheap, but `plat_log_append` reopens the file for every line, a torn tail needs its own validation, and compaction needs the atomic rewrite anyway, so this is two mechanisms. Rejected.
- **C. (Recommended) a small whole-file state, replaced atomically.** One mechanism, already body-proven (STATE.CFG/ORIG.CFG), readable on the PC.

### Format (`T3IFILM/QUEUE.DAT`, ASCII, `\n`, at most about 12 KB)
```
T3IQ 1
MODE A                                  A = auto, M = manual
MARK 100CANON 9838                      highest JPEG ever enqueued (or seen at first enable)
DONE 1234                               developed in total (for the status line)
P 100CANON I 9839 0 5049344 60 200 24 20 15    pending: folder, I=IMG_/M=_MG_, number, attempts, source bytes, look
P 100CANON I 9840 1 4980112 60 200 24 20 15
S 100CANON I 9700 3 D                   skipped: ... attempts, reason (D damaged, G gone, B not baseline, N name taken, F failed 3x)
END 1a2b3c4d                            the cfg.c checksum over everything above
```
- Look fields are integers: halation strength x100, threshold, radius px, grain strength x10, grain size x10.
- Only the last 16 `S` lines are kept (LOG.TXT has them all).
- Parse rejects any line it does not know, so a file from a newer build is treated as damaged (section 4.1) rather than half-read.

### Write points (each is one `plat_file_write_atomic`: write `QUEUE.TMP`, read back, remove, rename)
1. After a scan that found something (enqueue, mark advanced).
2. **Before** a develop starts: attempts+1 for that entry. A photo that hangs or crashes the camera is retried at most 3 times, then skipped with reason `F`.
   - An ABORT from the gate does not count: after an abort the worker rewrites the queue with the attempt given back (one extra rewrite per abort; aborts only come from PLAY/MENU visits, guards and 30 s pauses).
   - Only a power cut, a crash or a codec or card failure costs an attempt. Three battery pulls on one photo would skip it, which is accepted and visible in the soak report.
3. After the result: done (the line is removed, DONE+1) or skipped (the `S` line).
4. Mode change from the menu.
- Cost: about 3 rewrites per photo, each a few FIO calls. To be measured in S0 (the guess is 50-150 ms each), against 26 s of developing.

### Order of operations for one photo
1. Gate RUN.
2. Guards OK.
3. If `DEV/<folder>/T3I_nnnn.JPG` exists: done. This covers a cut between the rename and the queue write.
4. Write the queue (attempt+1).
5. Pass 0, pass 1 and pass 2 into `T3I_nnnn.PRT`, flush and check the end.
6. Rename `.PRT` to `.JPG`. The target cannot exist (step 3), so there is no remove-then-rename gap.
7. Write the queue (done).

A power cut at any step leaves either the source plus a `.PRT`, or the source plus a complete JPEG. Every state is repaired by the boot sequence below.

### Boot sequence (in `tf_dark`, after the card is up and SAFE has been checked by `tf_run`)
1. `plat_file_recover(QUEUE.DAT, dq_valid, ...)`: completes or drops a `QUEUE.TMP` from a cut mid-rewrite.
2. Load the queue. If it is missing or invalid, follow section 4.1.
3. **Sweep stale partials**: delete every `*.PRT` in `T3IFILM/DEV/*/` and `T3IFILM/DEV/`. They are ours by name and place, and a `.PRT` is never a finished file by construction. Each deletion is logged.
4. Wait 5 s plus the normal gate (the user just switched on, probably to shoot), then run the boot scan.

### Dedupe
- Scans only take numbers above the mark, so a photo is enqueued at most once.
- Step 3 above makes a re-develop of a finished photo impossible.
- The same (folder, number) twice in the file is a parse error.

## 6. Point 4: pause in place versus restart

| | Pause in place (recommended for short busy) | Restart from scratch (on abort and power-off) | Checkpoint to card (rejected) |
|---|---|---|---|
| Memory | none extra: the 330 KB is already held for the session | none extra | the decoder bit position, DC predictors, encoder bit buffer, `.PRT` offset and the 280 KB plane would all be written to the card |
| Time lost | 0 | up to about 28 s per abort (about 22 s with plane reuse) | a few seconds per checkpoint |
| Risk | open handles while Canon writes other files (normal DryOS use; ML does it constantly). Unsafe when files can be erased, hence ABORT for PLAY/MENU. | none new | a new state format to validate, resume bugs that produce subtly wrong JPEGs (the worst failure for "zero corrupted files") |
| Complexity | a sleep loop in three callbacks | already how M4 works | high |

**Recommendation:** pause in place for every PAUSE state, abort for ABORT states, and after 30 s paused restart from scratch.

**Plane reuse (cut-able):** keep `plane_owner = (folder, number, look)` in RAM. A restart of the same photo in the same session skips pass 1 (about 6 s). It is safe because the plane is a pure function of the source and the look, and the source cannot change underneath (Canon never rewrites a JPEG).

## 7. Point 5: low-card and low-battery guards

**Section 15 (body results) overrides the property IDs, units and thresholds below where they differ.**

These are checked **between photos**, never mid-photo. The one exception is a card-full write error, which already aborts cleanly in M4 (`.PRT` deleted, original untouched).

- **Card** (the threshold is open question Q3):
  - Start a photo only if `free - 1.6 x source_bytes >= 512 MB`.
    - 1.6x covers the +50 % grain worst case seen in M4.
    - 512 MB is about 16 RAW+JPEG L shots or about 80 JPEG L: room to keep shooting. The architecture's 200 MB was about 6 RAW+JPEG shots, too tight.
  - Free space comes from Canon's free-space property (S0 confirms the ID and units). If Canon only refreshes it after its own captures, subtract our bytes written since the last delivery.
  - If the property is never delivered: guard **closed** ("Darkroom paused: card space unknown"). Filling the card is the one guard failure that hurts shooting.
- **Battery**:
  - The 600D's LP-E8 reports levels, not a percentage (ML `internals.h`: "Battery does not report exact percentage").
  - Run only at Canon's top two levels. Pause at the low level and below.
  - If the level is never delivered: guard **open**, logged once, with "battery unknown" on the status line. A battery pull mid-develop is proven safe, so an unknown battery costs runtime, not files.
  - On AC power (DR-E8), the reported value is logged in S0.
- **What the user sees** (the status line in our menu, and the overlay counter in 7.1):
  - `Darkroom: 3 waiting`
  - `Developing 2 of 5: IMG_9840 (64%)`
  - `Darkroom paused: card under 512 MB free`
  - `Darkroom paused: battery low`
  - `Darkroom paused: Canon busy` (only while our menu is open and forced)
  - `Darkroom: all developed`
  - `Darkroom off: not enough memory` (heap refused the 330 KB; retried at the next boot)
- **Auto power-off** is left alone in M5. That needs a new stub (ML's `prop_request_icu_auto_poweroff`, commented out for the 600D) and a write outside the M3 whitelist. With Canon's shortest settings (30 s, 1 min) a develop rarely finishes before the camera sleeps. Nothing is harmed (the `.PRT` is swept and the photo is redone at the next power-on), but the backlog drains slowly.
  - Proposal: mbito sets Auto power off to 4 min on the sacrificial body.
  - A hold-off spike is an M5b follow-up (open question Q2).

### 7.1 Overlay counter (cut-able)
The existing overlay text gains ` · 3 dev` while the count is above 0. M6 owns the real design.

## 8. Point 6: "Develop now" in the Trash menu

- The last row "Develop newest JPEG (test)" becomes **`Develop now (n waiting)`**.
  - SET sets a volatile `force` flag read by `tf_dark`. The quiet timer is waived, and the queue runs until it is empty.
  - The flag clears when the queue empties. While a photo is developing (forced or not) the row reads `Stop developing`.
  - **Stop always stops, in Auto and in Manual** (owner decision, M5 S4 re-check). SET on `Stop developing` lets the photo in progress finish (row `Stopping... (finishing this photo)`; a second SET is ignored), then the darkroom is **held**: nothing develops, in either mode, until `Develop now` is picked or the next power-on. While held the row reads `Develop now (n waiting)` and the status and overlay read `Darkroom: stopped, n waiting`. The hold is not saved in `QUEUE.DAT` (a power cycle clears it; Auto then resumes) and it clears when the queue empties. The Auto/Manual row is independent of it.
  - The busy gate and the guards still apply. Forced runs still never start in LV or movie mode.
- The menu does not block: `tf_ui` redraws the status row on its 500 ms refresh from a snapshot that `tf_dark` publishes.
  - The snapshot is a seqlock struct: count, index, percent (MCUs done / total), state code and current name.
  - `tf_ui` never touches `QUEUE.DAT`.
- **`Darkroom: Auto` / `Darkroom: Manual`** row: SET toggles it. It is stored in `QUEUE.DAT` `MODE` (the darkroom owns its own state, so STATE.CFG does not change). In Manual mode only "Develop now" runs the queue, and scans still enqueue. **Cut first if the budget runs over** (Auto only).
- The old test behaviour (re-develop the newest) stays only in the `T3I_SELFTEST` build.
- A full-shutter press closes the menu (M2 rule), and the develop simply carries on under the normal gate.

## 9. Interfaces and files

| File | Change |
|---|---|
| `src/app/dq.{h,c}` (new) | Queue model: `dq_load/dq_valid/dq_encode`, `dq_first_enable(mark)`, `dq_enqueue(folder, prefix, num, size, look)`, `dq_next`, `dq_start` (attempt+1), `dq_done`, `dq_skip(reason)`, `dq_mode`. Pure, no plat calls. |
| `src/app/dark_gate.{h,c}` (new) | `struct tf_dark_snap`; `int tf_dark_decide(const struct tf_dark_snap *)` returns RUN/PAUSE/ABORT. Pure. |
| `src/app/dark.{h,c}` (new) | The `tf_dark` task: boot sequence, scan, guards, the loop, the gate callback, the status snapshot, the `force` flag. `tf_dark_start()` is called from `tf_run` after SAFE is checked. |
| `src/app/develop.{h,c}` | `int tf_dev_job(const struct dq_job *, int (*gate)(void))`: source, destination and look come from the job; the gate runs in `rd_cb`/`wr_cb`/`combo_mcu`; new `TF_DEV_ABORTED`; `.PRT` sweep helper; per-folder DEV path; plane reuse. `tf_dev_run` stays for the selftest only. |
| `src/app/cfg.c` | Factor out the frame helpers (put, sum, END, frame parse) for `dq.c`. |
| `src/app/ui.c` | Rows and status (section 8), and the input stamp in `tf_ui_button`. |
| `src/app/main.c` | Start `tf_dark`; `tf_ui` priority 0x1E. |
| `src/plat/plat_gui.c`, `plat.h` | `plat_prop_seq(id)`; `plat_halfshutter()` (RAM 0x1bdc); the guard properties added to `watch_ids` (S0); `plat_free_bytes()` and `plat_battery_level()` (return -1 if unknown). |
| `src/plat/plat_file.c` | `plat_log_append` gets a lock: ARMv5 `SWP` test-and-set, `plat_sleep(20)` back-off. `tf_ui` and `tf_dark` both log. No new stub. |
| `tests/host/test_dq.c`, `test_dark_gate.c`, `test_dark.c` (new) | Section 10. |
| `tools/soak-check.sh` (new) | PC-side soak verifier (section 10.3). |

No new Canon stubs. No property writes. Nothing written in DCIM.

## 10. Failure modes and recovery

| Failure | What happens | Recovery |
|---|---|---|
| Battery pull, power switch or auto power-off mid-develop | `.PRT` left, source intact (body-proven) | Boot sweep deletes the `.PRT`. The photo restarts (attempt counted). |
| Cut mid-queue-rewrite | `QUEUE.TMP` and/or a missing `QUEUE.DAT` | `plat_file_recover` at boot. |
| Cut between rename and queue write | JPEG done, entry still pending | Step 3 marks it done without redeveloping. |
| Queue file invalid | Renamed `QUEUE.BAD`, first-enable rule | Pending photos are left undeveloped and logged. |
| A photo that hangs or crashes the camera | Up to 3 boots each lose one attempt | Skip `F` after 3. SAFE file as a last resort. |
| User erases or formats in PLAY/MENU while a develop runs | Gate ABORTs on entering PLAY/MENU, before any erase is possible | Restart later. A gone source is skipped `G`. |
| Pass-2 bad bytes (the open M4 read issue) | End check fails, one retry (M4) | Counted as an attempt. Shows in LOG and the soak report. |
| Card full mid-write | Write error, `.PRT` deleted (M4) | Guard pauses the queue. |
| Heap refuses 330 KB | Darkroom off for this session, status says so | Next boot. |
| FAT lost clusters from cuts mid-write | Free space leaks a little; no file damage | Canon format, or `fsck.fat` on the PC (mbito). |
| Two tasks appending LOG at once | Prevented by the log lock | n/a |

## 11. Point 7: test plan

### 11.1 Host (`make test-host`)
- `test_dq`:
  - encode/parse round trip; every malformed line rejected; checksum
  - cap of 256; mark across folders and the 9999 to 101CANON wrap; `_MG_`
  - RAW-only folder (CR2s, no JPEGs); duplicate entries rejected; attempts to skip `F`
- `test_dark_gate`: the full truth table of section 3, including unknown gui_mode values, 30 s pause expiry, and `forced`.
- `test_dark` (the whole worker on the fake card from `test_develop.c`, with a fake clock and a scripted snapshot):
  1. **Power cut at every card operation**, numbered across a 5-photo run. For each cut point k: run until op k, drop the card's open handles (the fake card's "lose power"), run the boot sequence, finish the queue.
     - Invariants after every k: sources byte-identical; every `DEV/*/T3I_*.JPG` byte-identical to `t3i-jpeg` output for that source and look; no `.PRT`/`.TMP`; queue valid; every photo either done or pending.
  2. Gate PAUSE at random reads: output byte-identical to the unpaused run.
  3. Gate ABORT at every Nth read: no output, `.PRT` gone, attempt not counted.
  4. Deleted source, damaged source, card full at 50 %, rename failure, stale `.PRT` at boot.

### 11.2 QEMU (t440; never `pkill -f qemu` over ssh: stop QEMU through its monitor socket or the run script's own PID)
- **What it proves:** the real ARM build of the queue, scan, boot sequence and develop on a FAT image. It cannot prove capture, the gate's real signals, cache and DMA behaviour, timing, battery or LV.
1. Card image with `DCIM/100CANON/IMG_0001..0010.JPG` (the synthetic files from M4 slice 3; no photo of mbito's leaves the PC) and a pre-placed `QUEUE.DAT` with `MARK 100CANON 0000`. Boot: all 10 developed. md5s equal the host tool's, the originals are unchanged, `djpeg -strict` is clean.
2. Same image; quit QEMU from its monitor at about 30 %, 60 % and 90 % of the run (3 runs), reboot the image, let it finish. Same invariants as 11.1, plus `fsck.fat -n` on the image: no errors other than lost clusters.
3. A `QUEUE.DAT` with a bad checksum gives `QUEUE.BAD` and the first-enable rule. A pre-placed `QUEUE.TMP` with an absent `QUEUE.DAT` is recovered.
4. `IMG_9998..9999` in 100CANON plus `IMG_0001..0002` in 101CANON go to two DEV subfolders with no collision.

### 11.3 Body: yield check (S3), then the soak (S6)
**Yield check** (sacrificial body, about 20 minutes):
- 10-shot RAW+JPEG burst with SAFE present (baseline), then the same burst with 5 photos queued and the worker mid-pass-2.
- Pass bar: frame count and burst duration within 5 % of the baseline (stopwatch or EXIF timestamps). No Canon "busy" message. The shutter fires on every press.
- LOG carries the gate latency: busy onset to worker quiet, per event. Target under 50 ms, maximum under 100 ms.

**300-shot soak** (sacrificial body, full battery, Auto power off at 4 min, about 3 h):

| Block | Shots | What | Exercises |
|---|---|---|---|
| A | 60 | JPEG L singles, viewfinder, 5-15 s apart | pause, resume, steady drain |
| B | 60 | RAW+JPEG bursts of 10, 30 s between | job-state trigger, one scan per burst, CR2 untouched |
| C | 40 | one shot every 15 s while developing | pause in place mid pass 1/pass 2, plane reuse |
| D | 30 | live view shots; PLAY and MENU opened mid-develop; delete one queued photo in PLAY | ABORT path, skip `G` |
| E | 30 | 10 RAW-only, 10 JPEG M/S, 10 Adobe RGB (`_MG_`) | RAW-only not queued, sizes, `_MG_` |
| F | 70 | mixed, while doing: 3 battery pulls (one in pass 1, two in pass 2), 2 power-switch offs mid-develop, 1 auto power-off mid-develop, 1 "Develop now" with the menu open to the end | resume, `.PRT` sweep, attempts |
| G | 10 | then leave the camera idle until "all developed" | drain, final state |

The sacrificial body was near IMG_98xx, so the soak should cross IMG_9999. Note the folder Canon moves to.

After the soak, power-cycle once more, then hand the card to Lady.
- Reading the card as a block device needs root, so **copying an image of the card is a step for mbito**: `dd` the card read-only to an image on the PC.
- `tools/soak-check.sh` runs on a copy, never on the card.

### 11.4 The "done" bar (all must hold)
1. **Originals**: every Canon file shot in the soak is present (count = shots taken; no number missing except deliberate deletions). Every JPEG passes `djpeg -strict` and its size equals the size in its queue/LOG line. Every CR2 parses with `exiftool` (we never open CR2s; this proves nothing touched their clusters).
2. **Developed**: every `T3IFILM/DEV/*/T3I_*.JPG` is **byte-identical** to `t3i-jpeg` run on the PC on its original with the logged look. The codec is deterministic, so this is the strongest check available.
3. **Coverage**: every JPEG above the starting mark is either developed or listed with a skip reason. Skips are allowed only as `G` (deliberately deleted) or `F` caused by the scripted pulls. Any `D` or `B` is a finding.
4. **No leftovers** after the final boot: no `.PRT`, no `QUEUE.TMP`, a valid `QUEUE.DAT`, nothing of ours in DCIM.
5. **FAT**: `fsck.fat -n` on the image shows no cross-links, no bad directory entries, no duplicate names. Lost clusters are allowed only up to the number of scripted cuts.
6. **Shooting**: the yield check passed, and no missed shot or Canon error message during the soak (mbito's notes).
7. LOG shows no pass-2 retry. One or more retries is a finding for the M4 read issue, not a blocker, as long as 1-6 hold.

## 12. Point 8: slices for Forge

Sizes: XS under 1 h, S about 2 h, M about half a session, L about one 5 h session.

| # | Slice | Size | Needs | Gate to next |
|---|---|---|---|---|
| S0 | **Probe build.** Watch the candidate free-space, cluster-size, battery and auto-power-off property IDs (copy them from upstream ML `property.h`, not vendored here; check each against ML's 600D usage); log every delivery with its length. Log `HALFSHUTTER_PRESSED` transitions. Time one listing of the newest DCIM folder and one 4 KB `plat_file_write_atomic`. | XS | **body** (mbito about 10 min: boot, shoot 3, half-press, open MENU, power off, send LOG) | Guard IDs known (S3). Can run in parallel with S1-S2. |
| S1 | Queue model `dq.c` and the frame helpers factored out of `cfg.c`, with `test_dq`. | M | host | none |
| S2 | Develop refactor: `tf_dev_job`, gate hooks, `TF_DEV_ABORTED`, per-folder DEV path (pending Q1; the fallback is the no-replace rule), `.PRT` sweep, plane reuse; host tests 11.1 items 2-4 for develop; QEMU 11.2 item 1 through the selftest. | M | host + QEMU | none |
| S3 | Worker: `dark_gate.c` and its truth table, `dark.c` (boot sequence, scan, trigger, guards, status snapshot), `plat_prop_seq`, `plat_halfshutter`, the log lock, `tf_ui` at 0x1E; `test_dark` power-cut sweep; QEMU 11.2 items 2-4. | L | host + QEMU, then **body** yield check (11.3) | Burst within 5 %, gate latency under 100 ms |
| S4 | Menu: "Develop now (n waiting)", the Auto/Manual row, the status line, the overlay counter. QEMU screenshot. | S | QEMU + body (together with the S3 body run) | none |
| S5 | `tools/soak-check.sh` and the soak checklist (11.3/11.4) written for mbito in the style of the M4 checklist. | S | host | none |
| S6 | Soak by mbito, then Forge analyses the image and LOG. | S (Forge) + about 3 h mbito | **body** | the done bar |

Order:
- S0 runs in parallel with S1 and S2.
- Then S3, S4 and S5. S3 and S4 share one body visit.
- Then S6.

Forge total: XS + M + M + L + S + S + S, about 2.5-3 sessions, which is M.

**If it runs larger, cut in this order:**
1. Overlay counter (menu status only).
2. Auto/Manual row (Auto only).
3. Plane reuse.
4. Kept `S` lines (LOG only).

**Never cut:**
- gate PAUSE/ABORT
- the atomic queue
- the `.PRT` sweep
- the attempt limit
- the card guard
- the power-cut host sweep
- the soak

## 13. Open questions for mbito

- **Q1.** Output layout `T3IFILM/DEV/100CANON/T3I_nnnn.JPG` (recommended: no collisions after the 9999 wrap or a reset), or keep the flat `DEV/` and skip photos whose name is taken?
- **Q2.** Auto power-off: leave Canon's in charge (recommended for M5; set 4 min on the body), or fund an M5b spike to hold it off while photos wait (a new stub)?
- **Q3.** Card floor of 512 MB free (recommended), or another number?
- **Q4.** No developing in live view (recommended until the body shows LV is unaffected)?
- **Q5.** First enable develops only photos shot from then on, with no backfill of the card's older photos (recommended)?
- **Q6.** Until recipes carry grain and halation, Auto mode develops every new JPEG with the M4 look. Is that wanted, or should M5 ship in Manual mode by default?

## 14. Verified vs assumed

- **Verified in the repo:**
  - the M4 develop, atomic helpers, watched properties and busy rule
  - `HALFSHUTTER_PRESSED` at 0x1bdc in `consts.h`
  - no battery, free-space or auto-power-off stub or watched ID
  - recipe grain and halation keys parsed but unused
  - `plat_log_append` without a lock
  - 16 KB reads, 64 KB write-behind
- **From M4 body logs (trusted):** per-photo time, card read and write times (they give the 2.5 ms per 16 KB read and about 12 ms per 64 KB write used in section 3), `.PRT` after a battery pull.
- **Assumed, to be measured:**
  - free-space and battery property IDs, units and refresh behaviour (S0)
  - directory-listing and small-rewrite cost (S0)
  - the 0x1bdc flag on the body (S0)
  - that open handles during Canon's own writes are harmless (S3 and the soak)
  - that LV and quick review are reported as described by ML's values (S0 log)
  - Canon's behaviour at IMG_9999 (soak)
  - that running at 0x1F with 4 % sleeps starves nothing (soak)

## 15. S0 body results (2026-12-06, sacrificial body, probe 3f51115-probe, files t440 `~/t3i-roms/m5-s0-body-1/`)

Run: boot, MENU, 4 shots (IMG_9845-9848, JPEG), half-presses, MENU, PLAY, power-off. Battery full, Auto power off 4 min. Live view and movie mode were not exercised.

### 15.1 Guard signals (S3 uses exactly these)

| Guard | Property / source | Measured | Rule for S3 |
|---|---|---|---|
| Free space | `0x0201000a` FREE_SPACE_B, len 4 | 880532 at boot; unit = free **clusters** | free KB = w0 x (cluster/1024) (u32-safe; bytes overflow 32 bits: 880532 x 32768 = 28.9 GB). Floor 512 MB = 16384 clusters at 32 KB. |
| Cluster size | `0x02010007` CLUSTER_SIZE_B | 32768 (bytes) | Needs both deliveries; if either is missing: guard closed (as section 7). |
| Free space refresh | same | Delivered twice per shot: at the press (880283, an estimate lower than the final) and when job state returns to 0 (880330 = final). About 6.5 MB per JPEG at this setting. | Canon's own writes are accounted. Whether **our** writes show up is **unknown** (the probe's 4 KB file was removed again; one cluster is too small to see). **Answered by the S3/S4 re-check: Canon's in-session figure never includes our writes** (it fell by exactly the same 7968 KB per shot after 9.6 MB of our writes as after none); the boot figure does. So the rule is: subtract our bytes written since **boot** (rounded up to 32 KB clusters) and never reset it on a delivery. |
| Battery | `0x80030004` BATTERY_POWER, len 4 | 2 at full | Only one point on the scale. Provisional: run while w0 >= 2, pause at w0 <= 1; log every change (with time) so the soak maps the scale. Unknown scale is acceptable: a wrong pause only costs runtime. |
| Battery, not usable | `0x8003001d` BATTERY_REPORT (96 B), `0x80030020` ERR_BATTERY, `0x80030013` BATTERY_CHECK | REPORT and ERR_BATTERY were byte-identical to QEMU's defaults (stale/static), CHECK stayed 0 | Do not use. Drop them from S3's watch list (keep BATTERY_POWER). |
| Auto power-off | `0x80000024` AUTO_POWEROFF_TIME | 240 = **seconds** (4 min). `0x80030024` ICU_AUTO_POWEROFF 1 (permit). | Nothing to do in M5 (Q2). Log the value once at boot. |
| Capture / card job | `0x80030012` JOB_STATE | 0 idle. Per shot: **0x0B** at the shutter press, **0x0A** about 0.3 s later, **0** about 0.6 s after the press, together with GUI_STATE 3. Several deliveries can land between 100 ms polls: use the seq. | Busy while != 0. Trigger = seq change; scan after 2 s at 0. As in section 4. |
| Power prohibit | `0x80030007` EMPOWER_OFF | 1 from press until the write ends, then 0 | Optional second busy signal; not needed. |
| Review | GUI_STATE 3 and CURRENT_GUI_MODE **0x10 (16)** for about 2.8 s after each shot | seen on every shot | PAUSE (section 3 table amended). **Without 0x10 in the table, the "unknown gui_mode: ABORT" rule would abort the develop after every shot.** |
| PLAY / MENU | PLAY: gui_mode 1, GUI_STATE 1. MENU: gui_mode 2, GUI_STATE 1. | confirmed | ABORT (unchanged). |
| Idle | GUI_STATE 0 and gui_mode 0 | confirmed | RUN conditions unchanged. GUI_STATE 1 is delivered first at boot until the first user action. |
| Half shutter | `plat_halfshutter()` (RAM 0x1bdc) | 1 exactly with button 0x48, 0 with 0x49, every time (also from MENU and PLAY) | Use the flag. |
| Display on/off | `plat_display_on()` | drops to 0 at each half-press and in MENU | Do **not** use in the gate. |
| Live view, movie | `0x80050022` LV_ACTION, `0x80030033` MVR_REC_START, `0x80000000` SHOOTING_MODE | only the boot delivery (LV 1, REC 0, mode 2); SHOOTING_TYPE `0x80040004` never delivered | Unchanged from section 3, but **LV and movie remain unverified**. Drop SHOOTING_TYPE. |

Input stamp: system events with codes below 0x48 (0x11, 0x0f, 0x34, 0x4e, 0x52...) arrive in bursts at every state change without a user key. They only extend the 2 s quiet window a little after a shot, which is harmless. Real keys seen: 0x06 MENU, 0x0b PLAY, 0x48-0x4b shutter.

### 15.2 Timings and what they change

| Operation | Boot (t = 3 s, cold) | After a shot (warm) |
|---|---|---|
| List DCIM subfolders | 39 ms | 0.5 ms |
| List newest folder (193-196 files) | 82 ms (0.42 ms per file) | 2.3-2.4 ms |
| 4 KB `plat_file_write_atomic` | avg 123 ms, max 491 ms | avg 30-72 ms, max 208-217 ms |

- **No change needed to the boot delay:** the 5 s wait before the boot scan already covers the cold start. Cold listing scales with folder size (a full 9999-file folder would be about 4 s cold, about 0.1 s warm): the scan callback must stop early when the gate says busy (return nonzero), and the scan stays off the idle-worker path.
- **Queue rewrite is the slow card call, not the develop I/O.** One rewrite is 30-70 ms typical with outliers up to 0.2-0.5 s, against the 12-15 ms in-flight call assumed in section 3. Changes: (1) the 50 ms / 100 ms gate-latency target applies to develop I/O only; for a rewrite the target is "at most one rewrite in flight, under 0.5 s", and the S3 yield check reports rewrite durations separately; (2) rewrites run only after a RUN decision and never right after a PAUSE; (3) the three rewrites per photo stay (3 x 70 ms against 26 s is under 1 %), but if the yield check shows a burst slowed by one, merge "attempt+1" into the scan rewrite for the first entry. Not needed now.
- Timing numbers here are from the 4 shots only; the long-run spread comes from the soak.

### 15.3 Still unknown (needs a body run)

1. Battery scale below full (drain or a half-charged pack) and which value Canon shows as "low".
2. Whether free space is refreshed after **our** writes (develop one photo, watch FREE_SPACE_B; the S3 build will log every delivery, so the yield-check visit answers it).
3. Live view and movie mode signals (LV_ACTION changes, MVR_REC_START): add an LV step to the S3 body visit.
4. Whether the 0.2-0.5 s rewrite outliers delay Canon's capture (the S3 burst test).

## 16. S3 build notes (Forge, 2026-12-06)

What the S3 worker does where the text above left room, so S4 and the body visit read the same thing:

- **Gate** (`src/app/dark_gate.c`): rows exactly as section 3 with the section 15 amendments. gui_mode PAUSE set is 4, 5, 6, 8, 9, 0x10 (review), 0x1F (Q), 0x22; PLAY (1) and MENU (2) and any other value ABORT. A gui_state that is not 0, 1, 2, 3 or 12 (for example 9) with a quiet gui_mode is a PAUSE ("Canon screen"), never a start. Every PAUSE becomes an ABORT after 30 s of continuous pause. `forced` waives the 2 s quiet timer only (not live view, movie, half-press or a Canon screen).
- **gui_state 1 after power-on** (section 15.1) means the worker waits for the first user action before it develops anything; the body checklist asks mbito to press a button once.
- **Live view** = LV_ACTION delivered and not 1 (1 was the boot value); **movie** = MVR_REC_START not 0 or SHOOTING_MODE 20. Both unverified; every delivery is logged.
- **Guards**: card start needs `free_kb - own_kb >= 512 MB + ceil(1.6 x source)`, free_kb = clusters x (cluster bytes / 1024), `own_kb` = 1.6 x the source of each photo we finished (rounded up to clusters) since boot (a FREE_SPACE delivery does not reset it: Canon's in-session figure ignores our writes, the boot figure includes them). Missing free-space or cluster-size delivery: closed. Battery: `BATTERY_POWER` below 2 pauses, never delivered: open (logged once). Under `CONFIG_QEMU` (emulator builds only) a missing free-space delivery is open, because the emulated card reports under 512 MB for a 512 MiB image; the emulator images are 1 GiB.
- **Queue rewrites** run only on RUN and not within 100 ms of the last non-RUN decision; each is logged with its own duration (`queue rewrite N ms (why), max M ms`). Gate latency is logged per pause as the time since the last RUN check (an upper bound of busy onset to worker quiet). Log lines from the worker go through a RAM ring and are written only on RUN.
- **Results**: GONE, NOT_BASELINE and CODEC map to the skip reasons G, B and D through `dq_fail`; a card read or write failure counts as an attempt (`F` after 3, 5 s or 30 s apart); a gate ABORT and a busy develop (the M4 test row running) give the attempt back; "no memory" turns the darkroom off for the session.
- **Not built**: `plat_free_bytes()` and `plat_battery_level()` (the worker reads the properties directly), the Auto/Manual row and "Develop now" in the menu (S4; `tf_dark_force()` and `tf_dark_status_get()` are the hooks), the overlay counter. The develop's read-abort code is now `TF_DEV_RD_ABORT` (it clashed with the gate answer).
- **Emulator proof** (`tools/qemu/darkroom-test.sh`, section 11.2): item 1 (10 synthetic photos, pre-placed queue), item 2 (QEMU quit by timer at 30/33/38/45/52/57/60/66/75/82/88/90 % of the develop phase, and the moment the 3rd, 6th and 9th file appeared, then reboot and finish; plus stale `.PRT` files at boot), item 3 (bad checksum gives `QUEUE.BAD` and first enable; `QUEUE.TMP` without `QUEUE.DAT` is recovered), item 4 (`IMG_9998-9999` in 100CANON plus `IMG_0001-0002` in 101CANON go to two DEV folders). Every run: developed files byte-identical to `t3i-jpeg`, originals unchanged, `djpeg -strict` clean, no leftovers, `fsck.fat -n` clean. No emulator cut ever caught a visible `.PRT` (Canon's file system seems to publish the directory entry at close), so the sweep itself is proven by pre-placed stale files and by the host power-cut sweep.
