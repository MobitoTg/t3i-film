# t3i-film signature mark: "The Lean"

Author: Ryan. Date: 2026-12-02. Status: proposal for Lady and mbito. It extends `docs/design-system.md` (v3) and does not replace it.
Renders: `docs/design/v3/mark/` (720x480 plus `@2x`). Renderer: `docs/design/tools/mark.py`, which imports `v3.py` and changes only the live plate.

## The mark in one sentence

**The live plate leans.** Its free right edge slopes back at one fixed angle (1 px in for every 4 px up, about 14 degrees from vertical). The bottom corner stays square on the red index bar. The top is set back by a quarter of the plate's height.

Everything else in v3 stays the same: the type, palette, grid, unit grammar, scale, plates flush to an edge, and one live plate per screen. The mark sits on the one element that already means "the dial moves this". It adds no new element, colour or meaning. It only gives the signal its own silhouette.

## Why this one

- **The signal can be recognised from its shape.** Base v3 already had one idea (a light plate with a red bar under it), but critics kept reading it as a "generic tile with an underline". The lean turns that tile into a shape no stock camera UI or dashboard uses. Critics on the full four-screen sheet called it "the only one recognisable at a glance as its own product".
- **It doesn't touch any value.** The cut only removes empty plate space on the side away from the text, so clarity stays at 9. Every candidate that changed the type itself (Footing, Split) lost glance legibility on the live-view bar. That is the one value the user is reading at that moment.
- **The silhouette carries the meaning.** The plate sits square on its index and leans away from the edge it is anchored to. It is a slab standing on the red line. It is not a corner trim or a decoration.
- **One rule covers every screen.** The slope is fixed, so the mark is literally the same angle at 72 px (live-view chip, 18 px set-back), 64 to 112 px (list rows) and 232 px (viewfinder hero, 58 px set-back). I chose a fixed angle over a fixed run on purpose: it works like an italic angle in type, where one angle is the identity and size follows the content. One r07 critic asked for a fixed run so the small chip shows a bigger wedge. That is the open question below.
- **It's cheap on the camera.** It's a per-row horizontal clear, `w = (h - 1 - r) // 4`, done once when the plate is drawn. There are no diagonals to anti-alias, and the staircase is exact at 1 bit. The only colours are the plate's own and the ground index 2. The index check on all six screens shows 0, 1, 2, 8, 47, 56 and 66, with nothing in 20-37 and nothing outside the guaranteed set.

## Spec (add to design-system.md §5.1 Live plate)

- The plate's free right edge leans back with slope 1:4. For row r of h (0 = top), clear `(h - 1 - r) // 4` px at the right end, painting the ground behind the plate (index 2). The bottom rows, including the 6 px red bar, stay full width or within 1 px of it, so the index bar keeps a square right end.
- The left edge is never leaned. It is the edge flush to the frame.
- Full-width plates (list rows, darkroom actions) lean from x = 720 at the bottom. Right-aligned text inside them ends at x = 696, which sits inside the lean everywhere below the top quarter. Keep right-aligned text on the plate's lower half: baselines at least h/4 below the plate top. The current mocks meet this.
- Never lean anything else. No black plates, the error sign, buttons or the progress track. If the shape spreads to other elements, it stops meaning "live".
- No animation. The lean is static. A dial turn just redraws the plate, the same as in v3.

## The candidates

| Candidate | What it is | Outcome |
|---|---|---|
| Datum | The red index runs on past the plate as a 2 px line to the screen edge | Read as a stock divider. It weakened the one-signal rule and was nearly invisible at the bottom edge of live view. Dropped after r02. |
| Footing | The live value stands on the red bar, with the bar overprinting the numerals' feet. The live-view bar is cut to 48 px with type on the floor | The most distinctive idea in r02 (7.5) and the least AI-looking. But it clips the live value, and critics read the small live-view version as a bug. Clarity 4 to 5. Dropped. |
| Cut | A 45-degree chamfer on the plate's top-right corner (corner faces the camera's main dial) | The safe pick in r02 to r05. Coherence 8 and clarity 9, but critics kept calling it the stock "sci-fi HUD chamfer". Distinct stalled at 4.5 to 6 and not-AI at 5 to 6. |
| Split (r05) | The hero value straddles the plate's top edge and inverts across it | Bold on the viewfinder, but it reads as a strikethrough on live view. Clarity 3. Dropped. |
| Steep cut (r06) | A 1:2 notch on the top-right corner only | One critic read it as a leaning edge, which led to the Lean. |
| **Lean (r07)** | **The whole free edge leans at 1:4** | **Winner** |

## Critic scores

Each round used two fresh, zero-context critics: one on the default model and one on sonnet, with the candidate order swapped between them. They saw only the @2x sheets and the rubric. Scores are medians in the order distinct / coherence / clarity / not-retro / not-AI. Base distinct was scored 3 to 5 in every round.

| Round | Candidate | Scores | AI-made? | Retro? |
|---|---|---|---|---|
| r02 (viewfinder + shoot) | Datum | 4.5 / 7.5 / 8 / 9 / 6 | somewhat / somewhat | no / no |
| | Footing (4 px crop) | 7.5 / 5.5 / 4 / 8 / 7 | no / least | no / no |
| | Cut 40/16 | 6.5 / 7.5 / 9 / 6 / 5 | slightly / yes | no / mildly |
| r03 | Footing (2 px, 48 px bar) | 6 / 5 / 5 / 8.5 / 6.5 | somewhat / less | no / no |
| | Cut 40/24 | 6 / 8 / 9 / 7 / 6 | somewhat / slightly | slightly / faint |
| r04 | Cut 64/32, live plate only | 4.5 / 7.5 / 9 / 7.5 / 6 | somewhat / somewhat | no / no |
| r05 | Split | 7.5 / 4.5 / 3 / 8 / 6.5 | somewhat / no | no / no |
| | Cut 64/32 | 6 / 8 / 9 / 7.5 / 6 | not especially / yes, trope | slight / slight |
| r06 (all four screens) | Cut 24, 45 degrees | 5.5 / 7.5 / 9.5 / 6.5 / 5 | somewhat / somewhat | no / mild |
| | Steep cut 16x32 | 6.5 / 7 / 9 / 7.5 / 6.5 | less / less | no / no |
| **r07 (all four screens)** | **Lean 1:4** | **7 / 7.5 / 9 / 7.5 / 7** | **no / somewhat** | **no / slightly** |

Rounds are named by their still folder. r01 was a first draft with no critics; its Footing cut was too deep, so the decimal point vanished.

r07 verbatim:
- **Sonnet:** 8 / 8 / 9 / 8 / 8. "The only one recognisable at a glance as its own product... costs nothing in legibility." It called the lean "forward-leaning italic, motion-oriented... more sport/performance than nostalgic."
- **Default model:** 6 / 7 / 9 / 7 / 6. "The only mark that changes how the product reads at a glance." Its risk: "mild 80s–90s speed-stripe".

Both picked the Lean.

## Against the bar and mbito's rules

- **Bar.** Distinct moved from base 3 to 5 up to 7 (median), and one critic gave it 8. Coherence, clarity and not-AI are at 7 to 9. Not every dimension reaches 8, so the bar is not fully met. I stopped because the last four critic rounds of shape and type changes converged here, and every other route cost clarity.
- **Retro / nostalgic.** "No" from one critic, "slightly" from the other. The other critic's note is a sport/livery read, not a camera nod. It has no film or camera reference.
- **AI-made.** "No" from one critic, "somewhat, restrained" from the other. This is the best not-AI result of any candidate that kept clarity.
- **Hardware.** It uses legal indices only, opaque plates, 1-bit and no animation. R1 is untouched because the mark adds no counts, cells or segments.

## Open questions (defaults in brackets)

1. Fixed angle or fixed run? A fixed run would make the 72 px live-view chip show a larger wedge, but the angle would then change per screen. [Fixed angle 1:4.]
2. Speed-stripe risk: one critic sensed a faint sport/livery note. A steeper lean (1:6) reads calmer but weaker. [Keep 1:4 and let mbito judge from `lean-viewfinder@2x.png`.]
3. Should Iris fold the spec into `docs/design-system.md` §5.1 and re-render `docs/design/v3/`? [Yes, after mbito approves. I have not edited v3.py or the system doc.]

## Files

- Winner: `docs/design/v3/mark/lean-{viewfinder,viewfinder-tv,shoot,picker,picker-invalid,darkroom}.png` and `@2x`
- Candidates:
  - `docs/design/v3/mark/datum-*`, `footing-*`, `split-*` (viewfinder and shoot)
  - `cut45-*`, `cut12-*` (all four screens)
- Round stills: `docs/design/v3/mark/r01..r07/`
- Critic sheets: `docs/design/v3/mark/compare/`
- Renderer: `docs/design/tools/mark.py`
