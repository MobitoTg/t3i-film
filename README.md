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
