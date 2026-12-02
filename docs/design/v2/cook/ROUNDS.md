# Cook ledger: t3i-film UI v2 (options A "Datum" and B "Field")

Started: 2026-12-02 (after mbito's 00:32 reset). Bar: 8 on glance, hierarchy, type, color, distinct; AI-made "no"; retro "no".
Critics: two per round (default model + sonnet), zero context, given only the @2x stills and the rubric. No reference images this time (the brief asks for an identity of its own).

## User feedback inbox
- mbito 00:32: "Feels a bit meta... I'm not trying to be nostalgic, I just want the output of legacy giants. Let's not get too reminiscent." Done: no film tags, no camera meters, no nod; recipe names are plain labels.

## Round 01 (stills/r01)
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| A-shoot | 7 | 6.5 | 7 | 7.5 | 5 | yes / partly | no / no |
| A-viewfinder | 8 | 7 | 7 | 7.5 | 5 | yes / mild | no / no |
| A-picker | 6 | 6 | 6 | 6.5 | 5 | yes / yes | no / no |
| B-shoot | 8 | 7 | 6.5 | 7.5 | 7 | no / no | mild / mild |
| B-viewfinder | 9 | 8 | 7 | 8 | 8 | no / slight | slight / no |
| B-picker | 8 | 7.5 | 6 | 7.5 | 7 | no / no | mild / no |
Both critics: B stronger. A reads as a generic dark dashboard; B has its own identity but a mildly "terminal/label" feel and mixed weights.

## Round 02 (stills/r02)
Changes: A live value drawn in cyan, plates flush to the frame corners, a full-width second tier on the viewfinder, cursor edge attached to the row, unclipped scales, proper error sign. B all-Bold type, bottom plate flush to the edge, seven-block exposure meter, mode moved into the right column, red only for "now" (the error is a white sign plus its reason), three-step blocks in the picker.
Measured: index check clean on all six screens.
Critic results: appended below.
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| A-shoot | 7 | 6.5 | 7 | 7 | 4.5 | yes / partly | no / no |
| A-viewfinder | 8 | 7 | 7 | 7.5 | 4.5 | yes / yes | no / no |
| A-picker | 7 | 6.5 | 6.5 | 7 | 4.5 | partly / yes | no / no |
| B-shoot | 7.5 | 6.5 | 6 | 7.5 | 7 | no / no | slight / slight |
| B-viewfinder | 8 | 8 | 7 | 8 | 7.5 | no / no | slight / mild |
| B-picker | 8 | 7.5 | 7 | 8 | 6.5 | no / no | slight / mild |
Both critics again: B stronger. Flag: one critic read B's unlabelled seven-block meter as a frame counter (R1). The "retro" reads on B come from Atkinson's slashed zero.

## Round 03 (stills/r03, copied to docs/design/v2/)
Changes: A non-live values step down to grey, full-width double-height exposure scale with its value above the pointer, equal-height corner plates. B meter labelled (-3, 0, +3, "Exposure", taller zero), meter dropped from the shoot strip, both shoot plates keylined white, red bar inside the strip, "!" beside the invalid name, reason in white, two-line descriptions within the margin.
Critic results: appended below.
| Screen | glance | hierarchy | type | color | distinct | AI-made | retro |
|---|---|---|---|---|---|---|---|
| A-shoot | 7 | 7 | 7.5 | 8 | 5.5 | yes / mildly templated | no / no |
| A-viewfinder | 7.5 | 7.5 | 7.5 | 7 | 5.5 | yes / borderline | no / no |
| A-picker | 7 | 7.5 | 6.5 | 7 | 5.5 | somewhat / yes-ish | no / no |
| B-shoot | 8 | 6.5 | 6.5 | 7.5 | 7 | no / no | borderline / partly |
| B-viewfinder | 8 | 7 | 6.5 | 8 | 8 | no / no | no / borderline |
| B-picker | 8 | 7.5 | 6.5 | 8 | 6.5 | no / no | no / yes-ish |
Both critics: B stronger (identity, outdoor contrast, single red accent). A is clean but still reads as a templated dark dashboard (ruled cells, grey label under each value, hairline scales). Sonnet critic suggested a hybrid: A's grid and type with B's light slab and red signal.

Stop check: bar (8 on every dimension) NOT met on any screen. Stopped at the self-set round cap (3) to return the choice to mbito before more polish.
Open faults for the next round (B):
- Viewfinder meter contradicts the readout: whole-stop blocks show 0 while the value says -1/3 EV. Needs third-stop cells. "Exposure" is printed twice.
- Shoot: keylined top plates and the flat bottom strip are two systems. Unify on the flat strip; spread the bottom values on a grid.
- Picker: detail panel has no tie to the selected row; "In use" is weaker than the error line; error body should drop to grey with only "!" bright.
- Type: Atkinson's slashed zero is the main source of the retro read. Swap the zero glyph (or move numerals to Plex Condensed Bold).
- Minor: "Con trast" spacing fault in the A picker (bitmap kerning).
