# t3i-film

Our own add-on firmware for a Canon EOS Rebel T3i (600D, DIGIC 4) that makes it shoot like a high-end 35mm film camera, with film "recipes".

## Requirements (from mbito, 2026-12-01)
- Build our own, not reuse Magic Lantern's features. Only borrowed piece: the one-time bootflag installer that lets the camera boot code from SD.
- Runs ALONGSIDE Canon's firmware (add-on, not replacement). Must keep working: Av / Tv / M and other modes, flash (built-in + hot shoe), self-timer countdown (10 s / 2 s), video recording.
- Ours: film recipe picker (color, contrast, WB shift, grain, sharpness), grain + halation, simple film-camera shooting screen, recipe files on the card.
- Distinctly unique UI built through the team's design pipeline (Otis inventory -> Ryan direction -> Iris cook loop -> Forge -> Otis QA). Must not read as AI-made.
- Hardware: 3" 720x480 3:2 vari-angle LCD, palette-limited bitmap overlay over live view, buttons only (4-way pad, SET, main dial, Q, MENU, INFO, PLAY, DISP, AV +/-), no touch.
- Develop in the Magic Lantern QEMU fork (600D) before hardware arrives. Sacrificial body bought (KEH); mbito's own T3i stays untouched. SD: SanDisk 32GB SDHC (FAT32).

## Decisions (mbito, 2026-12-01 23:52)
- NO roll mode. Goal is to shoot in a way that mimics iconic vintage film cameras (Fuji, Leica, Canon) loaded with high-end film, while keeping the modern advantage of shooting as much as the card holds. No frame limits, no roll counters.
- Defaults Lady applied pending his override: RAW+JPEG; recipe color carries into video (native only, no grain on video); starter recipes = a few translated classics, then his own. Grain timing: no rolls to "develop", so Ada decides between background-after-shot and on-demand batch.
- Always show the photo after the shot (23:55). No "hide review" option, not even later.
- Recipes are camera + film pairings (film = color/grain/halation; camera = crispness/vignette + a subtle nod in the shooting screen, not a full reskin).
- Starter three: Leica M6 + Kodak Tri-X (B&W), Canon AE-1 + Kodak Portra 400 (warm color), Fuji + Fujicolor Pro 400H/Superia (cool greens). Brand names are personal-use only; rename if ever published.
- Success target: >=70% of kept photos used straight from camera JPEG in first month (revisit after).

## Decisions (mbito "your picks", 2026-12-02 00:08)
Ada (architecture §12): D1 YES start from ML minimal/hello-world + 600D stubs behind src/plat/ (GPLv2 accepted; swap later possible). D2 YES one ROM dump on sacrificial body. D3 if body is fw 1.0.3: ADAPT our code, never downgrade. D4 YES background darkroom + "Develop now"; ungrained review preview acceptable (show a "developing" cue). D5 OUR-KEY = TRASH button (BGMT_TRASH 0xD), a plain press, revised by mbito in M2 slice 2 (was DOWN arrow, then Av long-press). Consumed only where our drawing is allowed; Canon keeps it in playback. D6 NO ungrained JPEG copies. D7 Canon tone curves via EOS Utility: LATER.
Otis (ui-inventory): OUR-KEY = down arrow (not DISP). Canon-menu drift: keep user's change, show "modified", re-apply on re-pick. Review time Off: force >=2 s on boot/apply, tell once. Recipes may use User Def 1-3 (snapshot ORIG.CFG, restore in Settings). No/bad recipe: plain Canon with clear "no recipe" state, no silent fallback.
- No splash screen at boot, for now (mbito 2026-12-02 00:18).
- NO safe mode (mbito 2026-12-02 00:20). Recovery = remove or reformat the card (Canon firmware in ROM is never modified; without our autoexec.bin the body boots stock). Rollback path = Canon's official firmware update re-applied from the menu, and/or the bootflag uninstaller. Drop boot-counter/safe-mode states (B8 etc.) from the inventory. KEEP the camera-setting write guard (allow-list, range checks, read-back): it is a correctness check, not a fallback, and the one failure a card pull can't undo is a bad persistent setting.
- One card holds both our software (tiny, its own folder + autoexec.bin) and photos (DCIM). Requirement: Canon in-camera Format must preserve our files (restore them after format, as ML does); offloading photos must never require touching our folder. Code is never installed into camera flash.
- UI DIRECTION RESET (mbito 2026-12-02 00:32, on Ryan's "Loaded" r4): "feels a bit meta... I'm not trying to be nostalgic, I just want the output of legacy giants. Let's not get too reminiscent." The legacy cameras/films are about the IMAGE OUTPUT only. The UI must be its own modern, distinctive, unique design: no film-box tags, no per-camera meter cosplay, no retro theming, no camera "nod" in the screen (overrides earlier subtle-nod decision). Recipe names (camera + film) stay as plain labels describing the look.
- UI direction chosen (mbito 2026-12-02 06:26): MIX = Datum (A) shooting overlay + Field (B) viewfinder screen, unified into one system (A type: Plex Sans Condensed Bold, plain zero; single "live value" signal consistent across both). Iris polishes to bar 8.
- v3 base approved (mbito 2026-12-02 07:43, "feels right"). Picks: RAW+J shown only when NOT RAW+JPEG; shoot top plate stays a tab; P mode has no hero plate. Next: Ryan proposes a signature mark, Iris 2+ rounds to bar (no self-imposed usage cap).
- Signature mark REJECTED (mbito 2026-12-02 07:55): keep the square/symmetrical v3 plate. "Don't need distinctiveness for the sake of distinctiveness... I'm more of a clean lines guy." Drop "distinct" from the critic bar; bar = clarity, hierarchy, type, color, coherence, not-AI, not-retro.
- (mbito 2026-12-02 21:00) Top bar shows just "Developing" (no count; count lives in darkroom). Big live-value plate INSET to the 24 px text margin (no longer touches left edge). Design of main screens DONE after this.

## Developing

Everything below runs on the T440p as a normal user. You need `arm-none-eabi-gcc` with `arm-none-eabi-newlib`, the host `gcc`, and Docker with your user in the `docker` group.

### Layout
- `src/app/`: our code. It includes only `src/plat/plat.h`, and the build enforces that.
- `src/plat/`: the platform layer over DryOS and the Magic Lantern boot code.
- `vendor/ml/`: Magic Lantern files, copied unmodified (GPLv2). See `NOTICE` and `vendor/ml/UPSTREAM.txt`.
- `platform/600D.102/`: 600D firmware 1.0.2 headers, `platform.mk`, and `stubs.S`, which holds only the stubs we link.
- `tests/host/`: PC unit tests. `tests/lint/`: self-test for the flash-write guard.
- `tools/lint-forbidden-stubs.sh`: the flash-write guard. `tools/qemu/`: the qemu-eos Docker image and run script.

### Build
```
make                # build/AUTOEXEC.BIN for the camera, then the flash-write guard
make qemu-build     # build/qemu/AUTOEXEC.BIN with CONFIG_QEMU (emulator only, hangs a real camera)
make sd-image       # build/sd.img: emulator card (MBR + FAT32, bootable strings, qemu AUTOEXEC.BIN, empty DCIM)
make sd-image-safe  # build/sd-safe.img: same, plus T3IFILM/SAFE
make clean
```
Warnings are errors. Every build runs `tools/lint-forbidden-stubs.sh` over `stubs.S`, every object, both ELFs and `AUTOEXEC.BIN`. The build fails if anything refers to a flash or ROM erase, program or write, the bootflag or boot disk, a firmware update, or a Canon eventproc called by name (`call`). The photo flash is not affected.

### Test
```
make test           # host unit tests + guard self-test + camera build with guard
make test-host      # host unit tests only (system gcc, ASan/UBSan)
make test-lint      # guard self-test, including a build that must fail on a forbidden stub
```
To add a host test, drop a `tests/host/test_<name>.c` that uses `t3i_test.h`. It is picked up automatically.

### JPEG codec (M4, host only)
```
make jpeg-tool                                   # build/host/t3i-jpeg
build/host/t3i-jpeg roundtrip FILE.JPG...        # decode + re-encode, must say IDENTICAL
build/host/t3i-jpeg grain IN.JPG build/OUT.JPG --strength 4 --size 1.5 --seed 1
T3I_JPEG_DIRS="dirA:dirB" make test-host         # also round-trips every .JPG in those folders (skipped if unset)
```
Design, results and the halation note: `docs/m4-codec.md`. Camera photos never go in the repo.

### Emulator (qemu-eos)
```
make qemu-image                 # build the Docker image t3i-film/qemu-eos:4.2.1 (first time about 7 min on the T440p)
tools/qemu/run.sh --version     # qemu starts and lists the 600D machine (no ROM needed)
tools/qemu/run.sh --help
```
The emulator cannot boot the camera until we have a ROM dump from the sacrificial body. We never download Canon ROMs. Once the dump exists:
1. Put it outside the repo as `~/t3i-roms/600D/ROM0.BIN` and `~/t3i-roms/600D/ROM1.BIN`. `run.sh` refuses a ROM dir inside the repo, and `.gitignore` blocks `ROM*.BIN`.
2. Run `tools/qemu/run.sh` to boot Canon's firmware. Connect a VNC viewer to `127.0.0.1:5900`, or pass `--display none`.
3. Run `make sd-image`, then `tools/qemu/run.sh --boot --sd build/sd.img --display none --timeout 40` to boot Canon's firmware and load `AUTOEXEC.BIN` from the card image. Afterwards read the card with `python3 tools/fatimg.py ls|get build/sd.img /T3IFILM/LOG.TXT` (no root, no mtools). `tools/make-sd-image.sh` takes `--autoexec FILE`, `--safe`, `--size-mib N` and an output path.
4. `run.sh --screendump build/shot.png` saves the emulated screen, and `--mon "pmemsave 0x2007100 518400 vram.bin"` dumps the bitmap VRAM to `build/qemu-run/`. The emulated LCD does not show our bitmap layer yet, so use the VRAM dump to see what we drew.

`run.sh` only accepts image files. It refuses block devices and anything under `/dev`, `/run/media`, `/media` or `/mnt`, so a real SD card is never touched.
