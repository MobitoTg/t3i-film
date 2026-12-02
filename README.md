# t3i-film

Our own add-on firmware for a Canon EOS Rebel T3i (600D, DIGIC 4) that makes it shoot like a high-end 35mm film camera, with film "recipes".

## Requirements (from mbito, 2026-12-01)
- Build our own, not reuse Magic Lantern's features. Only borrowed piece: the one-time bootflag installer that lets the camera boot code from SD.
- Runs ALONGSIDE Canon's firmware (add-on, not replacement). Must keep working: Av / Tv / M and other modes, flash (built-in + hot shoe), self-timer countdown (10 s / 2 s), video recording.
- Ours: film recipe picker (color, contrast, WB shift, grain, sharpness), grain + halation, roll mode (24/36 frames, counter, optional no-review), simple film-camera shooting screen, recipe files on the card.
- Distinctly unique UI built through the team's design pipeline (Otis inventory -> Ryan direction -> Iris cook loop -> Forge -> Otis QA). Must not read as AI-made.
- Hardware: 3" 720x480 3:2 vari-angle LCD, palette-limited bitmap overlay over live view, buttons only (4-way pad, SET, main dial, Q, MENU, INFO, PLAY, DISP, AV +/-), no touch.
- Develop in the Magic Lantern QEMU fork (600D) before hardware arrives. Sacrificial body bought (KEH); mbito's own T3i stays untouched. SD: SanDisk 32GB SDHC (FAT32).
