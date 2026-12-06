# t3i-film: on-camera UI inventory (screens, states, flows)

Author: Otis (technical UX/QA). Status: draft v1 for Ryan (direction), Iris (visual), Forge (build). Spec only: no styling, no layout, no colors.
Sources: README.md (Requirements + Decisions), docs/vision.md, docs/architecture.md sections 4-7, 9, 10.

How to use: every item has an ID. Design must cover every ID; QA tests against every ID. Tags: **MH** = must-have for v1, **LT** = later. Where the source docs are silent I state an assumption as **[ASSUME]**; the ones that need mbito are in section 14.

## 0. Ground rules from the decisions (these constrain every screen)

- R1. No roll mode, no frame counter, no "frames left" and no roll-end anywhere in our UI. Nothing counts down shots. (The only counter we show is the darkroom backlog, which is photos waiting, not film left.)
- R2. The photo is ALWAYS shown after the shot. There is no hide-review setting in our UI, not even a disabled one. Canon draws the review; we must make sure it can appear (see S-REV and section 10).
- R3. Canon owns: Av/Tv/M/P/auto modes, flash, self-timer, video, playback, MENU, Q screen. We never replace them; we stand aside.
- R4. Our UI never takes over exposure. Suggested exposure compensation (vision.md) is a hint only.
- R5. Never lag the shooting. Our UI must never delay half-press, shutter, or the next shot. If our redraw would compete with Canon, we skip our redraw.
- R6. We claim ONE button to open our UI while shooting: **OUR-KEY = Trash**; while our menu is open every user button is ours (consumed, no-op unless the menu uses it), only the shutter and system events reach Canon (D5, decided: a plain press, consumed only while shooting; in playback and Canon dialogs Trash stays Canon's erase). Everything else passes through to Canon. When our UI is closed, every other button is Canon's.
- R7. Our UI is hidden over HDMI and while any Canon dialog is up.
- R8. No grain/halation/vignette on video, ever; the UI must not imply it.

## 1. Surfaces and seams

### 1.1 Surfaces (where our pixels can appear)
- SF1 (MH) Viewfinder-shooting info screen: LCD shows Canon's info screen, which is all bitmap, so we can cover it fully (arch 4.3). This is the main "film camera" screen.
- SF2 (MH) Live view overlay: our pixels over the YUV image, sharing the buffer with Canon's LV overlays. Limited, never full cover.
- SF3 (MH) Our full-screen menus (picker, darkroom, settings): opaque full-screen pages, Canon drawing suppressed (M2 spike).
- SF4 (MH) Our transient messages (toasts) on SF1/SF2.
- SF5 (MH) Pre-OS boot-time indication (LED blink codes only; no screen) for safe mode/boot errors. Specified in B-states.

### 1.2 Seams: where Canon draws and we cannot (or must not) hide
Each seam is a state QA must test as "our UI and Canon's coexist without damage".

- SM1 (MH) Canon MENU open: we hide overlay completely and release input. On MENU close we redraw within 200 ms.
- SM2 (MH) Canon Q (quick control) screen: same as SM1. Note Q is a Canon button; we never claim it.
- SM3 (MH) Canon PLAY / playback and its sub-modes (single, index, zoom, erase dialog, protect, rate, histogram/INFO pages): we stand aside completely.
- SM4 (MH) Canon review image after shot (the "always shown" photo): Canon draws it; we draw nothing on top. We only queue the shot. Our badge appears after review ends.
- SM5 (MH) Canon "Busy" / card-access indicator / "buSY" in viewfinder: Canon's; our overlay must not cover it on SF2.
- SM6 (MH) Canon warnings and error dialogs (Err xx, card errors, "No card", "Card full", low battery icon, ERR70/80): Canon's, on top; ours stays hidden while the dialog is up.
- SM7 (MH) Self-timer countdown: Canon's display (10 s / 2 s) stays visible and unobstructed; our overlay must not cover it; no darkroom work, no toast, during countdown.
- SM8 (MH) Video recording indicators (red dot, time, mic level): Canon's, kept on purpose; our overlay must not cover them.
- SM9 (MH) AF point/frame, focus magnify box, face-detect boxes in LV: Canon's; our overlay must leave them visible and must not be drawn under them in a way that hides focus confirmation.
- SM10 (MH) Canon LV bottom bar/exposure strip (exposure values, ISO, battery, shots left, WB, style): partly unhideable. Design decision pending: either coexist or cover; must not show two conflicting values.
- SM11 (MH) Canon flash popping and flash-ready indicator in viewfinder: Canon's; our screen shows our own "flash charging" mirror state only if source data exists (see FL states).
- SM12 (MH) Canon repaint flash: when a setting changes, Canon may paint its info screen for up to 100-200 ms before we repaint over it. Design must tolerate this brief flash (arch 4.3, 9).
- SM13 (MH) Canon "Display off" (screen blanked after half-press/idle/auto power-off): our UI must be gone too and must not wake the screen.
- SM14 (LT) Canon HDMI out: our UI hidden entirely (R7).
- SM15 (MH) Canon's INFO button cycles Canon's own info pages; INFO stays Canon's unless we choose it as OUR-KEY. Must not cause us to draw on a Canon page we did not cover.
- SM16 (MH) Canon exposure-comp / aperture / dial feedback: AV+/- and main dial remain Canon's and their on-screen scale (exposure bar) draws as Canon does; our screen must reflect the new value within 200 ms.
- SM17 (MH) Canon shooting-mode change (mode dial turned): our screen re-reads mode and redraws; unavailable data (e.g. Auto modes lock recipe-related settings) shown per S1-state rules.
- SM18 (MH) Canon power-off / battery door / card door: we are gone with the camera; on next boot see B-states; card door open during darkroom write: see D-states.

## 2. Input map

Our UI has two contexts: CLOSED (shooting; Canon owns everything except OUR-KEY) and OPEN (one of our full-screen menus; we own the buttons). The shutter is never consumed in either context. Half-press is observed only.

### 2.1 CLOSED context (shooting, SF1/SF2)
| Button | Action |
|---|---|
| OUR-KEY (placeholder) | Opens recipe picker (S3) from SF1; from SF2 same. Press timing: short press only [ASSUME]; long-press is reliable only on arrows and DISP (arch 9). |
| Shutter half | Canon. We observe: pauses darkroom, dismisses our toast. |
| Shutter full | Canon. Never consumed. |
| 4-way pad, SET, Q, MENU, PLAY, AV+/-, main dial, INFO, DISP | Canon, except whichever is OUR-KEY. |
| (the button chosen as OUR-KEY) | loses its Canon function in shooting context: this loss must be listed in Help (S8) and in first-run (B2). |

### 2.2 OPEN context (our pages), global rules
- G1 (MH) MENU = back one level; at the top level = close our UI. Never dumps into Canon's MENU.
- G2 (MH) OUR-KEY or half-press of shutter = close our UI immediately (and return to shooting, shutter ready). Half-press must always work, even mid-redraw.
- G3 (MH) PLAY while open: close our UI and let Canon go to playback [ASSUME]; otherwise ignored.
- G4 (MH) Up/Down = move selection; Left/Right = change value or page; SET = confirm/enter; main dial = same as Up/Down (scroll), 1 detent = 1 row.
- G5 (MH) Q = context action when one exists (see per-screen), else ignored. INFO = detail/help toggle. DISP = toggle brightness-dim/readability mode (LT) else ignored. AV+/- = jump a page/10 rows in lists.
- G6 (MH) Auto-close: our UI closes after 60 s idle [ASSUME] and returns to shooting. Applies before camera auto power-off.
- G7 (MH) A button that does nothing on a screen is ignored silently (no error beep). Canon beep stays Canon's.
- G8 (MH) Held buttons: arrows repeat after ~500 ms at max 5/s (matches 2-4 fps large redraw; we step by selection, not by animation).
- G9 (MH) Focus/selection must never be lost: after any redraw, selection remains on the same item.

## 3. Boot and first-run states (B)

Boot has no UI until our init runs. Screen messages only after DryOS is up.

- B1 (MH) Normal boot, recipes present, card ok. Brief splash or none [ASSUME: none; go straight to SF1 to avoid delaying shooting]. Time from power-on to ready must not exceed stock by more than X (Ada sets). 
- B2 (MH) First boot ever (no STATE.CFG, no ORIG.CFG): snapshot user's original settings to ORIG.CFG silently; show a one-time intro page (what recipes are, what OUR-KEY does, that Canon works as usual). Dismissed with SET; never shown again (flag in STATE.CFG).
- B3 (MH) First boot, no `T3IFILM/` folder at all on card: create folder, create RECIPES/, write default recipe set? [ASSUME: starter three are shipped on the card by the installer; if missing, see B4].
- B4 (MH) No recipes on card (RECIPES/ empty or missing): shooting works as stock Canon; SF1 shows "no recipe loaded" state; picker shows empty-state with instruction ("put .RCP files in T3IFILM/RECIPES on the card").
- B5 (MH) Recipe file broken (parse error, out-of-range value, unknown key only = ignored, truncated file, zero bytes, non-ASCII): listed in picker as "invalid" and never applied (arch 7); other recipes unaffected; reason line shown (first bad key + value).
- B6 (MH) STATE.CFG missing or corrupt: fall back to defaults; previously selected recipe lost; show one-time toast "settings reset" (no recipe applied).
- B7 (MH) STATE.CFG refers to a recipe that no longer exists / invalid: fall back to no recipe loaded; toast on first SF1 appearance.
- B8 (MH) Safe mode: `T3IFILM/SAFE` exists. Our init creates no tasks and draws nothing, so there is NO on-screen indication from us [constraint]. Camera is stock. QA: verify camera behaves stock and no overlay at all. Indication only via LED blink code (SF5), if M1 delivers it. Design must decide whether to leave a visible hint (cannot, by design) so Help (S8) must explain how to leave safe mode (delete SAFE file).
- B9 (MH) Boot after interrupted darkroom job (power lost mid-write): leftover .TMP files deleted at boot; in-progress jobs restarted; no user prompt; darkroom badge shows resumed count.
- B10 (MH) Boot with low battery (< ~25%): UI normal; darkroom refuses background work (see D-states); battery state shown on SF1.
- B11 (MH) Boot with card absent: Canon shows "no card"; ours shows "no card" in the slot where recipe/darkroom status would be, and recipe cannot be loaded (recipes live on the card). Previously applied native settings (WB, picture style) persist in camera; show "recipe settings active, card missing" [see C-states].
- B12 (MH) Boot with card write-protected (lock switch): recipes can load; darkroom cannot write; STATE.CFG cannot save; show lock state; picker changes work for the session only and are lost at power-off.
- B13 (MH) Boot with different card than last session (recipe set differs): re-read RECIPES/, STATE.CFG from this card; if empty, B4; if STATE has recipe id not found, B7.
- B14 (LT) Boot on a body whose firmware is not 1.0.2: the boot code hangs safely (arch 4.1); nothing for us to draw. Document only.
- B15 (MH) Boot-time RAW-only or JPEG-only quality set in Canon (not RAW+JPEG): darkroom has nothing to process in RAW-only (no JPG); SF1 shows grain-capable status "off: no JPEG" until quality changes. See Q-states.

## 4. S1 Shooting screen on the viewfinder info surface (SF1)

The main screen. Always visible while shooting through the optical viewfinder with the LCD showing Canon's info screen (and covered by ours). Contents are defined here as information, not layout.

### 4.1 Information elements
- I1 (MH) Recipe identity: camera name + film name (e.g. Leica M6 / Tri-X). Max length handled: see edge cases E1.
- I2 (MH) "Camera nod": subtle touchpoint tied to the camera half of the recipe (name/feel in the shooting screen, not a full reskin). Exact nod is for Ryan/Iris; inventory lists every place it may appear in section 8.
- I3 (MH) Exposure: shutter speed, aperture, ISO, exposure comp, metering/exposure meter scale; mirrors Canon's real values (R4).
- I4 (MH) Shooting mode (P/Tv/Av/M/other, Auto/Scene) read-only.
- I5 (MH) Battery level.
- I6 (MH) Card status (present, absent, error, full) and remaining shots figure is NOT shown (R1). Card full is indicated as a state, not as a number [ASSUME]. See C-states.
- I7 (MH) Darkroom badge: backlog count (photos waiting), shown discreetly; hidden when 0 (arch 6).
- I8 (MH) Flash state (off/ready/charging/auto) mirrored from Canon properties if available; otherwise Canon's own icon is left visible.
- I9 (MH) Drive mode (single/continuous/self-timer 10 s / 2 s) read-only.
- I10 (MH) Image quality / format indicator: must show RAW+JPEG is active, or warn if not (see Q-states).
- I11 (LT) Suggested exposure compensation hint for the recipe (shown, never applied).
- I12 (MH) White balance and Picture Style are NOT shown by name as Canon values; we show the recipe name instead. If the user changes them via Canon after recipe applied, see drift states (RA-states).
- I13 (MH) Our OUR-KEY affordance: a minimal hint of how to open the picker (needed for discoverability; shown on first N sessions then subtle [ASSUME]).

### 4.2 States of S1
- S1-01 (MH) Recipe applied, idle, ready to shoot: normal state.
- S1-02 (MH) No recipe loaded (B4, B7, or user chose "stock"): identity element reads "no recipe"; nod absent; darkroom off.
- S1-03 (MH) Recipe invalid (selected recipe now fails parse): treated as S1-02 with a warning line; native settings left as they are.
- S1-04 (MH) Recipe applied but drifted: Canon settings no longer match recipe (user changed WB/Picture Style in Canon's menu/Q). Show "modified" marker. [question Q2]
- S1-05 (MH) Half-pressed: our UI stays; any toast dismissed; darkroom pauses; nothing animates.
- S1-06 (MH) After shot / review showing: Canon's review is on screen (SM4). Our SF1 is not drawn during review.
- S1-07 (MH) After review ends: SF1 returns; darkroom badge incremented by shots taken; briefly new count visible.
- S1-08 (MH) Burst in progress (continuous): redraw suppressed during burst (R5); on end, badge updated once. No mid-burst partial counts.
- S1-09 (MH) Flash charging: indicator on, shutter use is Canon's call; our screen never blocks.
- S1-10 (MH) Flash ready / flash off: indicator accordingly.
- S1-11 (MH) Self-timer counting: Canon's countdown rules (SM7); our screen drawn quietly or hidden [Ryan to decide], but must not cover countdown.
- S1-12 (MH) Low battery (warning level): battery element changes state; darkroom paused; Canon's low-battery icon coexists.
- S1-13 (MH) Battery critical/empty: Canon's shutdown; our screen is gone.
- S1-14 (MH) Card absent: "no card" state; shutter behavior is Canon's (Release shutter w/o card setting).
- S1-15 (MH) Card full: "card full" state; shutter blocked by Canon; darkroom refuses work (arch 7: < 200 MB).
- S1-16 (MH) Card error/unreadable: error state per Canon; our recipe status shows "card error".
- S1-17 (MH) Camera busy writing: "busy" per Canon; our darkroom paused; badge may show "busy" state or remain.
- S1-18 (MH) Video mode active (mode dial on movie): see V-states; S1 is replaced by video screen rules.
- S1-19 (MH) Safe mode: no S1 at all (B8).
- S1-20 (MH) LCD display-off (Canon blanks screen): no S1; wake by Canon.
- S1-21 (MH) Mode dial turned to Auto/Scene modes where picture style/WB are camera-controlled: recipe cannot be honored; show "recipe not applied in this mode" state [ASSUME; verify which modes lock props].
- S1-22 (MH) Mode dial turned to M/Tv/Av/P: recipe applied normally.
- S1-23 (MH) Exposure out of range (meter scale over/under) and exposure lock: values mirror Canon.
- S1-24 (MH) Very long names (recipe, camera, film): truncation rule needed (E1).
- S1-25 (MH) "Develop now" running while on S1: progress indicator in the darkroom badge, not full-screen [ASSUME].
- S1-26 (MH) Darkroom just finished: "done" state visible briefly in badge (2-4 frame state change max, no animation).
- S1-27 (MH) Camera screen flipped forward (selfie) / closed: see section 9.
- S1-28 (MH) RAW+JPEG not active: warning state (Q-states).
- S1-29 (LT) HDMI connected: hidden.

## 5. S2 Live view overlay (SF2)

Entered when LV is on (LV button, or movie mode). Our overlay is partial: coexists with Canon's bar, AF box, histogram.

- S2-01 (MH) LV on, recipe applied: compact identity (recipe name/nod) + darkroom badge; must not cover AF box area (SM9).
- S2-02 (MH) LV on, no recipe loaded: compact "no recipe".
- S2-03 (MH) LV on, recipe invalid/drifted: marker as S1-03/S1-04.
- S2-04 (MH) LV with Canon bottom bar visible: no duplicate/conflicting values (SM10).
- S2-05 (MH) LV with Canon bottom bar hidden (if spike works): show our minimal exposure line.
- S2-06 (MH) LV with magnify (5x/10x): our overlay is minimized/hidden; Canon's magnify frame is visible.
- S2-07 (MH) LV with face detect/AF box moving: our overlay does not repaint on AF changes (R5).
- S2-08 (MH) LV during recording: Canon's red dot/timer unobstructed (SM8); see V-states.
- S2-09 (MH) LV during capture (mirror slap in LV): overlay hidden until Canon redraws.
- S2-10 (MH) LV exposure simulation: recipe native effects (WB, picture style) show in LV through Canon (arch 5.1). Grain/halation do NOT show in LV. The UI must not imply they do. A "grain not previewed" cue is needed (E2).
- S2-11 (MH) LV frozen/stuttering because of our redraw: overlay skips frames (fallback behavior).
- S2-12 (MH) LV timeout (Canon exits LV after long time / overheating warning): Canon's; we hide.
- S2-13 (MH) LV with screen flipped forward: mirrored; see section 9.
- S2-14 (MH) LV with histogram/grid/level overlays on: our overlay must not obscure; Canon draws these.

## 6. S3 Recipe picker (SF3)

Opened by OUR-KEY. A list of recipes (camera + film pairings) read from `T3IFILM/RECIPES/*.RCP`.

### 6.1 Contents per row
- Name (camera + film), a short tag for type (color / B&W), a state marker (current, invalid, modified).
- Detail view (INFO): all recipe fields (arch 5.1 table: base style, contrast, saturation, tone, sharpness, WB, WB shift, ALO/HTP, grain, halation, vignette, notes, author).

### 6.2 States
- S3-01 (MH) Opened with list of valid recipes; selection starts on the currently applied recipe.
- S3-02 (MH) Opened with no recipe applied; selection on the first item.
- S3-03 (MH) Empty list (B4): empty state with instruction; only "Back".
- S3-04 (MH) List with some invalid recipes: invalid entries visible, marked, selectable for details only; SET on invalid shows reason, not apply.
- S3-05 (MH) List very long (many recipes: 30+): scroll with position indicator; AV+/- jumps; wrap at ends? [ASSUME: no wrap; stop at ends].
- S3-06 (MH) List with one recipe.
- S3-07 (MH) A "Stock / no recipe" entry always first: restores/leaves Canon's own settings (and runs "restore stock settings" semantic, see S6).
- S3-08 (MH) Recipe applied confirmation: SET on a valid recipe applies it (writes Canon props, see Apply flow) and closes picker back to SF1 with a one-line confirmation.
- S3-09 (MH) Applying in progress: writing properties and read-back takes time; show applying state; input locked except cancel? [ASSUME: input locked briefly; half-press aborts UI close but not the write mid-property]. 
- S3-10 (MH) Apply failed (read-back mismatch / refused / property rejected): "camera setting write failed", previous settings restored from the pre-apply snapshot; picker stays open with an error line naming the failed item; previous recipe remains current.
- S3-11 (MH) Apply blocked: capture in progress / recording / Canon dialog active: apply refused with reason; picker stays (arch 7 rule: never write during capture/record/dialog).
- S3-12 (MH) Apply refused because mode dial is Auto/Scene (S1-21).
- S3-13 (MH) Apply refused because card is write-protected or missing: native apply still works [ASSUME] (it is camera, not card), but STATE not saved; warn.
- S3-14 (MH) Recipe detail page (INFO): shows all fields; Left/Right moves to prev/next recipe; MENU returns to list.
- S3-15 (MH) Recipe detail with long notes/author text: scroll or truncate (E1).
- S3-16 (MH) Recipe whose native values clamp to camera limits (e.g. out-of-range contrast): invalid per arch 7, not clamped silently.
- S3-17 (MH) Recipe requires User Def slot (recipes own slots 1-3, arch 5.1): more than 3 slot-using recipes are applied by rewriting a slot at apply time; the UI hides this but must warn the first time [question Q4].
- S3-18 (MH) Duplicate recipe names/ids: both listed with disambiguation (filename shown on detail).
- S3-19 (MH) Recipe file changed on card while picker open: not live-reloaded; list refreshes on reopen.
- S3-20 (MH) Picker opened while darkroom is running: allowed; shows the same list; applying a recipe mid-queue does NOT retroactively change queued jobs (each job keeps its recipe id).
- S3-21 (LT) Mark favorite / reorder recipes.
- S3-22 (LT) Edit recipe on camera (explicitly "Later" in vision.md): not in v1; no edit controls shown.

### 6.3 Button map (S3)
| Button | List | Detail |
|---|---|---|
| Up/Down, main dial | move selection | scroll if long |
| Left/Right | none (or page) | previous/next recipe |
| SET | apply highlighted recipe | apply this recipe |
| INFO | open detail | back to list |
| Q | none | none |
| MENU | close picker | back to list |
| OUR-KEY | close picker (no change) | close picker |
| AV+/- | jump 5-10 rows | none |
| PLAY | close picker, Canon playback | same |
| DISP | none (LT: brightness) | none |
| Half-press | close picker | close picker |

## 7. S4 Darkroom (SF3)

Our menu for the background queue (arch 6). Reached via S5 entry in the main menu hub or from the badge: [ASSUME: the hub below].

### 7.0 Hub (S5 Our menu)
Opened from a long-press of OUR-KEY or from the picker footer [ASSUME; Ryan decides the entry]. Items: Recipes (S3), Darkroom (S4), Settings (S6), About/Help (S8).
- S5-01 (MH) Hub shown with four entries; selection on last used.
- S5-02 (MH) Hub badge states: backlog count next to Darkroom, warning markers next to Settings (e.g., write-protect).
- S5-03 (MH) Hub button map: Up/Down move, SET open, MENU/OUR-KEY close.

### 7.1 Darkroom screen states
- D-01 (MH) Idle, no backlog: "nothing waiting"; "Develop now" disabled with explanation.
- D-02 (MH) Backlog waiting, auto mode, camera idle: count shown; "developing in background" indicator with current photo n of m (not frame limits; just queue progress).
- D-03 (MH) Backlog waiting, auto mode, camera busy (half-press, job writing, recording, menu/playback, self-timer, any button in last 2 s): state "waiting for camera to be idle"; no time estimate promised.
- D-04 (MH) Backlog waiting, manual mode (T2): "Develop now (n waiting)" is the primary action.
- D-05 (MH) Developing now: running; progress shown as n of m, current file name; Cancel available; any shooting button interrupts safely (finish current band, then pause).
- D-06 (MH) Develop now cancelled: partially done; remaining stay pending; count updates.
- D-07 (MH) Done: "all developed" state, shown 2-4 s then idle (no animation).
- D-08 (MH) Low battery (< ~25%): refuses background work; "Develop now" shows battery warning and requires explicit confirm [ASSUME] or is blocked.
- D-09 (MH) Card low space (< 200 MB): refuses work; message "not enough space; free space on card".
- D-10 (MH) Card removed during run: job aborts atomically; TMP removed at next boot; UI shows "card removed"; queue persists on that card.
- D-11 (MH) Card write-protected: cannot run; message.
- D-12 (MH) Job failed on one file (corrupt JPEG, unsupported sampling/Huffman, verification failed): skip file, mark "failed"; list failed count; does not block remaining.
- D-13 (MH) Failed items list: file names; actions: retry, skip all; never delete files.
- D-14 (MH) Large backlog (hundreds): count display must not overflow (E3); time estimate not shown.
- D-15 (MH) Queue file corrupt (QUEUE.DAT unreadable): backlog unknown; offer "rebuild queue" (scan DCIM for JPGs without done marker?) [ASSUME] else message; never block shooting.
- D-16 (MH) Auto power-off holding: while jobs pending and idle, camera stays awake up to 3 minutes; show a "camera staying awake to develop" cue? [ASSUME: no extra UI]; after that, sleep and queue resumes next power-on.
- D-17 (MH) Power-off mid-job: B9 on next boot.
- D-18 (MH) Recipe of a queued job was deleted from card: job still runs using its stored parameters? Records hold recipe id and seed only (arch 6): if recipe file missing, job state = "recipe missing": skip, shown in failed list.
- D-19 (MH) Video-mode active: queue paused; screen explains "paused while recording/video mode".
- D-20 (MH) Dropdown: Auto/Manual setting (T1/T2) switch lives here or in S6; changing it takes effect immediately; switching to Manual stops background work after the current band.
- D-21 (MH) Playback caveat state: in RAW+JPEG, Canon playback may show the CR2 preview (no grain). Help text/explanatory note must exist so the user does not think grain is missing (arch 6).
- D-22 (LT) Keep ungrained negatives in NEG/ (D6) toggle: off by default; if on, space guard accounts for it.

### 7.2 Button map (S4)
| Button | Action |
|---|---|
| Up/Down | move between items (Develop now, mode, failed list) |
| SET | run the selected item (Develop now / toggle mode) |
| Q | none |
| INFO | explain what the darkroom does (short text) |
| MENU | back to hub / close |
| Half-press | close UI; running job pauses, never blocks shooting |
| OUR-KEY | close UI |
| Left/Right | change Auto/Manual when on that row |

## 8. Camera nod touchpoints (recipe-to-camera subtle nod)

A recipe is camera + film. The camera half "sets character around it: crispness, optional vignette, and the name and feel shown while shooting" (vision.md). The nod is subtle, not a reskin (README). Every place the nod may appear is listed so none is forgotten; design decides which carry it.

- N1 (MH) SF1 identity element (camera name).
- N2 (MH) SF1 exposure readout arrangement/glyph style for the camera (cannot change the information, only presentation).
- N3 (MH) Picker rows: camera name leads, film second (or per design).
- N4 (MH) Apply confirmation toast: camera + film.
- N5 (MH) Darkroom screen: recipe name shown per queued file group.
- N6 (MH) LV overlay compact identity.
- N7 (LT) Boot/intro page.
- N8 (MH) Nothing in Canon-owned screens (menus, review, playback): the nod never touches them (SM1-SM4).
- N9 (MH) Per-recipe nod absent (recipe has no nod data): default neutral presentation.
- N10 (MH) Nod must never alter units, labels or position of Canon-critical info (flash ready, battery, mode) in a way that misleads.

## 9. Display orientation, viewfinder vs LV vs vari-angle

The T3i vari-angle LCD can be closed facing in (LCD off from our view), open normal, or flipped forward (selfie).

- V-01 (MH) Viewfinder shooting, screen open normal: SF1.
- V-02 (MH) Viewfinder shooting, screen closed facing in: screen is dark/not visible; our UI is moot; no wake, no drawing cost. Darkroom may continue.
- V-03 (MH) Screen flipped forward in viewfinder shooting: Canon mirrors/rotates (`DISPLAY_ORIENTATION`). Our SF1 must stay legible or simplify: required behavior: mirrored text is a bug; either draw mirrored-aware or fall back to a simplified state with large recipe name only.
- V-04 (MH) LV with screen flipped forward: SF2 simplified; no text smaller than readable at arm's length; no buttons labels needed since user cannot reach buttons easily [ASSUME].
- V-05 (MH) Flip transition while our menu is open: menu closes to SF1/SF2 or redraws mirrored; no partial drawing; no crash.
- V-06 (MH) Flip while darkroom running: no effect on job.
- V-07 (MH) Screen closed while our menu is open: UI closes; state saved.
- V-08 (MH) Eye-level (viewfinder) shooting: user cannot see the LCD; SF1 content is irrelevant while looking through the finder but we must not turn the LCD on and waste battery or light (Canon controls LCD on/off).
- V-09 (MH) Video mode (mode dial on movie): LV always; recipe native color carries into video (README); show recipe name; no grain claims (R8). 
- V-10 (MH) Video recording in progress: overlay hides everything except a minimal recipe name [ASSUME]; Canon's indicators visible (SM8); darkroom paused.
- V-11 (MH) Video mode with no recipe loaded: stock.
- V-12 (MH) Video: recipe applied but Canon limits (e.g., video disallows some picture-style values): apply status shows partial; see RA-states.
- V-13 (MH) Switching from video mode back to stills: recipe state re-validated; any settings Canon changed during mode switch are noticed as drift.
- V-14 (MH) Movie still capture (still photo while recording, if supported): not queued (arch 4.4: nothing queued in movie mode).

## 10. Recipe apply, restore and drift (the "touches the camera" states)

Our code writes Canon properties. This is the highest brick risk (arch 10) and the highest UX risk.

- RA-01 (MH) Apply success: all whitelisted props written, read back equal; confirmation.
- RA-02 (MH) Apply partial failure: some props accepted; roll back all to the pre-apply snapshot; show failure (S3-10).
- RA-03 (MH) Apply refused because property length mismatch / out of range (Canon-side differs from table): same as RA-02; logged.
- RA-04 (MH) Apply while capturing/recording/dialog: refused (S3-11).
- RA-05 (MH) Restore after failed write: "settings restored" confirmation shown so the user knows the camera is back to the previous state; if restore itself fails: severe state, message "camera settings may differ; use Canon Clear all camera settings" with no further writes by us.
- RA-06 (MH) "Restore stock settings" (S6): returns Canon settings to the ORIG.CFG snapshot made on first boot; confirm dialog (destructive-ish); result message.
- RA-07 (MH) ORIG.CFG missing/corrupt: restore unavailable; message explains; fallback hint to Canon "Clear all camera settings".
- RA-08 (MH) Drift detection: user changes WB, Picture Style, ALO/HTP, or WB shift via Canon Q/MENU while a recipe is applied: SF1 shows "modified"; picking the same recipe re-applies.
- RA-09 (MH) Drift on mode change (mode dial): recipe values may be forced by Canon; show the "not applied in this mode" state (S1-21), re-apply on return? [ASSUME: re-apply automatically only when the mode returns to a creative zone; otherwise wait for the user].
- RA-10 (MH) Camera reset by user (Canon "clear all settings") with our recipe active: STATE.CFG says recipe applied but the camera isn't: drift state; offer re-apply.
- RA-11 (MH) Recipe applied while a custom User Def slot is in use by the user: overwritten (Q4); first-time warning.
- RA-12 (MH) Battery removed during apply: persisted NVRAM may be mid-write; boot behaves as Canon; our B-states handle STATE mismatch (drift).
- RA-13 (MH) Camera Picture Style set to Monochrome base for a B&W recipe: the B&W filter/toning fields apply only to Monochrome; color recipes ignore these.
- RA-14 (MH) Image quality is not RAW+JPEG (user changed it): recipe applies natively, but grain/halation will be absent for RAW-only; our UI warns (Q-states).
- RA-15 (MH) "Photo always shown after shot" enforcement: the Canon review time property (`PROP_REVIEW_TIME`) may be Off or short in Canon's menu. Because hide-review is not a feature (R2), on apply and on each boot we check it. Behavior options (Q1): (a) write review time to a safe value, (b) warn only. Default pending mbito.
- RA-16 (MH) Review time set to "Hold" or long in Canon: allowed; our UI never forces shorter.

## 11. Quality, card, battery, flash (environment states that affect our UI)

### Q-states: image quality
- Q-01 (MH) RAW+JPEG active (default): everything normal.
- Q-02 (MH) JPEG only: darkroom works; "no RAW safety net" advisory once.
- Q-03 (MH) RAW only: darkroom has nothing to process; SF1 and darkroom screen say so; no queue entries created (arch 4.4: stat JPG fails).
- Q-04 (MH) Smaller JPEG size (M/S) with RAW+JPEG: darkroom runs on that file; time differs; no UI change.
- Q-05 (MH) Quality changed mid-queue: queued items unaffected.

### C-states: card
- C-01 (MH) Card present, healthy.
- C-02 (MH) Card absent.
- C-03 (MH) Card full (shutter blocked by Canon).
- C-04 (MH) Card write-protected.
- C-05 (MH) Card removed while our menu is open: menu shows "card removed" and returns to SF1; no crash; no further file writes.
- C-06 (MH) Card swapped to another card while powered off: B13.
- C-07 (MH) Card errors during darkroom write: D-12 / D-10.
- C-08 (MH) Card very slow or large (32 GB SDHC FAT32 is the supported card): non-FAT32 card (SDXC exFAT): Canon behavior; our folder not found; state B4/C-02-like "unsupported card" [ASSUME].
- C-09 (MH) Card with DCIM folder rollover (100CANON → 101CANON): queue records folder number so jobs match; no UI.
- C-10 (MH) Card nearly full while queue pending: D-09.

### BAT-states: battery
- BAT-01 (MH) Healthy: normal.
- BAT-02 (MH) Below ~25%: darkroom auto-work paused; battery element in warning state; picker/menus still work.
- BAT-03 (MH) Canon low-battery warning (icon/dialog): Canon's (SM6).
- BAT-04 (MH) Battery grip/AC adapter (DC coupler): battery element must tolerate an unknown level [ASSUME].
- BAT-05 (MH) Battery swap while off: B9/B13.

### FL-states: flash
- FL-01 (MH) Built-in flash popped, charging.
- FL-02 (MH) Built-in flash ready.
- FL-03 (MH) Hot-shoe flash attached and ready/charging.
- FL-04 (MH) Flash firing during capture: no UI interaction.
- FL-05 (MH) Flash disabled by the shooting mode: no indicator.
- FL-06 (MH) Flash exposure comp/menu is Canon's (Q/MENU); never ours.

## 12. S6 Settings, S7 Account-equivalent, S8 About/Help

There is no account, sign-in, or pairing in this product (no network, no phone link). These are the unglamorous screens that must exist anyway.

### S6 Settings (SF3)
Items: Darkroom mode Auto/Manual; Restore stock settings; (LT) display brightness/readability mode; (LT) keep negatives (D6); (LT) which recipe loads at boot.
- S6-01 (MH) Settings list opened; selection on first item.
- S6-02 (MH) Darkroom mode: toggle Auto/Manual; takes effect immediately; saved to STATE.CFG.
- S6-03 (MH) Restore stock settings: confirm dialog (SET confirm, MENU cancel; default focus = Cancel); result message.
- S6-04 (MH) Settings change cannot be saved (card missing/protected): change applies for session; warning shown.
- S6-05 (MH) There is NO "hide review" setting (R2). QA verifies absence.
- S6-06 (MH) There is NO "frame counter/roll" setting (R1). QA verifies absence.
- S6-07 (LT) Readability mode (larger type/higher contrast) toggle.
- S6-08 (LT) Keep negatives toggle (D6).
- S6-09 (LT) Default recipe at boot vs last used.
- S6-10 (MH) Settings screen with button map: Up/Down select, Left/Right change value, SET confirm/enter, MENU back.

### S8 About / Help (SF3)
- S8-01 (MH) About: product name, version, build id, firmware compatibility (1.0.2), card folder path, log location.
- S8-02 (MH) Help page 1: what OUR-KEY does, what Canon controls, and what button the claimed OUR-KEY lost.
- S8-03 (MH) Help page 2: how to put recipes on the card (path, file naming, example), what "invalid" means.
- S8-04 (MH) Help page 3: darkroom explained, including the playback caveat (D-21), and what "waiting" means.
- S8-05 (MH) Help page 4: safe mode: how to enter (create SAFE file) and leave (delete it); fallback (pull battery, non-bootable card).
- S8-06 (MH) Help page 5: "stock Canon is untouched; to remove, use Clear all settings / restore stock".
- S8-07 (MH) Help pages: more than one page: Left/Right turns pages; page indicator.
- S8-08 (LT) Credits and licenses (GPL notice since base is GPLv2, arch D1): required if the binary is distributed; stub only for v1.
- S8-09 (MH) Log viewer: LT; LOG.TXT is off-camera only for v1.

## 13. Cross-cutting dialogs, toasts, errors

Toasts: transient, non-modal, 2-4 s, dismissed by half-press. Dialogs: modal, require a button.

- T-01 (MH) Recipe applied toast.
- T-02 (MH) Apply failed + restored toast/dialog (RA-02, RA-05).
- T-03 (MH) "Settings reset" toast (B6).
- T-04 (MH) Backlog notice: "N waiting".
- T-05 (MH) Develop done toast.
- T-06 (MH) Card low space during darkroom.
- T-07 (MH) Low battery darkroom paused.
- T-08 (MH) Recipe invalid reason (S3-04).
- T-09 (MH) Not applied in this mode (S1-21).
- T-10 (MH) Drift "modified" cue.
- T-11 (MH) RAW-only / JPEG-only advisory.
- DLG-01 (MH) Confirm restore stock settings.
- DLG-02 (MH) Confirm cancel Develop-now (LT: no confirm, just cancel).
- DLG-03 (MH) Fatal-ish: restore failed (RA-05).
- DLG-04 (MH) Queue rebuild (D-15) confirm.
- E-01 (MH) Unexpected internal error in our UI (assert/exception): we silently drop to safe passthrough: UI disabled for the session, Canon intact, log entry; next boot normal. Must not show Canon-style Err codes ourselves.
- E-02 (MH) Out-of-memory in our allocations (exmem unavailable): darkroom pauses; UI minimal; message "not enough memory".
- E-03 (MH) Time/clock not set (date resets): no effect on our UI except file timestamps; no UI.
- E-04 (MH) LOG.TXT full (64 KB rotating): no UI.

## 14. Edge cases (cross-cutting)

- E1 (MH) Long content: recipe/camera/film names longer than the field: truncate with marker rather than clip; max name length enforced by the parser (stated in recipe spec; Ada to confirm). Notes/author lines wrap in detail view.
- E2 (MH) Grain/halation not visible in LV or in playback of the review at first (arch 6); first shots after apply will review ungrained. The UI must tell the user this in Help and via the darkroom badge, so the absence of grain is not read as a bug.
- E3 (MH) Large numbers: backlog count up to thousands (card holds many); the badge shows "999+" or similar cap [ASSUME].
- E4 (MH) Odd characters in names: ASCII only (arch 7); anything non-ASCII in a recipe file makes the file invalid; display must never render a control character, never interpret file text as markup or commands.
- E5 (MH) Pasted/injected content in recipe name or notes (control chars, very long line, "%s", terminal sequences): shown literally, inert, length-limited.
- E6 (MH) Duplicate button press / double SET: applying the same recipe twice is idempotent; second press during apply ignored (no re-entrancy).
- E7 (MH) Rapid OUR-KEY toggling: open/close stable; no flicker lock.
- E8 (MH) Button pressed while Canon is mid-repaint: ignored if state ambiguous; never leaves UI half-drawn; next event redraws fully.
- E9 (MH) Holding a button across a context change (e.g., arrow held while our UI closes): the release does not trigger a Canon action unexpectedly.
- E10 (MH) Bursts + OUR-KEY: opening our UI during a burst or buffer flush: allowed but darkroom stays paused; no effect on writing.
- E11 (MH) Power button/auto power-off at any moment: no data loss (TMP-then-rename); UI state (open menu) not restored; boot normal.
- E12 (MH) Slow card: redraw never waits on card I/O; menus load recipe list once when opened and then work from memory; a slow listing shows "reading card".
- E13 (MH) Recipes directory with very many files (100+): picker loads a cap and shows "more not shown"? [ASSUME cap 64]; never hangs.
- E14 (MH) Time between half-press and shot unaffected: QA measures against stock baseline (success guardrail).
- E15 (MH) Dial wheel spinning fast: no event queue flood; selection moves at most per 100 ms tick.
- E16 (MH) Sleeping/waking the camera mid-darkroom: resume, no duplicate processing of a done job.
- E17 (MH) Same photo processed twice (e.g., crash before marking done): detect via record state, never double-grain a file.
- E18 (MH) Files renamed or deleted by the user in Canon playback while queued: job skipped, listed failed only if file missing is unexpected [ASSUME: silent skip].
- E19 (MH) Canon "Erase all"/format card while queue pending: queue entries stale; on next scan drop stale entries; no error.
- E20 (MH) Recipes edited on a computer while card in camera: not possible; only at boot or picker open.

## 15. Accessibility and readability (3" screen, outdoors)

- A1 (MH) Contrast: any text vs. its background at least 4.5:1 (WCAG 2.2 AA) measured on the fixed palette; large text/icons 3:1. Over live view, text sits on an opaque or semi-transparent black plate; never on raw image.
- A2 (MH) Bright sun: the LCD is hard to read outdoors; design for maximum contrast over finesse; avoid mid-grey on grey; no information encoded in subtle greys of the 42-step ramp (use at least a 25% step in ramp for state differences) [ASSUME].
- A3 (MH) Color is never the only signal: every state color (warning, error, ok) has a shape, glyph or word as well.
- A4 (MH) Min text size: smallest of the 3 bitmap sizes must be legible at arm's length in sun (target: cap height at least 9 px on the 720x480 canvas [ASSUME]); the smallest size is used only for non-critical info.
- A5 (MH) Aliased 1-bit text over live view: glyphs designed to be clear without anti-aliasing; no thin 1 px hairlines for essential information.
- A6 (MH) The critical info (recipe applied, darkroom busy, card/battery problems) is readable in a glance of one second.
- A7 (MH) Selection state: highlight must not be color-only; must be visible in mono; at least two cues (inverse + marker).
- A8 (MH) Focus order: top-to-bottom, left-to-right; selection wraps never; the first press after opening goes to the logical start.
- A9 (MH) One-handed use: every action reachable with the camera held in right hand: OUR-KEY and the main dial/SET reachable with thumb; no two-button combos (we can claim only one button anyway).
- A10 (MH) Gloves/cold: no tiny repeated key-hold gestures; long-press only on arrows and DISP (reliable).
- A11 (MH) Reduced motion: the product has no animation; verify no blinking elements for warnings (flicker at 2-4 fps is not a safe blink rate for photosensitive viewers): no flashing faster than 1 Hz; prefer static state.
- A12 (MH) Eyesight: no information requiring viewing without glasses; hint text shorter than 1 line each where possible; minimum text count per screen.
- A13 (MH) Eyepiece shooting: the LCD isn't visible; sound/Canon beeps are Canon's; no additional audio from us [ASSUME].
- A14 (MH) Light/dark: product has one UI state over LV and the info screen; if two themes exist (day/night LT), both must meet A1.
- A15 (MH) Touch targets: not applicable (no touch); instead, every action reachable in at most 3 button presses from SF1 (OUR-KEY, Up/Down, SET).
- A16 (LT) Dim/readability mode for night shooting (avoids blinding while still readable).
- A17 (MH) Language: English only for v1; no truncated words in labels; abbreviations explained in Help.
- A18 (MH) Palette safety: no use of indices 20-37; every screen has a fallback if custom palette indices (80-255) prove unstable (arch 9); verify fallback renders correctly with only the fixed 14 hues + grey ramp.
- A19 (MH) Refresh safety: no more than 2-4 full redraws per second; no animation beyond 2-4 frame state change; no scrolling "smooth"; list scroll jumps row by row.

## 16. Breakpoints
Not applicable in the web sense: one canvas, 720 x 480 (LCD only). Rendering contexts to test instead:
- BP1 (MH) Normal LCD, viewfinder shooting surface.
- BP2 (MH) Normal LCD, live view.
- BP3 (MH) Screen flipped forward (mirrored).
- BP4 (MH) Screen closed.
- BP5 (LT) HDMI: hidden (960x540 buffer; offsets differ).
Light/dark: one theme (see A14).

## 17. Counts

Total numbered items: about 289 (of which about 222 are screen/seam/state IDs; the rest are edge cases E1-E20, accessibility A1-A19, info elements I1-I13, nod N1-N10, breakpoints BP1-BP5). Coarse split: seams 18, surfaces 5, boot 15, S1 29, S2 14, picker 22, hub 3, darkroom 22, orientation/video 14, recipe apply/drift 16, quality/card/battery/flash 26, settings 10, help 9, toasts/dialogs/errors 19.

## 18. Questions for mbito (max 5; my default in brackets)

1. Which button is OUR-KEY? [Default: DISP; on the T3i it only toggles Canon's screen info, which our SF1 supersedes. Avoid INFO/Q/AV+/- because they are used while shooting.]
2. If you change white balance or Picture Style in Canon's own menu after a recipe is applied, what should happen? [Default: leave your change alone, show "modified" on our screen, and re-apply only when you pick the recipe again.]
3. "Photo always shown after the shot" depends on Canon's Review time. If Canon's Review is set to Off, should we force it on (write a safe value) or only warn? [Default: write a 2 s minimum on first boot and on apply, and tell you once.]
4. Recipes need to overwrite Canon's User Def 1-3 picture-style slots (up to 3 at a time). Is overwriting your own User Def styles acceptable on the sacrificial body, with the first-boot snapshot restoring them? [Default: yes, snapshot to ORIG.CFG, restore via Settings.]
5. When no recipe is loaded or the file is bad, should the camera behave as plain Canon with our screen showing "no recipe", or should we fall back to the last good recipe? [Default: plain Canon with a clear "no recipe" state, no silent fallback.]
