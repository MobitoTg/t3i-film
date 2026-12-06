# M4 slice 1: coefficient-domain JPEG codec, grain, halation design

Host-only. Nothing here is linked into the camera build yet (`src/codec/` is not in `PAYLOAD_OBJS`).

## What exists

| Piece | File |
|---|---|
| Baseline JPEG parser + Huffman decoder/encoder, one MCU at a time | `src/codec/jpegc.{h,c}` |
| Luma grain in the coefficient domain | `src/codec/grain.{h,c}` |
| Host CLI: `t3i-jpeg roundtrip FILE...`, `t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N]` | `tools/t3i-jpeg.c`, `make jpeg-tool` -> `build/host/t3i-jpeg` |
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

## Halation: design note (not built) for Ada/Lady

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
