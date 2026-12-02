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
