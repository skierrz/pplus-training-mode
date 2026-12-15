# Changelog

All notable public releases and changes to **Project+ Training Mode Mod (P+TMM)** are documented here.

For the complete list of current features, see [docs/features.md](docs/features.md).

---

## [v1.0.1-pre4] - 2026-12-15

Major update for **Project+ v3.2.1** (offline). Brings native **Vault -> Replays** streaming and live Replay Takeover, overhauled scenarios and skill drills, 45-fighter tech guides, universal Lab Items, in-match Study Tools, cleaner menus and audio, expanded Wii memory headroom, and the new P+TMM logo by **ilikepizza107**.

### Replay Vault and Live Takeover
- **In-Place `Vault -> Replays` Integration:** Browse native Wii `.bin`, SD / Brawlback `.bin` (including `YYYY-MM/` subfolders), and same-build Brawl Online `.brep` replays from `/Project+/replays/`, with `Hide Short Replays` (`<30s` default filter), persistent `Takeover: On / Off`, up-front version checks, and a clear mid-replay desync prompt (`Continue Watching` / `Exit to Vault`).
- **Watch & Live Takeover UX:** 3-tab Replay Pause Menu (**Playback | Visuals | OSDs**), bottom feathered seekbar HUD with intact native `P1`-`P4` flags and nametags, Watch-paused `R: +1f` frame advance, `X`/`Y` stock jumps, `D-Pad Left` / `Start -> Z` instant retry, **Return to Watch** at Row 1, and `.tmr` setup export.

### Curated Modes and Drills Overhaul
- **3-Tab Boot Mode Select & Mode Isolation:** Consolidated CSS Mode Select into **All Modes** (23 entries), **Scenarios** (10), and **Tech & Arcade** (8) with `A: Select - B: Close`, placing **Replays** right under **Training Lab** and **Quick Setup**, **Saved Lab Setups**, and **Credits** below a divider. Every curated mode opens a focused **Setup | Visuals | OSDs | Preferences** pause menu with `Auto-Reset` and `Random Spacing` on **Setup**, **Speed & Stage** subpages, per-character SD Personal Bests, and clean isolation from your Home Lab setup.
- **Scenario Overhauls:**
  - **Shield Drop:** Added `Up-Tilt`, `Up-Smash`, `On Plat Pressure`, `Random Mix`, and `Custom Mix` (**Edit Attack Mix**).
  - **Ledgetech:** Replaced fixed attacker behavior with calibrated attacks driven by whichever of the 45 fighters is loaded as the CPU.
  - **SDI Training:** Added loaded-CPU **Routine** coverage across all 45 fighters plus 10 instant-swap **Matchup Preset** drills.
  - **Slide-Off:** Added synced rep starts, tumble and grounded platform hit grading, and a toggleable open-sky **Timing Cue** (`NOW!`).
  - **Crouch Cancel:** Added 4 match situations (`Close Pressure`, `CPU Dash-In`, `Attack vs Grab`, and live `CC Cutoff %`), selectable CPU attacks, `Random Delay`, and `Random %`.
- **Skill & Arcade Drill Upgrades:** Upgraded **Wavedash** (3D stage-floor **Target Zone** pad, borderless Timing Bar, **Short-Hop 1f Grace**, and separate **Timing** + **Zone** readouts), **Ledgedash** (frameless 31-cell HUD synced with Colorblind Mode), **L-Cancel** (solo CSS + optional `Stationary CPU` / `Shielding CPU` / `Moving CPU` Practice Dummy), **Item Training** (5 focuses, 8 items + `Auto`, `Item Fuse: Normal / Infinite`), and **Break the Targets!** (native bullseyes and crisp target-hit audio).

### 45-Fighter Tech, Universal Lab Items, and Cast Kits
- **45-Fighter Tech Guides & OSD:** Expanded the **Fighter Tech** OSD and **Display > Overlays & Cues > Fighter-Specific Tech** guides to cover all 45 playable Project+ v3.2.1 fighters.
- **Universal Lab Items (`Stage & Cast > Items`):** Available for all 45 fighters with 8 items plus native `Auto` pulls, **Item Fuse** (`Normal` / `Infinite`), **Start Holding Item**, and rebindable **Give Item** on D-Pad Up/Down.
- **25-Fighter Cast Tools & Savestates:** Expanded cast RNG, charge, resource, and kit controls to 25 fighters plus Wario-Man (including Olimar's full Pikmin kit with 16 lineup presets and **Shuffle on Reset**), unified **Lab > Savestates** (up to 8 quick slots, SD Save/Load, and `Savestate RNG`), `Custom 1-3` OSD save slots, **Respawn Auto-Drop**, and OEM GameCube **Snapback Filter**.

### Live Visuals, Study Tools, and Menu Polish
- **Study Tools & Lab Aids:** Added **Move & Kill % Lab**, live in-match **Attack Stat Editor** (with Undo/Redo and Fighter Swap auto-restore), shareable **Share Setup Code** (with controller keypad), 4 **Warm-Up Playlists**, a 22-entry **Tech Guide**, **OSDs > Fade Aids on Streak**, world-space **Threat Range** bubbles, and **CPU > Proximity Trigger** presets.
- **Cleaner Menus, Visuals & Audio:** Organized Lab into 7 categories (`Lab | CPU | Recording | Display | OSDs | Stage & Cast | Controls`), added `Display > Overlays & Cues`, enlarged **Overhead Indicators**, port-agnostic **Player / CPU Color Overlays**, `N Moves` / `N Active` Custom Mix summaries, unified **Frame Meter**, single-pass DI curves, `Pinned / Rolling` OSD stacking (`4.0s` hold), rebalanced **Colorblind Mode**, **Drill Success Sound** (`Off / Confirm / Chime / Clang / Snap`) and **Drill Miss Sound** (`Off / Beep / Tick / Buzz`), **SD Custom** `.ini` themes, instant-start 12-slot Recording with **Edit Frame Inputs**, safe two-tap resets and **Delete Setup**, and full 4-controller parity.
- **Clean Personal vs. Session Settings:** Personal rig preferences save automatically to SD while per-session match settings (damage, game speed, frame advance, hitboxes, stage/item/fighter overrides, recording state) always start fresh at vanilla defaults.

### Stability, Memory, and Wii Compatibility
- **Rebuilt Memory Architecture:** Split Training into on-demand mode modules so larger drills, study tools, Replay Takeover, and 26 of 27 Assist Trophies run cleanly within Wii memory limits while keeping Netplay 100% untouched.
- **Real-Wii Safeguards:** Added Wii HOME Menu, Disc Cover Open, and Shutdown overlay gating (with Replay audio recovery), controller sync safeguards, and safer SD replay streaming. Automated strict-Wii Dolphin suites pass; physical Wii hardware is not thoroughly tested yet.
- **Smooth `v1.0.1-pre3` -> `v1.0.1-pre4` Upgrades:** Existing SD settings prompt cleanly on first launch without losing Personal Bests.

### Artwork, Docs, and Credits
- **New P+TMM Logo:** Created by **ilikepizza107**.
- **Credits & Docs:** Added **Ethical Melee Unlocked** (`0xburn`) attribution in `CREDITS.md`, `THIRD_PARTY_NOTICES.md`, and the in-mod Credits modal, added Brawl Online (`v0.2.47+`) installation instructions, and refreshed README and guides with individual full-bleed screenshots.

---

## [v1.0.1-pre3] - 2026-11-24

Initial public pre-release of **Project+ Training Mode Mod (P+TMM)** for **Project+ v3.2.1** (offline).

- **Native P+ UI:** Rebuilt CSS Training Menu (`All Modes`, `Offense`, `Defense`) and in-match Lab Menu (Category Rail and Top Tabs) with Brawl fonts, controller glyphs, stock icons, and `16:9` / `4:3` support.
- **Practice Scenarios & Combo Trainer:** Initial 10 practice scenarios (`Combo Lab`, `Techchase`, `Edgeguard`, `Shield Pressure`, `OoS / Reversal`, `Ledgetech`, `Slide-Off`, `P+ Multi-Hit SDI`, and more) with hitstun-drop auto-resets and 7 floating state indicators.
- **CPU & P+ AI:** 44-fighter offstage recovery AI, On-Ledge reversals, Clatter Escape, Dual-Stick SDI, and Adaptive CPU habit tracking.
- **Visualizers & HUD:** Hitbox Heatmap with reach bounds, 3D Grab/Tether boxes, Dual-Stick DI trajectory preview, 19 On-Screen Displays, and Info Display metrics.
- **Stage, Cast & Recording:** Mid-match fighter/costume swaps, live stage hazard and platform controls, 17-fighter RNG and mechanics controls, `Start On Input` recording, savestates, and GameCube + Wii controller support.
- **Packaging:** Released as standalone `TrainingMode.rel`, `TrainingMode-1.0.1-pre3-SD-card-files.zip`, `TrainingMode-1.0.1-pre3-Dolphin-sd.zip` (with Brawlback `game.json`), and `TrainingMode-Brawlback-config.json`.
