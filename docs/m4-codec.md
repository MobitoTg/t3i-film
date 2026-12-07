# M4 slices 1-4: coefficient-domain JPEG codec, grain, halation, develop hook, speed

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

## Slice 4: speed (same output, about half the instructions)

The first body run (slice 3) took 55-57 s per 18 MP photo: pass 1 15.2-15.7 s (card read 3.0), pass 2 40.1-41.5 s (card read 3.0, card write 3.9-4.1). **The output did not change by a single bit; the same photo, the same settings, the same file.** Proof is below.

**How it was measured.** There is no cycle counter on the body we can read back cheaply, so `tools/bench-arm/run.sh JPEG [CFLAGS]` (t440: ARM toolchain + Docker) builds the codec for the ARM926 with the camera's flags and runs the two passes under `qemu-system-arm -M versatilepb -icount shift=0`. With `-icount shift=0` one emulated instruction takes exactly 1 ns of emulated time, and the program reads that clock from the SP804 timer, so the result is an **instruction count** of each pass, deterministic and independent of how busy the t440 is. It also prints the size and an FNV hash of the developed file. It is a proxy: no cache misses, no multi-cycle multiplies or taken-branch penalties. The proxy is good enough to rank code changes, and it calibrates well against the body: slice-3 code measured 1172 M instructions in pass 1 and 3310 M in pass 2, which against the body's compute time (card I/O taken out: 12.4 s and 33.9 s) is **10.6 and 10.2 ns per instruction** (about 2 cycles per instruction at 200 MHz, the same for both passes).

**Where the time went** (slice-3 code, ARM instructions per 18 MP photo, `IMG_9832.JPG`): pass 1 was dominated by the Huffman decode plus two things done for every luma block: a 63-term energy sum with 64-bit multiplies and a bit-by-bit 64-bit square root. Pass 2 had a division-heavy halation (14 64-bit divisions per MCU, 64-bit variables everywhere), a grain loop that did a 64-bit multiply and a clamp for every one of 64 coefficients, a decoder that called a refill function for almost every coefficient, and an encoder that wrote bits through a function per byte. The blur divided by a variable in every element of six passes.

**What changed** (all in `src/codec`, plus the card layer):

| Change | Where | Effect |
|---|---|---|
| The decoder keeps its bit buffer and read pointer in registers and refills 16 bits inline (the careful byte loop only runs at a `0xFF`, a window edge or the end); table pointers resolved once per component; the lookup table is 8 bits (97 % of Canon's AC codes are at most 8 bits) instead of 9, so four tables take 1 KB of the 8 KB data cache instead of 4 KB | `jpegc.c`, `jpegc.h` | decode |
| Analysis pass has its own decode walk, `jc_dec_mcu_scan`: no coefficients are stored, chroma AC data is only skipped, luma AC energy is added up while decoding (non-zero coefficients only, one `umlal`) | `jpegc.c`, `halation.c` | pass 1 |
| Luma AC energy `e2` is now delivered by the decoder (`jc_info.e2[]`) and used by both passes; nothing sums 63 coefficients any more. The square roots disappeared too: `floor(sqrt(e2)/16) = isqrt(e2 >> 8)`, and a block that cannot reach the threshold is decided by comparing `e2 >> 8` with `need^2` | `halation.c` | both passes |
| Halation per MCU: 32-bit arithmetic with explicit `smull` for the wide products, no 64-bit divisions (`dither + floor` collapsed to one 32-bit floor division, rho by 32-bit divide only where clipping happened, chroma average by shift), and an exact early-out: an MCU whose glow neighbourhood is all zero is left alone | `halation.c` | pass 2 |
| Blur: reciprocal multiply instead of a division per element, edge clamps compiled out of the middle of each line, the excess-to-0..255 mapping through a table | `halation.c` | pass 1 |
| Grain: one multiply for the four-byte noise sum, an exact test that skips the 64-bit product when the result rounds to no change, the tail of coefficients that can never change dropped from the loop, no clamp unless the result left the range | `grain.c` | pass 2 |
| Encoder: bits go to locals without bounds checks (room for a whole block is made once), one `clz` for the category, code and value bits in one write, the end of the block found by 8-coefficient group tests, no per-coefficient function calls | `jpegc.c` | pass 2 |
| Codec compiled `-O2 -mtune=arm946e-s` (the rest of the payload stays `-Os`) | `Makefile` | all |
| Card: read-ahead and write-behind through two 64 KB uncached DMA buffers (16 KB if Canon's heap cannot spare them) instead of a 16 KB request per call. Write errors can now appear at a later `plat_fwrite` or at `plat_fflush` (the develop hook flushes before it checks); the logic is header-only `fio_buf.h`, tested with a fake card | `plat_file.c`, `fio_buf.h`, `develop.c` | I/O |

**Instruction counts** (`IMG_9832.JPG`, the t440 photo; ARM, whole photo; pass 1 / pass 2):

| | pass 1 | pass 2 | total | vs slice 3 |
|---|---|---|---|---|
| slice 3 (before), `-Os` | 1172 M | 3310 M | 4482 M | 1.00 |
| slice 4, `-Os` | 485 M | 1778 M | 2263 M | 0.50 |
| slice 4, `-O2` (what the camera build uses) | **469 M** | **1659 M** | **2128 M** | **0.47** |

Of the 1659 M in pass 2, decode + encode alone are 1109 M and halation + grain 550 M (grain about 500 M of that on a photo with little glow); on a synthetic photo that glows everywhere halation costs about 130 M. In pass 1 the bare decode walk is 427 M and the whole analysis (energy, plane, three blurs) adds about 42 M.

**Estimated body time (an estimate, not a measurement).** Scaling the body's own compute time by the instruction counts, at 10.6 ns (pass 1) and 10.2 ns (pass 2) per instruction: pass 1 compute 12.4 s -> **5.0 s**, pass 2 compute 33.9 s -> **16.9 s**, so about **22 s of compute** (was 46 s). Card time (was 3.0 + 3.0 + 4.0 s) is the open part: if the card is dominated by a fixed cost per 16 KB call, 64 KB requests cut it to roughly a third, if it is bandwidth bound it does not change. That gives **about 25 s (best case) to 32 s (no I/O gain) per photo, against 55-57 s**: a bit over 2x faster, not yet under 20 s. The model ignores cache effects (smaller tables and loops should help a little) and the new `-mtune`. The next body run's LOG.TXT line `card buffers N bytes each` and the card-read/write times show which case it is.

**Host (x86, 18 MP, hook settings, best of 5):** develop 0.288 / 0.308 / 0.308 s -> 0.219 / 0.231 / 0.232 s (IMG_2298 / 2601 / 2660), pass 1 0.063-0.071 -> 0.040-0.046 s; plain round trip 0.140 -> 0.104 s. The x86 gain is small because x86 has fast division and 64-bit arithmetic: the ARM instruction count is what the work was aimed at.

**Proof that nothing changed:**
1. Round trip on the real files: `T3I_JPEG_DIRS=... make test-host` -> 68 Canon files byte-identical, flags 0.
2. Old tool (the slice-3 binary) against the new one on 6 real photos, two settings each (the hook's look, and a heavy one: halation 1.0 / threshold 150 / radius 40 px, grain 5 / 2.5), plus halation-only and grain-only: all 14 outputs have the same md5. 88 more runs on synthetic JPEGs (4:4:4, 4:2:2, 4:2:0, restart markers, tiny, odd sizes, saturated white, noise; four settings each): same md5 or same error.
3. `tests/host/test_codec_fast.c` runs a copy of the old halation code (`ref_halation.h`) and the old grain loop next to the new code on random blocks (three chroma layouts, all quantizer extremes, 1.3 M checks): identical coefficients. It also checks `isqrt32` against `sqrt` (exhaustive to 2^20) and the reciprocal division for every box window.
4. ARM: the same bench run before and after gives the same hash (`fnv=cbb8dec7`, 5 915 632 bytes) for `IMG_9832.JPG`.
5. QEMU, the camera build with the self-test on `IMG_9832.JPG` (copied to a card image as `IMG_0001.JPG`): `T3I_0001.JPG`, 5 914 150 bytes, md5 `a6fe55ef...` = what the new host tool writes = what the OLD host tool writes for the same settings. `djpeg -strict` says nothing, the original's md5 is unchanged. LOG.TXT: working memory 325 544 bytes (codec 45 608, plane 279 936), pass 1 617 ms, pass 2 1835 ms in QEMU's clock (meaningless for the body).

**Not done, and why.** Under 20 s would need another third off the compute. What is left, in order of gain: (1) grain is 25 % of the instructions and is bounded by one random draw per coefficient (the xorshift and the four-byte sum are about 8 instructions, the rest of the loop another 15); a cheaper noise source changes the look, so it needs mbito's eyes, not a decision here. (2) Reading the file twice and decoding it twice is the design (no room for the coefficients): keeping the compressed file in Canon's big shoot memory would remove one card pass (3 s on the body now) but needs a new stub. (3) Bit-copying unchanged chroma blocks instead of decode + encode (about 20 % of the symbols) needs bit-exact DC predictor bookkeeping. (4) Halation's 14 divisions per MCU could use per-image reciprocals (about 80 M on a photo that glows everywhere).

Memory on the camera: codec 45.6 KB (was 49.6 KB), halation plane 280 KB, plus the card buffers 2 x 64 KB and the first 16 KB (never freed; Canon's heap is shared with Canon). If the heap cannot give 64 KB the hook falls back to 32 or 16 KB and the log line says which.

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
11. Send back: LOG.TXT, the two JPEGs, and a line on what playback showed (step 6). Slice 4 adds one LOG line, `card buffers N bytes each`; with it and the card-read/write times we learn whether 64 KB requests helped (see Slice 4).

If anything makes the camera hang or misbehave: pull the battery, remove the card, and put the camera back to stock with a card without our files; nothing was written to the camera itself.

## Decision needed: how developed files are named so Canon playback can show them

**Not built; mbito decides.** Slice 3 writes `T3I_nnnn.JPG` beside `IMG_nnnn.JPG`; on the body Canon's playback did not list it (the file is fine: it decodes on the PC, byte-identical to the host tool). Nothing in this section was checked on a camera except that one observation. Facts and guesses are marked.

**What the rules say (DCF 2.0, CIPA DC-009 / JEITA CP-3461; the 600D follows it).** Pictures live in `DCIM/nnnXXXXX`: a 3-digit folder number 100-999 plus 5 characters from A-Z 0-9 `_`, e.g. `100CANON`. A file is 4 characters from the same set plus a 4-digit number 0001-9999 plus the extension, e.g. `IMG_0001.JPG`. Files that share the number in one folder are **one DCF object** (RAW+JPEG is the standard case); a folder holds up to 9999 objects. A reader may ignore anything that does not fit. Canon itself makes two prefixes: `IMG_` and `_MG_` (Adobe RGB). So `T3I_` is a legal DCF prefix, which means the name alone should not be the reason. (Facts above are from the standard's public description; I could not fetch the standard or the 600D manual from here, so the Canon-specific behaviour below is from memory of how EOS cameras behave and must be tested.)

**Why `T3I_nnnn.JPG` was probably not listed** (three guesses, each testable):
1. *Same number = same DCF object.* `T3I_9835.JPG` has the same number as `IMG_9835.JPG` in the same folder, so Canon's list (keyed by folder + number) may treat it as the same picture and show only one. If this is the cause, no prefix will ever work next to the original.
2. *Stale list.* Canon builds its picture list when the card is mounted and updates it for files the camera itself writes; a file added behind its back may only appear after a power cycle / card-door open. Slice 3's test may not have power-cycled between develop and playback (I do not know).
3. *The prefix.* The 600D has no custom file name feature (I believe), so it has only ever seen `IMG_` and `_MG_` from itself, but it displays other makers' cards (`DSC_`, `100NIKON`), so a foreign prefix alone should be fine.

**Experiment that settles it (about 10 minutes, no firmware; Lady prepares a scratch card with mbito's OK).** Make one developed JPEG on the PC with the host tool from one T3i photo (`t3i-jpeg grain ...`), and copy it to the card as: P1 `DCIM/100CANON/T3I_9990.JPG`, P2 `DCIM/100CANON/_MG_9991.JPG`, P3 `DCIM/100CANON/IMG_9992.JPG` (control: if even this is not listed the test itself is flawed), P4 `DCIM/150T3IFM/T3I_9993.JPG` (separate DCF folder, a later number than the card's), and keep the slice-3 sibling `T3I_nnnn.JPG` next to its `IMG_nnnn.JPG`. Use numbers above the card's highest. Power the camera off, open the card door, power on, Playback: note which ones show. Then take **one photo** and note its folder and number (does Canon now shoot into `150T3IFM`, or jump its numbering after 9992?). Delete the probes afterwards; the camera's counter may stay advanced on that card. Reading: P3 only -> only exact Canon names work; P1 or P2 -> a fresh number in the same folder is enough (guess 1); sibling shows after the power cycle -> it was a stale list (guess 2); P4 shows -> a separate folder works.

**Options**

| | A. Sibling (slice 3) | B. Fresh number, same folder | C. Own DCF folder | D. Outside DCIM |
|---|---|---|---|---|
| Name | `DCIM/100CANON/T3I_9835.JPG` | `DCIM/100CANON/T3I_<free n>.JPG` | `DCIM/150T3IFM/T3I_9835.JPG` | `T3IFILM/DEV/T3I_9835.JPG` |
| Canon playback | not listed (observed once) | listed if guess 1 holds | listed as its own folder if Canon accepts the folder | never |
| Canon's numbering | untouched | **risk**: taking a number Canon will use later; `_FIO_CreateFile` does not check for an existing name (we found that in M3), so a collision could overwrite or double an entry. Safe only for gaps below Canon's highest number, which may not exist | **risk (unverified)**: Canon saves into the highest-numbered folder as far as I remember, so a folder above `100CANON` could receive the next photos; P4 + the shot tells | none |
| Overwriting originals | no | no, if numbers are free | no | no |
| Easy to tell original from developed | adjacent in file lists, same number | poor: developed picture sits at some other number; Canon's info screen shows folder-number, not the prefix | good: its own folder, name visible in Canon's folder selection and in file lists | best: nothing else in the folder |
| PC import (Windows/macOS/Lightroom) | both files imported, sort next to each other | both imported, far apart | whole folder imported; the `T3I_` prefix keeps names from colliding with the originals | not picked up by DCIM importers; copy `T3IFILM/DEV` by hand (Lady's sync can do it) |
| EXIF | the original's, byte for byte (date, Canon file-number tag), so apps group the pair | same | same | same |

**Recommendation: D now, C only if the experiment allows it.** D cannot disturb Canon (no numbering, no folder, no overwrite risk, nothing to remember), keeps the originals and developed files visibly apart, and is a one-line change (another destination directory, same `.PRT` + rename logic). Its price is that Canon cannot show the result: to look at it on the camera we would need our own viewer (a later slice) or the PC. If mbito wants Canon playback, run the experiment first: if P4 shows and the test shot stays in `100CANON`, choose C (a developed copy of each photo in `DCIM/150T3IFM`, `T3I_` names, one folder for everything developed); only if P1/P2 show and P4 does not, consider B, and then only with a number allocator that uses gaps and never moves Canon's counter (probably not worth it). A is out unless the experiment says the stale list was the whole story, in which case it needs nothing but a power cycle.

## Slice 4 body result and fix (m4-body-3)

First body run of 33583eb: IMG_9838 developed in 24.5 s (pass 1 6.3 s, pass 2 18.2 s, card read 1.6 s, write 1.1 s; byte-identical to the host), but the first develop after boot (IMG_9837) failed its end check, `codec rc=0 flags=3`: pass 2 decoded without error yet saw bad padding/stray bytes, so the card delivered different bytes than in pass 1 (the host decodes the same file cleanly). The cause was **not found**; the 64 KB reads are the new variable (writes cannot change what the decoder reads). There is no asynchronous read-ahead in the code (fio_buf is synchronous), so the suspects are the card/DMA behaviour with 64 KB requests into the uncached buffer. Fix: reads go to the card in 16 KB pieces again (the size proven on the body in slice 3); write-behind stays at 64 KB; a failed end check with a clean decode (rc=0, flags!=0) is retried once automatically; the LOG now carries `scan_in`, `out`, `tail` and the source offset of the last read. If a retry shows up in a future log, the read path is still suspect.

## Decision (2026-12-06, mbito): Option D

On the body a power cycle confirmed that Canon playback does not list `T3I_` files in `100CANON` (so Option A is out). Developed files now go to **`B:/T3IFILM/DEV/T3I_nnnn.JPG`**, outside DCIM; the folder is created if missing (checked first: Canon's mkdir duplicates an existing entry), same `.PRT` + rename write, status line still `Developed: T3I_nnnn.JPG`. Nothing in DCIM is written. Existing `T3I_` files in `100CANON` from earlier runs are left alone. Option C (own DCF folder, `DCIM/150T3IFM`) stays a possible later experiment (see the probe list above).
