# t3i-film design system (v3, unified)

Author: Iris. Updated: 2026-12-02 (after mbito approved v3, "feels right", and asked for clean lines over a signature mark).
Source decisions (README): MIX = Direction A "Datum" shooting overlay + Direction B "Field" viewfinder screen, one system. mbito picks: square plates (no slanted mark), format shown only when NOT RAW+JPEG, the shoot top plate stays a tab, P mode has no hero plate.
Mocks: `docs/design/v3/` (720x480 plus nearest-neighbour `@2x`); the previous approved state is in `docs/design/v3/prev/`. Renderer, and the single source of truth for every coordinate: `docs/design/tools/v3.py` (run `/home/mbito/ryan-work/t3i-film/venv/bin/python docs/design/tools/v3.py OUTDIR`). Critic history: `docs/design/v3/cook/ROUNDS.md`.

## 1. The idea

**The light plate with a red bar under it is the cursor: what the dial, or Up/Down and SET, acts on now.** On the viewfinder it is the huge value, on the live-view bar it is one cell, and in our menus it is the selected row. Everything else is white or grey type on black.

Four rules carry the system:
1. **One signal.** Light plate + 6 px red bar = the cursor. Exactly one per screen. Red never means anything else (never error, never recording).
2. **White is a value or a name; grey describes it.** White: values with their units, recipe and screen names, actions. Grey: key names (SET, INFO, MENU), explanations, the mode in words, scale graphics, the "Drive" label. No third meaning, and grey never means "disabled".
3. **Units, not word labels.** Written as photographers write them, unit and value as ONE token in one tone, same size, one line: `f5.6`, `ISO 400`, `-1/3 EV`, `1/125`. A grey unit drops out in sun and leaves a bare "400" where Canon shows shots left (R1). No caption rows under values.
4. **Value plates sit inside the margin; bands and rows run to the edge.** The light plates that hold a value (the viewfinder hero, the shoot chip) stay inside the 24 px text margin and touch no screen edge (mbito: clean lines). Black bands over live view (the shoot tab and bar) and list selection rows (a row highlight) run to the screen edge.

Not in the system: decoration, signature marks, film boxes, camera nods, per-recipe colours, segmented meters or cell strips (they read as frame counters, R1), switches or other phone widgets, animation.

## 2. Canvas and grid
- 720 x 480, square pixels, LCD only (hidden on HDMI).
- Grid unit 8 px. Outer text margin 24 px on every screen.
- One vertical datum on the viewfinder: x = 456 (hero plate edge); right column text at x = 480.
- Full screens share two bands: **header** (S, baseline 40) and **footer** (S, baseline 464).
- Row pitch: list rows 48 px + 8 px gap; open (selected) recipe row 112 px; viewfinder right column 84 px (baselines 112, 196, 280: the hero's height).

## 3. Type
One family: **IBM Plex Sans Condensed** (OFL; in `/home/mbito/ryan-work/t3i-film/fonts/`). Plain zero, tabular figures. One weight per size, so still three atlases: S in SemiBold (at 20 px 1-bit the Bold counters clot in "half-press", "couldn't"), M and L in Bold.

| Size | px | Cap height | Used for |
|---|---|---|---|
| S | 20 | 14 | Header and footer bands, explanations, scale numbers, "In use", the mode line, the shoot tab |
| M | 28 | 20 | Every unit + value pair, list rows, status sentences |
| L | 116 | 81 | The hero value (viewfinder), and the P-mode pair |

- 1-bit, no anti-aliasing.
- **Atlas spacing:** each glyph advances by its own rounded advance plus pair kerning, as the camera's bitmap blitter will place it (this fixed Ryan's "Con trast" gap). Tracking S 0, M 0, L -2 px; word space +1 px at S and M.
- Glyph sets: printable ASCII 32-126 at S and M; at L only `0-9 . / " f` and space.
- Memory (estimate; Ada to confirm): S ≈ 3.4 KB, M ≈ 6.5 KB, L ≈ 13.5 KB as 1-bit atlases, ≈ 24 KB in total. No fourth size.
- Sentence case. Uppercase only for real key names (SET, INFO, MENU) and format words (RAW, JPEG).

## 4. Palette (fixed indices only; none in 20-37; no custom palette needed)

| Role | Token | Index | RGB (ML LUT) | Contrast | Use |
|---|---|---|---|---|---|
| Ground | ground | 2 | #000000 | | All full screens; all plates over live view |
| Value / name | ink | 1 | #EBEBEB | 17.6:1 on black | Values, names, mode, actions, needle, zero tick |
| Describes | ink2 | 66 | #AAAAAA | 9.0:1 on black | Key names, explanations, the mode in words, ticks, track outline |
| Cursor plate | plate | 1 | #EBEBEB | | The cursor |
| On plate | onplate | 2 | #000000 | 17.6:1 on plate | Everything on the plate except the mode line |
| Describes, on plate | onplate2 | 47 | #404040 | 8.7:1 on plate | The mode line on the plate ("Aperture priority"), recipe detail names |
| Index bar | index | 8 | #EA0001 | 4.5:1 on black, 3.9:1 on plate (graphic, needs 3:1) | The 6 px bar under the cursor plate. Nothing else. |
| Transparent | clear | 0 | | | Live view shows through |

Indices used in the mocks: 0, 1, 2, 8, 47, 66 (checked by the renderer on every render). Not used: 3 (semi-transparent black fails AA over a bright sky), 56 (retired: a second grey gave grey two meanings).

**Why red for the signal, not cyan:** it must hold on black and on the light plate. Red holds 3:1 as a graphic on both (4.5 and 3.9); cyan drops to 1.9:1 against the plate. Red is drawn only as a bar, never as a dot or a word, and our overlay shrinks to the recipe name while Canon records (V-10), so it never sits beside Canon's red recording dot.

## 5. Components

### 5.1 Cursor plate
- `plate` rectangle plus a 6 px `index` bar along its bottom edge, full plate width.
- Content in onplate / onplate2 only.
- Where it sits: the viewfinder hero runs from the text margin (x = 24) to the datum (456); list selections run 0 to 720; the shoot chip is 48 px tall (y 424-472) and ends 8 px above the screen's bottom edge.
- It stays on a selected row SET cannot act on (an unloadable recipe). The row says why itself (5.4), and the footer simply doesn't offer SET.
- Rule for any light plate placed directly over live view (none in v1): add a 2 px black keyline (index 2) on its free sides; a white plate on a white sky is 1.0:1.

### 5.2 Unit + value
- Unit and value in the value's tone (ink; onplate on the plate), same size, same baseline. Prefix units: `f` (3 px gap), `ISO` (8 px). Suffix: `EV` (6 px).
- Shutter carries no unit. The mode is said in words on the viewfinder ("Aperture priority", "Shutter priority", "Program"), S grey, never drawn as a value; the shoot bar keeps the short `Av` as its first item. Drive is written `Drive Single` (key-style label + value) so "Single" can't be read as a count.

### 5.3 Exposure scale (one component, two sizes)
- -3 to +3 EV in thirds: 19 ticks, 3 px wide, hanging from a 2 px ink2 baseline. Ticks are ink2; zero is ink.
- Viewfinder: thirds 10, stops 20, zero 28 px tall; stops labelled -3 to +3 in S (zero white); x 40 to 680.
- Shoot bar: the same full width (x 40 to 680), unlabelled; thirds 10, stops 16, zero 24 px. Thirds are about 37 px apart, so the needle reads to the third at arm's length.
- Needle: a solid ink wedge pointing down onto the baseline at the reading, 23 px wide (viewfinder) or 21 px (bar). It always sits on the third that matches the printed value.
- The value is printed once per screen, as `-1/3 EV`. "Exposure" is never written.
- Beyond ±3, the needle rests on the end tick and the value shows the real number (S1-23).

### 5.4 Error sign
- A 24 px square (20 px in the shoot tab) with a cut-out "!", placed 10-12 px **after** the words it belongs to, never before them, so the left text edge never moves. White with a black "!" on black; black with a light "!" on the plate.
- The words are white (on the plate, black). A reason line under them is grey on black and black on the plate.

### 5.5 Value stepper (Left/Right settings)
- The value (M, white) between two 17 px grey triangles, right-aligned at x = 696. It is the cue Canon's own menus use; no switch widget.

### 5.6 Header and footer bands
- Header, baseline 40, S. On menus it is the screen's name in white. On the viewfinder it is the recipe (white), 48 px, then **one** status: a warning (white words + sign) beats the developing note (grey).
- Footer, baseline 464, S. Key name grey, action white, 8 px between, 40 px between pairs, always in the order SET, INFO, MENU. A key that can't act is not shown (the screen says why in words); the others close up. SET's action uses the same words as the row it acts on. The Down key is drawn as a 13 px grey triangle followed by its action ("Recipes").
- The viewfinder's camera state sits at the footer's right end: `Drive Single`, then the battery (36 x 18, 2 px stroke, three segments). Battery is always bottom-right.

### 5.7 Over live view
- Top-left tab: opaque black, 40 px tall, flush to the corner, sized to its words with 24 px padding on both sides. Recipe (S white), 48 px, then one status (developing in grey, or a format warning in white + sign).
- Bottom bar: opaque black, 112 px, full width: the scale row (5.3, baseline 2 px at y 392) over the values row (baseline y = 455, centring the cap height in the chip). The zero tick ends 8 px above the chip.
- Nothing else is drawn over the image. The centre stays clear for Canon's AF box, magnify frame, self-timer and face boxes, and the top-right stays clear for Canon's busy and card indicators (SM5).

### 5.8 Progress track (darkroom only)
- A 12 px track across the content width: a 2 px ink2 outline, filled white for what is done (done / (done + waiting + failed)). Not a solid grey remainder: white on grey is only 1.4:1 and reads as one bar outdoors (r14). One continuous track, never cells, never a bare percentage. Labelled under it in words: "6 developed so far". Never "6 of 22": an "n of N" reads as a frame on a roll (R1).

## 6. Screens

### 6.1 Shoot: live view overlay (S2-01, S2-05). `v3/shoot.png`, `v3/shoot-jpeg.png`
- Tab: ends on the datum (x = 456) in every state, so its width never changes with the message (longer recipe names push it out in 8 px steps). `Leica M6 + Tri-X 400` + `Developing` (hidden when nothing is waiting, I7). No count up here: a number in the top bar reads as Canon's shots left (R1). The count lives in the darkroom.
- Format: shown only when NOT RAW+JPEG, as what the camera is doing, `Saving JPEG only` or `Saving RAW only`, + sign. It replaces the developing note while it applies (`shoot-jpeg.png`).
- Bar: the scale row; then `Av`, `1/125`, the cursor cell `f5.6` (the dial's value), `-1/3 EV`, then `ISO 400` and the battery at the right. The six groups are spread with equal gaps from margin to margin.
- In Tv and M the cursor cell holds the shutter; in P there is no cursor cell and both values are plain white.
- Magnify (S2-06): draw nothing. Recording (S2-08, V-10): tab with the recipe only.

### 6.2 Viewfinder info screen (SF1, S1-01). `v3/viewfinder.png`, `-tv.png`, `-p.png`
- Header: recipe + developing note.
- Hero cursor plate x 24-456, y 64-296 (centre x 240): the mode in words (S onplate2: "Aperture priority", "Shutter priority") centred at y 108; value at L, centred, baseline 236. Av: `f5.6`. Tv and M: `1/125`.
- Right column at x = 480, two rows across the hero's height: the other exposure value (144), `ISO 400` (256). All M, white. ISO never moves between modes.
- Exposure: `-1/3 EV` at baseline 344; scale at y = 376.
- Footer: Down triangle + `Recipes` on the left (OUR-KEY = Down, D5); `Drive Single` and the battery on the right.
- **P (mbito: no hero plate):** the main dial shifts the pair together, so neither is the cursor. Both are drawn at L in white on the text margin, shutter over aperture (baselines 168 and 288: 23 px between the pair, 47 px to the header), with no words: the `f` and the fraction name themselves. The column's first row says "Program" (S grey, y 108, the plate's mode-line baseline); ISO stays at 256.

### 6.3 Recipe picker (S3-01, S3-04, S3-07). `v3/picker.png`, `v3/picker-invalid.png`
- Header "Recipes". Rows from y = 64; "Stock Canon" is always first (S3-07).
- The selected row opens in place to 112 px as the cursor plate: name (M), the look in one sentence (S), then `Contrast soft  Grain fine  Glow light` (names onplate2, values onplate). The detail belongs to the row (Ryan's fix).
- In use: the word "In use", S white, right-aligned on the name's baseline (stronger than the grey error reason, Ryan's fix).
- Unloadable: name white, sign right after it, reason under it in S grey (only the "!" is bright, Ryan's fix). Selected: the plate opens to 88 px with the reason in black, and the footer drops SET (`INFO All settings`, `MENU Back`).
- Footer: `SET Load`, `INFO All settings`, `MENU Back`.
- Long names (E1): truncate at the row's right limit with "..."; the open row may wrap the name to two lines.
- Long lists (S3-05): scroll a row at a time; the open row is kept fully on screen.

### 6.4 Darkroom (S4 D-02 with D-12). `v3/darkroom.png`
- Header "Darkroom". Status sentence (M): "16 photos waiting to develop"; explanation (S grey): "Stops whenever you half-press."
- Track (5.8) at y 152; "6 developed so far" under it, then the failure line "1 photo couldn't be developed" + sign (status block). Actions start at y 264.
- Rows: "Develop all now" (cursor when selected; second line "The camera is busy until all 16 are done."), "Develop between shots" with a stepper value (On / Off; Off = manual, T2).
- Footer: `SET Develop all now`, `INFO Why it failed`, `MENU Back`.
- D-01 (nothing waiting): "Nothing waiting to develop", no track, the "Develop all now" row reads "Nothing to develop" and SET is not offered. D-07 (done): "All photos developed" for 2-4 s, then D-01. No animation.

## 7. Seams with Canon
- Our full screens are black like Canon's, so the repaint flash (SM12) is dark to dark.
- When Canon's own LV bar can't be hidden (S2-04), we draw only the tab, never a second set of values (SM10).

## 8. Coverage of Otis's inventory
Drawn: S2-01, S2-05, Q-state format warning (shoot); SF1/S1-01 in Av, Tv and P (viewfinder); S3-01, S3-04, S3-07 (picker, normal and unloadable selected); S4 D-02 with D-12 (darkroom).
Specified here, not drawn: S2-06, S2-08/V-10, S1-23, M mode, E1, S3-05, D-01, D-07.
Not designed yet (same rules apply): toasts T-01..T-11, dialogs DLG-01..04, hub S5, settings S6, help S8, no-recipe and drift states (S1-02..04, S2-02/03), card and battery states, flipped screen (V-03/V-04), first run B2.
