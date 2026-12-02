# t3i-film: on-camera UI direction v2 (two options)

Author: Ryan. Date: 2026-12-02. Replaces the "Loaded" direction (docs/design-direction.md), which mbito rejected as "a bit meta... let's not get too reminiscent". Rule from his reset (README, 00:32): the legacy cameras and films describe the **image output only**. The UI is its own modern design: no film-box tags, no per-camera meters, no retro theming, no camera nod. Recipe names ("Leica M6 + Tri-X 400") stay as plain text labels.

Mocks: `docs/design/v2/`. Each PNG is exactly 720x480, rendered pixel-honest (8-bit indices from the fixed palette, 1-bit text). The `@2x` copies are nearest-neighbour enlargements for phone review. Renderer: `docs/design/tools/v2.py`.

## What carries over from v1 (hardware lessons, not style)
- Text always sits on an opaque plate. Measured: white text over semi-transparent black on a bright sky is 3.3 to 3.8:1, which fails AA.
- Fixed palette only, indices 20 to 37 never used, and no unnamed indices. Every mock passes the index check.
- No frame counter and no fractions that look like one (R1). The darkroom count says "3 developing".
- Same polarity as Canon (dark ground) on our full screens, so MENU, Q and PLAY don't flash light and dark (seam SM12). Option B's plates are the one deliberate exception, discussed below.
- Plain words in our own voice. Mixed case. No uppercase labels, no monospace.

---

## Option A: "Datum"

**Concept.** The screen behaves like a calm measuring instrument: every value sits in a ruled cell with its unit written beneath it, and exposure is drawn as a calibrated scale, the one graphic on the screen. A single signal colour, cyan, marks only what the main dial is moving right now, so in Av it underlines the aperture and in Tv the shutter speed.

**Principles**
1. Values above, units below, in ruled cells. The grid is visible as 2 px dividers (index 45), and there is no other ornament.
2. Exposure is a scale, not a number alone: -3 to +3 in thirds, stops marked, zero tallest, pointer above the ticks, and the exact value printed at the right.
3. Cyan means "live": the value the dial moves is itself drawn in cyan and underlined (two cues), and the picker's cursor edge is cyan. Nothing else is coloured.
4. Recipes are shown as what they measure: contrast, saturation, warmth, grain and glow on small scales, so you can compare them at a glance.

**Type.** IBM Plex Sans Condensed (OFL). It had the cleanest 1-bit rendering of the seven fonts tested, because it ships TrueType hinting. S 17 px SemiBold (cap 12), M 25 px SemiBold (cap 18), L 58 px Bold (cap 40). The numerals are tabular, so values don't shift as the dial turns.

**Palette (fixed indices).** Black 2 ground, white 1 values, grey 66 units (9.0:1), grey 56 minor ticks, grey 45 dividers (structure only), **cyan 5 = live (9.2:1 on black)**. Error rows use a white "!" and grey text, never colour alone.

**Screens**
- `v2/A-shoot.png` (live view, S2-01 and S2-05):
  - The recipe name sits on a black plate flush with the top-left corner, and "3 developing" on a plate of the same height flush top right, so the plates read as part of the frame rather than floating chips.
  - The bottom panel has six cells: mode, shutter, aperture (live, cyan underline), the exposure scale with its value, ISO, and battery with format.
  - The centre of the frame stays clear for Canon's AF box, magnify frame and self-timer.
- `v2/A-viewfinder.png` (SF1):
  - Three large cells: shutter, aperture and ISO. The live one is cyan and underlined, with "on the dial" beneath it; the other two step down to grey, so hierarchy comes from tone in the same size.
  - The exposure scale runs the full width with double-height ticks, and its value sits right above the pointer.
  - A full-width exposure scale with labelled stops.
  - A second tier of three cells across the full width (mode, developing, drive), then the down-arrow Recipes hint.
- `v2/A-picker.png` (S3):
  - Each row is a recipe name and a plain description of its look.
  - Selection is an inverse white bar with a cyan edge (two cues, A7).
  - A square and "in use" mark the loaded recipe. The invalid file has a white "!" sign and its reason.
  - The right column shows "What it sets" as four calibrated scales (contrast, warmth, grain, glow) with the value at the end.

---

## Option B: "Field"

**Concept.** Built for sun at arm's length: the value the main dial moves is printed huge in black on the one white plate, and everything else steps back to small white type on black. A single red index bar marks "now". Identity comes from the jump in scale and the white plate, not from decoration.

**Principles**
1. One hero value at a time: whatever the dial changes (aperture in Av, shutter in Tv, both stacked in M).
2. White plates with black type wherever text must survive glare. Each plate has a 2 px black keyline, because the white plate measures 1.0:1 against a white sky.
3. Red index bar = "now" (the live value, the picker cursor). Graphic only: 3.9:1 on white, 4.5:1 on black.
4. Recipes are described in a sentence ("Warm, soft color that is kind to skin...") with three plain-word settings. No numbers unless you press INFO.

**Type.** Atkinson Hyperlegible (OFL, Braille Institute), drawn for low-vision legibility, with distinct letter shapes that survive 1-bit rendering and glare. All three sets are Bold, because the Regular went thin and grey at 18 px: S 18 px (cap 12), M 27 px (cap 18), L 92 px (cap 62). Critics found its slashed zero clunky in names ("400", "100"); the atlas clean-up should swap in a plain zero.

**Palette (fixed indices).** Black 2 ground, white 1 plates and type, grey 47 secondary text on plates (8.7:1), grey 66 secondary on black, **red 8 = now**.

**Screens**
- `v2/B-shoot.png`:
  - The recipe name and "3 developing" sit on keylined white plates, top left and top right.
  - One white plate runs flush along the bottom edge with mode, shutter, aperture (red index bar under it), exposure in EV, ISO, format and battery. A meter was tried here and dropped: at strip size its blocks were unreadable.
- `v2/B-viewfinder.png`:
  - The hero plate (aperture 5.6 at 92 px, "Main dial", red bar).
  - Mode, shutter, exposure and ISO stacked to the right. Under the card, a seven-block exposure meter labelled -3, 0, +3 and "Exposure" with a taller zero block. The labels matter: unlabelled, one critic read the blocks as a frame counter.
  - The mode line, the darkroom count and the Recipes hint.
- `v2/B-picker.png`:
  - Single-line recipe names in M; the selected one is a white plate with a red index edge.
  - "In use" marks the loaded recipe. The invalid file gets a white "!" sign beside its name and its reason beneath in white, so red means only "now".
  - To the right, the look in a short phrase ("Warm, soft color, kind to skin.") plus contrast, grain and glow as three-step blocks with a word.

**Seam trade-off.** Canon's live-view overlay is white text on the image, and ours is white plates. That is a visible change of style when Canon's own bar shows (S2-04). On the opaque screens the ground stays black, so the repaint flash (SM12) is still dark to dark.

---

## How the two differ
| | A Datum | B Field |
|---|---|---|
| Idea | Measure everything, in place | Read one thing, from far away |
| Ground | Black; values in ruled cells | Black, with white plates for what matters |
| Signal | Cyan = live | Red bar = now |
| Exposure | Calibrated scale in thirds | Seven blocks (whole stops) plus the signed number |
| Recipes | Settings as scales | The look in a sentence |
| Type | Plex Sans Condensed, tabular | Atkinson Hyperlegible, large |
| Risk | Can drift toward a "dashboard" if cells multiply | White plates are heavy over live view |

## Not designed yet (both options)
The darkroom page, toasts, dialogs, empty states, flipped screen and video carry the same rules. They are drawn once mbito picks A or B.

## Status against the bar
See the critic medians at the end of `docs/design/v2/cook/ROUNDS.md`.

After 3 rounds with two fresh critics per round, no screen reaches 8 on every dimension. B leads on every screen for glance and distinctiveness (B-viewfinder 8/7/6.5/8/8). Both critics read it as not AI-made, and as not retro or only borderline retro. A has stayed at 5.5 on distinctiveness and still reads as a templated dashboard.

Recommendation: go with B ("Field"). In the next round, take the numerals from A (Plex Condensed Bold, plain zero) to remove the slashed-zero retro read, make the meter third-stop so it agrees with the readout, and put both shoot plates on the flat strip treatment.
