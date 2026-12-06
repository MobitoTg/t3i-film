# M4 slices 1-3: coefficient-domain JPEG codec, grain, halation, develop hook

Slices 1-2 are host-only. Since slice 3 the codec is in the camera build (`jpegc.o grain.o halation.o develop.o` in `PAYLOAD_OBJS`) behind one test hook, described at the end.

## What exists

| Piece | File |
|---|---|
| Baseline JPEG parser + Huffman decoder/encoder, one MCU at a time | `src/codec/jpegc.{h,c}` |
| Luma grain in the coefficient domain | `src/codec/grain.{h,c}` |
| DC-plane halation (slice 2) | `src/codec/halation.{h,c}` |
| Host CLI: `t3i-jpeg roundtrip FILE...`, `t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N] [--halation S] [--hal-threshold T] [--hal-radius PX]` (halation runs first, then grain; `--strength 0` = halation only) | `tools/t3i-jpeg.c`, `make jpeg-tool` -> `build/host/t3i-jpeg` |
| Tests | `tests/host/test_jpegc.c` (runs in `make test-host`) |

Rules the codec follows: C99 + `string.h` only, no malloc, no float in the per-MCU path (DIGIC 4 has no FPU), streaming, never writes the header. Everything before the entropy data (EXIF, Canon APP markers, DQT, DHT, SOF, SOS) and everything after it (EOI) is copied byte for byte, so the header length and every EXIF/MakerNote offset stay valid. Rejected on purpose: progressive, arithmetic, 12-bit, multi-scan.

Real-file gate: `T3I_JPEG_DIRS="dir1:dir2" make test-host` (unset = skipped). The camera files are never in the repo; output goes to `build/` (gitignored).

## Round-trip result

Decode -> re-encode with no edits reproduces the file **byte for byte** (header, scan, trailer), on all 68 `.JPG` files in the two Luftgekuehlt folders (40 distinct: folder (2) repeats folder 1's files). All are T3i fw 1.0.2, 5184x3456, 4:2:2 (Y 2x1, Cb 1x1, Cr 1x1), no restart markers, Canon's standard Annex-K Huffman tables, padding bits all 1. Because the encoder reuses the file's own tables and Canon's encoder makes the canonical choices (shortest codes, ZRL only before a non-zero, EOB when the tail is zero), no bit differs. The decoder also reports two flags (padding bits not 1, stray bytes before the marker) so a file that would not round-trip is detected rather than silently rewritten; both were 0 on every file.
Synthetic tests cover what Canon's files do not: restart markers (including RSTn wrap), 0xFF byte stuffing, ZRL runs, full-scale values, a value in the last slot (no EOB), partial edge MCUs, truncated data, a wrong RSTn, progressive input and a failing sink.

Limits of the evidence: only one camera model, one firmware, 4:2:2, and no restart markers were seen in real files. Playback on the camera itself is NOT tested (no body access in this slice); header and trailer are identical to Canon's, only the entropy bytes change.

## Grain pass

Per luma 8x8 block, add noise to the quantized coefficients. The DCT is orthonormal, so pixel noise of std `s` is coefficient noise of std `s`; each coefficient gets `round(noise / q_k)`, so Canon's own quantizer limits which frequencies survive. Noise: Irwin-Hall (sum of 4 bytes) from an xorshift32 seeded by `(seed, block x, block y)`: deterministic and independent of processing order, so a resumed run (M5) reproduces the same grain. Midtone weighting from the block's DC (`4p(1-p)`, floor 0.35). `size` low-passes the noise spectrum: 1.0 = as fine as the quantizer allows, 2-3 = clumpier. Chroma is untouched (monochrome grain). Coefficients are clamped to the baseline range (DC +-2047, AC +-1023).

Parameters in pixel-level std: strength 2 subtle, 4 clear (default), 8 heavy.

**File size warning (matters for the card and for playback speed):** noise is incompressible. IMG_2298 (5.05 MB): strength 4, size 1.5 -> 7.57 MB (+50%); strength 8, size 2.5 -> 5.76 MB (+14%). Bigger/clumpier grain costs far fewer bytes than fine grain. Recipes should pick size first, and we may want to cap the highest-frequency coefficients touched (`kmax`).

Output verified with `djpeg -strict` (no warnings) on both samples. Look at (crops at 100%, original | strength 4 size 1.5 | strength 8 size 2.5): `build/codec/compare_orig_a_b.png`; full files `build/codec/grain_a.jpg`, `build/codec/grain_b.jpg` (IMG_2298, seed 7).

## Host cost per full-size image (5184x3456, 5 MB file, desktop CPU)

| | time | peak RSS |
|---|---|---|
| decode + re-encode, byte-compare | 0.13 s | ~16 MB for the tool, mostly the whole input file read into memory plus libc |
| decode + grain + re-encode, write file | 0.22 s | 7.3 MB (5 MB of that is the input buffer) |

Codec state is small and constant: `jc_info` 2.8 KB, decoder 9.6 KB, encoder 4.3 KB, grain 0.3 KB, plus one MCU of coefficients (<= 1.3 KB) and a 1 KB output buffer: about 20 KB, independent of image size.

**What it implies for the ARM:** the work is Huffman-bound (bit I/O and table lookups), not math-bound, so the missing FPU and NEON hurt little. The unmeasured guess is a 50-100x slowdown against a modern desktop core (about 200 MHz, in-order ARM946, small caches), i.e. roughly 10-20 s per image. That fits a background queue (M5), not an inline step. Replace the guess with a body benchmark. Things to change before the port:
1. Input is a whole in-memory buffer today. On the camera, read the file through a small chunked source (the decoder only needs `fill()` to change). Memory is then ~20 KB + I/O chunks.
2. Output already streams through a sink: write to a temp file on the card and rename (M5 needs that anyway).
3. The grain table setup uses `float`/`expf` once per image (soft-float, negligible). Easy to precompute if we want zero float.
4. Not compiled with `arm-none-eabi-gcc` here (not installed on this machine; it lives on the t440). It builds clean with `-std=c99 -pedantic`; the Makefile will need the objects added when M5 uses it.

## Halation: design note (written before slice 2, built as Option A; results below)

Halation is light from bright areas that scatters back through the film base and exposes the emulsion again: a soft, warm (red-orange) glow around bright highlights, radius tens of pixels at 18 MP. Its defining property is that it is large and smooth, which is exactly what survives in the low-frequency part of the DCT.

**Option A (recommended): work on the DC plane, still in the compressed domain.**
1. Pass 1 (streaming decode only): keep each block's DC. That is a 648x432 luma image plus 324x432 Cb and Cr (about 0.8-1.1 MB as int16, half as int8). Also record a per-block highlight hint from the AC energy (DC + sum |AC|) so a small bright specular on a dark block is not averaged away; for the few blocks above threshold, optionally do a real 8x8 IDCT to get the true peak.
2. In memory, on that tiny image: threshold, blur (3 box-blur passes approximate a Gaussian, radius 3-8 blocks = 24-64 px; integer, a few ms-to-100 ms on ARM), tint toward red/orange.
3. Pass 2 (decode again, edit, encode): add the glow to each block's luma DC and to Cb/Cr DC (red = Cr up, Cb down). To avoid an 8x8 staircase, also write the glow's local gradient into the (0,1) and (1,0) AC coefficients of luma from neighbouring glow values (a block-level linear ramp; exact for a linear field).
- Pro: no pixel reconstruction, no generation loss (we never re-quantize pixels), the file size barely changes (a handful of extra bits per touched block), memory is about 1-2 MB, cost is one extra Huffman decode pass (about +0.06 s host, same order as the grain pass), and it shares the pipeline and seeding with grain.
- Con: resolution is one value per 8x8 block (16x8 for chroma in 4:2:2), so the glow cannot hug a thin edge; with large radii that is invisible, but small halos around a streetlamp will be coarser than film's. Added DC steps in slow gradients (sky) can band; the gradient ACs and a 1-LSB dither on the DC deltas are the mitigation, and M4b already lists a banding check. Needs two decode passes (or storing coefficients, 72 MB, which we cannot afford), so about 1.5x the grain-only time.

**Option B: strip-based pixel domain (this is M4b's job).** Full IDCT of strips, blur/screen at full resolution, forward DCT, requantize, encode. Highest fidelity and handles fine halos, but costs a decode, an IDCT, an FDCT and a re-quantization per block with no FPU (likely 3-5x Option A on the ARM), adds generation loss, needs strip buffers for the blur radius (blur window x 5184 x 3 bytes, a few hundred KB to 1 MB), and inflates files because requantizing breaks Canon's zeros.

**Option C: skip the threshold-and-blur, bake a fixed bloom into the recipe tone curve.** Cheap, but it is not halation (no dependence on the actual highlights), so no.

**Recommendation:** build Option A as the next slice's halation spike on the host first, with a pixel-domain reference render (Python/ImageMagick in a tool, not in the repo's code path) to judge visually and to check sky banding; if A looks right, ship it and keep B for M4b only for effects that need pixels (LUT, split tone). The host data-flow (pass 1 DC collect -> blur -> pass 2 edit) also tells us the real on-camera memory need before M5.

## Slice 2 result: DC-plane halation (host spike)

Built as Option A: pass 1 (`hal_analyze`, decode only) keeps one value per 8x8 luma block, the block mean plus half its AC standard deviation, as a "bright excess" above the threshold; three box blurs (integer, ~gaussian, radius in px); pass 2 (`hal_mcu`) adds red-orange light (RGB 1 : 0.35 : 0.05) to luma, Cb and Cr DC plus the glow's slope into the first horizontal and vertical AC, with a hashed 1-level dither on the DC rounding. Parameters: `strength` (glow levels per level of blurred excess, 1.0 = full), `threshold` (luma 0-254, default 200), `radius` (sigma in px, default 24). Deterministic, integer in the per-MCU path, composable with grain (`--halation S --strength G`). Planes: two uint16 of 648x432 = 1.1 MB total; codec state unchanged.

Two things the spike taught us (both fixed, both worth knowing):
1. **Decoders clip each of Y, Cb, Cr to 0-255 after the IDCT**, so luma "headroom" above white does not exist. Adding the glow naively turned white sky orange (luma stuck at 255, chroma still shifted). Fix: model the block's mean RGB, add the glow light, clip per channel, convert back and apply only the resulting change.
2. The DC difference between consecutive blocks must fit 11 bits for the standard tables; large edits crashed the encoder. `jc_enc_mcu` now saturates the DC difference (never touches unedited files) and grain/halation clamp to +-2047.

Reference: `tools/halation-ref.c` (dev only, not shipped, not in any make target): per-pixel luma threshold, the same three-box blur at pixel resolution, same tint, per-channel clip, on the decoded PPM. Run through `djpeg`, compared with the decoded DC output.

| photo (strength 1.0, thr 200, r 24 px) | glow corr. vs ref | mean abs error | file size | time (whole run / pass 1) |
|---|---|---|---|---|
| IMG_2660 dark hall, bright screens | 0.984 | 0.20 levels (17% of mean glow) | 5.99 -> 6.00 MB (+0.2%) | 0.26 s / 0.07 s |
| IMG_2606 chrome rim, smooth gradient body, bright sky | 0.989 | 0.24 (15%) | 4.90 -> 4.91 MB (+0.3%) | 0.22 s / 0.06 s |
| IMG_2601 white overcast sky, bottle, trees | 0.991 | 0.20 (12%) | 5.95 -> 5.95 MB (+0.1%) | 0.24 s / 0.07 s |

Peak RSS 8-9 MB in the host tool (5 MB of it the input file); codec + planes about 1.2 MB. Halation then grain (strength 3, size 1.5) together: 0.30-0.32 s; output is byte-identical on a rerun with the same seed and passes `djpeg -strict`.

Banding / blockiness: the glow's 8-pixel-boundary step ratio (mean |step| at block borders / inside; 1.0 = none) is 1.8-2.1 for the DC version against 1.1-1.2 for the reference, in units of a fraction of a grey level. By eye, IMG_2606 (smooth gradient on the car body, sky corner) shows no bands or steps next to the reference, and IMG_2660 matches closely. Comparison images (900 px wide, original / DC-plane / pixel reference): `build/codec/cmp_2660.jpg`, `cmp_2606.jpg`, `cmp_2601.jpg`.

**Known defect:** along a hard, high-contrast edge next to a bright area (building roof against white sky in IMG_2601) the blocks that straddle the edge cannot separate the already-clipped white pixels from the darker ones, so the edge shows a faint 8-px sawtooth where the glow is a little too strong or too weak. A chroma fade in edge blocks (`EDGE_K`) trades a warm sawtooth for a cool one; neither removes it. At strength 0.5 it is visible only at 200% zoom; at strength 1.0 it can be seen at 100%. It cannot be fixed inside one block's DC/low AC; it is the resolution limit of this method. Also, edge-block behaviour was only checked with libjpeg's decoder; Canon's playback decoder is untested.

### Verdict

**Good enough to ship as the default halation for soft glow (strength up to about 0.6, radius 16-40 px): it matches the pixel reference at 0.98-0.99 correlation, is nearly free in file size, adds about 0.13 s on host (about 1.5 times the grain-only cost, two decode passes, 1.2 MB), and shows no gradient banding.** It is not good enough for strong, edge-hugging halos: those show the 8-px sawtooth on hard edges and need pixel resolution, so keep full-strength halation as an M4b option rather than blocking M5 on it. Before the camera port: chunked input, a body playback check (Canon's decoder with these streams), and a body timing for the second Huffman pass.

## Slice 3: the codec on the camera, and the develop test hook

**Chunked input.** The codec no longer needs the file in memory. `jc_in` is a 16 KB sliding window over a `jc_read` callback (the camera passes `plat_fread` on an open file); the header (EXIF, Canon markers, tables) is copied through to the output as it is parsed, one segment at a time; the scan data is decoded and re-encoded one MCU at a time into a 16 KB output buffer that goes to the sink; the trailer is copied. All state is one `jc_work` (about 50 KB, caller-allocated because the camera task stack is 16 KB). Halation's analysis pass simply opens the file again (the hook reads the source three times: headers, analysis, develop). Still byte-identical on all 68 real files, also when the source hands out 4093 bytes at a time, and in synthetic tests with 1, 3, 7 and 4096-byte reads (every window edge). `libm` is not linked on the camera, so `sqrtf`/`expf` became `fmath.h` (setup only). DC differences are saturated by the encoder, and `plat.h` gained `plat_fopen_r/w`, `plat_fread/fwrite/fclose`, `plat_file_rename`, `plat_subdir_list`.

**Memory on the camera.** Codec 49.6 KB plus one halation plane of 280 KB for an 18 MP image, **330 KB in all**, from Canon's heap through `plat_alloc` on the first run and kept for the session; stack use is about 3 KB (16 KB task stack). If the heap cannot give it, the hook says so and stops before reading or writing anything. Payload size grew from 45 KB to 64 KB; Canon's boot reserves 576 KB for us and we use 76 KB of it (static data included), as the emulator's boot line shows. The first full-size QEMU run found that two 560 KB halation planes did not fit the heap (the hook bailed out cleanly, nothing written). Halation therefore now blurs in place in a single 8-bit plane (0..255 per block, 6 box passes through a 2 KB line buffer); the quality is unchanged (glow correlation with the pixel reference 0.984 / 0.990 / 0.992 on the three test photos at strength 0.6, error 17 / 14 / 12 % of the mean glow, no banding on the gradient crop).

**The hook** (`src/app/develop.c`): the last row of the Trash menu, "Develop newest JPEG (test)". SET on it takes the newest `IMG_nnnn.JPG` (highest DCIM folder, highest number) and writes `T3I_nnnn.JPG` next to it in the same folder: halation 0.6 (threshold 200, radius 24 px) then grain strength 2.0 size 1.5, seeded with the file number so the result is repeatable. It writes `T3I_nnnn.PRT` first and renames it only when the whole file is written and ends in FFD9; an older `T3I_nnnn.JPG` (ours) is replaced at that moment, never `IMG_*`. The original is only opened for reading. Refusals, each leaving the card exactly as it was: SAFE file, same busy guard as property writes (capture, recording, Canon screen, unknown state), no source file, no working memory, not a baseline 3-component JPEG, unreadable or damaged source, write failure (card full or locked; the `.PRT` is deleted), rename failure. LOG.TXT gets: working memory, pass 1 time with card-read time, pass 2 time with card-read and card-write time, total, bytes read and written. Times use the 20-bit microsecond timer accumulated in the I/O wrappers (it wraps every 1.05 s).

Tests: `tests/host/test_develop.c` runs the real `develop.c` on a fake card: the new file, the untouched original, the `.PRT` gone, header byte-identical, result re-decodes; every refusal above including card full at half and at zero bytes, a failing rename, a stale `.PRT`, a truncated source.

**What QEMU proved (and what it cannot).** The camera build with the self-test (`make qemu-build QEMU_SELFTEST=y`, ROM on the t440) ran the hook through the same code path on a card image holding one JPEG: it wrote `T3I_0001.JPG` (the original's md5 unchanged), `djpeg -strict` decodes it, and it is **byte-identical to what the host tool produces for the same file and settings**, which also proves the ARM build computes the same numbers as the host (no float or int64 surprises). QEMU's clock and speed mean nothing for timing.

| QEMU run (camera build, self-test) | working memory | pass 1 | pass 2 | out |
|---|---|---|---|---|
| synthetic 1296x864 baseline 4:2:2, 0.3 MB | 119 KB | 0.17 s | 0.45 s | 0.33 MB |
| synthetic 5184x3456 baseline 4:2:2, 2.0 MB | 329 KB | 1.1 s | 3.7 s | 2.4 MB |

These times come from QEMU's own timer and say nothing about the body; the same two files take 0.02 s and 0.20 s on the host. Both developed files decode with `djpeg -strict`, the originals' md5 is unchanged, and both are byte-identical to the host tool's output for the same settings. The synthetic files are generated (ImageMagick gradient + noise, `cjpeg -sample 2x1`), not Canon files; no photo of mbito's went to the t440. Real-file behaviour of the codec is covered on the host (68 Canon files, byte-identical).

## On-body test checklist (slice 3)

Needs: the sacrificial body, a card with `AUTOEXEC.BIN` from this build, `T3IFILM/` and no `SAFE` file. mbito copies `AUTOEXEC.BIN` himself.

1. Before: in Canon's menu set **Auto power off: Disable** (a develop can take minutes; an auto power-off mid-run is safe for the files but ends the test) and a **full battery**. Set quality to **JPEG L Fine (or RAW+JPEG L)**, 18 MP. Format nothing.
2. Power on. Expect the two LED blinks and the "t3i-film" overlay as before. Shoot **one** photo with a bright spot in it (a window, a lamp, chrome in sun) and wait until the card LED is off.
3. On the card nothing else is needed. Press Trash: the menu opens. Press **Down** until the last row, **Develop newest JPEG (test)**, then **SET**. The status line shows "Working..." and the screen stays still while it runs. Do not press anything else. Note the time it took (stopwatch) until the status reads **Developed: T3I_nnnn.JPG**.
4. If the status shows a refusal instead, write it down and stop: "Not now: Canon is busy" (go back to the shooting screen, wait, try again), "Not enough memory" (this is the finding we need), "No IMG_nnnn.JPG" (wrong folder or RAW only), "Write failed".
5. Press Trash to close the menu. The camera should behave exactly as before: half-press the shutter, take a second photo, check that it saves and the review shows.
6. Open **Canon playback** (PLAY). Step to the new picture. It may not appear at all (Canon only lists files it likes). Write down: does `T3I_nnnn.JPG` show up? If it does, zoom in on the bright spot: you should see a soft warm glow and a fine grain, no stripes, no blocks, no wrong colours.
7. Power off, take the card out (the usual way), and on the PC copy **both** `IMG_nnnn.JPG` and `T3I_nnnn.JPG` and `T3IFILM/LOG.TXT` off it (copy, never move). Do not open anything from the card with an editor that saves in place.
8. PC checks (Forge can do these from the copies): the original is byte-for-byte the file Canon wrote (compare with the copy of the shooting day, or with its CR2's embedded preview if both were kept); `djpeg -strict` decodes the developed file; the timing lines in LOG.TXT (`develop ...`) give pass 1, pass 2, card read, card write, total and the memory.
9. Put the card back, power on again. Expect a normal boot, the overlay, the shooting screen. The developed file must still be on the card and Canon must still shoot normally. Pick Stock or any recipe once to see the menu is unharmed.
10. Power-cycle test: start a develop again (it replaces `T3I_nnnn.JPG`) and **pull the battery about halfway** (a few seconds after SET). Put the battery back, power on: Canon boots stock-normal, the original `IMG_nnnn.JPG` is intact, and there may be a leftover `T3I_nnnn.PRT` that the next develop removes (it is never shown by Canon as a photo). Check the original on the PC again.
11. Send back: LOG.TXT, the two JPEGs, and a line on what playback showed (step 6).

If anything makes the camera hang or misbehave: pull the battery, remove the card, and put the camera back to stock with a card without our files; nothing was written to the camera itself.
