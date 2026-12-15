# Changelog

All notable public releases and changes to **Project+ Training Mode Mod (P+TMM)** are documented here.

For the full list of current features, see [docs/features.md](docs/features.md).

---

## [v1.0.1-pre4] - Upcoming

Major update for **Project+ v3.2.1** (offline). Introduces the mode-partitioned packed `.rel` architecture for Wii MEM2 headroom, native `Vault -> Replays` streaming and live Replay Takeover, Study Tools, universal Lab Items, 45-fighter tech guides, expanded skill drills and scenario setups, Wii hardware compatibility hardening, and the P+TMM logo by **ilikepizza107**.

### Boot Menu and Curated Modes
- **3-Tab Boot Mode Select:** Consolidated CSS Mode Select into **All Modes** (23 entries), **Scenarios** (10), and **Tech & Arcade** (8) with `A: Select - B: Close`, placing **Replays** right under **Training Lab** and **Quick Setup**, **Saved Lab Setups**, and **Credits** below a divider.
- **4-Tab Curated Pause Menu & Isolation:** Curated modes use a mode-first **Setup | Visuals | OSDs | Preferences** menu with `Auto-Reset` and `Random Spacing` promoted onto **Setup** and match/stage controls grouped under **Speed & Stage**. Curated modes preserve personal preferences (`Menu Accent`, `Colorblind Mode`, `Controls`, OSD/audio prefs, study gating) without overwriting Home Lab settings, and resetting a mode leaves Personal Bests untouched.
- **Per-Character Personal Bests (v2):** Overall and per-character bests save to SD (`bests-a.bin` / `bests-b.bin`) and show on Boot Menu cards and the CSS best-score pill.
- **Session-Only vs. Personal Rig Split:** Personal rig preferences save automatically to SD while 19 per-session field ranges (percents, speed, frame advance, camera, match HUD, debug tools, recording state, stage/item overrides, and fighter RNG/mechanics/kits) always boot at vanilla defaults without breaking v2 SD saves.

### Scenarios and Skill Drills
- **10 Isolated Scenarios:** `Combo Lab`, `Techchase` (Offense & Defense with 4 CPU chaser styles), `Edgeguard` (Offense & Recovery Practice), `Shield Pressure` (Offense & Defense), `Grab Defense`, `Shield Drop`, `Ledgetech`, `Slide-Off`, `SDI Training`, and `Crouch Cancel`.
- **Scenario Overhauls:**
  - **Shield Drop:** Added tilts (`Up-Tilt`), `Up-Smash`, `On Plat Pressure`, `Random Mix`, and `Custom Mix` (**Edit Attack Mix**).
  - **Ledgetech:** Replaced fixed attacker behavior with loaded-CPU attacks calibrated across all 45 playable fighters.
  - **SDI Training:** Added loaded-CPU filtered **Routine** across all 45 fighters plus 10 instant-swap **Matchup Preset** drills.
  - **Slide-Off:** Added synced rep starts, tumble and grounded platform hit grading, and a toggleable frameless open-sky **Timing Cue** (`NOW!`).
  - **Crouch Cancel:** Added 4 situations (`Close Pressure`, `CPU Dash-In`, `Attack vs Grab`, and live PSA `CC Cutoff %`), selectable CPU attacks, `Random Delay`, and `Random %`.
- **8 Freeform Skill & Arcade Drills:** `L-Cancel` (1P Solo CSS + optional `Stationary CPU`, `Shielding CPU`, or `Moving CPU` Practice Dummy), `Wavedash` (3D stage-floor **Target Zone** pad, borderless Timing Bar, **Short-Hop 1f Grace**, and separate **Timing** + **Zone** readouts), `Ledgedash` (frameless 31-cell Block-Centered HUD synced with Colorblind Mode), `Powershield`, `Float & DJC`, `Footstool`, `Item Training` (5 focuses, 8 verified items + native `Auto`, `Item Fuse: Normal / Infinite`), and `Break the Targets!` (`Timed 30s`, `Timed 60s`, `Infinite`, with native bullseyes and target-hit audio).

### Study Tools, Lab Aids, Universal Items, and Cast Kits
- **Study Tools (`extra_lab`):** Live **Move & Kill % Lab**, live MEM2 **Attack Stat Editor** (with Undo/Redo, Fighter Swap auto-restore, and `[ATKDIFF]` export), and Crockford Base32 **Share Setup Code** with a 4x8 real-Wii keypad.
- **Lab Aids:** 4 curated **Warm-Up Playlists** with live Project+ v3.2.1 detectors, a 22-entry **Tech Guide**, **OSDs > Fade Aids on Streak**, world-space **Threat Range** bubbles, and **CPU > Proximity Trigger** presets.
- **45-Fighter Tech & Universal Lab Items:** Expanded the `Fighter Tech` OSD and **Display > Overlays & Cues > Fighter-Specific Tech** guides to all 45 playable fighters, and added universal **Stage & Cast > Items** (8 items + `Auto`, `Item Fuse: Normal / Infinite`, `Start Holding Item`, 4-item FIFO cap, rebindable `Give Item` on D-Pad Up/Down).
- **25-Fighter Cast Tools & Savestates:** Expanded cast RNG/resource/kit rows to 25 fighters plus Wario-Man (including Olimar's full Pikmin kit with 16 lineup presets and **Shuffle on Reset**), unified **Lab > Savestates** (up to 8 dynamic quick slots + `.tms` SD Save/Load and `Savestate RNG`), `Custom 1-3` OSD save slots, **Respawn Auto-Drop**, and OEM GameCube **Snapback Filter**.

### Native Replay Vault and Live Takeover
- **In-Place `Vault -> Replays` Integration (`extra_replay`):** Streams native Wii `.bin`, SD/Brawlback `.bin` (`YYYY-MM/` subfolders), and same-build Brawl Online `.brep` replays from `/Project+/replays/` with `Hide Short Replays` (`<30s` default), persistent `Takeover: On / Off`, up-front version checks, and a mid-replay desync dialog.
- **In-Replay UX:** 3-tab Replay Pause Menu (**Playback | Visuals | OSDs**), Watch-paused `R: +1f` frame advance, `X`/`Y` stock jumps, bottom-only feathered seekbar HUD preserving native `P1`-`P4` flags and nametags, `D-Pad Left` / `Start -> Z` instant retry in Live Takeover, `Return to Watch` at Row 1, and `.tmr` setup export.

### Menu UX, Visuals, Audio, and Controllers
- **7-Category Lab Menu & Naming Clarity:** Organized Lab into `Lab | CPU | Recording | Display | OSDs | Stage & Cast | Controls` with switchable **Sidebar** / **Top Tabs**, active override pills, `Display > Overlays & Cues`, enlarged **Overhead Indicators**, port-agnostic **Player / CPU Color Overlays**, **Single-Category Custom Mix** summaries (`N Moves` / `N Active`), and `Display > Debug & Collision` separation.
- **Safe Shortcuts & 4-Controller Parity:** Streamlined shortcuts (`Start -> Z` Quick-Retry, `Hold R +/-10`, Mini-CSS `X`/`Y` costume cycle; destructive resets and **Delete Setup** require two-tap `A: Confirm`) with full GameCube, Classic Controller, Wii Remote + Nunchuk, and Sideways Wii Remote parity.
- **Visuals, Audio & Themes:** Unified Frame Meter with gated `Off / Frame Adv / Always` study telemetry, single-pass DI curves, `Pinned / Rolling` OSD stacking with `4.0s` hold, rebalanced **Colorblind Mode** (`Off`, `Deuteran`, `Protan`, `Tritan`), audited Heap-0 **Drill Success Sound** (`Off / Confirm / Chime / Clang / Snap`) and **Drill Miss Sound** (`Off / Beep / Tick / Buzz`), native `1.00f` Brawl menu SFX, and **Menu Accent** presets including **SD Custom** `.ini` themes.
- **12-Slot Recording:** Instant-start auto-save on first Record, **Record on First Input** (`ARMED` / `DRIVE CPU`), Smart `D-Pad Left`, **Cancel on Input**, and **Edit Frame Inputs**.

### Wii Memory Architecture and Compatibility Hardening
- **Mode-Family Packed Split:** Partitioned Training into mutually exclusive MEM2 Slot-2 `.rel` modules (`extra_lab`, `extra_scen`, `extra_drills`, `extra_replay`) plus Training-only page offloading out of `OverlayMenu`, reclaiming live `PokemonResource` and `OverlayMenu` RAM while keeping Assist Trophies functional, `Heaps::Network` costume reserves intact, and Netplay 100% untouched.
- **Retail Wii / vWii Hardening:** Gated mod pad and render hooks during Wii HOME Menu, Disc Cover Open, and Shutdown overlays (with Replay SFX recovery), guarded `g_gfPadSystem` queue switching with IRQ disable/restore, aligned `.brep` SD DMA buffers to 32 bytes, and added a 128 KiB `Heaps::MenuResource` reserve in Replay Vault. Automated strict-Wii Dolphin suites (MMU, AccurateCPUCache, DSP LLE, SyncGPU, 4-player MEM2) pass; physical Wii hardware is not thoroughly tested yet.
- **Backwards-Compatible Upgrades:** Layout v1 (`pre3`) SD settings prompt cleanly on first launch without corrupting Personal Bests.

### Artwork, Docs, and Credits
- **Official P+TMM Logo:** Created by **ilikepizza107**.
- **Credits & Notices:** Added **Ethical Melee Unlocked** (`0xburn`, `GPL-2.0-or-later`) attribution in `CREDITS.md`, `THIRD_PARTY_NOTICES.md`, and the in-mod Credits modal, and refreshed README/docs with individual full-bleed 16:9 captures.

---

## [v1.0.1-pre3] - 2026-11-24

Initial public pre-release of **Project+ Training Mode Mod (P+TMM)** for **Project+ v3.2.1** (offline).

- **Native P+ UI:** Rebuilt CSS Training Menu (`All Modes`, `Offense`, `Defense`) and in-match Lab Menu (Category Rail and Top Tabs) using Brawl fonts, controller glyphs, stock icons, and `16:9` / `4:3` layouts.
- **Practice Scenarios & Combo Trainer:** Initial 10 practice scenarios (`Combo Lab`, `Techchase`, `Edgeguard`, `Shield Pressure`, `OoS / Reversal`, `Ledgetech`, `Slide-Off`, `P+ Multi-Hit SDI`, and more) with hitstun-drop auto-resets and 7 floating state indicators.
- **CPU & P+ AI:** 44-fighter pure-C++ PPlusAI offstage recovery, On-Ledge reversals, Clatter Escape, Dual-Stick SDI, and Adaptive CPU habit tracking.
- **Visualizers & HUD:** Hitbox Heatmap with reach bounds, 3D Grab/Tether boxes, Dual-Stick DI trajectory preview, 19 On-Screen Displays, and Info Display metrics.
- **Stage, Cast & Recording:** Mid-match fighter/costume swaps, live stage hazard and platform controls, 17-fighter RNG and mechanics controls, `Start On Input` recording, savestates, and GameCube + Wii controller support.
- **Packaging:** Released as standalone `TrainingMode.rel`, `TrainingMode-1.0.1-pre3-SD-card-files.zip`, `TrainingMode-1.0.1-pre3-Dolphin-sd.zip` (with Brawlback `game.json`), and `TrainingMode-Brawlback-config.json`.
