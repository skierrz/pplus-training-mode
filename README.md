<div align="center">

<img src="docs/assets/logo.png" alt="Project+ Training Mode Mod (P+TMM) Logo by ilikepizza107" title="Logo by ilikepizza107" width="160" />

# Project+ Training Mode Mod (P+TMM)

A free, open-source training lab plugin for **Project+ v3.2.1** that expands Brawl's Training mode with savestates, multi-slot input recording, native Replay Vault takeover, programmable CPUs, 18 curated practice modes, study tools, frame data, and visualizers.

[![Download Releases](https://img.shields.io/badge/Releases-Download-16A34A?style=for-the-badge&logo=github&logoColor=white)](https://github.com/skierrz/pplus-training-mode/releases)
[![Discord](https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/WHNtJd2KAJ)
[![Project+ v3.2.1](https://img.shields.io/badge/Project%2B-v3.2.1-00B4A6?style=for-the-badge)](https://projectplusgame.com)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-3B82F6?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Discord Server:** Join the **[P+TMM Discord](https://discord.gg/WHNtJd2KAJ)** for test builds, bug reports, setup help, and shared `.tmr` recordings.

> [!NOTE]
> **AI Use and Credits:** P+TMM is developed with AI assistance and builds on years of foundational Project+ and Brawl modding work. Every feature is backed by Project+ 3.2.1 source research, native Wii GX UI design, automated Dolphin and Wii-compatibility testing, and hands-on playtesting. [Read the full disclosure and credits](#ai-use-and-credits).

<p align="center">
  <img src="docs/assets/01_boot_mode_select.png" alt="CSS Boot Menu (All Modes 1/3) with 3-Tab Mode Select" width="49%" />
  <img src="docs/assets/02_lab_menu_display.png" alt="In-Match Lab Menu Display Tab with Sidebar and Active Override Pills" width="49%" />
</p>

<p align="center">
  <img src="docs/assets/04_inmatch_hud_frame_meter.png" alt="Battlefield In-Match HUD Showing Compact OSDs, Combo Counter, Overhead Indicators, Input Viewer, and Unified Frame Meter" width="100%" />
</p>

---

## Installation

### Option 1: Brawlback (One-Step Game Config)

Do not replace your **Fresh Project+ SD card** under **Settings -> Game Files**; importing a separate game config keeps your regular Project+ rollback setup untouched.

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) (it includes an embedded Brawlback `game.json`).
2. Open Brawlback **Settings -> Configs** and drag and drop the `.zip` directly onto the window without extracting it (or click **Browse** and select the `.zip`).
3. On the **Play** screen, switch to the **Offline** tab, select **P+ Training Mode Mod (P+TMM)**, and click **Play offline**. Switch back to **Project+** on the **Netplay** tab for rollback netplay.

*(Already have an `sd.raw` with P+TMM installed? Keep it in a permanent folder outside Downloads, drag `TrainingMode-Brawlback-config.json` from [Releases](https://github.com/skierrz/pplus-training-mode/releases) onto **Settings -> Configs**, and pick your `sd.raw` when prompted.)*

### Option 2: Pre-Packed SD Card Image (Standalone Project+ Dolphin)

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) or grab the latest test build in the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ).
2. Extract `sd.raw` to a separate folder.
3. In Dolphin (**Config -> Wii -> SD Card Settings**), point **SD Card Path** at that `sd.raw`, enable **Insert SD Card** and **Allow Writes to SD Card**, and uncheck **Automatically Sync with Folder**.
4. Launch **Project+ Offline Launcher** with your Super Smash Bros. Brawl (USA, `RSBE01` rev 2) ISO.

### Option 3: Add to an Existing Project+ v3.2.1 Build (Dolphin or Wii)

Download `TrainingMode.rel` (or `TrainingMode-<version>-SD-card-files.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) and copy `TrainingMode.rel` into `Project+/pf/plugins/` on your SD card.

- **Dolphin (`sd.raw`):** Open **Options -> Configuration -> Wii -> SD Card Settings**, enable **Insert SD Card** and **Allow Writes to SD Card**, click **Unpack SD Card Now**, copy `TrainingMode.rel` into `Project+/pf/plugins/`, then click **Pack SD Card Now**.
- **Wii:** Copy `TrainingMode.rel` directly into `Project+/pf/plugins/` on your SD card.

Delete `TrainingMode.rel` to uninstall. No other files in your Project+ build are modified. See [docs/install.md](docs/install.md) for the full setup walkthrough.

> **Note on ProjectPunch:** Project+ does not have enough memory to load P+TMM alongside [ProjectPunch](https://github.com/WispSSBM/ProjectPunch), so keep only one plugin in `Project+/pf/plugins/` at a time. P+TMM builds on Wisp's MIT-licensed ProjectPunch work (with Wisp's blessing) and carries over its core training tools (frame advance, ledgedash/GALINT HUD, color overlays, invisible techs, and frame advantage) so you keep those features when switching.

### Requirements

- **Project+ v3.2.1**
- **Super Smash Bros. Brawl** (USA, `RSBE01` rev 2) disc image
- **Brawlback**, **Dolphin**, or **Wii** (Dolphin is the primary test target; strict Wii-compatibility suites covering MMU, accurate CPU cache, DSP LLE, and heap checks pass in Dolphin, though physical Wii hardware is not thoroughly tested yet)
- **Offline play only** (do not use on netplay)

---

## Controls

GameCube, Classic Controller, Wii Remote + Nunchuk, and Sideways Wii Remote are all supported across the Boot Menu, Quick Setup, Saved Lab Setups, In-Mod Credits, and in-match Lab controls.

### Character Select (Boot Menu)

| Action | GameCube | Classic | Nunchuk | Sideways Wii Remote |
|---|---|---|---|---|
| Boot to Versus instead of Training | Hold `X` or `Y` | Hold `X` or `Y` | Hold `-` | Hold `-` |
| Switch tabs (`All Modes`, `Scenarios`, `Tech & Arcade`) | `L` / `R` | `L` / `R` (`ZL` / `ZR`) | `-` / `+` | `-` / `+` |
| Select mode, **Replays**, **Quick Setup**, **Saved Lab Setups**, or **Credits** | `A` | `A` | `A` | `2` |
| Close menu to CSS / Hold to exit to Solo menu | Tap / Hold `B` | Tap / Hold `B` | Tap / Hold `B` | Tap / Hold `1` |
| Reopen Boot Menu from CSS | `L + R` | `L + R` | `C + Z` | `- + B` |

### In-Match

| Action | GameCube | Classic | Nunchuk | Sideways Wii Remote |
|---|---|---|---|---|
| Open / Close Lab Menu (or Replay Pause Menu) | `Start` | `+` | `+` | `+` |
| Quick-Retry / Reset (in Curated Modes & Live Replay Takeover) | `Start -> Z` | `+ -> ZL / ZR` | `+ -> Z` | `+ -> -` |
| Coarse `+/-10` adjustment on wide numeric rows (in Lab Menu) | Hold `R` + Left/Right | Hold `R` + Left/Right | Hold `1` + Left/Right | Hold `B` + Left/Right |
| Cycle costume inside Fighter Swap Mini-CSS Grid | `X` / `Y` | `X` / `Y` | `C` / `2` | `A` |
| Save / Load Savestate (or Instant Retry in Replay Takeover) | Hold `D-Pad Right` / Tap `D-Pad Left` | Hold `D-Pad Right` / Tap `D-Pad Left` | Hold `D-Pad Right` / Tap `D-Pad Left` | Hold `- + D-Pad Right` / `- + D-Pad Left` |
| Place CPU in front of P1 (rebindable; `Give Item` also bindable on D-Pad Up/Down) | `D-Pad Down` | `D-Pad Down` | `D-Pad Down` | `- + D-Pad Down` |
| Cycle Item Training focus / Refill item (Item Training) | `L + D-Pad Up` / `D-Pad Right` | `L + D-Pad Up` / `D-Pad Right` | `C + D-Pad Up` / `D-Pad Right` | `- + D-Pad Up` / `- + D-Pad Right` |

- **Lab Menu layout, Brawl Training & Credits:** **Sidebar** is the default style, opening deterministically on the left category rail (with a hardware `GXSetScissor` highlight lens and active-override summaries). Switch between **Sidebar** and **Top Tabs** under **Controls > Menu Style**, and select **Brawl Training** or **Credits** near the bottom of the left sidebar (or in the **Lab** tab under Top Tabs).
- **Resetting or deleting data safely:** There are no single-press destructive wipe hotkeys. Open **Quick Setup > Reset Data** at the bottom of **All Modes** or **Controls > Reset Data** in-match to confirm **Reset Settings**, **Reset Personal Bests**, or **Reset All P+TMM Data** with a deliberate two-tap `A: Confirm` (exported `.tmr` setups are never deleted). Inside **Saved Lab Setups**, deleting a setup uses the explicit **Delete Setup** row with two-tap `A: Confirm`.
- **Native Replay Vault (`Replays`):** Launch **Replays** directly below **Training Lab** on **All Modes** (or via Brawl's **Vault -> Replays**) to browse Wii Vault `.bin`, SD / Brawlback `.bin` (including `YYYY-MM/` subfolders), and same-build Brawl Online `.brep` replays in `/Project+/replays/`. During playback, **Start** opens the 3-tab Replay Pause Menu (**Playback**, **Visuals**, **OSDs**); in Watch mode, **Z** pauses, **R** steps `+1f` while paused (or fast-forwards `4x` while playing), and **X** / **Y** jumps stock markers; in Live Takeover, **D-Pad Left** (or **Start -> Z**) retries instantly and **Return to Watch** sits at Row 1 of the Pause Menu.
- **P+ Code Menu shortcut (`L + R + D-Pad Down`):** Disabled by default inside Training to avoid shortcut conflicts. Re-enable it under **Controls > Allow P+ Code Menu**. Main Menu access and regular Versus matches are unchanged.

---

## Features

### Sensible Clean Defaults

**Training Lab** starts clean out of the box with no unrequested visual clutter:

- **Home Lab OSDs** default to **Off**, and every optional visualizer, particle cue, study aid, and character-specific guide (Frame Meter, Hitboxes, DI Display, Input Viewer, Combo Counter, Movement FX, Threat Range, Fighter-Specific Tech guides, and all fighter RNG/kit overrides) defaults to **Off** or **Default**.
- **Dedicated drills and scenarios** auto-enable only the OSDs relevant to that drill via **Drill Auto OSDs** (`On` by default), without modifying your Home Lab OSD toggles. Any OSD tweaks made inside a drill or scenario save independently per mode.

### Practice Modes, Drills, and Replays (18 Curated Modes)

Launch **Training Lab** for an open sandbox, jump straight into **Replays** (`Vault -> Replays` with SD `.bin`/`.brep` takeover), or pick any of the **18 curated modes and drills** from the 3-tab Boot Menu (**`All Modes`** scrolls over all 23 entries, while `L` / `R` jumps to focused category tabs). Each curated mode opens a focused 4-tab pause menu (**Setup | Visuals | OSDs | Preferences**) with `Auto-Reset`, `Random Spacing`, and **Speed & Stage** kept easy to reach without modifying your saved Home Lab config:

- **Training Lab & Replays:** Open sandbox (with **Warm-Up Playlist**, **Tech Guide**, **Move & Kill % Lab**, **Attack Stat Editor**, and **Share Setup Code**) plus direct access to Brawl's enhanced **Vault -> Replays** browser.
- **Scenarios (10 modes):** Unified Project+ setups running directly on the lab engine:
  - **Combo Lab**, **Techchase** (Offense & Defense roles with 4 CPU chaser styles), **Edgeguard** (Offense & Recovery Practice), **Shield Pressure** (Offense & Defense), and **Grab Defense**.
  - **Shield Drop** (`Full Hop U-Air`, `SHFFL Aerial`, `Up-Tilt`, `Up-Smash`, `On Plat Pressure`, `Random Mix`, and `Custom Mix` via **Edit Attack Mix**), **Ledgetech** (loaded-CPU-driven attacks calibrated across all 45 fighters), **Slide-Off** (synced rep start, tumble and grounded platform hit grading, and a toggleable frameless open-sky **Timing Cue**), **SDI Training** (loaded-CPU **Routine** across all 45 fighters plus 10 auto-swapping **Matchup Preset** drills), and **Crouch Cancel** (`Close Pressure`, `CPU Dash-In`, `Attack vs Grab`, and live PSA `CC Cutoff %`).
- **Tech & Arcade (8 modes):** Freeform skill drills and arcade targets tracking live hit rate, streaks, and timing/angle/GALINT readouts:
  - **Movement & Defense:** **L-Cancel** (1P Solo CSS with optional `Stationary CPU`, `Shielding CPU`, or `Moving CPU` Practice Dummy), **Wavedash** (3D stage-floor **Target Zone** pad, **Short-Hop 1f Grace** toggle, and separate truthful **Timing** + **Zone** readouts), **Ledgedash** (frameless 31-cell Block-Centered HUD), **Powershield**, **Float & DJC** (Peach, Mewtwo, Ness, Lucas, Yoshi, Ganondorf), and **Footstool**.
  - **Items & Targets:** **Item Training** (5 focuses, 8 verified items, `Item Fuse: Normal / Infinite`) and **Break the Targets!** (`Timed 30s`, `Timed 60s`, `Infinite`).
- **Per-Character Personal Bests:** Overall and per-character bests save automatically to SD (`bests-a.bin` / `bests-b.bin`, v2) across the Project+ cast and display live in both the Boot Menu cards and Training's CSS best-score pill.

<p align="center">
  <img src="docs/assets/03_curated_setup_menu.png" alt="SDI Training Curated Pause Menu Showing Setup Tab, Routine, Matchup Preset, Auto-Reset, and Speed & Stage" width="49%" />
  <img src="docs/assets/05_wavedash_3d_target_pad.png" alt="Wavedash Drill with 3D Stage-Floor Target Zone Pad, Borderless Timing Bar, and Separate Timing and Zone Readouts" width="49%" />
</p>

<p align="center">
  <img src="docs/assets/06_slideoff_timing_cue.png" alt="Slide-Off Training on Battlefield with Frameless Open-Sky Timing Cue and Coaching Panel" width="49%" />
  <img src="docs/assets/07_break_the_targets.png" alt="Break the Targets! on Battlefield with Native Brawl Bullseyes and Frameless Top HUD" width="49%" />
</p>

### Savestates and Input Recording

- **Savestates:** Save and load cleanly mid-attack, in hitlag, during grabs, on ledge, and with projectiles or Ice Climbers active (up to three fighters / 1-2 CPUs). Supports optional random percent variance on load.
- **12-Slot Recording (P1 and CPU):** Savestate-backed deterministic playback with instant auto-save on first Record, **Record on First Input** (`ARMED` HUD), compact `DRIVE CPU` pill, **Cancel on Input** (`Off` / `Player` / `CPU`), Smart D-Pad Left harmony, weighted random slot playback, mirrored playback, looping, per-frame input editing (**Recording > Slots > Edit Frame Inputs**), Frame Rewind, and `.tmr` SD export/import (`/Project+/tm/`).

### Programmable CPU and Combo Trainer

- **44-Fighter P+ AI Recovery:** Pure C++ offstage recovery covering all Project+ recovery families.
- **Counter Mixups, Reversals & Proximity Trigger:** Trigger counters on hit, on shield, in the air, or on ledge (`Cliff_Wait`) with custom delays, **Custom Mix**, 10-hit **Per-Hit Counters** tables, **SHFFL / FFL** pressure, **Adaptive CPU** habit tracking, and spacing-reactive **Proximity Trigger** presets under **CPU > Proximity Trigger** (`Approach Poke`, `Burst Dash`, `Anti-Air Jump`, `Ledge Trap`).
- **DI, Techs & Combo Trainer:** 10 P+ DI modes (including live 2D **Custom** stick aiming, **Survival**, **Combo**, and **Down & Away**), SDI, **Dual-Stick SDI**, ASDI, weighted tech/getup mixups, invisible techs, bury/stun mashing, and hitstun-drop **Combo Lab** auto-resets with selectable **Combo Reset** (`Both Fighters`, `CPU Only`, or `Load State`) and floating **Overhead Indicators** (**Display > Overlays & Cues > Overhead Indicators**: `Stun & Hitlag`, `Actionable (IASA)`, `Invincibility`, and `DI Stick Ring`).

### Frame Data, Visualizers, and OSDs

- **Unified Frame Meter (`Display > Frame Meter`):** Dual-row SF6-style live timeline displaying startup, active strikes, active grabs/tethers, vulnerable lag/recovery/landing, stun/hitlag, intangibility/GALINT, signed frame advantage, and optional **Move Frame Data** (`Off` / `Frame Adv` / `Always`), color-synced with the Ledgedash HUD and Overhead Indicators.
- **Hitboxes, DI Display & Debug Collision:** Native P+ hitboxes/hurtboxes (with **Classic**, **Sweetspots**, and **Priority** hitbox color modes) and real-time **DI Display** (`Off`, `Live DI`, `Survival Guide`, `Surv + Combo`, `All (+ No DI)`). **Display > Debug & Collision** groups **Launch-Angle Arrows** (`Off` / `Frame Adv` / `Always`), **Hitbox Heatmap** with reach bounds, 3D **Grab / Tether Boxes**, **Ledge-Grab Box**, and **Stage Collision**.
- **HUD Overlays & World Guides:** Native top-left **Combo Counter** (`Off` / `True` / `String (45f)`), multi-controller **Input Viewer**, **Player Color Overlays** and **CPU Color Overlays**, **Overhead Indicators**, and world-space **Threat Range** bubbles (**Display > Overlays & Cues > Threat Range**).
- **Study Tools & Inspection:** 34-field **Info Display** (up to 8 rows per fighter), read-only **Move Script (PSA)** 11-thread & FSM inspector, **Move & Kill % Lab**, and live **Attack Stat Editor** (MEM2 editing with undo and `[ATKDIFF]` export) under **Display > Debug & Collision**, plus **Share Setup Code**, **Warm-Up Playlist**, and **Tech Guide** under **Lab**.
- **21 On-Screen Displays:** Neutral monochrome cards (**OSD Style**: `Bare Text` / `Smoked` / `Solid`, `Pinned` or `Rolling` stacking, `4.0s` hold with a 3px bottom lifetime bar), **Drill Auto OSDs**, **Fade Aids on Streak**, **Show CPU OSDs** / **Timing OSDs: Misses Only** filters, 4 built-in presets (**Off**, **Essentials**, **Movement**, **Defense**) plus 3 saved custom slots (**Custom 1**..**Custom 3**, and **Custom**), and per-mode overrides.
- **Timing Bar, Movement FX, Drill Audio, Snapback Filter & Themes:** Single-focus **Input Timing Bar** (`Off` / `L-Cancel` / `Wavedash`) and **Movement FX** cues (`Off` by default, 5 native particle styles) under **Display > Overlays & Cues**, audited Heap-0 **Drill Success Sound** (`Off`, `Confirm`, `Chime`, `Clang`, `Snap`) and **Drill Miss Sound** (`Off`, `Beep`, `Tick`, `Buzz`), OEM GameCube **Snapback Filter** (**Controls > Snapback Filter**), and **Menu Accent** themes under **Controls** (including **SD Custom** via `/Project+/tm/themes/custom.ini`).
- **Colorblind Mode:** Built-in **Display > Colorblind Mode** (`Off`, `Deuteran`, `Protan`, `Tritan`) across OSDs, Frame Meter, Ledgedash HUD, Drill HUDs, Overhead Indicators, DI Display, Input Timing Bar, and Color Overlays.

<details>
<summary>Full list of 21 On-Screen Displays</summary>

- **Wavedash** (timing, angle, and short-hop frames)
- **L-Cancel** (with P+ Auto L-Cancel rule and hitlag awareness)
- **Fastfall**
- **Ledgedash** (GALINT, frames on ledge, and P+ 5-ledgegrab limit tracking)
- **Fighter Tech** (character-aware fighter tech OSD)
- **Act OoS** (action out of shieldstun)
- **Shield Advantage** (with PSA script lookahead)
- **Hit Advantage**
- **Act Out of Lag**, **Act Out of Air**, and **Act Out of Hitstun**
- **Powershield** (tracks physical, reflect, and Light->Hard timing)
- **SDI**
- **Tech Lockout** and **Mash Out**
- **Dashback** (direct, P+ Slow Turn, and failed)
- **RAR** and **B-Reverse & Wavebounce**
- **JC & Pivot Grab**
- **Boost Grab & DACUS** (including hitlag Gatling DACUS)
- **Glide Toss & Items**

</details>

<p align="center">
  <img src="docs/assets/08_hitboxes_heatmap_di.png" alt="Battlefield Capture Showing Sweetspot Hitboxes, Hitbox Heatmap Reach Bounds, and Single-Pass DI Display Trajectory Arcs" width="100%" />
</p>

### Stage, Cast, and Character Tools

- **Mid-Match Swaps & Stage Control:** Switch fighters and costumes on the 8x6 Mini-CSS grid (with `X`/`Y` costume cycling and BrawlEx custom slot support) without leaving the match, toggle stage hazards, and control moving platforms (including Fountain of Dreams left/right heights).
- **45-Fighter Tech Visual Guides & OSD:** Optional **Display > Overlays & Cues > Fighter-Specific Tech** (`Off` by default) renders character-specific 3D rays, reach arcs, blast rings, armor/window cues, and resource gauges across all 45 playable Project+ v3.2.1 fighters (including the 3D Wolf Flash Guide, Spacie shorten ticks, PKT2/teleport vectors, and bomb/C4/Din's blast radii), paired with the character-aware **Fighter Tech** OSD.
- **Universal Lab Items (`Stage & Cast > Items`):** Available for all 45 fighters with 8 verified items (plus native `Auto` signature pulls for Link, Toon Link, Peach, Diddy Kong, R.O.B., and Snake), **Item Fuse** (`Normal` / `Infinite`), **Start Holding Item**, a 4-item FIFO cap, and rebindable **Give Item** on D-Pad Up or Down.
- **Olimar Lab Kit & 25-Fighter Cast Tools:** Cast-specific RNG, charge, resource, float, glide, and kit rows filter automatically to the active matchup across **25 fighters** (plus Wario-Man), including Olimar's full Pikmin kit (`B+D-Pad Pluck`, 16 `Lineup Presets`, 5-color Pull Pool, Whistle Lead, Maturity lock, 4-slot Starting Lineup, and **Shuffle on Reset**).
- **4-Player & Offline VS Displays:** Full 4-player Training support plus opt-in read-only displays in local Offline VS (**Controls > Offline VS Displays**, rendering OSDs, Frame Meter, Info Display, and Move Script (PSA) with `extra` loaded into `PokemonResource` when Poke Balls are off, or `AssistFigureResource` when Poke Balls are on and Assist Trophies are off).

<details>
<summary>Supported character RNG, resource, and kit controls under Stage &amp; Cast</summary>

Universal **Stage & Cast > Items** (all 45 fighters, with native `Auto` pulls for Peach, Link, Toon Link, Diddy Kong, R.O.B., and Snake), plus dedicated cast rows for Peach (Turnip, F-Smash, Float), Luigi (Misfire, Misfire Power, Cyclone), Mr. Game & Watch (Judge, Oil Panic, Bucket Power), Samus (Charge, Beam, Air Bombs), Mewtwo (Shadow Ball, Hover), Lucario (Aura, Sphere), Wario (Waft) and Wario-Man (Waft), Donkey Kong (Giant Punch), Ivysaur (Solarbeam), R.O.B. (Air Boosts, Gyro Charge, Beam), Lucas (Offense Up), Squirtle (Water Gun), Sheik (Needles), King Dedede (Waddle), Snake (Tranq Ammo, Cypher), Ganondorf (Float), Ice Climbers (Nana Throw, Nana State, Nana Start Offset, Nana AI), Bowser (Fire Breath), Zero Suit Samus (Flip Jump), Ike (Quick Draw), Knuckles (Glide), Meta Knight (Glide), Pit (Glide), Charizard (Glide), and Olimar (full Pikmin kit + Shuffle on Reset).

</details>

Personal preferences (controls, OSDs, colorblind mode, input viewer, timing bar, movement FX, color overlays, DI display, frame meter, combo counter, fighter-specific tech guides, respawn auto-drop, savestate RNG, and CPU custom mixes), per-character personal bests, and exported recordings save automatically to `/Project+/tm/` on your SD card, while per-session match settings (damage, game speed, frame advance, camera, match HUD, debug/stage/fighter overrides, and recording state) boot cleanly at vanilla defaults.

---

## Documentation

| Guide | Covers |
|---|---|
| [docs/install.md](docs/install.md) | Brawlback, Dolphin, `sd.raw`, and Wii installation |
| [docs/files.md](docs/files.md) | SD card `/Project+/tm/` layout, layout v2 settings (20 areas), v2 per-character bests, and `.tmr` recordings |
| [docs/formats.md](docs/formats.md) | Binary container specifications (`TMPK` packed RELs, `TMSF`/`TMBF`/`TMRF` files, share codes, `.brep`/`.bin` replays) |
| [docs/limitations.md](docs/limitations.md) | Current limitations, offline-only scope, and hardware testing status |
| [docs/building.md](docs/building.md) | Compiling from source (`Normal`, `PERF=1`, `TELEMETRY=0`), module budgets, and `make verify-release` |
| [docs/testing.md](docs/testing.md) | Release gate, host unit tests, and automated Dolphin suites (including `test-wii-strict` and `test-torture`) |
| [docs/internals.md](docs/internals.md) & [docs/internals-extra.md](docs/internals-extra.md) | Plugin architecture, hooks, memory layout, and extra-module services |

### Quick Build

Requires devkitPro MSYS2 and Python 3.8+ (3.10 recommended); `make tools` downloads Metrowerks CodeWarrior 4.2 and `elf2rel` automatically. Running `make check-host` requires Visual Studio Build Tools (32-bit x86 C++ on Windows) or `g++ -m32` / `clang++ -m32` on Linux.

```bash
make tools               # download CodeWarrior 4.2 and elf2rel
make -j4                 # build build/TrainingMode.rel
make TELEMETRY=0 -j4     # build release binary without test telemetry (build/release/TrainingMode.rel)
make check-host          # run host unit, layout, and text-fit tests
make verify-release      # run full 3-config build, headroom, generator, and host test gate
```

---

## Community and Bug Reports

- **Discord:** [Join the P+TMM Discord](https://discord.gg/WHNtJd2KAJ) for test builds, discussion, and setup help.
- **Bug Reports:** Open a [GitHub Issue](https://github.com/skierrz/pplus-training-mode/issues) with your platform (Dolphin or Wii), fighter, stage, settings, and steps to reproduce.

---

## AI Use and Credits

### Development and AI Use

P+TMM is developed with AI coding assistance under continuous human direction, code review, and controller playtesting. AI tools help accelerate implementation and test coverage, while the architecture, game mechanics, and UI follow standard engineering and Project+ modding practices.

The plugin splits across scene-loaded Wii `.rel` modules (`stub`, `match`, `menu`, `extra`, plus mutually exclusive Slot-2 mode-family modules in MEM2) to fit cleanly within Brawl's MEM1 and MEM2 heaps, keeps SD save formats backwards-compatible, and compiles with zero warnings across all build configurations (`Normal`, `PERF=1`, `TELEMETRY=0`). Changes are gated by host unit tests, automated Dolphin gameplay suites, a 14-category torture suite, and strict Wii-compatibility checks (`MMU`, accurate CPU cache, `DSP LLE`, non-JIT CPU, and 4-player heap fragmentation).

Frame windows, fighter states, memory addresses, and physics rules are verified against Project+ 3.2.1 source, Brawl disassembly, and live Dolphin runtime behavior rather than assumed from Melee. Menus and overlays are built natively on Wii GX hardware for 480i CRTs and high-IR Dolphin in both `16:9` and `4:3`, using standard Smash and Project+ terminology, a unified action-state color system with colorblind modes, and controller-tested navigation across GameCube and Wii controllers.

### Credits

P+TMM builds on years of reverse engineering, tooling, and training-mod groundwork by the Project+ and Brawl modding community. See [CREDITS.md](CREDITS.md) for full details and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the file-by-file record and licenses.

- **Wisp** - [ProjectPunch](https://github.com/WispSSBM/ProjectPunch) (MIT), the pioneering Project+ training plugin whose frame advance, ledgedash/GALINT tracking, frame advantage, color overlays, and fighter-state tools P+TMM builds directly on (with Wisp's blessing).
- **ilikepizza107** - P+TMM logo artwork, plus the Partially Invisible Techs design used by ProjectPunch's invisible-tech trainer.
- **fudgepop01** - [PPlusAI](https://github.com/fudgepop01/PPlusAI) and SuperTraining, whose 44-fighter recovery framework, Combo Trainer, Hitbox Heatmap, Adaptive CPU, and PSA Inspector specification underpin major parts of P+TMM (adapted with express permission).
- **lil klon** - ProjectPunch dummy tools (Record on First Input, On-Ledge reversals, weighted reversal slots) and Project+ 3.2.1 research notes, used with permission.
- **0xburn** - [Ethical Melee Unlocked](https://github.com/0xburn/ethical-melee-unlocked) (GPL-2.0-or-later), whose feathered Replay Takeover HUD layout and replay marker ergonomics were adapted onto Wii GX for P+TMM's Replay Takeover mode.
- **Project+ Development Team & PMDT** - [Project+](https://projectplusgame.com), including **Eon**, **QuickLava** ([PowerPC-Assembly-Functions](https://github.com/QuickLava/PowerPC-Assembly-Functions)), **Magus**, **DukeItOut**, **Fracture17** ([ProjectMCodes](https://github.com/Fracture17/ProjectMCodes) symbol/code references), and **Kapedani**.
- **Sammi Husky** - [Syriinge](https://github.com/Sammi-Husky/Syriinge), [SyriingePluginTemplate](https://github.com/Sammi-Husky/SyriingePluginTemplate) (MIT), and [BrawlHeaders](https://github.com/Sammi-Husky/BrawlHeaders), which make C++ plugins inside Brawl possible.
- **[doldecomp/brawl](https://github.com/doldecomp/brawl)** (CC0) and **[BrawlRE](https://github.com/BrawlRE/BrawlRE.github.io)** (MIT) for reverse engineering and documenting Brawl's internals.
- **[Brawl Online](https://brawlonline.net)** (with sarahkittyy's permission) and the **[Brawlback](https://github.com/Brawlback-Team)** team for rollback memory ranges, Dolphin tooling, and loader architecture research.

---

## License

Copyright (c) 2026 skier. Original code in this repository is licensed under **GPL-3.0-or-later** ([LICENSE](LICENSE)). Adapted and third-party components retain their respective licenses in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This project is not affiliated with Project+, Brawl Online, Brawlback, or Nintendo. No game assets are included; you must provide your own copy of Super Smash Bros. Brawl and Project+.
