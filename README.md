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
Ada (architecture §12): D1 YES start from ML minimal/hello-world + 600D stubs behind src/plat/ (GPLv2 accepted; swap later possible). D2 YES one ROM dump on sacrificial body. D3 if body is fw 1.0.3: ADAPT our code, never downgrade. D4 YES background darkroom + "Develop now"; ungrained review preview acceptable (show a "developing" cue). D5 OUR-KEY = DOWN arrow (Picture Style key). D6 NO ungrained JPEG copies. D7 Canon tone curves via EOS Utility: LATER.
Otis (ui-inventory): OUR-KEY = down arrow (not DISP). Canon-menu drift: keep user's change, show "modified", re-apply on re-pick. Review time Off: force >=2 s on boot/apply, tell once. Recipes may use User Def 1-3 (snapshot ORIG.CFG, restore in Settings). No/bad recipe: plain Canon with clear "no recipe" state, no silent fallback.
- No splash screen at boot, for now (mbito 2026-12-02 00:18).
- NO safe mode (mbito 2026-12-02 00:20). Recovery = remove or reformat the card (Canon firmware in ROM is never modified; without our autoexec.bin the body boots stock). Rollback path = Canon's official firmware update re-applied from the menu, and/or the bootflag uninstaller. Drop boot-counter/safe-mode states (B8 etc.) from the inventory. KEEP the camera-setting write guard (allow-list, range checks, read-back): it is a correctness check, not a fallback, and the one failure a card pull can't undo is a bad persistent setting.
- One card holds both our software (tiny, its own folder + autoexec.bin) and photos (DCIM). Requirement: Canon in-camera Format must preserve our files (restore them after format, as ML does); offloading photos must never require touching our folder. Code is never installed into camera flash.
- UI DIRECTION RESET (mbito 2026-12-02 00:32, on Ryan's "Loaded" r4): "feels a bit meta... I'm not trying to be nostalgic, I just want the output of legacy giants. Let's not get too reminiscent." The legacy cameras/films are about the IMAGE OUTPUT only. The UI must be its own modern, distinctive, unique design: no film-box tags, no per-camera meter cosplay, no retro theming, no camera "nod" in the screen (overrides earlier subtle-nod decision). Recipe names (camera + film) stay as plain labels describing the look.
- UI direction chosen (mbito 2026-12-02 06:26): MIX = Datum (A) shooting overlay + Field (B) viewfinder screen, unified into one system (A type: Plex Sans Condensed Bold, plain zero; single "live value" signal consistent across both). Iris polishes to bar 8.
- v3 base approved (mbito 2026-12-02 07:43, "feels right"). Picks: RAW+J shown only when NOT RAW+JPEG; shoot top plate stays a tab; P mode has no hero plate. Next: Ryan proposes a signature mark, Iris 2+ rounds to bar (no self-imposed usage cap).
- Signature mark REJECTED (mbito 2026-12-02 07:55): keep the square/symmetrical v3 plate. "Don't need distinctiveness for the sake of distinctiveness... I'm more of a clean lines guy." Drop "distinct" from the critic bar; bar = clarity, hierarchy, type, color, coherence, not-AI, not-retro.
- (mbito 2026-12-02 21:00) Top bar shows just "Developing" (no count; count lives in darkroom). Big live-value plate INSET to the 24 px text margin (no longer touches left edge). Design of main screens DONE after this.
