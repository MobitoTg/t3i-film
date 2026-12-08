# t3i-film: technical architecture and build plan

Author: Ada (tech lead). Date: 2026-12-01, colour pipeline revised 2026-12-02. Status: proposal, needs the decisions in section 12.
Inputs: `README.md` (requirements and the 2026-12-01 23:52 decisions). The product side is in `docs/vision.md` (Juno), which was written in parallel and not read for this doc.

---

## 0. Recommendation in brief

- **Base:** start from Magic Lantern's `minimal/hello-world` target for the 600D. It gives us ML's boot loader, the 600D 1.0.2 stub addresses, and the DryOS headers, but none of ML's features. Every feature is ours, written behind our own platform layer (`plat_*`). The consequence is that the binary is GPLv2. That costs nothing while it stays private, and it matters only if mbito ever hands the binary to anyone. This goes beyond the README's line "only borrowed piece: the bootflag installer", so mbito has to sign off on it (D1).
- **Color (revised 2026-12-02, section 5):** a layered pipeline.
  1. **DIGIC hardware does the heavy lifting.** It applies the stock controls plus **our own generated Picture Style blobs**: film tone curves and up to 100 hue/saturation/luminosity shifts. This costs zero lag and shows in live view and video.
  2. **A background "darkroom" CPU pass on the JPEG only.** It always adds grain and halation (5-15 s per image). Recipes that need more get an optional residual 3D-LUT and split-tone "finish" (35-70 s per image).
  3. **The RAW is never touched.** It can be developed with the same recipe on the PC later. We do not develop RAW in camera (1-3 min per image).

  Loading our own styles from the card has no public precedent and needs a reverse-engineering spike (S1). The fallback is EOS Utility over USB, with three slots.
- **Safety:** the only persistent change to the camera is the bootflag, set once on the sacrificial body. We never write flash. Every property write goes through a whitelist with length and range checks. mbito's own T3i never runs any installer.

---

## 1. Goal and constraints

| | |
|---|---|
| Goal | Add-on code for the EOS 600D / Rebel T3i that loads from SD alongside Canon DryOS. It adds film recipes, grain and halation, a film-camera shooting screen and recipe files on the card. |
| Must keep working | All exposure modes (Av, Tv, M and the rest), built-in and hot-shoe flash, the 10 s and 2 s self-timer, video recording. |
| Dropped (2026-12-01 23:52) | Roll mode, frame counters, frame limits. Shooting is unlimited up to card capacity. |
| Defaults (Lady, pending mbito) | RAW+JPEG. Grain is applied to the JPEG only, and the CR2 is never modified. Recipe color carries into video natively, with no grain on video. |
| Hardware | ARM946E-S (ARMv5TE, no FPU, no MMU, single core). 256 MB RAM. 720x480 3:2 LCD. 8-bit indexed bitmap overlay. Buttons only. |
| Firmware | ML supports only the **600D firmware 1.0.2**. Canon later released 1.0.3, so the KEH body's version must be checked (D3). |
| Card | SanDisk 32 GB SDHC, FAT32. DryOS file I/O assumes **8.3 upper-case names**. |
| Safety | No flash or ROM writes. Root, sudo and anything else that needs a password are steps for mbito. mbito's T3i is never touched. |

---

## 2. Current state (verified 2026-12-01)

### Repo
- `~/repos/t3i-film` holds only `README.md` and `docs/`. There is no code yet.

### Magic Lantern project
- **The project is alive.** It came back in June 2025 under a new core team led by names_are_hard (sources [1][2]). The canonical repo is now `github.com/reticulatedpines/magiclantern_simplified`, default branch `dev`, GPL-2.0. Commits were still landing in Oct 2026, for example "1300D: initial support" on 2026-10-04 [3].
- **The 600D is a maintained platform.** `platform/600D.102/` sits in the active list, not in `unmaintained/`. It contains `stubs.S`, `consts.h`, `gui.h`, `internals.h`, `features.h` and a prebuilt `ML-SETUP.FIR` [3].
- **The minimal target fits our needs.** `minimal/hello-world/minimal.c` is about 200 lines. It boots, waits for the bitmap VRAM, blinks the card LED and draws text. It still links ML's boot objects (`boot-d45-ch.o`, `reboot.c`), `dryos.h`, `bmp.h` and `font_direct`. It also contains a commented-out 16 MB ROM dumper [3].
- **ML has an LLM policy.** `LLM_POLICY.md` asks contributors to disclose LLM use and refuses large LLM-generated contributions [3]. We are not contributing upstream, so it does not bind us. If we ever ask ML developers for help, we must say an AI team wrote the code.

### QEMU (qemu-eos)
- **The supported branch is `qemu-eos-v4.2.1`** of `reticulatedpines/qemu-eos`. Its last commit is from Feb 2025 [4]. It builds with `configure --target-list=arm-softmmu --enable-plugins`, and is driven by `magiclantern/run_qemu.py`. A Docker builder, `build_qemu_docker.py`, is included.
- **The 600D model entry exists:** DIGIC 4, `ram_size 0x10000000` (256 MB) [4].
- **Emulated for the 600D** (evidence: the v4.2.1 source and ML forum history [5][6]):
  - DryOS boots to the Canon GUI, and Canon menus can be navigated, including a fix for the 600D's two Q-button codes.
  - SD card emulation can load `autoexec.bin` from a bootable image.
  - The bitmap overlay displays with its 256-entry, 8-bit YUV+opacity palette. This is `eos_handle_display`, registers `0xC0F14400-0x7FC` and `0x800-0xBFC`.
  - Properties come from the ROM dump.
  - Keyboard input maps to the camera buttons.
- **Not emulated, or not reliable:**
  - Live view: no real sensor or LV pipeline.
  - Real photo capture to a JPEG on the card. JPCORE (`JP51`) registers are only logged. The engine has a full-res raw capture test that feeds in a DNG from `VRAM/PH-QR/RAW-000.DNG` through dcraw, but there is no evidence it produces a Canon JPEG on the 600D.
  - Autofocus, half-shutter behaviour, flash, audio and video recording.
  - The ML forum lists "photo capture, autofocus, half-shutter and LiveView tests" as excluded from emulator test runs.
- **No 600D-specific test expectations ship** (`expected_test_output/` has 100D, 500D, 50D, 5D3, 60D and 700D only). The 600D is "boots and navigates" quality, not a regression-tested target.
- **QEMU needs a ROM dump from a real camera** (ROM0 and ROM1). We cannot download one, because it is Canon's copyrighted code. **QEMU therefore cannot start until the sacrificial body is in hand and dumped.** The README's "develop in QEMU before hardware arrives" only holds for host-side work (toolchain, JPEG engine, recipe parser).

### 600D facts from ML's platform files [3]
- `autoexec.bin` loads at `0x800000`. ML relocates to `RESTARTSTART 0xC70100`, the main firmware sits at `0xFF010000`, and the firmware signature is `0x27fc03de` (1.0.2).
- **Bitmap VRAM:** a 960x540 buffer whose visible LCD window is 720x480 at offset (+120, +30). ML clamps drawing to x -120..840 and y -30..510.
- **Palette:** `LCD_Palette` at `0x1C36C`, 256 hardware entries in two banks. Each entry is 32 bits: a 2-bit opacity code (3 opaque, 1 semi-transparent, 0 transparent), then Y, U, V. Canon's GUI uses indices 0-79 (see section 9).
- **Button codes** (`gui.h`):

  | Input | Code |
  |---|---|
  | Wheel | 0-3 |
  | SET press / release | 4 / 5 |
  | MENU | 6 |
  | INFO | 7 |
  | DISP press / release | 8 / 9 |
  | PLAY | 0xB |
  | Trash | 0xD |
  | Q | 0x13, plus 0x1C in LV |
  | Arrow press / release | 0x23-0x2A |
  | ISO | 0x33 |
  | Half-shutter | 0x48 |
  | Zoom | 0xE-0x11 |

- **Memory:** `SRM_BUFFER_SIZE 0x1F68000` (about 32 MB per capture buffer). `MALLOC_STRUCT_ADDR 0x172c8`.
- **Config flags:**
  - `CONFIG_PROP_REQUEST_CHANGE` is enabled, with ML's own comment: "Properties are persistent (saved in NVRAM) => a mistake can cause permanent damage."
  - `CONFIG_FIO_RENAMEFILE_WORKS` is set, which gives us atomic rename.
  - `CONFIG_VARIANGLE_DISPLAY` and `CONFIG_3_2_SCREEN` are set.
- **Canon ROM font** (`BFNT_*` at `0xff89477c`) exists, but that is Canon's typeface (see section 9).

### How ML boots, from ML's developer guide [3]
- **Camera bootflag.** This is a flag in camera flash, set once by `ML-SETUP.FIR` through Canon's firmware-update menu. It is ML's only direct persistent change.
- **Card bootable.** The strings `EOS_DEVELOP` at `0x47` and `BOOTDISK` at `0x5C` go into the FAT32 boot sector (`0x2B` / `0x40` on FAT16). This can be done from the PC.
- **Boot outcomes:**
  - Bootflag set and card not bootable: normal Canon boot.
  - Card bootable but no `autoexec.bin`: deliberate hang until the battery is pulled.
  - Card bootable and `autoexec.bin` present: loaded at `0x800000` and run.
- **The loader checks the firmware signature.** On a mismatch it blinks the LED and halts. It then copies the payload above DryOS's heap, patches a RAM copy of Canon's init code to shrink the OS memory region and add our init hook, and jumps into it.

---

## 3. Key decision: write from scratch or start from ML's minimal base

### Options

| | A. Pure from scratch | B. ML minimal as base, our code above a platform layer (**recommended**) | C. Our code as an ML module |
|---|---|---|---|
| What we reuse | Nothing but `ML-SETUP.FIR`. We take ML's published facts (addresses, register maps) as reference only. | `reboot.c`, `boot-d45-ch.c`, `entry.S`, `stubs.S` for 600D.102, `dryos.h`, linker script, Makefiles. No ML features: no `menu.c`, modules, ML GUI, Lua or fonts. | Full ML core plus our module. |
| Work to M1 | **L+**. Write the loader, cache-hack init patch, relocation and memory carve-out. Find about 40 stubs in Ghidra on the ROM dump. Every mistake means a battery pull. | **S-M**. The hello world already works on 600D builds. | S, but it ships all of ML. |
| Risk | Highest. Boot code is where hangs happen, and we would be re-learning ML's 2010-2014 lessons. | Low. The code is in active use on 600D bodies today. | Low technically. |
| Meets "build our own, not ML's features" | Fully. | Yes for features. It goes beyond "only the installer" for infrastructure. | No. |
| License | Ours, any license. | **GPLv2 for the whole binary.** | GPLv2, and the product is visibly ML. |
| Updates | Ours to maintain. | Can pull upstream stub fixes. | Tied to ML releases. |

### Recommendation: B, with a hard platform boundary

- **Use the ML base only where it carries no product value.** The boot code and stub addresses are plumbing with no product value and the highest risk. Every visible behaviour (recipes, grain, darkroom, UI, fonts, art) is ours, so mbito's "our own, not ML's features" intent holds.
- **Contain the ML code.** All ML-derived code lives in `platform/` and `vendor/ml/`, behind `src/plat/plat.h`. Our feature code includes only `plat.h`, never `dryos.h`. If licensing ever matters, we can replace `plat/` with a clean-room loader (option A) later without touching features. That keeps the decision reversible.
- **GPLv2 implications for mbito:**
  1. **Private use** (his own sacrificial body): no obligations.
  2. **Giving the binary to anyone, or posting it:** the complete corresponding source must go with it under GPLv2. It cannot be sold closed-source.
  3. **Recipe files, fonts and UI art** are separate works when loaded from the card as data. They can keep their own license. If they are compiled into `autoexec.bin`, they are distributed with it, so their licenses must permit that (pick fonts with OFL or similar).
  4. **Keep attribution:** ML's COPYING file and file headers stay in `vendor/ml/`.
- **If mbito refuses B:** use A, and add about +1 L to M1 plus an extra hardware-only debugging loop. In A, ML's addresses are still used as facts to check against our own disassembly. We copy no ML source text.

---

## 4. Architecture

```
SD card (FAT32, bootable bytes)          Camera RAM (DryOS)
├── AUTOEXEC.BIN  ──load @0x800000──▶  [plat: ML boot] → relocate @0xC70100 → patch init → DryOS boots
├── T3IFILM/                                           │
│   ├── RECIPES/*.RCP  (text)                          ▼
│   ├── STATE.CFG      (selected recipe, settings)   our init hook (boot_post_init_task)
│   ├── QUEUE.DAT      (darkroom queue)                ├── task "tf_ui"    prio 0x1F  : events → UI state → draw
│   ├── LOG.TXT        (rotating, 64 KB)               ├── task "tf_props" (prop slave cbr) : capture + settings watch
│   ├── NEG/           (optional originals)            └── task "tf_dark"  prio 0x1F  : grain/halation worker
│   └── SAFE           (if present: load nothing)
└── DCIM/1xxCANON/IMG_nnnn.JPG + .CR2  (Canon writes; we rewrite the JPG only)
```

### 4.1 Loading
- The bootflag is set once by `ML-SETUP.FIR` (Canon menu > Firmware update), on the sacrificial body only.
- The card is made bootable on the PC by `tools/make-bootable.sh`. It writes the two strings into the FAT32 VBR of the card's partition, not the MBR. It runs on a card image or the device, and needs root only when writing to a raw block device, so that step belongs to mbito.
- The ML boot code checks the firmware signature and hangs safely on a mismatch. It reserves memory and calls our `boot_post_init_task()`.
- **Safe mode:**
  - If `T3IFILM/SAFE` exists, our init creates no tasks and leaves the camera stock.
  - The universal fallback is to pull the battery and boot with any non-bootable card.

### 4.2 Hooking into DryOS
- **Tasks:** created with `task_create(name, prio, stack, fn, arg)`. In DryOS a lower number means a higher priority. Canon's GUI task runs around 0x10-0x1A. Our worker runs at 0x1F, the lowest practical priority.
- **Properties:**
  - Observe with `prop_register_slave(ids[], n, cbr, ctx, token_cbr)`, our own implementation of ML's `PROP_HANDLER` idea.
  - Read with `prop_get_value`.
  - Write only through `plat_prop_set()` (section 7).
- **Events (buttons):**
  - On DIGIC 4, Canon's `gui_main_task` reads `gui_main_struct.msg_queue` and dispatches through a function table (`GMT_FUNCTABLE 0xff56dccc`, 7 entries).
  - ML replaces the task at boot with a copy that calls its button handler first. Our `plat` does the same: our handler returns *consume* or *pass*.
  - Rule: when our UI is closed we pass everything except the one button we claim to open it (D5: Trash, 0xD, and only where drawing is allowed; elsewhere Canon gets it). While open we own every user button: only Trash closes the menu (MENU is a consumed no-op while open, and still Canon's when we are closed), Up/Down move the selection, and every other user button (press and release: Left, Right, SET, Q, INFO, DISP, ISO, PLAY, zoom, Av, main dial) is consumed and does nothing, so Canon cannot open its own dialogs over us. The 600D numbers button events from 0 up to the shutter, so the rule is: codes below 0x48 are user buttons; 0x48 and up (half shutter 0x48/0x49, full shutter 0x4A/0x4B, 0x61 OLC refresh, power/card-door/slot commands) always pass. A full-shutter press while open also closes the menu without restoring the old screen, so Canon's review shows. Unknown Av code: if Av turns out to send a code of 0x48 or higher it leaks to Canon (the log records every passed code while open). Implemented in M2 slice 2: `plat_gui.c` swaps in `tf_gui_main_task` through a task-dispatch hook (ML's init.c mechanism; stubs `task_dispatch_hook`, `gui_main_task`, `gui_main_struct`, `gui_init_end`, `msg_queue_receive`, `task_trampoline`), the callback is `tf_ui_button` in `src/app/ui.c`, and the decision runs in the gui task while all logging and drawing happen in `tf_ui`. The 600D has no Trash release event. With `T3IFILM/SAFE` the replaced task still runs but no callback is registered, so every event passes (the swap happens before the card is readable).
  - The shutter is never consumed. Half-shutter (0x48) is observed only.
- **Timers:** `msleep` is the minimum delay (20 ms, `MIN_MSLEEP`). Redraw scheduling uses a 100 ms tick in `tf_ui`.

### 4.3 Drawing over live view and the info screen
- We write palette indices straight into Canon's bitmap VRAM (`bmp_vram_info[1].vram2`, a 960x540 buffer) inside the visible 720x480 window. `plat_bmp_put()` clips to the hard limits. The minimal example shows that out-of-range writes corrupt memory.
- **Two shooting surfaces:**
  1. **Viewfinder shooting (the main film-camera case).** The LCD shows Canon's shooting-info screen. That screen is all bitmap, so we can cover it fully with an opaque "film camera" screen. We redraw after any change to the relevant exposure or recipe properties, and after Canon GUI events that repaint it.
  2. **Live view.** The overlay is drawn over the YUV live image. Canon's own LV overlays (bottom bar, AF box and so on) share the same buffer.
- **Flicker control:**
  - Draw into an off-screen 720x480 byte buffer, then copy the dirty rectangles into VRAM. Implemented in M2 slice 2 (`ui.c`; `plat_bmp_blit` clips to the visible window and skips buffer pixels of 0 so the overlay leaves Canon's pixels alone). The 345,600-byte buffer comes from Canon's heap (`_AllocateMemory`): ML's own region is only about 60 KB, so a static array would overrun it. The save-under (whole 720x480 screen) exists because Canon does not repaint its shooting screen by itself.
  - Redraw on Canon's refresh events (`GMT_LOCAL_DIALOG_REFRESH_LV 0x34`, `GMT_OLC_INFO_CHANGED 0x61`).
  - While a Canon dialog (MENU, Q, PLAY, review) is active, or the display is off, our overlay stays hidden. Implemented in M2 slice 1 (`plat_gui.c`, `tf_should_draw` in `src/app/main.c`), with ML's own signals on the 600D: `PROP_GUI_STATE 0x80020000` (a property slave), `CURRENT_GUI_MODE` (`*(int*)0x3ef4`) and `DISPLAY_IS_ON` (`DISPLAY_STATEOBJ` at 0x2480, `current_state != 0`). We draw only when gui_state is 0, gui mode is 0 and the display is on; `tf_ui` polls every 100 ms.
  - ML's `canon_gui_disable_front_buffer()` / `WINSYS_BMP_DIRTY_BIT_NEG (0xad80+0x2C)` trick redirects Canon's drawing while ML's menu is open. We implement our own equivalent (M2 slice 3): `plat_canon_bmp_suppress()` in `plat_gui.c` writes 1/0 to `WINSYS_BMP_DIRTY_BIT_NEG` (RAM 0xADAC), as ML's `dialog_test.c` does but without its BMP lock; no new stubs. `ui.c` pairs every suppress with an unsuppress on all close paths (Trash, Canon taking the screen, full shutter). The full-screen menu also saves Canon's whole VRAM on open and writes it back on close: no forced Canon repaint is known on the 600D yet (ML's `redraw()` only repaints ML). The menu consumes Up/Down (press and release) while open.

### 4.4 Capture notification
- **Watch:** `PROP_FILE_NUMBER 0x02010002`, `PROP_FOLDER_NUMBER 0x02010000`, and `PROP_LAST_JOB_STATE 0x80030012` (8 = writing, 0 = idle).
- **Path:** each file-number increment means a new image, at `DCIM/<folder>CANON/IMG_<nnnn>.JPG`. Bursts are handled because each increment is queued.
- **Queueing:** when the job state returns to idle, we stat the JPG (it exists in RAW+JPEG and JPEG modes) and append it to `QUEUE.DAT`. There is no shutter hook and no change to the capture path, so flash, self-timer and exposure modes are untouched.
- **Video:** in movie mode (`PROP_SHOOTING_MODE` / `PROP_MVR_REC`) nothing is queued. MOV files are ignored.

---

## 5. Color pipeline: film emulation in layers (revised 2026-12-02)

mbito's challenge is that Canon's stock controls (Picture Style sliders at ±4, WB shift at ±9) cannot reproduce high-end film looks. He is right. They change global contrast, saturation and hue, but cannot express:
- a film tone curve (toe and shoulder);
- per-hue shifts (for example, greens toward olive, skin toward warm, blues toward cyan);
- split toning (cool shadows, warm highlights);
- cross-channel behaviour.

**The design principle:** do the big moves in the DIGIC hardware, which works before 8-bit rounding, has zero lag and shows in live view and video. Only the parts hardware cannot do go to the CPU, and only as small residual corrections, so 8-bit banding stays invisible.

### 5.1 The three options evaluated

#### Option 1: custom Picture Style files in User Def 1-3 (DIGIC hardware)

**What a style can hold** (Canon PSE manual [8]):
- an RGB tone curve of up to 10 points;
- a luminosity curve;
- six-colour-axis adjustments;
- up to **100 "specific colours"**, each with its own hue, saturation and luminosity shift;
- the base sharpness, contrast, saturation and tone sliders.

PF2 files cannot store the RGB tone curve or the six-axis edits; only PF3 can. That is enough to express most of a film stock's colour response, but not grain, halation or a full 3D LUT.

**Evidence that it works on the 600D:**
- Technicolor CineStyle, a PF2 file, was widely installed on the T3i/600D through **EOS Utility 2.10 or later** with the mode dial on M. It works for stills and video [9].
- Canon's PTP property map (libgphoto2) exposes `PictureStyleUserSet1..3` (`0xD160-62`) and `PictureStyleParam1..3` (`0xD170-72`). These are the likely carriers EOS Utility writes over USB [10].

**Can our code load a style from the card itself?**
- **No public implementation exists.** I found nothing in ML's source or forum, nor elsewhere, that loads PF2/PF3 files from the card. ML only touches the base style and slider properties (`PROP_PICSTYLE_OF_USERDEFn`, `PROP_PICSTYLE_SETTINGS_*`) [3].
- **Canon's supported path is EOS Utility over USB** (2.x for this body; whether EU3 supports the 600D is unverified). EOS Utility runs on Windows or macOS only.
- **It is feasible in principle.** Whatever EOS Utility sends ends up in a DryOS property that persists in NVRAM. If we identify that property and its blob format on the ROM dump and on the body, our code could write it from the card. That would remove the three-slot limit: each recipe could carry its own style, swapped in when the recipe is selected.

**Is the format documented?**
- **No.** Canon documents PF2/PF3 only at the user level.
- An ML forum thread (2015-16) reports partial reverse engineering [11]:
  - PF3 is XOR-obfuscated except for the first 12 bytes, possibly with a 512-byte period.
  - The tone-curve blocks are protected by a checksum that someone re-computed with a Java tool.
  - PF3 has an "editing lock" byte.
- A 2025-26 community catalogue mentions internal tags such as `0x40001023` for selective-colour tables [12]. That is low-confidence evidence, from a README rather than a specification.
- **Conclusion: generating our own styles means reverse engineering.** The cheaper target is probably the **camera-side blob**, not the PF2/PF3 file, because the camera-side format is what we must write anyway. (Spike S1 below.)

**Persistence and brick risk:**
- The style blob persists in NVRAM, like any Canon property.
- **Expected failure:** a malformed blob gives wrong colours.
- **Worst case:** the image pipeline asserts on every LV start or capture, which means an ERR loop.
- **Recovery is unverified.** Canon's "Clear all camera settings" may or may not reset registered user styles, and re-registering a known-good style over USB is the second way out.
- **Mitigations:**
  - Only write blobs whose structure and checksum we validate.
  - The first test is a byte-identical round trip: read the existing blob and write it back unchanged.
  - Then change only fields we understand.
  - Sacrificial body only.
  - QEMU can store the property but cannot run the image pipeline, so QEMU will not catch pipeline crashes.

**Assessment:**

| Quality | Speed | Risk | Size |
|---|---|---|---|
| High for colour and tone, at hardware precision | Zero lag | Medium: NVRAM persistence, undocumented format | L (S1 spike) + M (loader) |

#### Option 2: our own full colour pass in the darkroom (CPU, pixel domain, JPEG only)

**Pipeline, run in strips of 16 lines:**
1. Huffman decode and IDCT to YCbCr 4:2:2.
2. Convert to RGB.
3. Apply a **3D LUT**: 17³ or 33³ entries, int16, tetrahedral interpolation, about 210 KB at 33³.
4. Apply per-channel curves and split toning (both can be folded into the LUT).
5. Apply halation in the pixel domain: a ¼-scale highlight mask, blurred, then upsampled and added.
6. Apply grain in the pixel domain (better shaped than in the DCT domain).
7. Convert back to YCbCr, FDCT, and quantize with **Canon's own DQT tables**.
8. Huffman-encode, with all APP/EXIF segments kept.

**Time per 18 MP L-fine image** (estimates, assuming about 200 MHz):

| Step | Cycles per pixel | Total |
|---|---|---|
| Decode | about 80-120 | - |
| Encode | about 100-150 | - |
| LUT | about 40-60 | - |
| Grain and halation | about 20-40 | - |
| **Total** | **about 250-370** | **about 4.5-6.5 G cycles, or 25-35 s CPU** |

Memory stalls and yielding to the camera should put real wall-clock time at **about 35-70 s per image**. That is 4-6x the DCT-only grain pass (5-15 s). Working memory is **about 1.5 MB**.

**Quality loss:**
- One extra JPEG generation at Canon's own quantization tables is small; edges show minor ringing at about 1:1 view.
- The real limit is **8-bit 4:2:2 input**. Strong curves applied after Canon's 8-bit rounding cause banding in skies and gradients.
- Highlights Canon already clipped cannot be rolled off into a film shoulder.

So Option 2 should only carry **residual** corrections on top of a good hardware base (Option 1), never the whole look.

**Can we drive the DIGIC JPEG encoder (JPCORE) ourselves?**
- The hardware exists: `JP51` handles JPEG and lossless compression, and is mapped in qemu-eos [4].
- Canon uses it internally for captures, playback decoding, and the small live-view JPEG streamed over USB (`GetJpegBufForLV`, commented-out stub in the 600D's `stubs.S`) [3].
- **No public documentation or ML API** exists for encoding an arbitrary full-resolution buffer. ML's silent pictures save YUV or DNG, not JPEG, which is good evidence nobody solved this.
- A spike could save about 40 % of Option 2's time. It is uncertain, and its failure mode is hangs, not bricks.
- **Not on the plan of record.** At most, a time-boxed spike after M4b.

**Assessment:**

| Quality | Speed | Risk | Size |
|---|---|---|---|
| Arbitrary looks (3D LUT, split tone), limited by 8-bit input | 35-70 s per image, background | Low: only touches JPEGs, atomic writes | L |

#### Option 3: developing from RAW in camera

**Pipeline:**
1. Decode the CR2's lossless JPEG (14-bit, about 22-25 MB per file): about 40-60 cycles per sample.
2. Black level, WB and demosaic. A cheap bilinear or edge-aware demosaic costs about 60-200 cycles per pixel.
3. Camera-to-film matrix, film curve and 3D LUT: about 60-80 cycles per pixel.
4. Grain and halation.
5. JPEG encode: about 100-150 cycles per pixel.

**Time:** about 6-10 G cycles, which is **about 1-2 min per image** in the best case. Realistically 2-3 min with card I/O for 25 MB in and yielding. Strip processing keeps memory to a few MB.

**Benefits:**
- Real highlight headroom (about 1-2 stops above the JPEG clip), which gives a true film shoulder.
- 14-bit precision, so no banding.

**Costs:**
- A 1,000-shot card becomes about 30-50 hours of background CPU and significant battery.
- The demosaic quality we can afford on this CPU is below Canon's own.

ML's precedent: heavy RAW work (Dual ISO via cr2hdr, MLV processing) runs on the PC, not in camera [3].

**Assessment:**

| Quality | Speed | Risk | Size |
|---|---|---|---|
| Best possible tone, but weaker demosaic | 1-3 min per image | Low for the camera; battery and backlog are the problem | L+ |

**Not recommended in camera.** The CR2 stays untouched, so the same recipe can be developed at full quality later on the PC (Layer 3).

### 5.2 Recommended layered pipeline

| Layer | What | Where | Lag | Status |
|---|---|---|---|---|
| **L1a native controls** | Base style, contrast, saturation, tone, sharpness, WB, WB shift, ALO/HTP; Monochrome filter and toning for B&W | DIGIC hardware, via whitelisted properties | 0 | Plan of record (M3) |
| **L1b custom film styles** | Our generated style blobs: tone curve plus up to 100 specific colours per film family | DIGIC hardware | 0 | Plan of record, gated on spike S1 (M3b/M3c) |
| **L2a grain and halation** | DCT-domain pass | CPU darkroom | 5-15 s background | Plan of record (M4) |
| **L2b colour finish** (per recipe, optional) | Residual 3D LUT, split toning, highlight tint. When on, grain and halation run in the same pixel-domain pass. | CPU darkroom | 35-70 s background | Plan of record (M4b) |
| **L3 RAW develop** | Same recipe applied to the CR2 at full quality | PC tool, later (`tools/develop`, exporting a `.cube` plus grain); darktable is an option | n/a | Later |

**How a recipe uses the layers:**
- A recipe = a film-family style (L1b) + slider and WB settings (L1a) + grain and halation (L2a) + an optional finishing LUT (L2b).
- With only three slots, before card loading works, the slots hold three **film families**, for example colour negative, slide and cine. Individual stocks differ through L1a and L2b. B&W uses Canon's Monochrome style and needs no slot.
- Once in-camera loading (M3c) works, each recipe carries its own style and the slot limit is gone.
- **Recipe authoring:** recipes are authored on the PC as one source (`.RCP` plus a reference `.cube`). Our tools compile them into:
  - the L1b style blob (fitting the curve and specific colours to the reference LUT);
  - the L2b residual LUT (what the style could not express).

  The L2b residual LUT stays small, so 8-bit artefacts stay small.

#### L1a property map (whitelist for `plat_prop_set`)

Corrected for the 600D during M3 against Magic Lantern's `property.h` and `picstyle.c` (the first draft of this table used the DIGIC 8 picture-style IDs). Code: `src/plat/propguard.c`.

| Field | Property | Encoding / range (600D) | M3 |
|---|---|---|---|
| Style select | `PROP_PICTURE_STYLE 0x80000028`, len 4 | `0x81` Standard, `82` Portrait, `83` Landscape, `84` Neutral, `85` Faithful, `86` Monochrome; User Def `0x21-23` (restore only) | written |
| Contrast, saturation, tone, sharpness | `PROP_PICSTYLE_SETTINGS_*` = `0x02060001-06` (Standard, Portrait, Landscape, Neutral, Faithful, Monochrome), len `0x18` | int32 words: contrast, sharpness, saturation, tone (-4..+4; sharpness 0..7), then two words we never change (checked equal to Canon's before a write) | written |
| WB | `PROP_WB_MODE_PH 0x8000000D`, `PROP_WB_KELVIN_PH 0x8000000E`, and the LV pair `PROP_WB_MODE_LV 0x80050018`, `PROP_WB_KELVIN_LV 0x80050019`, all len 4 | mode 0 auto, 1 sun, 2 cloud, 3 tungsten, 4 fluorescent, 5 flash, 8 shade, 9 kelvin (6 custom restore only); 2500-10000 K | written (ML always writes the LV and PH pairs together, `lens_set_kelvin`) |
| WB shift | `PROP_WBS_GM 0x80000010`, `PROP_WBS_BA 0x80000011`, len 4 | signed byte in the low byte, upper bytes 0 (so -1 is `0x000000FF`; body log: a sign-extended write is accepted but never reads back equal); -9..+9 | written |
| Exposure compensation (`ec=`) | `PROP_AE 0x80000008`, len 4 (ML `property.h:152`; written by `lens.c:2698` `prop_request_change_wait(PROP_AE, &ae, 4, 100)`, read as `(int8_t)` at `lens.c:1701`) | signed 1/8 stop: thirds are 3 and 5 (`lens.c:302-303`), so `ec=` -2..+2 in thirds = -16, -13, -11, -8, -5, -3, 0, 3, 5, 8, 11, 13, 16. Written in the low-byte form (as WB shift); compared by the signed low byte, as ML does (`lens.c:2699`), so Canon's sign-extended form also matches. Guard range: the 600D's +-5 stops (`MAX_AE_EV 5`, `platform/600D.102/consts.h:201`), third and half steps | written, optional: only on P/Tv/Av, only with the user's original in ORIG.CFG (an older ORIG.CFG gets it added at the next apply), only if Canon delivered it with len 4; otherwise skipped and logged. Not verified on the body yet |
| ALO, HTP | `PROP_ALO 0x8000003D`, `PROP_HTP 0x8000004a` | ALO 0 std, 1 low, 2 high, 3 off; HTP encoding unverified | **not written** (ML only reads them) |
| B&W filter and toning | not found | ML's settings struct has no such fields; on Canon's Monochrome the saturation and tone slots may carry them | **not written**; a recipe with `base=monochrome` may not set saturation or tone |
| User Def base | `0x0206000a-0c` | preset styles | **not written** (no User Def in M3) |
| (M3c only) style blob | found in spike S1 | validated blob | later |

### 5.3 What shows where

| Layer | Live view | Video | Instant review | Later playback | CR2 preview | PC (DPP) |
|---|---|---|---|---|---|---|
| L1a native controls | yes | yes | yes | yes | yes | yes (style recorded in the CR2) |
| L1b custom style | yes | yes (CineStyle precedent) | yes | yes | yes | only if the style file is on the PC |
| L2a grain and halation | no | no (by decision) | no | yes, once developed (JPEG; RAW+JPEG playback caveat in section 6) | no | the JPEG has it |
| L2b colour finish | no (optional low-fps preview, see below) | no | no | yes, once developed (same caveat) | no | the JPEG has it |
| Option 3 / L3 RAW | no | no | no | no (in camera) | no | yes, via our PC tool |

**Optional live-view look preview** (M7, experimental):
- The 600D supports display-buffer redirection (`CONFIG_CAN_REDIRECT_DISPLAY_BUFFER`, ML's "display filters" [3]).
- Running the L2b LUT on the 720x480 LV frame costs about 15-20 M cycles per frame, so roughly 4-8 fps with the CPU saturated.
- Good as a "check the look" toggle. Not good as the always-on viewfinder, because it would make the UI sluggish.

### 5.4 Grain and halation engine (L2a), unchanged from the earlier revision

Approach: DCT domain.
- Entropy-decode to quantized coefficients.
- Add frequency-weighted noise, scaled by each block's DC (its brightness).
- Compute halation from the 1/8-scale DC image (648x432) and add it back through DC and the low AC terms.
- Re-encode Huffman.

There is no IDCT/FDCT and no generation loss. About **5-15 s per image and about 1 MB**, with files 10-30 % larger.

**Estimate basis:**
- ARM946E-S at about 200 MHz (unpublished, so assumed).
- An L-fine JPEG is about 6-7 MB, 5184x3456, 4:2:2: about 0.84 M blocks and 8-10 M symbols.
- About 80-120 cycles per symbol plus 150 per block.
- Memory comes from `AllocateMemory`, never SRM capture buffers.

**Open checks (M4):**
- Standard Annex K Huffman tables (otherwise re-encode with standard tables and rewrite the DHT segment).
- 4:2:2 sampling.
- Canon playback accepts the rewritten file.

When L2b is on, grain and halation move into the pixel pass instead.

### 5.5 Spike S1: Picture Style blob discovery (first task of M3b)

1. **Read-only first.** On the body, our code dumps every property in the picture-style ranges (`0x8000006x-7x` and neighbours) to `LOG.TXT`, with IDs, lengths and hex.
2. **Register a known style.** mbito registers a known style (Canon's free styles, or CineStyle) to User Def 1 with EOS Utility 2.x. This needs a Windows machine or VM with USB passthrough, which is an mbito step. In parallel, capture the USB traffic with `usbmon` and Wireshark on Linux (needs root, also an mbito step).
3. **Diff.** Dump again and diff. The changed property, and its length, is the blob. Compare it with the PTP payload and the source PF2/PF3 bytes.
4. **Decode on the PC.** Use several styles that differ in one PSE control at a time (curve point, one specific colour). Target: a documented blob layout and checksum.
5. **Exit criteria:**
   - We can generate a blob that Canon's PTP path accepts (M3b).
   - A byte-identical in-camera round trip works without errors (gate for M3c).
   - If the blob is opaque or encrypted, we stop and fall back to registering PSE-made PF3 files with EOS Utility, which still gets L1b with three slots.


## 6. Grain timing with no rolls: the darkroom queue

Grain and halation have to be applied without perceptible lag while shooting, now that there is no roll-end "develop" moment.

| | T1. Background after capture, when idle (**recommended default**) | T2. On-demand batch from our menu | T3. Inline in the capture path |
|---|---|---|---|
| Shooting lag | None if we yield correctly (see rules below) | None | 5-15 s per shot. Rejected. |
| When grain appears | 5-15 s after the camera goes idle (35-70 s for recipes with the L2b colour finish) | When mbito runs it | Immediately |
| Battery | About 1-2 % per 10 images (estimate; CPU and card I/O while awake) | Same total, but paid at a chosen time | Same |
| Risk | Contention with Canon (mitigated below). Auto power-off mid-job (handled by the atomic write). | A forgotten backlog: off-camera JPEGs have no grain | Breaks "keep Canon working" |

### Recommended design: T1 by default, with T2 always available
- **Worker:** `tf_dark` runs at priority 0x1F and processes one MCU row band at a time (about 16 blocks high).
- **Between bands it checks a `camera_busy()` predicate**, which is true when any of these hold:
  - half-shutter is pressed (`HALFSHUTTER_PRESSED`);
  - the job state is not idle (Canon still writing);
  - recording (`PROP_MVR_REC`);
  - Canon's GUI is in MENU or PLAY, or our UI is animating;
  - the self-timer is counting;
  - the battery is below about 25 %;
  - any button event arrived in the last 2 s.
- **If busy:** finish the current band (at most about 50 ms of CPU), then sleep and re-check every 250 ms. Half-shutter to shutter stays at stock latency because the worker never holds a Canon resource.
- **Card I/O:** our reads and writes are 64-256 KB chunks issued only while the job state is idle. Canon's buffer flushing always wins.
- **Auto power-off:** while jobs are queued and the camera is idle, we hold off auto power-off for at most 3 minutes after the last user input (`prop_request_icu_auto_poweroff`; the stub exists but is commented out in ML's file). After that we let the camera sleep, and the queue resumes on the next power-on.
- **Atomic write:**
  1. Write `IMG_nnnn.TMP` in the same folder.
  2. fsync/close, then verify the size and the SOI/EOI markers.
  3. Optionally move the original to `T3IFILM/NEG/` (D6).
  4. Rename the TMP file over `IMG_nnnn.JPG`. Rename works on 600D (`CONFIG_FIO_RENAMEFILE_WORKS`).
  5. Mark the job done in `QUEUE.DAT`.
  
  If power fails at any step, the original or a complete file survives. Leftover `.TMP` files are deleted at boot.
- **Queue file:** fixed 32-byte records (folder, file number, recipe id, seed, state). State is ordered as pending, in progress, then done. On boot, in-progress jobs are restarted.
- **T2 controls:** a "Develop now (n waiting)" item in our menu, and the queue size shown discreetly on our shooting screen. An Auto/Manual setting chooses T1 or T2.
- **Playback caveat (verify in M5):** in RAW+JPEG, Canon's playback may show the CR2's embedded preview rather than the JPG. If so, grain will not be visible in camera playback while the default is RAW+JPEG, and the JPG still gets it. This is a product question for Juno and mbito (D4).

---

## 7. File handling and card layout
- **Names:** all 8.3 upper case.
- **`T3IFILM/RECIPES/*.RCP`** are UTF-8-free ASCII `key=value` files. They are parsed by our 200-line parser. Unknown keys are ignored. Every value is range-checked against the native-control ranges (Canon 600D: contrast, saturation, tone -4..+4; sharpness 0..7; WB shift ±9; Kelvin 2500-10000), and invalid recipes are shown as "invalid" and never applied. Example:
  ```
  name=PORTRA 400
  style=CNEG.PST   base=portrait   contrast=-1 saturation=1 tone=1 sharpness=2
  wb=daylight      wbs_ba=2 wbs_gm=-1
  alo=low          htp=off
  grain=fine:2     halation=3
  finish=P400.LUT  ; optional L2b residual 17^3/33^3 LUT, 0 = off
  ```
  `*.PST` files are our compiled style blobs (L1b). In the three-slot fallback, `style=userdef1..3` is used instead. `*.LUT` files are packed int16 residual LUTs. Both are generated on the PC by `tools/recipec` from one recipe source plus a reference `.cube`.
- **`T3IFILM/STATE.CFG`** stores the selected recipe, darkroom mode and UI settings. It is written with the same TMP-then-rename pattern, and only on change.
- **Property writes** (`plat_prop_set`, built in M3):
  - Whitelist of 13 IDs: the L1a property map in section 5.2 (no `PROP_REVIEW_TIME`).
  - Read the current value and length, and refuse if the length differs. The 600D has no verified `prop_get_value` stub, so the "read" is the value Canon last delivered to our property slave (`plat_gui.c`), kept with its length.
  - Writes go through `_prop_request_change`, only for values that differ from the current one.
  - Range-check against the table, and never write during capture, recording or a Canon dialog.
  - Read back (wait up to 1 s for Canon to report the new value) and log to `LOG.TXT`.
  - If `T3IFILM/SAFE` exists, no property is written at all.
  - On the first apply, snapshot the user's original values to `T3IFILM/ORIG.CFG` so "restore stock settings" exists. Every apply is "the original, plus this recipe's fields", so switching recipes leaves nothing of the previous one. Picking Stock writes the original back, checks it byte for byte, and deletes `ORIG.CFG` (the next apply snapshots whatever the user has set by then).
  - `ORIG.CFG` and `STATE.CFG` are small ASCII files with a checksummed end line; they are replaced via `NAME.TMP` (write, check, remove old, rename) and repaired at boot (`plat_file_recover`). A damaged `ORIG.CFG` blocks applying: nothing is written, and it is never overwritten.
  - M3 does not re-apply anything at boot: Canon keeps the settings itself, and `STATE.CFG` only says which recipe the menu marks as active.
- **Canon files:** `DCIM` naming, numbering and folders are never changed. CR2 and MOV files are never opened for writing.
- **Card-full:** Canon handles it. Our rewritten JPGs can grow by up to 30 %, so the darkroom refuses work when free space drops below 200 MB.

---

## 8. Milestones

Size scale for this project. Firmware work on real hardware is slower than app work, so these units are larger than the Detour scale:

| Size | Meaning |
|---|---|
| **S** | At most one Forge session |
| **M** | 2-3 sessions |
| **L** | 4-8 sessions, plus mbito hardware time |

| # | Milestone | Done when | Needs body? | Size |
|---|---|---|---|---|
| M0 | Toolchain and emulator | `arm-none-eabi-gcc` builds ML's `minimal/hello-world` for `600D.102`. qemu-eos v4.2.1 built in Docker. A host test harness exists (codec and parser under `tests/host`). **Blocked for QEMU until the ROM dump exists.** | Yes, for the ROM dump | S (+ mbito steps) |
| M1 | Hello world on emulator, then camera | Our `plat/` wraps ML's base. `AUTOEXEC.BIN` draws text and logs to `T3IFILM/LOG.TXT` in QEMU. Then on the sacrificial body: card LED blink, text on screen, clean power-off, SAFE file honoured. | Yes | M |
| M2 | Overlay and buttons | Off-screen buffer, dirty-rect blit, clipping. Our font renderer. Button hook (consume/pass). Full-screen menu with Canon drawing suppressed. Palette spike (done, negative: no custom palette). Measured redraw rates. | Partly (LV only on body) | L |
| M3 | Native recipes (L1a) | Recipe parser, the `plat_prop_set` safety layer, apply and restore, ORIG snapshot. Visible effect in LV and video. Verified in QEMU first (property read-back), then on the body. | Yes, for visual check | M |
| M3b | Custom film styles: spike S1 and the PC route (L1b) | Style blob located and decoded (section 5.5). `tools/recipec` generates blobs. Styles pushed from Linux over PTP (`0xD170-72` via libgphoto2 or our own small tool), or the EOS Utility fallback. Three film-family styles on the body, visible in LV and video. **Research-heavy, and the outcome is uncertain.** | Yes | L |
| M3c | In-camera style loading from the card (L1b, no slot limit) | Gated on S1's byte-identical round trip. Whitelisted blob write with structure and checksum validation, and swap on recipe select. Recovery procedure tested (clear settings, PTP re-register). | Yes | M |
| M4 | Grain and halation engine (L2a) | DCT-domain codec in portable C. Bit-exact host tests on real 600D JPEGs. On-camera benchmark (time per image, memory). Playback acceptance of rewritten files. | Yes | L |
| M4b | Colour finish pass (L2b) | Strip-based pixel-domain codec (Canon's DQT reused). Tetrahedral 3D LUT, split tone, pixel-domain grain and halation. Host golden images and an on-camera benchmark. Banding check on sky gradients. | Yes | L |
| M5 | Darkroom queue and file handling *(replaces the dropped roll mode)* | Capture detection, `QUEUE.DAT`, busy-yield worker, atomic rewrite, power-off resume, develop-now menu, low-card and low-battery guards, soak test (section 11). | Yes | M |
| M6 | The designed UI | Implements Ryan, Iris and Otis's design within section 9's constraints: shooting screen (viewfinder and LV), recipe picker, settings. Otis QA on device photos. | Yes | L |
| M7 *(optional)* | LV look preview | Display-buffer redirect with the L2b LUT on the 720x480 LV frame at about 4-8 fps, as a toggle | Yes | M |
| later | `tools/develop` on the PC (L3) | Same recipe applied to the CR2s at full quality | No | M |

**Order:**
- M0 → M1 → M2 → M3 → M4 → M5 → M6 is the plan of record.
- M3b's spike can start right after M1, in parallel, because it only reads properties at first.
- M3c and M4b follow their gates.
- Total is about 6 L + 5 M before the optional items.

**Critical path:** body arrives, then firmware check (D3), ROM dump, then M0 QEMU, then M1. Host-only work can start now: M0 toolchain, M4 codec on PC sample JPEGs (which can come from mbito's existing T3i photos; reading his files is harmless), and the M3 parser.

---

## 9. UI hardware constraints (for Ryan, Iris and Otis)

### Canvas
- **720 x 480 px, square pixels, 3:2 aspect.**
- On HDMI the buffer becomes 960x540 with different offsets. Design for the LCD only; our UI hides itself when HDMI is connected.
- **Vari-angle LCD:** when the screen is flipped to face forward, Canon mirrors or rotates the display. Our UI must stay legible or simplify in that state (`DISPLAY_ORIENTATION`).

### Color
- **8-bit indexed. Each pixel is one palette index. No alpha blending, no gradients except by dithering.**
- **Fixed Canon colors** (safe today, indices from ML's `bmp.h` and LUT):
  - **Transparent:** 0.
  - **Named colors:**

    | Color | Index |
    |---|---|
    | White | 1 (also 0x4F, almost white) |
    | Black | 2 (also 0x26, almost black) |
    | Semi-transparent black | 3 (the only reliable translucency) |
    | Cyan | 5 |
    | Green | 6, 7 |
    | Red | 8 |
    | Light blue | 9 |
    | Blue | 0x0B |
    | Dark red | 0x0C |
    | Magenta | 0x0E |
    | Yellow | 0x0F |
    | Orange | 0x13 |

  - **Grey ramp:** indices 38-79, 42 steps from near-black to near-white (`COLOR_GRAY(pct) = 38 + pct*41/100`).
  - **Do not use:** indices 20-37. They render as magenta or unknown on this generation.

  **Palette spike result (M2 slice 5, tried and dropped): no custom palette on the 600D.** We poked five entries at 0xF0-0xF4 into both display banks (`_EngDrvOut(LCD_Palette[3*i], v)` and `[3*i+0x300]`, ML's `alter_bitmap_palette_entry` method) and read them back with `shamem_read`. Hardware evidence (e537114): (1) Canon's black, index 2, is already `03000000` (opaque, Y 0, no chroma), so the navy-looking black is the LCD's own black level, not the palette; (2) indices 80-255 are NOT free: Canon loads its own entries there, plain greys on one boot (`pal[240]=03350000`) and a chroma ramp on the next (`pal[80]=03ccfb0c`, `pal[128]=032217ea`, `pal[240]=031e05fd`, `pal[255]=036d14f3`); (3) our writes "verified" by shadow readback, yet the screen went solid purple at times and the menu rendered washed-out light blue with low-contrast text, and no reset was ever detected, so shadow readback is not a trustworthy check. Conclusion: we never write the palette; the menu uses Canon's indices only (black 2, white 1, cyan 5, anti-aliasing greys 51 and 65). The code only logs Canon's table entries once per boot, read-only (`palette.c`, `plat_palette.c`, stub `LCD_Palette`). A custom palette would need a different, verified mechanism and its own spike.

  So the guaranteed palette is **about 14 hues plus a 42-step grey ramp**, with fully saturated "UI primary" colors. Plan for a mostly monochrome design with one or two accents from that set.
- **Custom colors: NOT available (M2 slice 5 spike failed, see above).** Every screen uses the fixed Canon set; "up to 16 brand colors" is off the table for the 600D until a new mechanism is proven.
- **Translucency:** only the semi-transparent level exists, with no fine alpha. Over live view, panels are either opaque, semi-transparent black, or absent.

### Type
- **Canon's ROM font is Canon's design**, which would look stock. We ship our own **bitmap fonts**, rasterized on the PC at build time from licensed OTF/TTF files (OFL recommended). Implemented in M2 slice 4: Inter SemiBold (OFL 1.1, `vendor/fonts/`) at three sizes, title 32 px (39 px line), body 22 px (28 px line), small 16 px (20 px line); `tools/mkfont.py` writes `src/app/font_data.c` (committed; `make fonts` regenerates it, `FONT`/`FONT_SIZES` pick another typeface), `gfx.c` draws it into the off-screen buffer. Glyphs are 2-bit coverage with proportional whole-pixel advances and no kerning; the menu uses Canon's grey indices (51, 65 and white) only over black, and the overlay and highlighted row are 1-bit. ML's 8x8 font is no longer linked into the payload.
- There is no runtime font rendering and no TrueType on camera. Each size is a separate bitmap set; budget **3 sizes**.
- **Anti-aliasing** is possible only as 1-2 grey intermediate pixels baked for a *known* background color. Over live view, text is aliased (1-bit). Design glyphs that look intentional at 1-bit; pixel or engraved styles suit this.

### What Canon draws that we cannot reliably hide
- MENU, Q (quick control), PLAY and their dialogs: we stand aside entirely.
- In LV:
  - AF point and frame, focus magnification box, face-detect boxes.
  - Canon's exposure and info strips. We choose Canon's lightest INFO display mode and cover what remains. ML has hidden the LV bottom bar via `LV_BOTTOM_BAR_STATE` before, which we will spike.
  - "Busy", card-access indicator, low-battery and error dialogs.
  - Self-timer countdown display and video recording indicators (kept on purpose).
- On the viewfinder info screen we can cover everything. Canon repaints regions on each setting change, and we repaint within 100-200 ms. A brief flash of Canon's UI on change is possible and must be acceptable to the design.

### Refresh
- Assume **at most about 10 updates per second** for small dynamic elements (exposure readouts, counters) and **at most 2-4 per second** for large redraws.
- No animation beyond simple 2-4 frame state changes.
- Full-screen opaque transitions are fine; slides and fades are not.

### Input
- Buttons only, no touch: 4-way pad, SET, main dial, Q, MENU, INFO, PLAY, DISP, Av ±.
- The shutter button and mode dial always belong to Canon.
- We can claim at most one button for "open our UI" while shooting (D5), since every claimed button loses its Canon function in that context.
- Note that `BGMT_UNPRESS_SET` only fires in menu mode. Long-press semantics are only reliable on the arrow keys and DISP.

---

## 10. Brick risks and how we avoid them

| Risk | Severity | Mitigation | Recovery |
|---|---|---|---|
| **Bad property write persisted to NVRAM** (ERR70/ERR80 every boot, or settings corrupted) | **Highest realistic** | Whitelist of about 12 props, length must match `prop_get_value`, range tables, no writes during capture, record or dialog, read-back and log, everything in QEMU first. | Canon "Clear all camera settings" if the GUI is reachable. Otherwise a Canon service visit (accepted on the sacrificial body only). |
| **Flash or ROM write** | Fatal | Our `stubs.S` carries **no** flash erase or write, firmware update, or bootflag stubs. A CI lint fails the build if any appear (forbidden-symbol grep on the ELF). We never call eventprocs by name. | n/a; prevented by construction. |
| **Bootflag setting** (the FIR runs Canon's update path) | Low but real | Sacrificial body only, full battery, AC not needed. Use ML's published `ML-SETUP.FIR` for 1.0.2 and verify its hash against ML's repo copy. | The ML installer FIR can also remove the bootflag. |
| **Firmware up or downgrade to reach 1.0.2** (if the body is on 1.0.3) | **Medium-high** | Only Canon-original files, full battery, never interrupted. Prefer porting stubs to 1.0.3 over a downgrade from untrusted sources (D3). | A failed firmware flash can hard-brick. This is the single riskiest act in the project. |
| **Boot hang** from our code | Low (annoying) | Signature check, SAFE file, LED blink codes, logs. | Pull the battery, then use a non-bootable card. |
| **Custom style blob written to NVRAM** (M3c) | **Medium-high** | Byte-identical round trip first. Structure and checksum validation. Writes only blobs that Canon's PTP path accepted on the PC route first. Never during capture or LV start. Sacrificial body only. | Re-register a known-good style over PTP or EOS Utility, or "Clear all camera settings" (whether this resets user styles is unverified, and is checked in M3b before any M3c write). |
| **Memory corruption that Canon later saves** | Medium | Clipped bitmap writes, bounded buffers, stack canaries, `-Wall -Werror`, host unit tests, QEMU memcheck (ML's `minimal/qemu-memchk` exists for reference). | Clear settings. |
| **Card or FAT damage on power loss** | Low (data) | TMP-then-rename, small writes, battery threshold, boot-time cleanup. | Reformat in camera. CR2 originals stay untouched in any case. |
| **mbito's own T3i affected** | Must never happen | His body never runs `ML-SETUP.FIR`. A bootable dev card in an un-flagged body does nothing (it boots stock). Dev cards are labelled "DEV - sacrificial only". | n/a |

---

## 11. Test strategy
1. **Host (PC):**
   - Recipe parser and the property range tables are unit-tested.
   - The DCT grain/halation codec is built for x86 from the same C sources.
   - Tests on about 50 real 600D JPEGs (mbito's existing photos, copied read-only) check that output decodes in libjpeg and exiftool, segments are preserved, sizes stay in bounds, and the seed is deterministic.
   - Golden-image diffs for each grain preset; Iris reviews the look here.
2. **QEMU (600D ROM dump):**
   - Boot, SAFE mode, logging.
   - Overlay drawing on the non-LV screens, and the button hook via keyboard.
   - Property read and write round-trips. Emulated NVRAM is harmless, and we reset by restoring the dump.
   - Darkroom queue logic, using JPEGs pre-placed on the SD image.
   - Scripted with `run_qemu.py` and screenshot diffs in CI later.
3. **Sacrificial body:**
   - Everything QEMU cannot do: LV overlay, real capture detection, performance, playback acceptance, flash and self-timer checks.
   - **Regression checklist for each build:** Av/Tv/M/P/auto shots, built-in flash, hot-shoe flash, 10 s and 2 s self-timer, continuous burst of 10 RAW+JPEG, 1 min video, menu/Q/PLAY, power-off and on.
   - **Soak:** 300 shots in mixed bursts with the darkroom on, plus a battery-pull test mid-develop.
4. **mbito's T3i:** never used for testing, as above.

---

## 12. Decisions needed from mbito

| # | Decision | Recommendation |
|---|---|---|
| D1 | Use ML's minimal boot code and stubs as the base, making our binary GPLv2. This goes beyond "only the bootflag installer". | Yes (option B), behind a replaceable `plat/` layer |
| D2 | Allow one ML tool run on the sacrificial body to **dump ROM** (ML's ROM dumper or our hello-world dumper), needed for QEMU | Yes, our hello-world dumper after M1, or ML's portable dumper before |
| D3 | If the KEH body reports firmware 1.0.3: downgrade to 1.0.2, or port the stubs to 1.0.3 | Check first. If 1.0.3, port the stubs (+1 M) rather than flash an untrusted 1.0.2 |
| D4 | Grain timing: background (T1) by default with "develop now" (T2). Accept that in-camera playback may show the CR2 preview without grain in RAW+JPEG. | Yes |
| D5 | Which button opens our UI while shooting (it loses its Canon function there) | DISP or Av± long-press; Ryan to propose |
| D6 | Keep ungrained JPEG "negatives" in `T3IFILM/NEG/`? | Off by default, because the CR2 is already the clean original |
| D7 | Spike S1 needs **one run of Canon EOS Utility 2.x** (Windows machine or VM with USB passthrough) to register a known style, plus a `usbmon` capture (needs root). This is a one-off reference measurement, not a dependency. | Yes |
| D8 | Colour layering: hardware styles plus the darkroom finish. No in-camera RAW develop; RAW goes to a later PC tool. | Yes |
| D9 | Accept that grain, halation and the colour finish never show in LV, video or instant review, only in later playback of developed JPEGs (with the RAW+JPEG caveat). An optional low-fps LV look preview is M7. | Yes |

### Steps for mbito (need root or the camera; Lady opens a terminal)
- Install the toolchain: `sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib docker` and enable Docker (the qemu-eos build needs it, because QEMU 4.2 is unlikely to build with Arch's current gcc).
- On the body:
  1. Read Menu > Firmware Ver.
  2. Charge the battery fully.
  3. Run `ML-SETUP.FIR` (bootflag) once, after D3.
- Write the bootable bytes to the dev card if that targets a raw block device.

---

## 13. Build plan for Forge (first slice: M0 to M1)
1. **Lay out the repo:**
   - `vendor/ml/`: a pinned copy of the needed ML files at a recorded commit hash, with COPYING.
   - `platform/600D.102/`
   - `src/plat/` (`plat.h` API: `plat_task`, `plat_sleep`, `plat_bmp_*`, `plat_prop_get/set`, `plat_on_event`, `plat_fs_*`, `plat_log`)
   - `src/app/` (ours)
   - `tests/host/`
   - `tools/make-bootable.sh`, `tools/lint-forbidden-stubs.sh`
2. **Build:** a Makefile that produces `build/AUTOEXEC.BIN` from ML's `Makefile.minimal` chain with our sources added. Turn `FATAL_WARNINGS=y` on, and add `CONFIG_QEMU=y` as a separate target (QEMU builds hang real cameras; ML notes this).
3. **Strip `stubs.S`** to the ones `plat` uses. Run the lint on every build.
4. **`app_main()`:** check SAFE, then start `tf_ui`, which draws "t3i-film" plus the build hash and appends to `LOG.TXT`.
5. **Host harness:** `make test-host` builds `tests/host` with the system gcc.
6. **Sample-image tooling:** a script that builds `sd.img` (FAT32, bootable bytes, `AUTOEXEC.BIN`, sample `DCIM` JPEGs) for `run_qemu.py`.
7. **Run QEMU** once the ROM dump exists. Store ROMs outside the repo (`~/t3i-roms/`), never in git (Canon copyright).
8. **Hardware run, M1 checklist:** LED, text, log, power-off, SAFE, and the regression checklist from section 11.

---

## Sources
1. [PetaPixel: Magic Lantern software for Canon cameras is back (2025-06-22)](https://petapixel.com/2025/06/22/magic-lantern-software-for-canon-cameras-is-back/), [Newsshooter (2025-06-21)](https://www.newsshooter.com/tag/magic-lantern/)
2. [No Film School: Magic Lantern is back](https://nofilmschool.com/magic-lantern-is-back), [RedShark News](https://www.redsharknews.com/magic-lantern-returns-after-five-year-gap?hs_amp=true)
3. [magiclantern_simplified (dev)](https://github.com/reticulatedpines/magiclantern_simplified): `platform/600D.102/{consts.h,gui.h,internals.h,stubs.S,Makefile}`, `minimal/hello-world/minimal.c`, `src/bmp.h`, `src/bmp.c`, `src/property.h`, `src/property.c`, `src/gui.c`, `src/bootflags.c`, `src/reboot.c`, `src/fw-signature.h`, `developer_guide/02_*` and `03_00_architecture.md`, `04_00_building_ML.md`, `LLM_POLICY.md`, read 2026-12-01
4. [qemu-eos, branch qemu-eos-v4.2.1](https://github.com/reticulatedpines/qemu-eos/tree/qemu-eos-v4.2.1): `magiclantern/README.md`, `hw/eos/model_list.c`, `hw/eos/eos.c` (display/palette, SD, JPCORE map), `hw/eos/engine.c`, `magiclantern/ml_tests/`, `expected_test_output/`
5. ML forum on QEMU menu navigation for the 600D after porting MPU messages: [msg 168321](https://www.magiclantern.fm/forum/index.php?msg=168321), [msg 168325](https://www.magiclantern.fm/forum/index.php?msg=168325)
6. ML forum on QEMU test coverage excluding photo capture, AF, half-shutter and LV: [msg 180959](https://www.magiclantern.fm/forum/index.php?msg=180959), [msg 183683](https://www.magiclantern.fm/forum/index.php?msg=183683); [Magic Lantern wiki: Emulation](https://magiclantern.fandom.com/wiki/Emulation)
7. Firmware: [Canon EOS 600D firmware 1.0.3](https://asia.canon/en/support/0400283302); [ML forum, 600D 1.0.3 vs 1.0.2 installs](https://www.magiclantern.fm/forum/index.php?msg=177589)

8. [Canon Picture Style Editor 1.25 instruction manual (PDF)](https://gdlp01.c-wss.com/gds/6/0300040276/01/pse-1-25-0-w-im-en.pdf): RGB tone curve up to 10 points; up to 100 specific colours; six-axis edits; PF3 required to save curve and six-axis; registration via EOS Utility. Also the [Picture Style file site](https://global.canon/en/imaging/picturestyle/file/index.html).
9. CineStyle on T3i/600D via EOS Utility 2.10+, with the mode dial in M: [Technicolor CineStyle](https://technicolor.com/cinestyle), [Creative COW thread](https://creativecow.net/?p=2032783), [Canon: registering a Picture Style file with EOS Utility 2.11-2.14](https://sg.canon/en/support/8201411800)
10. [libgphoto2 `camlibs/ptp2/ptp.h`](https://github.com/gphoto/libgphoto2/blob/master/camlibs/ptp2/ptp.h): `PTP_DPC_CANON_EOS_PictureStyleUserSet1..3 0xD160-62`, `PictureStyleParam1..3 0xD170-72`, `FlavorLUTParams 0xD17F`
11. ML forum, "Reverse Engineering Picture Styles" (2015-16, partial: PF3 XOR, checksum, lock byte): [msg 172616](https://www.magiclantern.fm/forum/index.php?msg=172616), [msg 172638](https://www.magiclantern.fm/forum/index.php?msg=172638), [msg 172890](https://www.magiclantern.fm/forum/index.php?msg=172890)
12. Low-confidence community note on PF3 internal tags (`0x40001023`): [MercuryDCD/canon-picture-styles-pf3-catalog](https://github.com/MercuryDCD/canon-picture-styles-pf3-catalog)

### Verified vs assumed
- **Verified by reading source today:** ML project status and the 600D platform being maintained; the boot chain and bootflag mechanics; 600D addresses, button codes, property IDs, palette register layout and bitmap geometry; qemu-eos branch, model entry and display/JPCORE emulation scope; RAM size.
- **Assumed, and checked in the noted milestone:**
  - CPU clock about 200 MHz and the per-image timings (M4).
  - Canon JPEG Huffman tables and 4:2:2 sampling (M4).
  - Playback behaviour in RAW+JPEG (M5).
  - Whether custom palette entries survive (M2).
  - Whether the LV bottom bar can be hidden on our terms (M2).
  - The KEH body's firmware version (on arrival).
  - The 600D shutdown property-save behaviour, inferred from ML's warnings.
  - Picture Style blob format, location and in-camera writability (S1, M3b).
  - Whether "Clear all settings" resets user styles (M3b).
  - L2b and RAW timings, which are extrapolated from the same 200 MHz assumption (M4b).
