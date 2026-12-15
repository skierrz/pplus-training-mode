<div align="center">

<img src="docs/assets/logo.png" alt="Project+ Training Mode Mod (P+TMM) Logo by ilikepizza107" title="Logo by ilikepizza107" width="160" />

# Project+ Training Mode Mod (P+TMM)

A free, open-source practice lab for **Project+ v3.2.1** with savestates, live replay takeover, focused drills and scenarios, programmable CPUs, and 60 fps frame-data visuals.

[![Download Releases](https://img.shields.io/badge/Releases-Download-16A34A?style=for-the-badge&logo=github&logoColor=white)](https://github.com/skierrz/pplus-training-mode/releases)
[![Discord](https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/WHNtJd2KAJ)
[![Project+ v3.2.1](https://img.shields.io/badge/Project%2B-v3.2.1-00B4A6?style=for-the-badge)](https://projectplusgame.com)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-3B82F6?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Join the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ)** for test builds, setup help, bug reports, and shared `.tmr` setups.

> [!NOTE]
> **AI Use and Credits:** P+TMM is developed with AI assistance and builds on years of foundational Project+ and Brawl modding work. Every feature is backed by Project+ 3.2.1 research, Wii GX UI design, automated Dolphin testing, and hands-on playtesting. [Read the full disclosure and credits](#ai-use-and-credits).

<p align="center">
  <img src="docs/assets/01_boot_mode_select.png" alt="CSS Boot Menu (All Modes 1/3) with 3-Tab Mode Select" width="49%" />
  <img src="docs/assets/02_lab_menu_display.png" alt="In-Match Lab Menu Display Tab with Sidebar and Active Override Pills" width="49%" />
</p>

<p align="center">
  <img src="docs/assets/04_inmatch_hud_frame_meter.png" alt="Battlefield In-Match HUD Showing Compact OSDs, Combo Counter, Overhead Indicators, Input Viewer, and Unified Frame Meter" width="100%" />
</p>

---

## Installation

Download the latest release from [GitHub Releases](https://github.com/skierrz/pplus-training-mode/releases) (your normal Project+ netplay setup stays untouched):

### Brawl Online (`v0.2.47+`)
1. Download **`TrainingMode-<version>-Dolphin-sd.zip`** and unzip it anywhere you will not delete it (like Documents or Desktop).
2. In Brawl Online, click **Games** (left side), then click **Add mod folder** (bottom-right).
3. Pick the folder you just unzipped and click **Add**.
4. **To play:** **right-click** the new entry in the right-hand games list and click **Play offline** *(left-clicking opens the room screen, so do not click **Create room**. Ignore the Cobalt icon if it shows one - it still opens Training Mode)*.

### Brawlback
1. Download **`TrainingMode-<version>-Dolphin-sd.zip`** (do **not** unzip it).
2. Open Brawlback **Settings -> Configs** and drag the `.zip` right onto the window.
3. **To play:** open **Play**, click the **Offline** tab (top-right, next to **Netplay**), choose **P+ Training Mode Mod (P+TMM)**, and click **Play offline** *(switch back to **Netplay -> Project+** anytime)*.

### Standalone Dolphin or Wii
- **Standalone Dolphin:** Unzip `sd.raw` from `Dolphin-sd.zip` -> set it as Dolphin's **SD Card Path** (**Insert SD Card** and **Allow Writes to SD Card** ON, **Automatically Sync with Folder** OFF) -> launch **Project+ Offline Launcher**.
- **Wii or Existing P+ SD Card:** Copy `TrainingMode.rel` into `Project+/pf/plugins/`. Delete `TrainingMode.rel` to uninstall.

See [docs/install.md](docs/install.md) for manual Brawl Online `Add game` paths, custom Brawlback `sd.raw` setup, Dolphin SD Card Sync steps, and `.bin`/`.brep` replay folders.

> **Note on ProjectPunch:** Project+ does not have enough memory to run P+TMM alongside [ProjectPunch](https://github.com/WispSSBM/ProjectPunch), so keep only one plugin in `Project+/pf/plugins/`. P+TMM carries over ProjectPunch's core training tools (frame advance, ledgedash/GALINT HUD, color overlays, invisible techs, and frame advantage) with Wisp's blessing.

**Requirements:** Offline **Project+ v3.2.1** with a USA **Super Smash Bros. Brawl** (`RSBE01` rev 2) disc image on **Brawl Online**, **Brawlback**, **Dolphin**, or **Wii** (automated strict-Wii checks pass in Dolphin, while physical Wii hardware is not thoroughly tested yet). Automatically inactive in netplay.

---

## What You Can Practice

Want the full list of all 18 modes, 21 OSDs, and cast tools? See **[Full Feature Reference](docs/features.md)** or **[Changelog](CHANGELOG.md)**.

- **Live Replay Takeover:** Watch and take over Wii `.bin`, Brawlback `.bin`, and same-build Brawl Online `.brep` replays right inside **Vault -> Replays** with instant retry.
- **Clean Defaults & 18 Focused Modes:** Training Lab boots clean with vanilla visuals, plus 10 P+ Scenarios and 8 Tech & Arcade Drills with per-character Personal Bests.

<p align="center">
  <img src="docs/assets/09_replay_takeover.png" alt="Replay Takeover on Pokemon Stadium 2 Showing Bottom Feathered Seekbar HUD, Native P1 and P2 Portraits, and Slanted Gold YOU Emblem" width="100%" />
</p>

<p align="center">
  <img src="docs/assets/03_curated_setup_menu.png" alt="SDI Training Curated Pause Menu Showing Setup Tab, Routine, Matchup Preset, Auto-Reset, and Speed & Stage" width="49%" />
  <img src="docs/assets/05_wavedash_3d_target_pad.png" alt="Wavedash Drill with 3D Stage-Floor Target Zone Pad, Borderless Timing Bar, and Separate Timing and Zone Readouts" width="49%" />
</p>

<p align="center">
  <img src="docs/assets/06_slideoff_timing_cue.png" alt="Slide-Off Training on Battlefield with Frameless Open-Sky Timing Cue and Coaching Panel" width="49%" />
  <img src="docs/assets/07_break_the_targets.png" alt="Break the Targets! on Battlefield with Native Brawl Bullseyes and Frameless Top HUD" width="49%" />
</p>

- **Savestates & Shareable Recordings:** Save or load mid-attack, in hitlag, or on ledge, and record, edit, or share `.tmr` setups for both Player and CPU.
- **Real P+ CPU Practice:** 44-fighter offstage recovery, custom counter mixes, 10 DI modes, weighted techs, Proximity Triggers, and Adaptive CPU.
- **60 fps Frame Data & Visuals:** SF6-style Frame Meter, Hitboxes & Heatmap, single-pass DI arcs, Overhead Indicators, Input Viewer, Colorblind Mode, and 21 OSDs.
- **Character Tools & Study Aids:** 45-fighter tech guides, universal Lab Items (`Infinite` fuse), 25-fighter cast kits (incl. Olimar), Move & Kill % Lab, Attack Stat Editor, and Snapback Filter.

<p align="center">
  <img src="docs/assets/08_hitboxes_heatmap_di.png" alt="Battlefield Capture Showing Sweetspot Hitboxes, Hitbox Heatmap Reach Bounds, and Single-Pass DI Display Trajectory Arcs" width="100%" />
</p>

---

## Quick Controls

GameCube, Classic Controller, Wii Remote + Nunchuk, and Sideways Wii Remote are supported everywhere.

| Action | GameCube |
|---|---|
| Boot to Versus instead of Training | Hold `X` or `Y` |
| Reopen Boot Menu on Character Select | `L + R` |
| Open / Close Lab or Replay Pause Menu | `Start` |
| Quick-Retry (Curated Modes & Live Replay Takeover) | `Start -> Z` |
| Save / Load Savestate (or Instant Retry in Replay Takeover) | Hold `D-Pad Right` / Tap `D-Pad Left` |
| Place CPU in front of P1 (rebindable) | `D-Pad Down` |

<details>
<summary>Wii controllers (Classic, Nunchuk, Sideways), extra shortcuts &amp; Replay controls</summary>

### Character Select (Boot Menu)

| Action | GameCube | Classic | Nunchuk | Sideways Wii Remote |
|---|---|---|---|---|
| Boot to Versus instead of Training | Hold `X` or `Y` | Hold `X` or `Y` | Hold `-` | Hold `-` |
| Switch tabs (`All Modes`, `Scenarios`, `Tech & Arcade`) | `L` / `R` | `L` / `R` (`ZL` / `ZR`) | `-` / `+` | `-` / `+` |
| Select entry | `A` | `A` | `A` | `2` |
| Close to CSS / Hold to exit to Solo | Tap / Hold `B` | Tap / Hold `B` | Tap / Hold `B` | Tap / Hold `1` |
| Reopen Boot Menu from CSS | `L + R` | `L + R` | `C + Z` | `- + B` |

### In-Match

| Action | GameCube | Classic | Nunchuk | Sideways Wii Remote |
|---|---|---|---|---|
| Open / Close Lab or Replay Menu | `Start` | `+` | `+` | `+` |
| Quick-Retry (Curated Modes & Takeover) | `Start -> Z` | `+ -> ZL / ZR` | `+ -> Z` | `+ -> -` |
| Coarse `+/-10` on wide numeric rows | Hold `R` + Left/Right | Hold `R` + Left/Right | Hold `1` + Left/Right | Hold `B` + Left/Right |
| Cycle costume (Fighter Swap Mini-CSS) | `X` / `Y` | `X` / `Y` | `C` / `2` | `A` |
| Save / Load State (or Takeover Retry) | Hold `D-Pad Right` / `D-Pad Left` | Hold `D-Pad Right` / `D-Pad Left` | Hold `D-Pad Right` / `D-Pad Left` | Hold `- + D-Pad Right` / `- + D-Pad Left` |
| Place CPU in front of P1 (rebindable) | `D-Pad Down` | `D-Pad Down` | `D-Pad Down` | `- + D-Pad Down` |
| Cycle focus / Refill item (Item Training) | `L + D-Pad Up` / `D-Pad Right` | `L + D-Pad Up` / `D-Pad Right` | `C + D-Pad Up` / `D-Pad Right` | `- + D-Pad Up` / `- + D-Pad Right` |

### Replay Playback (`Vault -> Replays`)

- **Watch mode:** `Start` (`+`) opens the 3-tab Replay Pause Menu (**Playback | Visuals | OSDs**), `Z` pauses, `R` steps `+1f` while paused (or holds `4x` fast-forward), `X` / `Y` jumps stock markers, and `B` hides/shows the HUD.
- **Live Takeover:** `D-Pad Left` (or `Start -> Z`) retries instantly, **Return to Watch** sits at Row 1 of the Pause Menu, and you can export any moment as a `.tmr` setup.

</details>

- **Sidebar** is the default menu layout (**Brawl Training** and **Credits** live at the bottom, and you can switch to **Top Tabs** under **Controls > Menu Style**). Destructive resets and **Delete Setup** always require two-tap `A: Confirm`.
- Project+'s Code Menu shortcut (`L + R + D-Pad Down`) is off by default in Training to prevent accidental triggers (**Controls > Allow P+ Code Menu**).

---

## Guides and Documentation

| Guide | Covers |
|---|---|
| [docs/features.md](docs/features.md) | Exhaustive reference of all 18 modes, 21 OSDs, visualizers, study tools, items, and cast controls |
| [CHANGELOG.md](CHANGELOG.md) | Full release history and detailed changes since `v1.0.1-pre3` |
| [docs/install.md](docs/install.md) | Brawl Online, Brawlback, Dolphin, `sd.raw`, Wii, and Replay Vault walkthrough |
| [docs/limitations.md](docs/limitations.md) | Known limitations, offline-only scope, and hardware testing status |

<details>
<summary>Building from source &amp; technical documentation</summary>

Requires devkitPro MSYS2 and Python 3.8+ (3.10 recommended). `make tools` downloads CodeWarrior 4.2 and `elf2rel`, and `make check-host` requires Visual Studio Build Tools (32-bit x86) on Windows or `g++ -m32` / `clang++ -m32` on Linux.

```bash
make tools               # download CodeWarrior 4.2 and elf2rel
make -j4                 # build build/TrainingMode.rel
make TELEMETRY=0 -j4     # build release binary (build/release/TrainingMode.rel)
make check-host          # run host unit, layout, and text-fit tests
make verify-release      # run full 3-config build, headroom, generator, and host gate
```

| Technical Doc | Covers |
|---|---|
| [docs/building.md](docs/building.md) | Build configurations (`Normal`, `PERF=1`, `TELEMETRY=0`), module budgets, and `make verify-release` |
| [docs/testing.md](docs/testing.md) | Host unit tests, fuzzers, automated Dolphin suites, and strict Wii-compatibility checks |
| [docs/files.md](docs/files.md) | SD card `/Project+/tm/` layout, layout v2 settings, per-character bests, and `.tmr` recordings |
| [docs/formats.md](docs/formats.md) | Binary container specs (`TMPK` packed RELs, `TMSF`/`TMBF`/`TMRF`, share codes, `.brep`/`.bin`) |
| [docs/internals.md](docs/internals.md) & [docs/internals-extra.md](docs/internals-extra.md) | Plugin architecture, hooks, memory layout, and extra-module services |

</details>

---

## Community and Bug Reports

- **Discord:** [Join the P+TMM Discord](https://discord.gg/WHNtJd2KAJ) for test builds, discussion, and setup help.
- **Bug Reports:** Open a [GitHub Issue](https://github.com/skierrz/pplus-training-mode/issues) with your platform (Brawl Online, Brawlback, Dolphin, or Wii), fighter, stage, settings, and steps to reproduce.

---

## AI Use and Credits

### Development and AI Use

P+TMM is developed with AI coding assistance under continuous human direction, code review, and controller playtesting. Every frame window, fighter state, memory address, and physics rule is verified against Project+ 3.2.1 source, Brawl disassembly, and live Dolphin runtime behavior, with native Wii GX menus and overlays built for `16:9`, `4:3`, and 480i CRTs. Changes are gated by automated host unit tests, fuzzers, Dolphin gameplay suites, and strict Wii-compatibility checks (see the technical documentation section above for architecture and test details).

### Credits

Built on years of Project+ and Brawl modding groundwork. See [CREDITS.md](CREDITS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for full attributions and licenses.

- **[Wisp](https://github.com/WispSSBM)** - [ProjectPunch](https://github.com/WispSSBM/ProjectPunch) (MIT), core training tools adapted with Wisp's blessing.
- **[ilikepizza107](https://github.com/ilikepizza107)** - P+TMM logo artwork and Partially Invisible Techs design.
- **[fudgepop01](https://github.com/fudgepop01)** - [PPlusAI](https://github.com/fudgepop01/PPlusAI) recovery and SuperTraining (Combo Trainer, Heatmap, Adaptive CPU, PSA Inspector), adapted with permission.
- **[lil klon](https://github.com/lilklon)** - ProjectPunch dummy tools and Project+ 3.2.1 research notes, used with permission.
- **[0xburn](https://github.com/0xburn)** - [Ethical Melee Unlocked](https://github.com/0xburn/ethical-melee-unlocked) (GPL-2.0-or-later), Replay Takeover HUD layout and marker ergonomics.
- **Project+ Development Team & PMDT** - [Project+](https://projectplusgame.com), including **Eon**, **[QuickLava](https://github.com/QuickLava)** ([PowerPC-Assembly-Functions](https://github.com/QuickLava/PowerPC-Assembly-Functions)), **Magus**, **DukeItOut**, **[Fracture17](https://github.com/Fracture17)** ([ProjectMCodes](https://github.com/Fracture17/ProjectMCodes)), and **Kapedani**.
- **[Sammi Husky](https://github.com/Sammi-Husky)** - [Syriinge](https://github.com/Sammi-Husky/Syriinge), [SyriingePluginTemplate](https://github.com/Sammi-Husky/SyriingePluginTemplate) (MIT), and [BrawlHeaders](https://github.com/Sammi-Husky/BrawlHeaders).
- **[doldecomp/brawl](https://github.com/doldecomp/brawl)** (CC0) and **[BrawlRE](https://github.com/BrawlRE/BrawlRE.github.io)** (MIT) for Brawl reverse engineering and documentation.
- **[Brawl Online](https://brawlonline.net)** (with **[sarahkittyy](https://github.com/sarahkittyy)**'s permission) and **[Brawlback](https://github.com/Brawlback-Team)** for rollback memory ranges and loader/Dolphin research.

---

## License

Copyright (c) 2026 **[skier](https://github.com/skierrz)**. Original code is licensed under **GPL-3.0-or-later** ([LICENSE](LICENSE)), and adapted third-party components retain their licenses in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Not affiliated with Project+, Brawl Online, Brawlback, or Nintendo. No game assets are included - you must provide your own copy of Super Smash Bros. Brawl and Project+.
