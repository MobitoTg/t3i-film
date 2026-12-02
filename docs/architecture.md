# t3i-film: technical architecture and build plan

Author: Ada (tech lead). Date: 2026-12-01. Status: proposal, needs the decisions in section 12.
Inputs: `README.md` (requirements and the 2026-12-01 23:52 decisions). The product side is in `docs/vision.md` (Juno), which was written in parallel and not read for this doc.

---

## 0. Recommendation in brief

- **Base:** start from Magic Lantern's `minimal/hello-world` target for the 600D. It gives us ML's boot loader, the 600D 1.0.2 stub addresses, and the DryOS headers, but none of ML's features. Every feature is ours, written behind our own platform layer (`plat_*`). The consequence is that the binary is GPLv2. That costs nothing while it stays private, and it matters only if mbito ever hands the binary to anyone. This goes beyond the README's line "only borrowed piece: the bootflag installer", so mbito has to sign off on it (D1).
- **Recipes:** apply color, contrast, saturation, sharpness, WB and WB shift natively, through Canon Picture Style, WB and WB-shift properties. That makes them free, instant, and visible in live view and video. Grain and halation are the only post-processing. They run on the CPU against the JPEG only, in the DCT (compressed) domain, from a low-priority background "darkroom" queue that yields to the camera whenever you touch it.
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
│   ├── QUEUE.DAT      (darkroom queue)                ├── task "tf_ui"    prio 0x1A  : events → UI state → draw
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
  - Rule: when our UI is closed we pass everything except the one button we claim to open it (D5).
  - The shutter is never consumed. Half-shutter (0x48) is observed only.
- **Timers:** `msleep` is the minimum delay (20 ms, `MIN_MSLEEP`). Redraw scheduling uses a 100 ms tick in `tf_ui`.

### 4.3 Drawing over live view and the info screen
- We write palette indices straight into Canon's bitmap VRAM (`bmp_vram_info[1].vram2`, a 960x540 buffer) inside the visible 720x480 window. `plat_bmp_put()` clips to the hard limits. The minimal example shows that out-of-range writes corrupt memory.
- **Two shooting surfaces:**
  1. **Viewfinder shooting (the main film-camera case).** The LCD shows Canon's shooting-info screen. That screen is all bitmap, so we can cover it fully with an opaque "film camera" screen. We redraw after any change to the relevant exposure or recipe properties, and after Canon GUI events that repaint it.
  2. **Live view.** The overlay is drawn over the YUV live image. Canon's own LV overlays (bottom bar, AF box and so on) share the same buffer.
- **Flicker control:**
  - Draw into an off-screen 720x480 byte buffer, then copy the dirty rectangles into VRAM.
  - Redraw on Canon's refresh events (`GMT_LOCAL_DIALOG_REFRESH_LV 0x34`, `GMT_OLC_INFO_CHANGED 0x61`).
  - While a Canon dialog (MENU, Q, PLAY) is active, our overlay stays hidden. `CURRENT_GUI_MODE` and `PROP_GUI_STATE` tell us when.
  - ML's `canon_gui_disable_front_buffer()` / `WINSYS_BMP_DIRTY_BIT_NEG (0xad80+0x2C)` trick redirects Canon's drawing while ML's menu is open. We implement our own equivalent for our full-screen menus, as an M2 spike.

### 4.4 Capture notification
- **Watch:** `PROP_FILE_NUMBER 0x02010002`, `PROP_FOLDER_NUMBER 0x02010000`, and `PROP_LAST_JOB_STATE 0x80030012` (8 = writing, 0 = idle).
- **Path:** each file-number increment means a new image, at `DCIM/<folder>CANON/IMG_<nnnn>.JPG`. Bursts are handled because each increment is queued.
- **Queueing:** when the job state returns to idle, we stat the JPG (it exists in RAW+JPEG and JPEG modes) and append it to `QUEUE.DAT`. There is no shutter hook and no change to the capture path, so flash, self-timer and exposure modes are untouched.
- **Video:** in movie mode (`PROP_SHOOTING_MODE` / `PROP_MVR_REC`) nothing is queued. MOV files are ignored.

---

## 5. How each recipe field is realized

### 5.1 Native fields

Each field is applied through a Canon property. The camera applies it in hardware, so it is free and it also shows in live view and video.

| Recipe field | Mechanism | Range (Canon 600D) | Live view / video |
|---|---|---|---|
| Base color / tone character | Picture Style select (`PROP_PICTURE_STYLE 0x80000028`). The base for User Def 1-3 is set with `PROP_PICSTYLE_OF_USERDEF1..3 0x80000071-73`. | Standard, Portrait, Landscape, Neutral, Faithful, Monochrome, User Def 1-3 | yes / yes |
| Contrast, saturation, color tone, sharpness | `PROP_PICSTYLE_SETTINGS_USERDEFn 0x8000006E-70` | contrast, saturation and tone -4..+4; sharpness 0..7 | yes / yes |
| B&W filter and toning | Monochrome style settings | filter N/Ye/Or/R/G; toning N/S/B/P/G | yes / yes |
| WB | `PROP_WB_MODE_PH 0x8000000D` (AWB, daylight ... Kelvin=9) and `PROP_WB_KELVIN_PH 0x8000000E` | Kelvin 2500-10000 | yes / yes |
| WB shift | `PROP_WBS_BA 0x80000011` and `PROP_WBS_GM 0x80000010` (signed 8-bit, len 4) | ±9 per axis | yes / yes |
| Highlights and shadows | `PROP_HTP 0x8000004a` and `PROP_ALO 0x8000003D` | on/off; ALO off/low/std/high | partly / yes |
| Film curves and 6-axis color (stretch goal) | Picture Style Editor `.PF2` loaded into User Def slots with Canon EOS Utility over USB, from mbito's PC. This is Canon's supported path. | 3 slots | yes / yes |

- **Recipes own the three User Def slots.** A recipe maps to a base style plus parameters, written to the slot assigned to it. Translated classics land here.
- **The `.PF2` route gives real tone curves** at zero runtime cost. Loading `.PF2` from the SD card ourselves is undocumented and out of scope unless a later spike finds a safe path.
- **Pixel-domain color LUTs are not used in v1.** They would need the full decode/encode path, at 4-6x the cost (section 5.3).

### 5.2 Post-capture fields (JPEG only, CPU)
- **Grain:**
  - Size (fine, medium, coarse), strength, and a luminance response (more grain in midtones than in clipped whites, as film does).
  - Mono grain by default. Chroma grain is optional and small.
  - Applied with a per-image seed, so the result is reproducible.
- **Halation:** a red/orange glow around highlights above a threshold, with set radius and strength.
- The CR2 is never modified. The RAW stays clean, which also serves as the safety net.

### 5.3 Engine options for grain and halation

| | P1. Pixel domain (decode, process, re-encode) | P2. DCT domain (**recommended**) | P3. Native only (high ISO, NR off) |
|---|---|---|---|
| How | Decode in MCU-row strips, add grain and halation, re-encode (IJG-style codec in C, no FPU) | Entropy-decode the Huffman data to quantized DCT coefficients and add noise there. Grain is shaped by frequency weighting, so coarse grain lives in the low-frequency coefficients; amplitude follows each block's DC (its brightness). Halation is computed from the DC-only 1/8-scale image (648x432), then added back through DC and the lowest AC terms. Then re-encode Huffman. No IDCT/FDCT and no color conversion. | Raise ISO and turn high-ISO noise reduction off |
| Quality | Best. Arbitrary LUTs are possible. | Good grain. Halation is soft (block-scale, about 8 px), which suits halation. No generation loss: coefficients are touched once and quantization tables are unchanged. | Digital noise, not film grain. Changes exposure. |
| Time per 18 MP L-fine JPEG (estimated, to be measured in M4) | 30-60 s | **5-15 s** | 0 |
| Working memory | about 1.5 MB (16-line strips at 5184 px, plus in/out buffers) | **about 1 MB**: 256 KB in, 256 KB out, DC plane 648x432 int16 per component about 0.8 MB, LUTs | 0 |
| Output size | about the same | +10-30 % (noise adds nonzero coefficients) | n/a |

- **Basis for the estimates (assumptions):**
  - The ARM946E-S clock is not publicly documented; I assumed about 200 MHz.
  - An L-fine JPEG is about 6-7 MB, 5184x3456, with 4:2:2 chroma. That is about 0.84 M blocks and about 8-10 M nonzero symbols.
  - Huffman decode plus encode costs about 80-120 cycles per symbol plus about 150 cycles per block, so P2 is about 1.5-3 G cycles. P1 adds IDCT, FDCT and color conversion at about 150-250 cycles per pixel.
  - Memory comes from `AllocateMemory` (exmem). We never take SRM capture buffers, because that would block shooting.
- **The figures are estimates.** M4 includes an on-camera benchmark, and the design does not depend on them, because the darkroom runs in the background either way.
- **Why P2:** it is 4-6x faster, uses less memory, and has no generation loss.
- **Open checks for M4:**
  - Confirm Canon's JPEG uses standard Annex K Huffman tables. If it uses optimized tables, re-encode with standard tables and rewrite the DHT segment.
  - Confirm 4:2:2 sampling.
  - Confirm Canon playback accepts the rewritten file. Keeping every APP/EXIF/DQT segment byte-for-byte and only re-entropy-coding the scan minimizes the risk.

---

## 6. Grain timing with no rolls: the darkroom queue

Grain and halation have to be applied without perceptible lag while shooting, now that there is no roll-end "develop" moment.

| | T1. Background after capture, when idle (**recommended default**) | T2. On-demand batch from our menu | T3. Inline in the capture path |
|---|---|---|---|
| Shooting lag | None if we yield correctly (see rules below) | None | 5-15 s per shot. Rejected. |
| When grain appears | 5-15 s after the camera goes idle | When mbito runs it | Immediately |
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
- **`T3IFILM/RECIPES/*.RCP`** are UTF-8-free ASCII `key=value` files. They are parsed by our 200-line parser. Unknown keys are ignored. Every value is range-checked against the table in section 5.1, and invalid recipes are shown as "invalid" and never applied. Example:
  ```
  name=PORTRA 400
  style=userdef1   base=portrait   contrast=-1 saturation=1 tone=1 sharpness=2
  wb=daylight      wbs_ba=2 wbs_gm=-1
  alo=low          htp=off
  grain=fine:2     halation=3
  ```
- **`T3IFILM/STATE.CFG`** stores the selected recipe, darkroom mode and UI settings. It is written with the same TMP-then-rename pattern, and only on change.
- **Property writes** (`plat_prop_set`):
  - Whitelist about 12 IDs: the ones in section 5.1 plus `PROP_REVIEW_TIME` if needed.
  - Read the current value and length with `prop_get_value`, and refuse if the length differs.
  - Range-check against the table, and never write during capture, recording or a Canon dialog.
  - Read back and log.
  - On first boot, snapshot the user's original values to `T3IFILM/ORIG.CFG` so "restore stock settings" exists.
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
| M2 | Overlay and buttons | Off-screen buffer, dirty-rect blit, clipping. Our font renderer. Button hook (consume/pass). Full-screen menu with Canon drawing suppressed. Palette spike: can unused indices 80-255 hold custom colors, and does Canon reset them? Measured redraw rates. | Partly (LV only on body) | L |
| M3 | Native recipes | Recipe parser, the `plat_prop_set` safety layer, apply and restore, ORIG snapshot. Visible effect in LV and video. Verified in QEMU first (property read-back), then on the body. | Yes, for visual check | M |
| M4 | Grain and halation engine | DCT-domain codec in portable C. Bit-exact host tests on real 600D JPEGs. On-camera benchmark (time per image, memory). Playback acceptance of rewritten files. | Yes | L |
| M5 | Darkroom queue and file handling *(replaces the dropped roll mode)* | Capture detection, `QUEUE.DAT`, busy-yield worker, atomic rewrite, power-off resume, develop-now menu, low-card and low-battery guards, soak test (section 11). | Yes | M |
| M6 | The designed UI | Implements Ryan, Iris and Otis's design within section 9's constraints: shooting screen (viewfinder and LV), recipe picker, settings. Otis QA on device photos. | Yes | L |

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

  So the guaranteed palette is **about 14 hues plus a 42-step grey ramp**, with fully saturated "UI primary" colors. Plan for a mostly monochrome design with one or two accents from that set.
- **Custom colors (M2 spike, not guaranteed):**
  - The hardware has 256 entries in YUV with a 2-bit opacity: opaque, semi-transparent, or transparent.
  - If indices above 79 prove stable, the design can use up to **16 brand colors** of our choosing.
  - Until proven, every screen must have a fallback using the fixed set.
- **Translucency:** only the semi-transparent level exists, with no fine alpha. Over live view, panels are either opaque, semi-transparent black, or absent.

### Type
- **Canon's ROM font is Canon's design**, which would look stock. We ship our own **bitmap fonts**, rasterized on the PC at build time from licensed OTF/TTF files (OFL recommended).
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
| D7 | Optional `.PF2` tone curves via EOS Utility on mbito's PC (USB, Canon's official tool) for the three User Def slots | Later, after M3 |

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
