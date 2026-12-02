# Cook brief: t3i-film on-camera UI direction

Started: 2026-12-02 00:15 (local). Owner: Ryan. Brief from Lady, same date.

## Target
Visual direction for our on-camera UI on a Canon T3i (600D), plus three mocks at exactly 720x480:
- S01 shooting overlay over live view, recipe active (Leica M6 + Tri-X). Extra stills: same screen for AE-1 + Portra 400 and Fujica ST801 + Pro 400H, to show the camera nod.
- S02 recipe picker.
- S03 darkroom, developing now.

## Bar (critic median, 0-10 per dimension; every dimension must reach it)
| Dimension | Bar |
|---|---|
| Glanceability: the one-second read at arm's length (recipe, exposure, darkroom) | 8 |
| Hierarchy and layout | 8 |
| Typography (1-bit pixel type that looks intentional) | 8 |
| Color and palette discipline | 8 |
| Distinctiveness: reads as film-camera language, not a template | 8 |
| Not AI-made | majority of critics answer "no" to "does this look AI-made?" |

Constraint honesty is measured, not scored: every overlay pixel is a legal palette index, none from 20-37, text is 1-bit, canvas is 720x480. `tools/check.py` output is logged per round.

## Hard rules (from README, architecture section 9, ui-inventory, and Lady)
- 720x480, 8-bit indexed. Fixed palette only for the main mocks (custom 16 colors are an M2 maybe). Indices 20-37 banned.
- Transparent (0), semi-transparent black (3) only. No alpha, no gradients, no anti-aliasing over live view.
- Our bitmap fonts, three sizes. No animation.
- No frame counter, no roll, no "frames left" anywhere (R1). Darkroom backlog is the only count.
- Slop bans from cook rules: eyebrow labels, monospace uppercase, purple, beige, 01/02/03 counters, glow, thin decorative lines, em dashes, emoji icons, rounded-card soup.
- Engraved-style lettering allowed (mbito, via Lady), flat and pixel-honest. No fake metal, leather or drawn dials.

## Time and usage
No cap set in the brief. Self-cap: about 3 rounds. Skill's 8h floor does not apply (team rule).

## Deliverable and permissions
docs/design-direction.md and docs/design/*.png. Design only: no code changes, no commits, no publishing.
