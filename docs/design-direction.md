# t3i-film: on-camera UI design direction

Author: Ryan (design lead). Date: 2026-12-02. Status: direction v1 for Lady and mbito. Next: Iris polishes by the cook loop, Forge builds, Otis QAs against `docs/ui-inventory.md`.
Mocks: `docs/design/` (each PNG is exactly 720x480; the `@2x` copies are nearest-neighbour enlargements for phone review, same pixels).

## 1. Concept: "Loaded"

The screen tells you two things a film photographer always knew without looking: **what film is loaded** and **what camera you are holding**. The film appears the way the torn end of its box sat in the camera's memo holder: a flat block of the box colour with the box speed set big ("400 Tri-X") over a dark band, as on the Tri-X box. The camera appears the way it speaks: its name in spaced top-plate lettering on that band, and its own exposure meter (the M6's two red triangles and dot, the AE-1's needle on a vertical aperture scale, the ST801's row of seven red LEDs). Everything else is plain exposure information, near-white on black, so our screens sit next to Canon's without a costume change.

## 2. Principles

1. **One coloured object per screen.** The film's box end is the only large block of colour. Everything else is white, grey or black. Colour is never decoration: it means film identity, the meter LEDs, the darkroom safelight or an error, and nothing else.
2. **Film speaks in box typography, camera speaks in its meter.** The nod changes how information is presented, never what it means (inventory N2, N10). Units, positions of battery, mode, flash and card states stay the same for every recipe.
3. **Opaque plates, never text on the image.** Measured: near-white text on the semi-transparent black over a bright sky is 3.3:1 to 3.8:1, which fails AA. So every text sits on opaque black (index 2) or on the film colour. Semi-transparent black is kept for large non-text areas only, if at all.
4. **Big numerals, few words.** Exposure values are the largest type on the viewfinder screen. Help and explanation live in INFO pages and one-time toasts, not on the shooting screen.
5. **Plain words in our own voice.** "3 developing", "Loaded", "Can't load: contrast 9, allowed -4 to 4". No icons where a word is clearer. No exclamation copy.
6. **No roll language that implies limits.** No frame counter, no frames left (R1). The darkroom's frame strip is the queue of photos waiting, labelled with Canon file numbers, and it falls back to a plain count over 40.
7. **The seam is a type change, not a scheme change.** Canon's menus, Q screen and playback are white-on-dark too. Ours keep the same polarity, so pressing MENU or PLAY swaps the typeface and the layout, not the lighting.

## 3. Type

**Family: IBM Plex Sans Condensed (SIL OFL 1.1), rasterised to 1-bit at build time.** Chosen by test, not taste: I rendered seven OFL candidates through FreeType's mono (no anti-aliasing) path at the real sizes. Plex Condensed kept the cleanest stems at 17 px because it ships full TrueType hinting, and its condensed width fits "Fujicolor Pro 400H, color" in a 330 px column. Its squared numerals sit close to the engraved numerals on lens barrels and shutter dials. Rejected: Barlow Semi Condensed (close second, softer at 17 px), Atkinson Hyperlegible (very legible but too wide for the strip), Archivo Narrow and Sofia Sans Condensed (unhinted variable fonts, broken stems at 1-bit), Saira (too thin).

| Set | Source | Pixel size | Cap height | Used for |
|---|---|---|---|---|
| S | Plex Sans Condensed SemiBold | 17 px | 12 px | secondary text, labels, key line, camera engraving (tracked +3 to +5 px) |
| M | Plex Sans Condensed SemiBold | 25 px | 18 px | names, exposure values over live view, list rows, actions |
| L | Plex Sans Condensed Bold | 54 px | 38 px | the box speed in the film block, shutter/aperture/ISO on the viewfinder screen, the darkroom count |

Pixel-font plan for Forge and Iris:
- Rasterise each set once with FreeType mono hinting (`FT_LOAD_TARGET_MONO`) to a 1-bit atlas, ASCII 0x20 to 0x7E plus four extras: true minus, plus-minus, the "1/" fraction pair kerned tight, and a narrow space.
- Hand-clean the atlas in the bitmap (Iris): equalise stems (S: 2 px, M: 3 px, L: 6 px), square the dots on i/j/period to 2x2, 3x3 and 6x6, and remove single-pixel spurs.
- Tracking is a draw-time parameter, so the engraved camera name costs no extra font.
- Weight changes are not available inside a set. Emphasis is by size, by colour (white vs grey) or by inverse, never by bold.
- Over live view all text is 1-bit. On our opaque pages it is 1-bit too: we never bake grey anti-alias pixels, so one atlas serves every surface.
- Mixed case everywhere except camera names, which are set as engraved on the body (LEICA M6, CANON AE-1, FUJICA ST801; one rule for all three, which a critic asked for after round 2). No uppercase labels, no monospace.

## 4. Palette, mapped to real indices

Fixed palette (guaranteed today). RGB is Magic Lantern's `indexed2rgbLUT` (src/bmp.c), ML's approximation of the DIGIC 4 palette. Contrast is measured against black (index 2) with the WCAG formula.

| Token | Index | RGB | Contrast vs black | Use |
|---|---|---|---|---|
| clear | 0 | transparent | | everything over live view that is not a plate |
| black | 2 | #000000 | | all plates and page grounds |
| veil | 3 | semi-transparent black | | reserved; never behind text (fails AA on bright scenes) |
| ink | 1 | #EBEBEB | 17.6 | primary text, selection bar, developed frames |
| ink2 | 66 | #AAAAAA | 9.0 | secondary text, values' labels |
| ink3 | 56 | #7C7C7C | 5.0 | tertiary text, waiting-frame outlines |
| unlit | 47 | #404040 | 2.0 | unlit meter LEDs, dark like an LED that is off (outlines were tried in round 3; critics read them as play/back buttons). The value is always printed beside the meter |
| trix | 15 | #D1C000 | 11.3 (black text on it) | Tri-X box end |
| portra | 19 | #E76D00 | 6.6 | Portra box end (Kodak warm family) |
| fuji | 6 | #009900 | 5.4 (black text on it) | Fujicolor box end (the darker of the two fixed greens; 7 read as a "success" green) |
| led | 8 | #EA0001 | 4.5 | meter LEDs (M6, ST801), the Leica red dot on the band |
| safe | 12 | #C80000 | 3.5 (graphics only) | darkroom safelight: the frame being developed |
| warn | 8 | #EA0001 | 4.5 | errors, always with a "!" glyph and words |

Rules:
- Indices 20 to 37 are never used. Indices 4, 10, 13, 16, 17, 18 appear in ML's table but are unnamed, so we treat them as unproven and do not use them.
- Grey steps that carry meaning are at least 10 ramp steps apart (47, 56, 66, 1), which meets inventory A2.
- Colour is never the only signal (A3): the loaded recipe has a "Loaded" tag, the selection has a triangle marker as well as the fill, and errors have the glyph plus words.
- Recipe files carry a `flag` colour token chosen from trix/portra/fuji plus cyan 5, blue 11, magenta 14, so mbito's own recipes can pick a box colour. Recipes without one get a white box end with black type (inventory N9).

Custom palette (only if Ada's M2 test proves indices 80+ stable; 8 of the 16 allowed are proposed):

| Token | Custom RGB | Falls back to |
|---|---|---|
| ink | #F2F0EA | 1 |
| trix | #F6C300 (Kodak yellow) | 15 |
| trixgreen | #0B5D3B (box type green, for "400 Tri-X" if we want the box's green type) | 2 |
| portra | #E08A1E | 19 |
| fuji | #2E9E5B | 7 |
| led | #FF301E (LED red) | 8 |
| safe | #D01A10 | 12 |
| asa | #3DB84A | 7 |

Every mock in this folder is rendered in the fixed palette. `tools/mocks.py OUTDIR --custom` renders the custom variants; they are in `docs/design/custom/`.

## 5. Iconography

- Words before icons. The only pictograms are the ones Canon users already read: battery, flash bolt, down-arrow key, drive glyphs (single, continuous, 10 s, 2 s) and the "!" error mark.
- Drawn on the pixel grid: 2 px strokes, solid fills, horizontal and vertical edges, 45-degree steps only. No 1 px hairlines for anything essential (A5). No rounded corners (they alias badly at 1-bit and read as app chrome).
- Glyph sizes match the type: 14 px tall next to S, 20 px next to M.
- Drive mode and flash are drawn only when not default (continuous, self-timer, flash up). Single-shot and flash-down show nothing. Otis: this is my call for I8/I9; please confirm it passes your inventory.
- Meters are the one place a camera gets its own glyphs (section 6).

## 6. The camera nod, per starter recipe

The nod has exactly three touchpoints: the engraved camera name (in the box end), the meter's form, and on the AE-1 the meter's position. Positions of every other element are identical across recipes. Values are always printed as a number next to the meter, so the nod never hides precision.

| Recipe | Box end (film) | Engraving | Meter in live view | Meter on viewfinder screen |
|---|---|---|---|---|
| Leica M6 + Kodak Tri-X 400 | trix yellow, "400 Tri-X", black type | LEICA M6, tracked +5 | Two red triangles and a red dot in the strip's centre, as in the M6 finder: left triangle under, dot within 1/3 stop, right triangle over | Same, 27 px tall |
| Canon AE-1 + Kodak Portra 400 | portra orange, "400 Portra" | CANON AE-1, tracked +3 | A short vertical aperture scale on the right edge of the frame (16 at top to 2.8 at bottom), as in the AE-1 finder, with a solid white needle bar across the aperture in use and the value inverted on it. The AE-1's red over-exposure zone was tried and dropped: next to the orange box end it read as an error. The strip shows exposure compensation as a number | The scale, larger |
| Fujica ST801 + Fujicolor Pro 400H | fuji green, "Pro 400H" (word first, as printed on its box) | FUJICA ST801, tracked +3 | Seven red LED squares, -3 to +3 stops, with a centre mark; a third of a stop lights two neighbours, as the ST801 does | Same, 16 px cells |
| No recipe / no nod data (N9) | none, identity reads "Stock Canon" | none | Canon-style tick scale | Canon-style tick scale |

The camera named for the Fuji recipe is my pick, not mbito's: the Fujica ST801 (1972), the first 35 mm SLR with LED exposure readout in the finder, which gives the most distinctive meter. If mbito wants a different Fuji body, the nod changes with it. Pro 400H was discontinued in 2021; Superia 400 is the other choice he named. Both would use the fuji green.

LV with Canon's bottom bar still visible (S2-04): our strip is not drawn. The box end and the darkroom count stay top-left and top-right, and the meter nod moves into the box end's lower line in S size. No value is shown twice.

## 7. Screens

### Shooting over live view (SF2): `docs/design/shoot-leica.png`, plus `shoot-ae1.png` and `shoot-fuji.png` for the nod
- Top left: the box end (colour field with speed and film name, dark band with the engraved camera name). Top right: darkroom count ("3 developing", M size), hidden at 0.
- Bottom: our exposure strip on opaque black, fixed columns: mode, shutter, aperture, meter, compensation, ISO, then format and battery at the right. It replaces Canon's bar only if the `LV_BOTTOM_BAR_STATE` spike works (S2-05).
- The centre of the frame is left clear for Canon's AF box, face boxes, magnify frame and self-timer countdown (SM7, SM9).
- "Grain is added after the shot" (E2, S2-10) is a one-time toast on the first three LV sessions after a recipe is loaded, and lives permanently in Help. It is not on the overlay.
- Flipped screen (V-04): only the box end, enlarged, top centre.
- Recording (V-10): only the box end, film name only, no grain claims.

### Viewfinder info screen (SF1): `docs/design/viewfinder-leica.png` (plus ae1, fuji)
The real "film camera" screen. Shutter, aperture and ISO in L numerals, set like dial numerals with a small "1/" and "f". The meter below in the camera's language. The box end bottom left with maker and type. Darkroom count ("3 developing") and the down-arrow "Recipes" hint along the bottom (I13).

### Recipe picker (S3): `docs/design/picker.png`
- One row per recipe: a small box-end chip (speed on the box colour over a dark band), the camera name in M, the film in S. Stock Canon gets an outlined chip with "C".
- Selection is the inverse white bar plus a black triangle marker (two cues, A7). It stays neutral so the box end in the right column is the only large colour, per principle 1.
- The loaded recipe carries an inverse "Loaded" tag.
- Stock Canon is always first (S3-07). An invalid file shows a red "!" chip and the first bad key in plain words (S3-04, B5).
- Right column: the highlighted recipe's box end at full size, then four settings lines in plain words. INFO opens all settings with exact values (S3-14).
- Key legend at the bottom: each key name set inverse, like the printed legend on the body, then its action.

### Darkroom (S4): `docs/design/darkroom.png`
- "16 waiting to develop" as one L lockup, with the photo and recipe in the developer beneath (N5). The count leads with what is waiting, never with a fraction, because critics read "7/23" as a frame counter (R1).
- The queue as a row of squares under the safelight: developed photos filled white, the one in the developer in safelight red, waiting ones as 3 px outlines in their film's box colour. No numbering of any kind: a round-2 critic read file numbers under the squares as a frame counter, which R1 bans. Over 40 waiting, the row becomes a single track with the count (D-14).
- One line for what is waiting, by film, with box-colour marks, and how many are done.
- "Pauses when you shoot." as the one reassurance line.
- A failure line only when there is one (D-12), white with its own "!" glyph, list behind INFO (D-13). Red on this screen means only the safelight.
- Stop is on SET in the key legend, not a big button, so the status stays the loudest thing on the screen. The playback caveat (D-21) moves to the INFO page and Help.

## 8. Seams with Canon

- Same polarity as Canon's screens (light type on black), so MENU, Q and PLAY do not flash the screen from light to dark.
- We never use Canon's own selection treatment or tab colours, so a user always knows whose screen they are on: ours is the inverse bar with a triangle; Canon's is its own frame.
- When Canon repaints the info screen for 100 to 200 ms before we redraw (SM12), the swap is between two dark screens with values in the same rough places (mode top left, exposure across the middle), so the flash reads as a flicker, not a jump.
- Toasts appear only on our surfaces and never during the self-timer countdown or recording (SM7, SM8).

## 9. What fought the hardware

1. **Semi-transparent black is not enough for text.** Measured 3.3:1 to 3.8:1 for near-white text over a bright sky. Every text plate is opaque, which takes more of the live view than a translucent design would.
2. **The fixed yellow (#D1C000) is olive, not Kodak yellow,** and the fixed orange is the only warm option. Tri-X reads fine; it reads like Kodak only with the custom palette (#F6C300).
3. **The darkroom red is 3.5:1** (#C80000), fine for a block but not for text, so the safelight colour is never used for words.
4. **No weight changes inside a font set** (three sets total). Hierarchy has to come from size, grey level and inverse. Bold L is spent on numerals.
5. **No unnamed indices.** Index 10 (khaki) and 17 (salmon) would have given a softer Portra colour, but they are not proven on this body.
6. **Portra and the old darkroom accent were both orange** in round 1, so orange meant two things. The darkroom moved to red for that reason.
7. **Three type sizes leave no "lead" size for the live-view strip.** Critics kept asking for shutter and aperture to be bigger than the rest of the strip, but the next size up (L, 54 px) is too tall for a strip over live view. Options for Iris: a fourth set just for strip numerals (about 32 px) if memory allows, or emphasis by grouping and grey levels only.
8. **Unlit LEDs.** Off LEDs drawn dark (#404040) are nearly invisible in sun, which is true to the real cameras but means lit-versus-unlit relies on the printed value next to the meter for A3.

## Status against the bar

Four cook rounds, eight fresh critics (two per round, two models). Round 4 medians: shooting overlays about 7 (the AE-1 and Fuji nods scored 8 on distinctiveness from one critic, who also judged them "not AI-made"), viewfinder screen about 7, picker about 6, darkroom about 5.5. The bar of 8 is not met yet. The weakest screens are the darkroom (hierarchy, empty band, thin waiting outlines) and the picker (rows still read as a settings list). These are the first targets for Iris. Ledger: `docs/design/cook/ROUNDS.md`.

## 10. References and what each gave

| Reference | Lesson taken |
|---|---|
| Fujifilm, "X-Pro3 Stories #1: Sub LCD" (fujifilm-x.com/en-us/stories/x-pro3-stories-1-sub-lcd/) | Fuji's own designers found "a film counter was not enough"; showing the loaded film is what gives the photographer readiness. We take the principle (film identity as one small object) and render it as flat box typography rather than a drawn box. |
| Leica M6 technical data and manual (leica-camera.com M6 technical specification; manualslib Leica M6 TTL p.29) | The meter is two triangles and a circle in the finder: three states, no scale. The M6 nod uses exactly that. |
| Leica M6 TTL top plate, Wikimedia Commons (File:Leica_M6_TTL_top.jpg, CC BY-SA 4.0) | Engraved numerals in white fill on black, wide spacing, no ornament. Source of the engraved camera name. |
| Canon AE-1 manual (manualslib id 1406963, pp. 17, 21) | Match needle on a vertical aperture scale, red over-exposure zones at the top. Source of the AE-1 nod and its position at the frame's right edge. |
| Canon AE-1 top plate, Wikimedia Commons (File:Canon_AE-1_top.jpg, CC BY-SA 3.0) | Shutter dial numerals in white condensed sans; ASA window in green. Confirms condensed numerals as the period voice. |
| Fujica ST801 owner's manual (butkus.org) and Fujifilm "History of Fujinon ep. 5" | Seven LEDs replace the needle, with fractional stops shown by adjacent pairs. Source of the Fuji nod. |
| Kodak Tri-X 400 box, Wikimedia Commons (File:Kodak_Tri-X_400_Film_(6639715393).jpg, CC BY 2.0) and the 1959 box (File:Kodak_Tri_X_Film_1959.jpg) | Speed first, set huge ("400TX"), flat yellow, small descriptive line below. Source of the box-end lockup. |
| Ricoh "PENTAX K-3 Mark III GUI" interview (ricoh-imaging.co.jp) | Keep the symbols and colours users already know; redesign for readability. Why we keep Canon's polarity and Canon's abbreviations (Av, Tv, RAW+J). |
| Canon EOS 600D manual, shooting settings display (cam.start.canon; manualsdir 600D p.20) | What Canon shows on SF1 and where, so our values land in the same rough places for the repaint seam. |
| Magic Lantern `src/bmp.h` and `src/bmp.c` (github.com/reticulatedpines/magiclantern_simplified) | The real palette indices and ML's RGB approximation used for every mock. |

The direction covers Leica and Hasselblad digital UIs only by principle (restraint, white on black, one accent). Their screenshots were not studied in this pass.

## 11. Open questions (each with my default)

1. **Fuji body for the third recipe.** Default: Fujica ST801 for its LED meter. Alternatives: a Fuji with no meter (GW690), which would make the nod a plain scale.
2. **Pro 400H or Superia 400.** Default: Pro 400H. Superia ships as a fourth recipe with the same green.
3. **Darkroom count copy.** Default: "3 developing" (critics found "3 in the darkroom" too long to read at arm's length). The screen itself is still called Darkroom.
4. **Drive and flash shown only when not default** (section 5). Default: yes. Otis to confirm against I8 and I9.
5. **Box colours for Portra and Pro 400H** are family colours from the fixed palette, not exact box colours. Default: accept until M2 decides the custom palette; mbito to check against a real box if he has one.
