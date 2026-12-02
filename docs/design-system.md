# t3i-film design system (v3, unified)

Author: Iris. Date: 2026-12-02. Status: for Forge, after Lady's review.
Source decision (README, mbito 06:26): MIX = Direction A "Datum" shooting overlay + Direction B "Field" viewfinder screen, merged into one system.
Mocks: `docs/design/v3/` (720x480, plus `@2x` nearest-neighbour copies). Renderer and single source of truth for every coordinate: `docs/design/tools/v3.py` (run with `/home/mbito/ryan-work/t3i-film/venv/bin/python docs/design/tools/v3.py OUTDIR`). Critic history: `docs/design/v3/cook/ROUNDS.md`.

## 1. The idea in one sentence

**The light plate with a red bar under it is where the dial is.** On the viewfinder screen it is huge, on the live-view bar it is one cell, and in our menus it is the selected row. Everything else is white or grey type on black, flush to the frame.

Three rules carry the whole system:
1. **One signal.** Light plate + red index bar = "the dial (or Up/Down) moves this now". It never means anything else, and nothing else is red.
2. **Units, not names.** A value is written the way photographers write it, with its unit in grey at the SAME size as the white value, on one line: `f5.6`, `ISO 400`, `-1/3 EV`, `1/125`, `Av`. No word labels ("Shutter", "Mode"), no caption rows under values, no small units beside big numbers. The one exception is the hero plate's quantity word ("Aperture", "Shutter"), because a 116 px number alone needs a name.
3. **Plates never float.** Every plate (black over live view, or the light live plate) touches at least one screen edge. Plates are part of the frame, never cards or chips.

What it deliberately is not: no film boxes, no camera nods, no per-recipe colours, no segmented meters or cell strips (they read as frame counters, R1), no animation.

## 2. Canvas and grid

- 720 x 480, square pixels. LCD only (hidden on HDMI).
- Grid unit 8 px. All plate edges and row pitches sit on multiples of 8.
- Outer margin 24 px (3 units) on every screen. Text never starts closer than 24 px to a screen edge; plates may run to the edge.
- Row pitch: list rows 48 px with 8 px gap (56 px pitch); value rows on the viewfinder 56 px; open (selected) picker row 112 px.
- Footer key line baseline y = 464 on every full screen. Title baseline y = 44.

## 3. Type

One family: **IBM Plex Sans Condensed Bold** (OFL, `ibmplexsanscondensed_IBMPlexSansCondensed-Bold.ttf` in `/home/mbito/ryan-work/t3i-film/fonts/`). Plain zero (Plex Sans's default), tabular figures. Bold only: SemiBold went grey at 1-bit.

| Size | px | Cap height | Used for |
|---|---|---|---|
| S | 19 | 13 | Sentences and descriptions, the footer key line, "In use", the hero plate's quantity word, scale numbers, shoot top plate |
| M | 28 | 20 | Every unit + value pair, titles, list rows |
| L | 116 | 81 | The hero value (and its unit) on the viewfinder plate only |

- 1-bit, no anti-aliasing (text sits over live view).
- **Atlas spacing:** each glyph advances by its own rounded advance plus the pair kerning, as the camera's bitmap blitter will place it. Tracking: S 0, M 0, L -2 px. Word space +1 px at S and M. (This is what fixed Ryan's "Con trast" gap and the round-1 "whe never" gap: whole-string hinting at render time does not exist on camera.)
- Glyph set for the atlas: printable ASCII 32-126 at S and M; at L only `0-9 . / " f` and space (the hero is always a number, f-prefixed for aperture). That keeps L small.
- Memory (estimate, Ada to confirm): 1-bit atlases, S ~95 glyphs x ~11x24 px ≈ 3.1 KB, M ~95 x ~16x34 ≈ 6.5 KB, L 15 x ~60x120 ≈ 13.5 KB. Total ≈ 23 KB plus metrics. No fourth size is needed.
- Case: sentence case everywhere. No uppercase labels except the real key names SET, INFO, MENU and the format word RAW+J.

## 4. Palette (fixed indices only; nothing in 20-37; works without the M2 custom palette)

| Role | Token | Index | RGB (ML LUT) | Contrast | Where |
|---|---|---|---|---|---|
| Ground | ground | 2 | #000000 | | All full screens; all plates over live view |
| Primary type | ink | 1 | #EBEBEB | 17.6:1 on black | Values, names, titles, status words |
| Label / secondary | ink2 | 66 | #AAAAAA | 9.0:1 on black | Labels before values, sentences, scale numbers |
| Disabled / minor | ink3 | 56 | #7C7C7C | 5.0:1 on black | Unloadable recipe name, third-stop ticks, scale baseline, progress track |
| Live plate | plate | 1 | #EBEBEB | | The live signal's plate |
| Type on plate | onplate | 2 | #000000 | 17.6:1 on plate | Values on the plate |
| Label on plate | onplate2 | 47 | #404040 | 8.7:1 on plate | Labels on the plate |
| Index bar | index | 8 | #EA0001 | 4.5:1 on black, 3.9:1 on plate (graphic, needs 3:1) | The 6 px bar under the live plate, nothing else |
| Transparent | clear | 0 | | | Live view shows through |

Not used: semi-transparent black (3). Measured on a bright sky, white on the veil is 3.3-3.8:1 and fails AA; every plate is opaque.

**Why red, not cyan, for the signal.** The signal has to sit on both grounds: on black (shoot bar edge, list rows) and under/along the light plate. Red holds 3:1 as a graphic on both (4.5 and 3.9). Cyan is 9.2:1 on black but only 1.9:1 against the plate, so it would vanish exactly where the signal lives. Red is also used as a bar, never as a dot or a word, so it does not echo Canon's red recording dot; during recording our overlay is reduced to the recipe name (V-10), so the two never meet.

**Red never means error.** Errors are a white square with a cut-out "!" (inverted to black on the plate), a white or grey sentence, and never colour alone (A3).

## 5. Components

### 5.1 Live plate (the signal)
- Solid `plate` (index 1) rectangle; a 6 px `index` (8) bar along its bottom edge, full plate width.
- Content inside uses `onplate` / `onplate2` only.
- Always touches a screen edge: the viewfinder hero runs from x = 0; list selections run 0-720; the shoot-bar cell fills the bar's full height so its red bar sits on the bottom frame edge.
- Over live view it only ever appears inside our black bar. If a light plate is ever placed directly over the image (not in v1), it gets a 2 px black keyline (index 2) on all free sides, because white plate on white sky is 1.0:1.
- Exactly one per screen.

### 5.2 Unit + value
- Unit in ink2, value in ink, same size, same baseline. Prefix units: `f` (gap 3 px; 2 px at L), `ISO` (gap 8 px). Suffix unit: `EV` (gap 6 px). On the plate: onplate2 + onplate.
- Shutter and mode carry no unit (`1/125`, `Av`); drive is a word ("Single shot").
- The hero uses the same rule at L: grey `f` + black `5.6`.

### 5.3 Exposure scale
- -3 to +3 EV in third stops: 19 ticks. A 2 px ink3 baseline; ticks hang below it. Third ticks 3 px wide, 5 px tall (ink3); whole stops 3 x 10 (ink2); zero 3 x 14 (ink). Viewfinder doubles tick heights and labels the stops -3 to +3 in S (zero in ink, the rest ink2).
- Needle: a solid ink wedge pointing down at the baseline, 23 px wide on the viewfinder, 17 px in the shoot bar, centred on the reading's tick. It must land on a third-stop tick that matches the printed value exactly (Ryan's fix: the meter agrees with the readout).
- The value is printed once: after the scale on the shoot bar, after the word "Exposure" on the viewfinder. Never twice.
- Beyond ±3: needle sits on the end tick and the value shows the real number (S1-23).
- No cells, blocks or segments anywhere (R1).

### 5.4 Error sign
- 24 x 24 square, `ink`, with a 4 px wide "!" cut out (stem 11 px, dot 4 px). On the plate: `onplate` square with the "!" in `plate`.
- Followed by a sentence: what happened, in plain words. On the picker the reason is ink2 (grey) under a grey name, so only the "!" is bright; on the darkroom the failed row is S ink.

### 5.5 Footer key line
- Baseline 464, S. Key name in ink, action in ink2, 8 px between, 32 px between pairs. Always in the order SET, INFO, MENU. Only keys that do something on that screen.

### 5.6 Black plates over live view
- Opaque `ground`, flush to the frame edges. Top-left plate 40 px tall; bottom bar 72 px tall, full width. Nothing else draws over the image (the centre stays clear for Canon's AF box, magnify frame, self-timer and face boxes).

### 5.7 Progress track (darkroom only)
- 8 px tall, full content width. Remaining = ink3, done = ink. One continuous track for the whole queue, labelled in words ("6 done"). Never cells, never a percentage on its own (a lone "62%" was read as battery).

## 6. Signal rules (the whole list)
| What | Signal |
|---|---|
| The value the main dial moves (Av: aperture; Tv and M: shutter; P: shown as program shift is not ours, so no plate in P) | Live plate |
| The selected row in any of our lists | Live plate, full-bleed |
| The recipe in use | The word "In use" in S at the row's right end (ink, or onplate when selected) |
| Unloadable recipe / failed photo | Error sign + sentence |
| Disabled | ink3 |
| Anything else | No colour, no plate |

## 7. Screens

### 7.1 Shoot: live view overlay (S2-01, S2-05). `v3/shoot.png`
- Top-left plate, 40 px, flush: recipe name (S ink), 32 px, "3 photos developing" (S ink). The count is always inside the words "photos developing", and lives with the recipe, away from Canon's shots-left corner. Hidden when nothing is waiting (I7).
- Top plate type: recipe name S ink, developing count S ink2 (the recipe leads).
- Bottom bar, 72 px, full width. Baseline y = 454. Left to right: mode (M), shutter (M), live plate (aperture in Av; fills the bar height, x padding 20), exposure scale (flexes to fill), `-1/3 EV`, `ISO 400`, battery (28 x 14). 24 px between groups.
- The format word appears only when the camera is NOT on RAW+JPEG, as "JPEG only" or "RAW only" (S ink) in the top plate after the developing count (I10 / Q-states). Default decision; see open questions.
- Top-right stays free for Canon's busy / card indicator (SM5).
- Magnify (S2-06): draw nothing. Recording (S2-08, V-10): top-left plate only, recipe name only.

### 7.2 Viewfinder info screen (SF1, S1-01). `v3/viewfinder.png`, `v3/viewfinder-tv.png`
- Title line, baseline 44: recipe name (M), 24 px, "3 photos developing" (S ink). Battery right.
- Hero live plate: x 0-456, y 64-296. Quantity word (S onplate2) at (24, 104); value baseline y = 244: aperture as `f5.6` at L (f in onplate2); shutter as the number alone (L).
- Right column, x = 488, baselines 112 / 168 / 224 / 280: `Av`, `1/125` (or `f5.6` in Tv/M), `ISO 400`, `Single shot`.
- Exposure: `-1/3 EV` at baseline 344; scale x 32-688 at y = 384, labelled stops.
- Footer: `Down Recipes` in the footer key grammar (OUR-KEY = down arrow, D5), right-aligned at 464. No arrow glyph: it would echo the meter needle.
- M mode: shutter is the hero (main dial); aperture moves to the right column. P mode: no hero plate; the shutter/aperture pair goes into the plate's place at M size, unhighlighted.

### 7.3 Recipe picker (S3-01, S3-04, S3-07). `v3/picker.png`, `v3/picker-invalid.png`
- Title "Recipes" (M) at baseline 44. "Stock Canon" is always the first row (S3-07).
- Rows from y = 72, 48 px tall, 8 px gap. Name in M at x = 24.
- The selected row opens in place to 112 px, full-bleed live plate: name (M onplate), the look in one sentence (S onplate), then three plain settings `Contrast soft   Grain fine   Glow light` (labels onplate2, values onplate). This replaces both A's and B's side panels, so the detail is literally the selected row (Ryan's fix).
- In use: the word "In use", S ink (white), right-aligned at x = 696 on the name's baseline. Stronger than the grey error line (Ryan's fix) without competing with the names.
- Unloadable: error sign, name in ink3, reason under it in S ink2 (only the "!" is bright). When selected, the plate opens with the reason and SET reads "Why".
- Footer: `SET Load` (or `Why`), `INFO All settings`, `MENU Back`.
- Long names (E1): truncate at the row's right limit with "..." (three periods, atlas has no ellipsis); the open row shows the full name on two lines if needed.
- More rows than fit (S3-05): the list scrolls a row at a time; the open row stays fully on screen.

### 7.4 Darkroom (S4 D-02, D-12). `v3/darkroom.png`
- Title "Darkroom" (M), baseline 44.
- Status sentence (M ink): "16 photos waiting to develop". The number is always inside a sentence with "photos", never alone or large (R1).
- One-line explainer (S ink2): "Developing goes on between shots and stops when you half-press."
- Queue track (5.7) at y 160, "6 done" (S ink) + "Now IMG_4821, Leica M6 + Tri-X 400" (S ink2) under it.
- Rows: "Develop all now" (live plate when selected; right note "Camera is busy until done" in S onplate), "Develop between shots" with `On` / `Off` at the right (Left/Right toggles; Off = manual, T2), failed row (error sign + S ink sentence).
- Footer: `SET Develop`, `INFO Why it failed`, `MENU Back`.
- D-01 (nothing waiting): status sentence "Nothing waiting to develop", no track, "Develop all now" row in ink3 and not selectable; selection starts on "When".
- D-07 (done): status "All photos developed" for 2-4 s, then D-01. No animation.

## 8. Seams with Canon
- Our full screens are black like Canon's, so the repaint flash (SM12) is dark to dark. The only light area is the hero plate, which Canon never paints over in a way that flashes a different colour behind it.
- Canon's own LV bar, when we cannot hide it (S2-04), wins: we draw only the top-left plate, never a second set of values (SM10).

## 9. Coverage of Otis's inventory in this round
Drawn: S2-01, S2-05 (shoot); SF1 / S1-01, S1-22 in Av and Tv (viewfinder); S3-01, S3-04, S3-07 (picker, two selections); S4 D-02 with D-12 (darkroom).
Specified in words above, not drawn: S2-06, S2-08, V-10, S1-23, P and M modes, E1, S3-05, D-01, D-07.
Not designed yet (same rules apply; next pass): toasts T-01..T-11, dialogs DLG-01..04, hub S5, settings S6, help S8, no-recipe and drift states (S1-02..04, S2-02/03), card and battery states, flipped screen (V-03/V-04), first-run B2.
