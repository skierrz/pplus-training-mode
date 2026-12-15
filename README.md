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

### Option 1: Brawl Online (`v0.2.47+`, Games / Add Mod Folder)

Brawl Online enables SD card writes by default and isolates the Wii save store per custom game, keeping your normal Project+ netplay card and save untouched.

1. Download `TrainingMode-<version>-Dolphin-sd.zip` from [Releases](https://github.com/skierrz/pplus-training-mode/releases) and extract it to a permanent folder outside Downloads (it contains `sd.raw` and `Launcher/Project+ Offline Launcher.dol`).
2. In Brawl Online, open the **Games** tab in the left sidebar and click **Add mod folder** in the right sidebar.
3. Select the extracted folder and click **Add**. Brawl Online automatically detects `Launcher/Project+ Offline Launcher.dol`, `sd.raw`, and your Brawl disc from Settings.
4. **Right-click** the entry in **Games** (or on a Home game chip) and click **Play offline**, or choose it from the arrow on the **Launch** button on the **Play** page. Do not click **Create room**.

*(Using your own patched `sd.raw`? Open **Games -> Add game**, click **Use my Brawl disc** under **Disc image**, set **SD card image** to your patched `sd.raw`, and set **Mod launcher** to `Project+ Offline Launcher.dol` - leaving **Mod launcher** blank or selecting Netplay Launcher loads `NETPLAY.GCT`, where P+TMM stays disabled. See [docs/install.md](docs/install.md) for default Brawl Online launcher paths on Windows, macOS, and Linux.)*

### Option 2: Brawlback (One-Step Game Config)

Do not replace your **Fresh Project+ SD card** under **Settings -> Game Files**; importing a separate game config keeps your regular Project+ rollback setup untouched.

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) (it includes an embedded Brawlback `game.json`).
2. Open Brawlback **Settings -> Configs** and drag and drop the `.zip` directly onto the window without extracting it (or click **Browse** and select the `.zip`).
3. On the **Play** screen, switch to the **Offline** tab, select **P+ Training Mode Mod (P+TMM)**, and click **Play offline**. Switch back to **Project+** on the **Netplay** tab for rollback netplay.

*(Already have an `sd.raw` with P+TMM installed? Keep it in a permanent folder outside Downloads, drag `TrainingMode-Brawlback-config.json` from `TrainingMode-<version>-SD-card-files.zip` onto **Settings -> Configs**, and pick your `sd.raw` when prompted.)*

### Option 3: Pre-Packed SD Card Image (Standalone Project+ Dolphin)

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) or grab the latest test build in the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ).
2. Extract `sd.raw` to a separate folder.
3. In Dolphin (**Config -> Wii -> SD Card Settings**), point **SD Card Path** at that `sd.raw`, enable **Insert SD Card** and **Allow Writes to SD Card**, and uncheck **Automatically Sync with Folder**.
4. Launch **Project+ Offline Launcher** with your Super Smash Bros. Brawl (USA, `RSBE01` rev 2) ISO.

### Option 4: Add to an Existing Project+ v3.2.1 Build (Dolphin or Wii)

Download `TrainingMode.rel` (or `TrainingMode-<version>-SD-card-files.zip`) from [Releases](https://github.com/skierrz/pplus-training-mode/releases) and copy `TrainingMode.rel` into `Project+/pf/plugins/` on your SD card.

- **Dolphin (`sd.raw`):** Open **Options -> Configuration -> Wii -> SD Card Settings**, enable **Insert SD Card** and **Allow Writes to SD Card**, click **Unpack SD Card Now**, copy `TrainingMode.rel` into `Project+/pf/plugins/`, then click **Pack SD Card Now**.
- **Wii:** Copy `TrainingMode.rel` directly into `Project+/pf/plugins/` on your SD card.

Delete `TrainingMode.rel` to uninstall. No other files in your Project+ build are modified. See [docs/install.md](docs/install.md) for the full setup walkthrough.

> **Note on ProjectPunch:** Project+ does not have enough memory to load P+TMM alongside [ProjectPunch](https://github.com/WispSSBM/ProjectPunch), so keep only one plugin in `Project+/pf/plugins/` at a time. P+TMM builds on Wisp's MIT-licensed ProjectPunch work (with Wisp's blessing) and carries over its core training tools (frame advance, ledgedash/GALINT HUD, color overlays, invisible techs, and frame advantage) so you keep those features when switching.

### Requirements

- **Project+ v3.2.1**
- **Super Smash Bros. Brawl** (USA, `RSBE01` rev 2) disc image
- **Brawl Online**, **Brawlback**, **Dolphin**, or **Wii** (Dolphin is the primary test target; strict Wii-compatibility suites covering MMU, accurate CPU cache, DSP LLE, and heap checks pass in Dolphin, though physical Wii hardware is not thoroughly tested yet)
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

Looking for every mode, OSD, cast control, and visualizer? See the **[Full Feature Reference](docs/features.md)** or read the **[Changelog](CHANGELOG.md)**.

### Clean Defaults and 18 Curated Modes

**Training Lab** boots clean at vanilla Project+ match visuals (all optional OSDs, visualizers, study telemetry, and overrides default to **Off**), while dedicated modes auto-enable only their relevant feedback without touching your saved Home Lab rig.

From the 3-tab Boot Menu (**All Modes**, **Scenarios**, **Tech & Arcade**), launch **Training Lab**, **Replays**, or any of **18 isolated modes** with a focused 4-tab pause menu (**Setup | Visuals | OSDs | Preferences**) and per-character SD Personal Bests:

- **10 Scenarios:** **Combo Lab**, **Techchase** (Offense & Defense), **Edgeguard** (Offense & Recovery), **Shield Pressure** (Offense & Defense), **Grab Defense**, **Shield Drop**, **Ledgetech** (45-fighter loaded-CPU attacks), **Slide-Off** (synced start & open-sky **Timing Cue**), **SDI Training** (loaded-CPU **Routine** + 10 instant-swap **Matchup Presets**), and **Crouch Cancel** (4 situations + live PSA `CC Cutoff %`).
- **8 Tech & Arcade Drills:** Freeform **L-Cancel** (solo + optional Practice Dummy), **Wavedash** (3D floor **Target Zone** pad & **Short-Hop 1f Grace**), **Ledgedash** (frameless 31-cell Block-Centered HUD), **Powershield**, **Float & DJC**, **Footstool**, **Item Training** (5 focuses, 8 items, `Item Fuse`), and **Break the Targets!**.

<p align="center">
  <img src="docs/assets/03_curated_setup_menu.png" alt="SDI Training Curated Pause Menu Showing Setup Tab, Routine, Matchup Preset, Auto-Reset, and Speed & Stage" width="49%" />
  <img src="docs/assets/05_wavedash_3d_target_pad.png" alt="Wavedash Drill with 3D Stage-Floor Target Zone Pad, Borderless Timing Bar, and Separate Timing and Zone Readouts" width="49%" />
</p>

<p align="center">
  <img src="docs/assets/06_slideoff_timing_cue.png" alt="Slide-Off Training on Battlefield with Frameless Open-Sky Timing Cue and Coaching Panel" width="49%" />
  <img src="docs/assets/07_break_the_targets.png" alt="Break the Targets! on Battlefield with Native Brawl Bullseyes and Frameless Top HUD" width="49%" />
</p>

### Native Replay Vault, Savestates, and Recording

- **Replay Vault & Live Takeover:** Enhances Brawl's native **Vault -> Replays** browser for Wii `.bin`, SD / Brawlback `.bin` (`YYYY-MM/`), and same-build Brawl Online `.brep` replays with live player takeover, stock jumps, frame stepping, instant `D-Pad Left` retry, and `.tmr` export.
- **Savestates & 12-Slot Recording:** Mid-attack, hitlag, grab, ledge, projectile, and Ice Climbers savestates (up to 8 quick slots + `.tms` SD saves), plus deterministic 12-slot P1/CPU recording with **Record on First Input**, **Cancel on Input**, **Edit Frame Inputs**, Frame Rewind, and shareable `.tmr` setups.
- **Programmable CPU & Combo Trainer:** 44-fighter pure-C++ PPlusAI recovery, 10 Project+ DI modes (including live 2D Custom aiming), SDI/ASDI, weighted counter & tech mixups, 10-hit **Per-Hit Counters**, **Adaptive CPU**, **Proximity Triggers**, and hitstun-drop auto-resets.

### Frame Data, Visualizers, Study Tools, and Cast Controls

- **Live Visuals & 21 OSDs:** Unified SF6-style **Frame Meter**, native hitboxes (`Classic` / `Sweetspots` / `Priority`), single-pass **DI Display**, **Input Timing Bar**, **Movement FX**, **Overhead Indicators**, **Player / CPU Color Overlays**, **Input Viewer**, **Combo Counter**, **Colorblind Mode**, **Drill Audio** cues, **Snapback Filter**, **SD Custom** `.ini` themes, and **21 On-Screen Displays** (`Pinned` or `Rolling`, 4 presets + 3 custom slots).
- **Study Tools & Debug Inspection:** Live **Move & Kill % Lab**, live MEM2 **Attack Stat Editor**, **Share Setup Code**, 4 **Warm-Up Playlists**, 22-entry **Tech Guide**, 34-metric **Info Display**, read-only **Move Script (PSA)** inspector, **Hitbox Heatmap**, and 3D **Grab / Tether / Ledge** boxes.
- **Stage, Items & Cast Tools:** Mid-match 8x6 Mini-CSS **Fighter Swap**, stage hazard/platform controls, **45-fighter tech visual guides**, universal **Stage & Cast > Items** (`Item Fuse: Normal / Infinite`), cast-specific RNG/resource/kit rows across **25 fighters** (plus Wario-Man and Olimar's full Pikmin kit), 4-player Training, and opt-in read-only **Offline VS Displays**.

<p align="center">
  <img src="docs/assets/08_hitboxes_heatmap_di.png" alt="Battlefield Capture Showing Sweetspot Hitboxes, Hitbox Heatmap Reach Bounds, and Single-Pass DI Display Trajectory Arcs" width="100%" />
</p>

See the **[Full Feature Reference](docs/features.md)** for the complete list of all 21 OSDs, cast controls, study tools, and SD persistence rules.

---

## Documentation

| Guide | Covers |
|---|---|
| [docs/features.md](docs/features.md) | Exhaustive reference of all 18 curated modes, 21 OSDs, visualizers, study tools, items, and cast controls |
| [CHANGELOG.md](CHANGELOG.md) | Full release history and detailed changes since `v1.0.1-pre3` |
| [docs/install.md](docs/install.md) | Brawl Online, Brawlback, Dolphin, `sd.raw`, and Wii installation |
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
- **Bug Reports:** Open a [GitHub Issue](https://github.com/skierrz/pplus-training-mode/issues) with your platform (Brawl Online, Brawlback, Dolphin, or Wii), fighter, stage, settings, and steps to reproduce.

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
