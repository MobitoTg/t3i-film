# Cook ledger: t3i-film on-camera UI direction

Started: 2026-12-02 00:15 local
Time: floor none (team rule) | cap self-set, about 4 rounds
Bar: glance 8 | hierarchy 8 | type 8 | color 8 | distinct 8 | not-AI: majority "no"
Calibration offset: none yet (no mbito estimate)
Gate: stills sent to Lady in the report | final = the PNGs in docs/design/ (no render step)
Best so far: round 04, `stills/r04/`

## Decisions
- 00:15 Cook state under docs/design/cook/ (not repo-root cook/), because the brief scopes deliverables to docs/.
- 00:20 Reference photos kept in ~/ryan-work/t3i-film/refs/, not the repo, for licence hygiene.
- 00:25 Plex Sans Condensed after a 1-bit render test of seven OFL fonts (hinting wins at 17 px).
- 00:30 Fixed palette for all deliverable mocks; custom palette only as `--custom` variants.
- 00:40 Live-view stand-in: CC0 harbour photo, not flat grey, to test legibility on a bright sky.
- r2 Darkroom accent moved from orange to red because orange also meant Portra.
- r3 Darkroom file numbers removed: a critic read them as a frame counter (R1).
- r4 Darkroom hero changed from "7/23" to "16 waiting to develop" for the same reason.

## User feedback inbox
- Lady 2026-12-02: references are inspiration, not literal skeuomorphism; then corrected: engraved-style lettering is allowed, flat and pixel-honest. Done: engraved camera name on the box-end band, no textures.

---

## Round 01
Focus: first full pass of all screens.
Stills: stills/r01/ | Side by side: compare/r01/ (JPEG; critics misread JPEG ringing as anti-aliasing, so later rounds use PNG)
Critic medians (2 critics, default model + sonnet), across the five screens: glance 6.5, hierarchy 6, type 6, color 6.5, distinct 5 (darkroom 4). AI-made: yes, 2 of 2.
Top gaps: the nod is a recolor of one template; explainer copy on live view; orange meant three things; darkroom generic.

## Round 02
Changes: box-end lockup (speed numerals first), explainer copy removed from live view, AE-1 vertical aperture scale at the frame edge, neutral darkroom badge, darkroom frame strip, recipe-colour selection in picker.
Critic medians (2 critics): glance 7, hierarchy 6, type 6, color 6.5, distinct 5.5 (picker 4.5, darkroom 4.5). AI-made: yes 2, somewhat 2 of the shooting screens.
Top gaps: box end is just a coloured rectangle (no band); file numbers read as a frame counter; two colour slabs in the picker; unlit LEDs invisible.

## Round 03
Changes: box end gets the dark band with the engraved camera name and a Leica red dot; darker fixed green for Fuji; picker selection neutral, chips with bands, key legend as inverse key names; darkroom without numbers or big button.
Critic medians (2 critics, 6 screens incl. viewfinder): glance 7, hierarchy 6.5, type 6, color 7, distinct 6.5 (picker 5, darkroom 4.5). AI-made: "partly" 4, yes 2 (critic E); yes 6 (critic F).
Measured: tools/mocks.py palette check, every screen: no banned indices, no non-guaranteed indices, 0 custom colours.
Top gaps: red meant both "developing" and "error" in the darkroom; "7/23" reads like a frame counter; picker chips all said "400"; Fuji lockup word order.

## Round 04
Changes: unlit LEDs dark and filled (as off LEDs); darkroom leads with "16 waiting to develop", waiting frames outlined in their film's colour, error neutral and compact so red means only the safelight; picker chips carry the film name; Fuji lockup "Pro 400H" as on its box; CANON AE-1 engraving consistent; smaller live-view darkroom count.
Side by side at native 2x (no resampling).
Critics: see report (round 4 results appended below when in).
Critic medians (2 critics, default + sonnet), 6 screens: shooting overlays glance 7, hierarchy 6.5-7, type 6.5, color 7.5, distinct 7.5; picker 7/6.5/6/7/5.5; darkroom 5.5/5.5/6/5.5/5; viewfinder 7.5/6.5/7.5/7.5/6.5.
AI-made verdicts: critic G "no" on AE-1, Fuji and viewfinder, "partly" on Leica, "yes" on picker and darkroom. Critic H "no (mild yes)" on Leica, "yes" on the rest.
Measured: palette check clean on all 8 screens; opaque screens contain only fixed-palette RGB values (picker 7 colours, darkroom 6, viewfinder 6), so no anti-aliased pixels.
Top open gaps (handed to Iris): darkroom hierarchy, empty band and thin outlines; picker rows read as a settings list; strip leads limited by having only three type sizes; viewfinder screen left-heavy.

Stop check: bar NOT met (no dimension reaches 8 by median on every screen). Stopped at the self-set cap after round 4. Best so far: r04, copied to docs/design/.
