# t3i-film: product vision

**One line:** Make a Canon T3i shoot like a classic high-end film camera loaded with great film, such as an iconic Fuji, Leica or Canon body. You pick a camera-and-film look and shoot as much as the card holds. Canon's own camera keeps working underneath.

## Problem
The T3i already has the raw parts of a film look, but they are scattered and incomplete:
- **The look is not one choice.** Picture Style (sharpness, contrast, saturation, color tone), white balance and white-balance shift are separate menu items. You can't pick a named look in one step, and you can't keep or share one as a file.
- **Some of the look can't be made at all.** The camera has no grain and no halation (the red-orange glow film shows around bright light).
- **It doesn't feel like a film camera.** The shooting screen is a generic DSLR screen. Nothing on it tells you what "film" is loaded.

Other cameras build some of this in. Fujifilm has film simulations and Ricoh GR has Image Control (for example "Positive Film"). The T3i has none of it.

**What we keep from digital on purpose:** unlimited frames (as many as the card holds), RAW files and instant playback. We take the film look and feel, not film's limits.

## Who it's for
mbito first, shooting his own photos on a sacrificial T3i body. His everyday T3i stays untouched. Other T3i/600D owners are a possible later audience if the project is published. [CHECK]

## The experience, in four moments
1. **Choosing a look.** He picks a camera-and-film pairing, for example "Leica M6 + Tri-X" or "Canon AE-1 + Portra 400" (examples only). The camera holds that look until he changes it, which he can do at any time.
2. **Shooting.** He shoots in Av, Tv or M as usual, with flash and self-timer working. The screen reads like the chosen film camera: the loaded look and the exposure, and no clutter. He never waits on our code between shots.
3. **Reviewing.** Playback works as Canon's does today. The JPEG shows the look, and the RAW is there as a safety net.
4. **Getting photos off.** He puts the card in a computer and finds finished JPEGs with the look applied, including grain and halation, next to clean RAW files. Each photo records which recipe made it.

Screens and interaction are designed by Otis and Ryan. Architecture is Ada's.

## What a recipe is
A recipe is a named, saved set of settings that produces one consistent look, stored as a small file on the card. This follows Fujifilm recipe practice (Fuji X Weekly), where a recipe is a film simulation plus tone, color, white balance, white-balance shift and grain. Fuji's recipes pin a fixed white balance rather than auto, because film has a fixed color balance. We do the same by default.

**Proposal: a recipe is a camera + film pairing, not film alone.** [CHECK]
- **The film** sets color, tone, grain and halation.
- **The camera** sets the character around it: how crisp the image is, an optional light vignette (darkened corners), and the name and feel shown while shooting.

This matches how mbito described the goal: shooting like specific cameras, not just specific films. Otis and Ryan can decide how far the camera half themes the shooting screen. If we ever publish, brand and model names would need care.

| Field | Who applies it | Notes |
|---|---|---|
| Base style (Standard / Neutral / Faithful / Monochrome / User Defined) | **Canon, at capture** | Built-in Picture Style |
| Contrast, saturation, color tone, sharpness | **Canon, at capture** | Picture Style settings. Ranges are about −4..+4 and 0..7 per Canon manuals; verify on the 600D |
| Monochrome filter and toning effect | **Canon, at capture** | Monochrome only |
| White balance (preset or Kelvin) and WB shift (blue/amber, magenta/green) | **Canon, at capture** | Native menu items |
| Highlight Tone Priority, Auto Lighting Optimizer | **Canon, at capture** | Close to Fuji's dynamic-range setting |
| Custom tone curve / color mapping | **Probably Canon, via a User Defined Picture Style file** [hypothesis for Ada] | If this works, deeper looks cost nothing extra in processing |
| Suggested exposure compensation | **Shown to the user** | A hint only. We never take over exposure |
| Grain (strength, size), halation (strength, threshold), vignette | **Ours, on the JPEG only** | Not possible natively. Ada decides when this runs |
| Name, camera, film, notes, author | Metadata | Shown in the picker and recorded with each photo |

**Defaults (mbito can override):**
- **RAW+JPEG.** The JPEG carries the full look. The RAW stays clean.
- **Video.** A recipe's native color (everything marked "Canon" in the table) carries into video. There is no grain, halation or vignette on video.
- **Starter recipes.** v1 ships a few translated classics, adapted from Fuji community recipes and well-known film stocks. mbito's own recipes come after that.

**Experience goal for grain and halation: no lag while shooting.** Ada chooses how to meet it. The options are processing in the background after each shot, or processing on demand in batches.

## Scope
**v1:**
- a picker that loads camera+film recipes from the card
- 3 to 5 translated classic recipes [CHECK count]
- grain and halation on JPEGs
- the film-camera shooting screen
- a record of the recipe on every photo

All of it is built and proven in the QEMU emulator first, then on the sacrificial body.

**Later:** mbito's own recipes; editing recipes on the camera; a companion tool on the computer for authoring and sharing recipes; vignette and other "camera" traits if they aren't in v1; a no-review option for people who want it.

## Non-goals
- **Not an OS replacement.** Canon firmware keeps running. Our code is an add-on.
- **Canon's modes stay as they are:** Av, Tv, M and the other modes; built-in and hot-shoe flash; the 10 s / 2 s self-timer; video recording.
- **No frame limits or rolls.** You can shoot as much as the card holds.
- **No reuse of Magic Lantern features.** The only borrowed piece is its one-time bootflag installer.
- **No exposure automation of our own, no RAW processing, no touch UI** (the camera has none), and no grain on video.

## Success measures
- **Primary: the JPEG is the photo.** This is the share of photos mbito keeps that he uses as the in-camera JPEG, without re-editing the RAW. Target: 70% or more over the first month on hardware [CHECK target]. Measured monthly: count the kept photos and how many needed a RAW edit.
- **Secondary: he reaches for it.** Count the outings where he shoots with a recipe loaded rather than stock settings.
- **Guardrail: Canon stays whole.** Zero failures on a fixed regression checklist (every mode, both flashes, both timers, video) on every release. Run in QEMU, then on hardware.
- **Guardrail: no lag while shooting.** Shot-to-shot time and burst rate match stock firmware within a margin we set once the baseline is measured.
- **Guardrail: safety.** Zero corrupted files and zero bricked bodies (cameras made unbootable).
- **Quality bar:** the UI passes Otis QA and mbito's own "doesn't read as AI-made" judgment. Each recipe looks the same from shot to shot.

## Open questions for mbito
1. **Pairings:** should a recipe be a camera + film pairing, as proposed, or film only?
2. **Starter set:** which cameras and films should the first translated classics be?
3. **Camera character:** should the chosen camera change only the image, or also how the shooting screen looks?
4. **No-review:** is an optional "don't show the photo after the shot" setting still wanted, now that rolls are gone?
5. **Primary target:** is 70% of kept photos used as the straight JPEG the right bar?

*Sources (accessed 2026-12-01): fujixweekly.com (recipe structure, fixed white balance); Canon Picture Style infobank and EOS manuals (parameters and ranges); ricoh-imaging.co.jp and grblog.jp (GR Image Control); blog.dehancer.com (halation and bloom parameters).*
