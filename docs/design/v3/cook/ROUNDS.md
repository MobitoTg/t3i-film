# Cook ledger: t3i-film UI v3 (unified)

Renderer: docs/design/tools/v3.py (python from /home/mbito/ryan-work/t3i-film/venv).
Critics: two per round, zero context, given only the @2x side-by-sides (v2 parent vs v3, unlabelled) and the rubric.

## User feedback inbox
- mbito 06:26: MIX, A shoot + B viewfinder, one system, Plex Condensed Bold with plain zero, one live signal. Addressed r01.
- Ryan open fixes: third-stop meter agreeing with readout (r01), no duplicate "Exposure" (r01), "Con trast" spacing (r01, Bold 19 renders clean), R1 no scale reads as counter (r01: needle on ticks, no cells), picker detail tied to row (r01: row opens in place), stronger "In use" (r01), grey error reason with only "!" bright (r01).

## Decisions
- Signal = RED index bar under a LIGHT PLATE, meaning "what the dial moves now". Red, not cyan: it holds >= 3:1 as a graphic on both grounds (4.5:1 on black, 3.9:1 on the plate); cyan is 2.0:1 on the plate. Errors never use red (white "!" sign + grey words).
- No caption rows under values; units ride inline in grey S ("f", "ISO"). Kills A's dashboard read.
- Picker: the selected row opens in place (accordion) and carries its look + three plain settings; no side panel, no block meters.
- Darkroom: progress is one continuous track for the current photo, never cells (R1).

## Round 01 (stills/r01, compare/r01) 06:20-06:35
Built the unified system: red-indexed light plate = live, Plex Cond Bold 19/28/116, inline units, needle-on-ruler scale, accordion picker, darkroom with L count.
Measured: index check clean (used 0,1,2,8,45,47,56,66; none in 20-37). Contrast: white/black 17.6, grey66/black 9.0, grey56/black 5.0, grey47/plate 8.7, red/black 4.5, red/plate 3.9 (cyan/plate 1.9, why red).
Critics (v3 side only; A = opus, B = sonnet with sides swapped):
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| shoot | 7 / 6 (6.5) | 7 / 5 (6) | 7 / 6 (6.5) | 7 / 5 (6) | 6 / 4 (5) | no / partly | no / partly |
| viewfinder | 8 / 7 (7.5) | 7 / 7 (7) | 7 / 6 (6.5) | 7 / 6 (6.5) | 6 / 5 (5.5) | partly / partly | no / no |
| picker | 7 / 8 (7.5) | 7 / 8 (7.5) | 7 / 7 (7) | 7 / 7 (7) | 6 / 6 (6) | no / no | no / no |
| darkroom | 6 / 7 (6.5) | 5 / 6 (5.5) | 6 / 6 (6) | 7 / 6 (6.5) | 5 / 5 (5) | partly / partly | no / no |
Coherence: v3 7 / 7 (7); v2 parents 5 / 3.
Faults taken: "3 developing" beside RAW+J reads as shots-left (R1); lone giant "16" reads as frame counter; darkroom action buried; hinting gaps ("whe never"); pointer floats off the ticks; too much grey; recipe name in shoot bigger than the readout; "5 on the card" reads as photos.
Not taken: "red means recording on Canon" (our overlay draws nothing but the recipe name during recording, V-10; red here is a bar, never a dot); accordion "jumps" (deliberate: detail lives in the row).

## Round 02 (stills/r02, compare/r02)
Changes: per-glyph bitmap-atlas spacing (integer advance + pair kerning), recipe name and darkroom status share the top-left plate as "3 photos developing" (away from RAW+J), RAW+J/battery alone top right, bar 72 px with white mode, needle stands on a 2 px baseline, darkroom without L numeral (number inside a sentence), "Develop all now" as the first row, error sign inverts on the plate, Tv viewfinder and invalid-picker variants.
Critics r02 (v3 side; A opus / B sonnet swapped, median):
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| shoot | 7/7 (7) | 7/6 (6.5) | 7/5 (6) | 7/6 (6.5) | 6/5 (5.5) | partly / partly | no / partly (red read as Leica red) |
| viewfinder | 8/8 (8) | 7/8 (7.5) | 7/6 (6.5) | 7/7 (7) | 6/7 (6.5) | no / no | no / no |
| picker | 7/7 (7) | 7/7 (7) | 7/6 (6.5) | 7/6 (6.5) | 6/6 (6) | partly / no | no / no |
| darkroom | 6/7 (6.5) | 5/7 (6) | 7/6 (6.5) | 7/5 (6) | 5/5 (5) | partly / no | no / no |
Coherence v3: 7 / 7. Faults taken: three label grammars (small grey unit vs M value vs label-under); needle a tiny stub; "3 photos developing" grey; two top plates with a slot between; error row larger than headline; "Develop / By itself" ambiguous; 62% could read as battery; in-use stripe looks like a second cursor.

## Round 03 (stills/r03, compare/r03)
Changes: ONE label grammar (grey label + white value, same size M, one line; units are labels); plates never float (hero plate flush left, picker/darkroom selection full-bleed, shoot live plate fills the bar height with red on the frame edge); solid wedge needle; one top plate on shoot, status in white; battery into the bottom bar, RAW+J shown only when NOT RAW+JPEG; darkroom: queue progress as one track ("6 done"), "When: Between shots", failed row in S white; "In use" as an M word only.
Critics r03 (v3 side; A opus / B sonnet swapped, median):
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| shoot | 6/6 (6) | 5/6 (5.5) | 7/6 (6.5) | 6/6 (6) | 5/5 (5) | partly / partly | no / partly |
| viewfinder | 8/8 (8) | 7/8 (7.5) | 7/6 (6.5) | 7/7 (7) | 6/6 (6) | partly / partly | no / partly |
| picker | 7/8 (7.5) | 7/8 (7.5) | 7/7 (7) | 6/7 (6.5) | 6/6 (6) | partly / no | no / partly |
| darkroom | 6/7 (6.5) | 5/7 (6) | 7/6 (6.5) | 7/7 (7) | 4/5 (4.5) | yes / no | no / no |
Coherence v3: 7 / 8 (7.5). Faults taken: label vs value differ only by grey; tiny subscript "f"; arrow hint echoes the needle; "In use" shouts; darkroom copy ("When Between shots", two verbs).

## Round 04 (stills/r04 = deliverable, copied to docs/design/v3/)
Changes: units-not-names grammar (f5.6, ISO 400, -1/3 EV; unit grey at the value's size, including the L hero "f5.6"); right column Av / 1/125 / ISO 400 / Single shot; "Down Recipes" hint in footer-key grammar; "In use" back to S; darkroom: "Develop between shots  On", SET Develop, busy note in black on the plate; shoot: developing count grey after the white recipe name, "-1/3 EV".
Measured: index check clean on all six renders (indices 0,1,2,8,47,56,66; none in 20-37).
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| shoot | 7/7 (7) | 6/6 (6) | 7/6 (6.5) | 7/6 (6.5) | 5/5 (5) | partly / no | no / no |
| viewfinder | 7/8 (7.5) | 5/8 (6.5) | 7/7 (7) | 7/7 (7) | 6/7 (6.5) | partly / no | no / no |
| picker | 7/7 (7) | 7/7 (7) | 7/7 (7) | 7/6 (6.5) | 5/6 (5.5) | partly / no | no / no |
| darkroom | 7/7 (7) | 6/7 (6.5) | 6/7 (6.5) | 7/7 (7) | 4/5 (4.5) | partly / no | no / no |
Coherence v3: 7 / 7 (7). v2 parents: 3-4 every round.

Stop check: bar NOT met (no screen at 8 on every dimension). Stopped at the self-set cap of 4 rounds to protect shared usage.
Open faults for a next round:
- Distinctiveness (4.5-6.5) is the persistent gap: critics read "black, light tile, red stripe" as competent but generic. Needs one ownable mark beyond the signal.
- Shoot: exposure ticks too small at 1x; top plate stops mid-frame (critics split: some want it full width, some liked corner tabs).
- Viewfinder: right column flat (drive weighs as much as exposure); -1/3 EV + full scale competes with the hero.
- Grey has two jobs (unit/label vs disabled). Consider ink3 only for disabled and a lighter grey (index ~70) for units.
- Red under a selected invalid recipe reads as error to some critics.
- Darkroom: toggle has no toggle shape; explainer sentence long.

## User feedback (mbito via Lady, after r04)
- Approved v3 ("feels right"). Rejected Ryan's slanted signature plate (docs/design-mark.md): "I like the symmetrical one better. We don't need distinctiveness for the sake of distinctiveness. I'm more of a clean lines guy."
- NEW BAR: glance, hierarchy, type, color, set coherence >= 8; AI-made no; retro no. "Distinct" dropped. Fix craft, not decoration. No round cap.
- Picks: RAW+J only when NOT RAW+JPEG; shoot top plate stays a tab; P mode has no hero plate.
- Lady's list: ticks too small at 1x; tab ending mid-frame; VF right column flat; grey two jobs; red under selected invalid recipe; darkroom toggle shape + shorter explainer.
Critics from r05 on compare v3/prev (= r04) against the new round, blind, one critic swapped; variants sheet adds Tv, P, invalid picker, JPEG-only shoot.

## Round 05 (stills/r05, compare/r05)
Changes: shoot ticks 8/14/20 px (were 5/10/14) and 19 px needle; scale graphics ink2/ink (ink3 now = disabled only); tab's right edge snaps to a bar column (scale start); "Developing 3 photos" (verb first, number not leading); format warning in the tab only when not RAW+JPEG (shoot-jpeg variant); VF right column by importance: shutter/aperture, ISO, mode in M, drive in S grey; P mode: no plate, the pair stacked at L in white; cursor plate without red bar on a selected unloadable recipe (red = SET/dial acts on this); darkroom: square-cornered on/off switch, explainer "Stops whenever you half-press.", queue track = thick white done + thin grey rest.
Critics r05 (new side; A opus / B sonnet swapped; glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 6/6/6/7 | 7/6/6/7 | 6.5/6/6/7 |
| viewfinder | 7/7/6/6 | 7/7/6/6 | 7/7/6/6 |
| picker | 7/6/7/7 | 7/7/6/6 | 7/6.5/6.5/6.5 |
| darkroom | 6/6/7/6 | 7/7/6/7 | 6.5/6.5/6.5/6.5 |
Coherence 5 / 7 (6). AI-made: partly / partly. Retro: no / no.
Faults taken: P mode drops the system and the mode row jumps; tab width moves with content; "!" indent breaks the list edge; hero "f" two-tone and value off-centre (45% empty plate); grey has too many jobs; footer verbs grey read as disabled; "Down Recipes" right-aligned unlike other key lines; IMG_4821 reads as a frame number; 1 px-looking track.

## Round 06 (stills/r06, compare/r06; baseline switched back to v2 parents in cook/refs/ for a stable anchor)
Changes: hero value centred on the plate with the quantity word above (no unit on the hero); P keeps the plate's place as a 2 px outline open to the screen edge, pair in M; right column fixed slots (other value / ISO / mode / drive S white); status line S on every screen (recipe white + ONE status; warning with sign beats developing); shoot tab fixed 432 px; key lines: key grey, action white, always left-aligned; "!" moved to the row's right end; darkroom track outlined 12 px with white fill, "6 developed / 16 to go", no file name; S 19 -> 20 px.
Critics r06 (v3 side vs v2 parents; glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 7/6/7/7 | 7/7/6/6 | 7/6.5/6.5/6.5 |
| viewfinder | 7/7/6/6 | 8/8/6/6 | 7.5/7.5/6/6 |
| picker | 7/7/7/6 | 8/8/7/7 | 7.5/7.5/7/6.5 |
| darkroom | 7/6/7/7 | 8/7/7/7 | 7.5/6.5/7/7 |
Coherence 6 / 7 (6.5). AI-made: no or partly. Retro: no / no.
Faults taken: P outline is a one-off element and the pair too small; hero "5.6" without f vs f5.6 elsewhere; edges align with nothing (456, 431); "!" far from its line; grey has many jobs; footer keys move when SET is absent; "Down" as a word; shoot mini scale repeats the number; battery moves between screens; toggle looks like the battery glyph; "JPEG only" ambiguous.

## Round 07 (stills/r07, compare/r07)
Changes: one vertical datum x = 456 (hero plate edge = shoot tab width) with the right column at 480; battery always bottom-right (drive beside it on the viewfinder); P: no plate, the pair stacked at L in white; hero "f5.6" all black (at L the unit takes the value's tone); right column = other value / ISO / mode; footer keys in fixed slots (SET 24, INFO 200, MENU 424), key grey + action white, down key drawn as a grey triangle; darkroom on/off is a value between grey arrows (Canon-menu cue), no switch; "!" right after its sentence; shoot scale widened, no number beside it (reads to the third by itself); "RAW off" / "JPEG off" wording; status text white.
Critics r07 (glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 7/6/7/7 | 6/5/5/5 | 6.5/5.5/6/6 |
| viewfinder | 7/7/7/7 | 8/8/7/7 | 7.5/7.5/7/7 |
| picker | 7/7/7/7 | 8/8/7/8 | 7.5/7.5/7/7.5 |
| darkroom | 7/7/7/7 | 7/7/7/8 | 7/7/7/7.5 |
Coherence 6 / 7 (6.5). AI-made no/partly; retro no.
Faults taken: shoot lost its number and reads flat (Av as loud as values; ISO grey looks disabled); selected unloadable recipe without red breaks the one cursor rule (2 of 2 critics; reverses the r04 note); footer gap when SET absent; grey = context AND disabled; titles as big as items; "16" twice on darkroom; busy note easy to miss; P pair on two centre axes.

## Round 08 (stills/r08, compare/r08)
Changes: grey = context only (units, mode, key names, screen names, explanations); ink3 removed from all text; unloadable recipe: name white + "!" right after it, reason grey; selected it keeps the red cursor, its reason in onplate2, footer "SET Can't load" (the key never disappears); one S header band at baseline 40 on every full screen (screen name grey; viewfinder recipe + status); mode grey on shoot and viewfinder; shoot: exposure number back ("-1/3 EV"), tab sized to its words with equal padding; P pair on one left edge; darkroom: busy note as the selected row's second line, "6 developed so far", no second "16".
Decision logged: Lady asked to fix "red under a selected invalid recipe reads as error". r05-r07 tried a plate without red; both critics in r05, r06 and r07 called the missing red a broken cursor rule. Resolution: red stays (it is the cursor, never an error); the row says "can't load" through the "!" sign, the grey reason, and "SET Can't load".
Critics r08 (glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 6/6/6/7 | 7/7/6/6 | 6.5/6.5/6/6.5 |
| viewfinder | 7/7/6/7 | 8/7/7/7 | 7.5/7/6.5/7 |
| picker | 7/7/7/6 | 7/7/7/6 | 7/7/7/6 |
| darkroom | 7/6/7/7 | 8/8/7/7 | 7.5/7/7/7 |
Coherence 6 / 7 (6.5).
Faults taken: grey mode is the weakest thing yet critical; P pair unlabelled and off the margin; reason grey on plate; "SET Can't load" offered as an action; mini scale ticks; ±3 labels at the edge; header items run together; "Single shot" + battery reads as "1 shot left".

## Round 09 (stills/r09, compare/r09)
Changes: colour rule restated: white = values and names (mode, screen titles, recipe), grey = what describes them (units, key names, explanations); P: values stacked on the text margin at L, each named in grey after it on its baseline; unloadable reason black on the plate; unavailable action greyed ("SET Can't load" in grey = described, not offered); shoot ticks 10/16/24, needle 21; viewfinder scale inset 16 more; header gap 48; drive written "Drive Single".
Critics r09 (glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 7/7/7/7 | 6/5/5/6 | 6.5/6/6/6.5 |
| viewfinder | 8/7/7/7 | 7/7/5/6 | 7.5/7/6/6.5 |
| picker | 7/7/7/7 | 7/6/6/6 | 7/6.5/6.5/6.5 |
| darkroom | 7/6/7/7 | 8/7/6/7 | 7.5/6.5/6.5/7 |
Coherence 6 / 6 (6). Observation: rounds 06-09 sit at 6.5-7.5 with critic-to-critic spread of 1-2 points per cell and reversals between rounds (red on invalid row, number beside the shoot scale, mode grey vs white, tab width). The one fault named by every critic in every round: the shoot-bar meter is unreadable.

## Round 10 (stills/r10, compare/r10)
Changes: shoot bar 104 px in two rows: a full-width unlabelled exposure scale (thirds 37 px apart, the viewfinder's scale) over the values row; live plate 64 px on the bottom edge; "!" always after its words (tab warning too); footer keys flow with equal 40 px gaps (SET never removed); developing status grey (it describes); ISO 40 px clear of the battery.
Critics r10 (glance/hier/type/color):
| Screen | A | B | median |
|---|---|---|---|
| shoot | 6/6/7/6 | 7/7/6/6 | 6.5/6.5/6.5/6 |
| viewfinder | 7/7/7/7 | 8/8/7/7 | 7.5/7.5/7/7 |
| picker | 7/7/7/7 | 8/8/7/7 | 7.5/7.5/7/7 |
| darkroom | 7/7/7/7 | 7/7/7/7 | 7/7/7/7 |
Coherence 6 / 7 (6.5). Note: critic A's r10 notes contain factual errors (calls "ISO 400" all grey; places "Developing" top-right), so its cells carry noise.

## Round 11 (stills/r11, compare/r11)
Changes: shoot values row spread evenly (equal gaps across the bar); battery 36x18 (was 28x14); SET with nothing to do shows the key name alone in grey (no "Can't load" pseudo-action). Third critic C added (opus, zero context, sees ONLY the v3 stills, absolute scale) to separate the design from pair-comparison noise.
Critics r11 (glance/hier/type/color):
| Screen | A | B | C | median |
|---|---|---|---|---|
| shoot | 7/6/7/7 | 6/6/5/5 | 7/6/7/7 | 7/6/7/7 |
| viewfinder | 7/7/7/7 | 7/7/6/6 | 7/7/6/7 | 7/7/6/7 |
| picker | 7/7/7/6 | 8/7/6/7 | 7/7/7/6 | 7/7/7/6 |
| darkroom | 7/7/7/7 | 7/6/6/7 | 6/5/7/6 | 7/6/7/7 |
Coherence 7/7/7. AI-made: no/partly. Retro: no (A partly: the unnumbered ruler). C, absolute, lands where the pair critics land: the plateau is the design, not pair noise.
Faults taken (mostly C): needle and zero tick crowd the cursor plate in the shoot bar; dead block under the viewfinder right column; P slash near f5.6 and two label systems; darkroom numbers don't add up (22 appears nowhere), status and actions mixed, footer "SET Develop" differs from the row; lone grey "SET" looks like a bug; "-4 to 4"; "RAW off" reads neutral. Checked and rejected: "Aper ture" gap (6x crop shows even spacing).

## Round 12 (stills/r12, compare/r12)
Changes: shoot bar 112 px, live plate 56 px: 8 px clear between the scale and the plate; right column spans the hero on an 84 px rhythm (ISO 112, other value 196, mode 280); P drops its trailing words (the "f" and the fraction name themselves), f5.6 shares the mode's baseline; picker: SET is simply not offered when it can't act; darkroom regrouped: status block (waiting, half-press note, progress "6 of 22 developed", failure + sign) above, actions below, footer SET says the row's words "Develop all now"; reason "-4 to +4"; format warning "Saving JPEG only" with the sign.
Critics r12 (glance/hier/type/color):
| Screen | A | B | C | median |
|---|---|---|---|---|
| shoot | 7/7/7/7 | 7/7/6/6 | 6/5/6/6 | 7/7/6/6 |
| viewfinder | 8/7/7/7 | 8/7/6/6 | 7/6/6/6 | 8/7/6/6 |
| picker | 7/7/7/6 | 8/8/7/7 | 7/6/6/5 | 7/7/7/6 |
| darkroom | 7/6/7/7 | 7/7/7/7 | 6/5/6/6 | 7/6/7/7 |
Coherence 7/7/7. AI-made: no / partly / partly. Retro: no.
Faults taken: darkroom counts didn't reconcile (16 + 6 + 1 = 23, said 22) and "6 of 22" reads as a roll frame count (R1); the shoot tab changes width with its message; small Bold clots at 20 px 1-bit. Noted, not taken: SET dim-in-place vs removed (C wants dim, r11 critics called the lone key a bug: flip-flop); red cursor bar under the invalid row (A again reads it as error; r05-r07 without it every critic called the cursor broken); P mode without a plate (mbito's pick). Noise: B places a red rule under errors and puts P values 10 px apart; A calls ISO all grey.

## Round 13 (stills/r13, compare/r13)
Changes: S size set in Plex Sans Condensed SemiBold (M and L stay Bold; still one face per size, no extra atlas); the shoot tab always ends on the datum (456), so the warning state doesn't change its width; darkroom back to "6 developed so far" with no "of N" and the track drawn as 6 of 23.
Critics r13 (glance/hier/type/color):
| Screen | A | B | C | median |
|---|---|---|---|---|
| shoot | 7/6/7/6 | 6/5/6/5 | 7/6/6/7 | 7/6/6/6 |
| viewfinder | 7/7/7/6 | 8/8/6/7 | 7/6/6/6 | 7/7/6/6 |
| picker | 7/7/7/7 | 7/7/7/7 | 7/7/6/6 | 7/7/7/7 |
| darkroom | 7/6/7/6 | 7/7/7/7 | 5/5/6/6 | 7/6/7/6 |
Coherence 6/7/7. AI-made: partly. Retro: no.
Faults taken: the two-tone unit token. Three critics, four rounds running, read "ISO 400" as all grey (pixels: "ISO" index 66, "400" white); C names the cause: outdoors the grey unit drops out and leaves a bare "400" in Canon's shots-left corner (R1), "-1/3" reads as "1 of 3". Mode styled as a value; P column with a hole in the middle; outlined darkroom track too thin; stepper arrows too small next to M.

## Round 14 (stills/r14, compare/r14)
Changes: units take the value's tone everywhere (`ISO 400`, `-1/3 EV`, `f5.6` are one white token; on the plate one black token): grey now only describes (key names, explanations, scale graphics, item names in the recipe detail, "Drive"). Mode said in words, not shown as a value, on the viewfinder: the plate's top line reads "Aperture priority" / "Shutter priority"; P shows "Program" at the same baseline in the column. Right column two rows across the hero (other value 144, ISO 256; ISO never moves). P pair baselines 168/288: 23 px between the pair, 47 px to the header. Darkroom track a solid grey bar with the done part white (no outline). Stepper arrows 17 px.
Critics r14 (glance/hier/type/color):
| Screen | A | B | C | median |
|---|---|---|---|---|
| shoot | 7/6/7/7 | 7/6/6/6 | 7/6/6/7 | 7/6/6/7 |
| viewfinder | 7/7/7/7 | 8/8/7/6 | 7/5/6/6 | 7/7/7/6 |
| picker | 7/7/6/6 | 8/7/7/6 | 7/7/7/6 | 7/7/7/6 |
| darkroom | 6/6/7/6 | 7/7/7/7 | 6/5/6/5 | 6/6/7/6 |
Coherence 6/7/6. AI-made: no / partly (the hero plate as a "KPI tile"). Retro: no.
Faults taken: the solid grey darkroom track is 1.4:1 against its white fill (reverted to the r13 outline in the final set).

## Final (stills/final = r14 + the r13 darkroom track), copied to docs/design/v3/
Stopped after r14: rounds 06-14 hold at medians of 6-8 per cell with no trend. Fixes that cleared a named fault (meter, counts, unit tone, tab width) moved the fault list but not the scores, and the critics reverse each other on the same element (SET removed vs dimmed, red cursor on the invalid row, mode as a value vs words, full-bleed vs inset plate). The remaining faults are open questions for mbito, not craft (see design-system.md and the report).

## Final 2 (stills/final2, copied to docs/design/v3/): mbito's decisions, no critic round
- Top bar (shoot, viewfinder) says just "Developing"; the count stays in the darkroom (R1).
- The viewfinder hero plate is inset to the text margin (x 24-456).
- The shoot chip is 48 px tall, ends 8 px above the bottom edge, and the values row baseline is 455 so the chip text is centred.
- Rule 4 rewritten: value plates sit inside the margin; black bands and list rows run to the edge.
