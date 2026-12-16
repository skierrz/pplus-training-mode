# Building

Project+ Training Mode Mod (`P+TMM`) is built with Metrowerks CodeWarrior 4.2 (`mwcceppc`, `mwldeppc`) and `elf2rel` (the same toolchain used by Syriinge and `SyriingePluginTemplate`), plus Python 3.8 or newer (standard library only) to pack the modules into one file.

The build produces `build/TrainingMode.rel`: a compact stub plugin (module ID `21581`) with eight scene-loaded modules (`match`, `menu`, `extra`, plus five mutually exclusive Slot-2 modules: `extra_replay`, `extra_lab`, `extra_scen`, `extra_drills`, and `extra_char`) appended to it. Because the toolchain binaries are Windows executables, these build instructions target Windows.

## Requirements

- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with its bundled MSYS2 (`make`, `sh`, `sed`, `awk`, `tr`). `devkitPPC` itself is not needed and `DEVKITPPC` does not need to be set.
- Python 3.8 or newer (standard library only) for `scripts/pack-rel.py`, `scripts/rel-exports.py`, `scripts/verify_release.py`, and the `scripts/gen_*.py` table generators.
- Git (included with devkitPro MSYS2 or Git for Windows).
- Network access to `github.com` for the one-time `make tools` download.

Clone into a path without spaces; `make` does not handle spaces in build paths.

## Quick Start

Open devkitPro's MSYS2 shell (`msys2/msys2.exe` inside your devkitPro installation), then run:

```sh
git clone --recurse-submodules https://github.com/skierrz/pplus-training-mode.git pplus-training-mode
cd pplus-training-mode
make tools
make
```

If you cloned without `--recurse-submodules`, initialize submodules first:

```sh
git submodule update --init --recursive
```

`make tools` runs `scripts/fetch-tools.sh`, downloading CodeWarrior 4.2 and `elf2rel` from [SyriingePluginTemplate](https://github.com/Sammi-Husky/SyriingePluginTemplate) at a pinned commit into `tools/` (git-ignored) and verifying every file's SHA-256 hash. To copy them from a local checkout instead, run `make tools TOOLS_SRC=path/to/SyriingePluginTemplate`.

### Using PowerShell or Another Shell

Any Windows shell works as long as devkitPro's `msys2/usr/bin` folder appears ahead of other `make`/`sh` installations on `PATH`:

```powershell
$env:PATH = "<devkitPro>\msys2\usr\bin;" + $env:PATH
make
```

Or as a one-off command from any prompt:

```sh
<devkitPro>\msys2\usr\bin\bash.exe -lc "cd /c/path/to/pplus-training-mode && make"
```

## Build Configurations and Targets

| Command | Effect |
|---------|--------|
| `make` | Incremental release build (`build/TrainingMode.rel`) |
| `make SLOT2=<mod>` | Faster inner-loop build (`extra_lab`, `extra_scen`, `extra_drills`, `extra_char`, `extra_replay`, or `all` default): skips rebuilding untouched sibling Slot-2 `.rel` files when already built on disk |
| `make V=1` | Same, printing full compiler and linker commands |
| `make PERF=1` | Instrumented benchmark build (`build/perf/TrainingMode.rel`, used by `make PERF=1 test-perf`) |
| `make TELEMETRY=0` | Release build stripping test-only RAM telemetry blocks (`build/release/TrainingMode.rel`) |
| `make VERSION_MARK="<label>"` | Override the on-screen version watermark via generated `$(BUILD)/version_mark.h` (up to 24 printable ASCII chars, keeping tracked files clean) |
| `make NIGHTLY=1` | Enable experimental nightly features such as Character Training in Boot Mode Select (default `NIGHTLY=0` keeps stable tagged-release behavior) |
| `make verify-release` | Full release gate: builds `Normal`, `PERF=1`, and `TELEMETRY=0` (9 ELFs each; 0 warnings + budgets + `PERF=1` `main` headroom `>= 512 B` + PowerPC stack checks on every config), runs ELF `.symtab` + PPC `lis`/`addi`/`ori` telemetry scrub on `build/release/`, runs `make check-host`, and verifies all `scripts/gen_*.py --check` tables |
| `make check-host` | Regenerates compressed tables, runs Python tooling/guardrail checks, and executes native 32-bit Visual Studio PC logic tests into `build/host/` (with incremental `/sourceDependencies` object caching) |
| `make fuzz-host` | Runs 77 deterministic property and shrinking stateful fuzzer tests across 23 C++ test groups under ASan and MSVC `/RTCsu`, plus `tests/host/test_tm_cli_fuzz.py`, codec parity, and PPC stack checks |
| `make negative` | Builds deliberately broken plugins (`badversion`, `corrupt`, `truncated`, `extra-corrupt`) for `test-reject` and a 1 MiB padded `.rel` for `test-big-file` |
| `make clean` | Delete `build/` |
| `make tools` | Populate `tools/` (no-op if already up to date) |

Emulator targets (`make install`, `make run`, `make test-*`) are documented in [testing.md](testing.md).

### Nightly Builds and Version Watermarks

Passing `VERSION_MARK="<label>"` or `NIGHTLY=1` to `make` (or `--version-mark "<label>"` and `--nightly` to `scripts/verify_release.py`) writes a build-local `$(BUILD)/version_mark.h` header via `scripts/write_version_mark.py` instead of modifying `src/shared/version.h`. Default builds (`NIGHTLY=0`, empty `VERSION_MARK`) use `P+TM v1.0.1-dev` and keep Character Training hidden from Boot Mode Select, while `NIGHTLY=1` re-exposes Character Training in `All Modes` and `Tech & Arcade`. Automated rolling pre-releases run daily from `dev` via `.github/workflows/nightly.yml` (with manual `workflow_dispatch` inputs for custom `ref`, `release_tag`, and `force`), using `scripts/verify_release.py --nightly` and `scripts/package_nightly.py --nightly` to publish `TrainingMode-<tag>-Packed-SD.zip`, `TrainingMode-<tag>-SD-card-files.zip`, and `TrainingMode.rel`.

## Memory Budgets and Compiler Flags

All intermediates (`.o`, `.dep`, `.elf`, `.map`, per-module `.rel`) live under `build/` (`build/stub/`, `build/main/`, `build/menu/`, `build/extra/`, `build/extra_replay/`, `build/extra_lab/`, `build/extra_scen/`, `build/extra_drills/`, `build/extra_char/`). On every build, `scripts/pack-rel.py` prints loaded footprints (`fixSize + .bss`, each rounded up to 32 bytes) and fails if any budget is exceeded:

| Budget Variable | Limit | Target Heap / Purpose |
|-----------------|-------|-----------------------|
| `STUB_BUDGET` | `20,480 B` (`20 KiB`) release (`TELEMETRY=0`); `21,504 B` (`21 KiB`) dev (`TELEMETRY=1`); `24,576 B` (`24 KiB`) with `PERF=1` | 64 KiB Syriinge heap shared with `sy_core` and other P+ plugins (~50 KiB free before our stub) |
| `MAIN_BUDGET` | `292,832 B` | `OverlayMenu` permanent block for `match` (`main`) module |
| `MENU_BUDGET` | `147,456 B` (`144 KiB`) | `OverlayMenu` permanent block for `menu` module on Training CSS and Vault `scReplay` |
| `EXTRA_BUDGET` | `344,064 B` (`336 KiB`) | Core `extra` module in MEM2 `PokemonResource` (`1,024 KiB`), `Fighter4Resource2` (`583.5 KiB`) in <= 3 distinct-set replays, or `AssistFigureResource` (`409.6 KiB`) fallback |
| `EXTRA_REPLAY_BUDGET` | `81,920 B` (`80 KiB`) | Replay-only `extra_replay` (`RPLY`) module in empty MEM2 `ItemExtraResource` (`204.8 KiB`, fallback to `extra`'s heap) during `sqReplay` and external offline replay sessions |
| `EXTRA_LAB_BUDGET` | `372,736 B` (`364 KiB`) | Training Slot-2 `extra_lab` (`XLAB`) module for General Training Lab, Adaptive CPU, Study Tools, and Lab Aids |
| `EXTRA_SCEN_BUDGET` | `372,736 B` (`364 KiB`) | Training Slot-2 `extra_scen` (`XSCN`) module for Curated Scenarios (1..10), incl. Olimar Lab Kit for Combo Lab |
| `EXTRA_DRILLS_BUDGET` | `327,680 B` (`320 KiB`) | Training Slot-2 `extra_drills` (`XDRL`) module for Skill Drills, Break the Targets!, and Item Training |
| `EXTRA_CHAR_BUDGET` | `360,448 B` (`352 KiB`) | Training Slot-2 `extra_char` (`XCHR`) module for Character Training (exposed in Boot Mode Select when built with `NIGHTLY=1`, hidden on default `NIGHTLY=0` stable builds) |
| `TEMP_BUDGET` | `65,536 B` (`64 KiB`) | Peak split-stream temporary relocation tail buffer during `OSLinkFixed` inside `MenuInstance` (typically `~35 KiB` with split-stream loading) |

Code-size optimization details in `Makefile`:

- **`COMPACT_CXXFLAGS`:** All nine modules (`stub`, `main`, `menu`, `extra`, `extra_replay`, `extra_lab`, `extra_scen`, `extra_drills`, `extra_char`) compile with `-opt level=4,space,peephole,nostrength -inline on,noauto -ipa file -schedule off -func_align 4 -use_lmw_stmw on -str pool,reuse,readonly -fp_contract on`, while `global_chain.cpp`, each module's `rel.cpp`, and `src/extra/save_rest_gpr_fpr.cpp` keep standard `CXXFLAGS`.
- **Source partitioning (`INFO_EXTRA_SRCS`, `EXTRA_REPLAY_*`, `EXTRA2_*`):** Match-adjacent UI/storage/script sources (`info_display.cpp`, `status_names.cpp`, `ledgedash_hud.cpp`, `debug_overlay.cpp`, `display/debug_draw.cpp`, `menu_draw.cpp`, `page_strings.cpp`, `match_hud.cpp`, `ready_go_skip.cpp`, `recording_file.cpp`, `script_source.cpp`, and `record/slots.cpp`) compile into `extra`. Replay playback and takeover (`replay_takeover.cpp`, `brep_player.cpp`, `replay_hud.cpp`, `replay_menu.cpp`) live in `extra_replay`. Training-only shared drivers (`lab_menu_driver.cpp`, `settings_modal.cpp`, `code_menu.cpp`, `training_controller.cpp`, `training_damage.cpp`, `overlays.cpp`, `pages/scenarios.cpp`), Lab-only `main` bridges (`EXTRA2_LAB_MAIN_SRCS`: `record/hud.cpp`, `savestate/snapshot_tms.cpp`, and Lab-only pages `recording.cpp`, `olimar.cpp`, `slot_odds.cpp`, `recording_slots.cpp`, `frame_editor.cpp`), and mode-family subsystems (including `adaptive_cpu.cpp` in `extra_lab`) compile into the four mutually exclusive Training Slot-2 modules (`extra_lab`, `extra_scen`, `extra_drills`, `extra_char`), keeping core `extra` small for `sqReplay` and Offline VS while giving each Training family generous MEM2 headroom.
- **Single-TU `.inl` fragmentation rule:** When splitting a large MWCC subsystem for readability (such as `src/extra/scenario_presets_*.inl` included by `src/extra/scenario_presets.cpp`), prefer `#include`d `.inl` fragments inside one translation unit on Wii rather than separate `.cpp` files so MWCC pools constants/strings and avoids multi-TU trampoline and code-size overhead. Pure logic fragments are compiled on host via a thin `#ifndef __MWERKS__` wrapper TU (`src/extra/scenario_presets_core.cpp`), and both `check_guardrails.py` and `text_rules.py` scan `.inl` files directly.
- **Generated compressed tables (`scripts/gen_*.py`):** Menu descriptions, page strings, Boot Menu/Quick Setup/browser/Credits strings (`gen_menu_strings.py`), PSA opcode names, and common status names are stored as compressed tables (regenerated by `make gen` / `make check-host` and checked via `--check` in `make check-gen` and `make verify-release`).

## Local Settings

Copy `local.mk.example` to `local.mk` (git-ignored) to configure local tool or emulator paths. Never commit machine-specific paths.

## Installing

Copy `build/TrainingMode.rel` into `/Project+/pf/plugins/` on your Project+ v3.2.1 SD card (or virtual `sd.raw`). Keep the exact filename `TrainingMode.rel`: the stub opens `plugins/TrainingMode.rel` to load its appended modules.

Expected OSReport boot log lines (the stub logs from `_prolog` before Syriinge logs the loaded plugin):

```text
[TrainingMode] v1.0.1 loaded (TMRB <hex>)
...
[TrainingMode] modules: /Project+/pf/plugins/TrainingMode.rel: ok; ...
[TrainingMode] module MTCH: id 21582, ...: ok
[Syringe] Loaded plugin (TrainingMode, v1.0.1)
```

## The Stub and Its Modules

Because Project+ v3.2.1's Syriinge heap is only 64 KiB shared across all plugins, only the stub stays resident permanently. Scene-specific modules load on demand and unload cleanly on scene exit:

| Module | Kind, ID | Loaded For | Heap | Contents |
|--------|----------|------------|------|----------|
| `main` (`src/main/`) | `MTCH`, `21582` | Every Training match, opted-in local offline Versus, and opted-in `sqReplay` | `OverlayMenu` | Lab engine, Lab Menu core, OSDs, trackers, CPU brain, Display Options, savestates, recording core, SD storage |
| `menu` (`src/menu/`) | `MENU`, `21583` | Training character select (`scSelctCharacter` in `sqTraining`) and Vault Replays (`scReplay`) | `OverlayMenu` | 3-tab Boot Menu launcher, Quick Setup, Credits modal, bests persistence, Saved Lab Setups (`.tmr`) browser, and enhanced native `Vault -> Replays` SD `.bin`/`.brep` loader |
| `extra` (`src/extra/` core + `INFO_EXTRA_SRCS`) | `XTRA`, `21584` | Training matches (1P to 4P), opted-in local offline Versus, and opted-in `sqReplay`, loaded right after `main` | `PokemonResource` (`1,024 KiB`; `Fighter4Resource2` `583.5 KiB` in `<= 3` distinct-set replays; `AssistFigureResource` `409.6 KiB` fallback when Poke Balls are on) | Info Display, Ledgedash HUD, status names, menu renderer & page strings, DI Display, PSA frame data & 11-thread inspector, Frame Meter / Action Log, PPlusAI recovery, Hitbox Heatmap & Colors, Grab Visualizer, Input Viewer, 45-fighter tech overlays, UI assets, menu descriptions, `.tmr` export/import, and core drill trackers |
| `extra_replay` (`src/extra_replay/` + replay sources) | `RPLY`, `21585` | Opted-in `sqReplay` and external offline replay sessions, unloaded first (LIFO) | `ItemExtraResource` (`204.8 KiB`; fallback to `extra`'s heap if occupied) | Native Replay HUD & 3-tab Pause Menu, `.brep` player (incl. 4-port streaming), and solo / 2v2 co-op live Replay Takeover |
| `extra_lab` (`src/extra2/` + Lab sources) | `XLAB`, `21586` | General Training Lab matches (`drill == 0, scenario == 0`), co-located after `extra` | `PokemonResource` (`AssistFigureResource` fallback on custom modpacks) | Shared Slot-2 core services (`EXTRA2_SHARED_CORE_SRCS`: Input Timing Bar, Movement FX, Custom SD `.ini` Themes, Fade Aids, Combo Trainer, Fighter Swap, Stage Options, Credits modal, menu summaries, Ledge-Grab Box, P+ Tech Tracker), Lab menu driver, Recording HUD, Character RNG, Fighter Mechanics & Kits, Olimar Lab Kit, Study Tools (`Move & Kill % Lab`, `Attack Stat Editor`, `Share Setup Code`), Lab Aids (`Threat Range`, `Proximity Trigger`, `Warm-Up Playlist`, `Tech Guide`), `.tms` streaming savestates |
| `extra_scen` (`src/extra2/` + Scenario sources) | `XSCN`, `21587` | Curated Scenarios (`1..10`, incl. Techchase Defense), co-located after `extra` | `PokemonResource` (`AssistFigureResource` fallback) | Shared Slot-2 core services (`EXTRA2_SHARED_CORE_SRCS`), Curated 4-tab menu & isolation, Scenario Presets, Move Frame Data & knockback-cutoff solver, Olimar Lab Kit (gated to Combo Lab) |
| `extra_drills` (`src/extra2/` + Drill sources) | `XDRL`, `21588` | Curated Skill Drills, Break the Targets!, and Item Training, co-located after `extra` | `PokemonResource` (`AssistFigureResource` fallback) | Shared Slot-2 core services (`EXTRA2_SHARED_CORE_SRCS`), Curated 4-tab menu & isolation, Skill Drill practice driver & HUD, Break the Targets!, Item Training |
| `extra_char` (`src/extra2/` + Character Training sources) | `XCHR`, `21589` | Character Training (`drill == 20`, exposed in Boot Mode Select on `NIGHTLY=1` builds and hidden on default `NIGHTLY=0` stable builds), co-located after `extra` | `PokemonResource` (`AssistFigureResource` fallback) | Shared Slot-2 core services (`EXTRA2_SHARED_CORE_SRCS`), Curated 4-tab menu & isolation, Character Training engine, Olimar Lab Kit |

- **Packed file format:** `scripts/pack-rel.py` appends each module `.rel` (32-byte aligned) after the stub `.rel`, followed by a module table (ID, kind tag, offset, size, FNV-1a checksum; `kMaxModules = 8`) and a 32-byte trailer (`src/stub/packed_file.h`). `gfModule::create` copies only the stub's first `fixSize` bytes, so the appended modules use zero Syriinge heap.
- **Boot verification:** The stub installs permanent inline hooks via `tm::hook` (the `main`, `menu`, `extra`, and Slot-2 modules only apply checked, reversible runtime patches that restore cleanly on clear/detach), verifies the table and checksum of every appended module inside `plugins/TrainingMode.rel`, and logs the verdict.
- **Scene load policy (`src/stub/load_policy.cpp`):**
  - Training (`scMelee` with Training game mode): loads `match` into `OverlayMenu`, `extra` into `PokemonResource`, and exactly one Training Slot-2 module (`XLAB`, `XSCN`, `XDRL`, or `XCHR`, chosen from the armed drill/scenario in the stub's session block) co-located after `extra` (with `AssistFigureResource` fallback if `PokemonResource` is occupied on custom modpacks, unloading strictly LIFO: `slot2 -> extra -> match` on exit).
  - Opted-in local offline Versus (`scMelee` in `sqVsMelee`, `sqSpMelee`, `sqQuMelee`, or `sqToMelee`, with Netplay GCT, Netplay VSync patch, and Replay flag all verified absent): loads `match` + `extra` (into `PokemonResource`, or `AssistFigureResource` if Poke Balls are on and Assist Trophies are off), or `match` only if both Poke Balls and Assist Trophies are enabled; `extra` registers read-only `kVsReadOnlyHooks`.
  - Replay (`scMelee` in `sqReplay`, Netplay absent): loads `match` into `OverlayMenu`, `extra` into empty `Fighter4Resource2` (`<= 3` distinct fighter sets) or empty `PokemonResource` (4 distinct sets with Poke Balls off, falling back to `AssistFigureResource` when Poke Balls are on and Assist Trophies are off), and `extra_replay` (`RPLY`) into empty `ItemExtraResource` (fallback to `extra`'s heap), starting passive under `s_replayWatchHooks` and promoting dynamically when Replay Takeover activates.
  - Training CSS (`scSelctCharacter` in `sqTraining`) and Vault Replays (`scReplay`): loads `menu` into `OverlayMenu`.
- **Split-stream linking and unloading (`src/stub/loader.cpp`):** The stub streams each module's fixed head (`0..fixSize`) directly into its permanent target heap block (`fixSize + .bss`) and reads only the unlinked relocation tail (`fixSize..size`, typically `~35 KiB`) into a small temporary buffer in `MenuInstance` (falling back to `PokemonResource` if `MenuInstance` lacks room), verifies the chained FNV-1a checksum across both spans, shifts dropped import offsets in place inside the resident import table so `OSLinkFixed` reads them from the temporary tail buffer and truncates `header->impSize` in place, frees the temporary buffer, and flushes the loaded prefix (`ppc::flushCode`) before `_prolog` and `attach` run. `extra` validates its `ExtraHooks` offset-0 ABI handshake (`abiMagic`/`abiVersion`/`abiSize`) when registering with `main`. The stub passes a persistent 1024-byte session block so settings, storage state, recording import state, and drill session data survive module unloads between matches. Just before scene `exit()`, the stub clears callback slots and unloads modules in reverse order (`detach`, `_epilog`, `OSUnlink`, free) and logs heap baseline restoration.

## The Extra Modules and Far-Call Trampolines

The `extra` module links directly against `main`'s global symbols (`build/main/exports.lst`, generated from `TrainingModeMain.elf` by `scripts/rel-exports.py`), and every Slot-2 module (`extra_replay`, `extra_lab`, `extra_scen`, `extra_drills`, `extra_char`) links against both `build/main/exports.lst` and `build/extra/exports.lst`, after Brawl's symbol lists (`lib/BrawlHeaders/RSBE01.lst` and `link/EXTRA.lst`). Any `main` or `extra` function called only across modules is marked `#pragma force_active on` so `mwldeppc` retains it.

Because `PokemonResource` and `AssistFigureResource` reside in MEM2 (`0x92xxxxxx`..`0x935fffff`, more than 32 MiB away from MEM1), `scripts/pack-rel.py --far-calls` runs on `extra` and all five Slot-2 modules, appending a shared 16-byte GOT dispatcher (`addis r12, r12, got@ha; lwz r12, got@l(r12); mtctr r12; bctr`) plus an 8-byte stub and 4-byte `R_PPC_ADDR32` GOT entry (12 bytes total) per unique external `R_PPC_REL24` target to each MEM2 module's `.text`, rewriting external call/tail-call sites to branch locally to the stub (inserting `R_DOLPHIN_NOP` spacers for deltas exceeding 64 KiB). `src/main/extra.cpp` excludes `extra`'s and the active Slot-2 module's `gfMemoryPool` payloads from savestates via `savestate::setOwnExclusionAt(1, ...)` and `setOwnExclusionAt(2, ...)`.

## Source Layout

All sources live under `src/` in namespace `tm` (with sub-namespaces per subsystem) and include project headers by path from `src/`.

| Folder | Contents |
|--------|----------|
| `src/common/` | Header-only components shared across `menu` and `extra`, including the scrollable GX Credits modal (`credits_modal.h`) |
| `src/shared/` | Stub/module interface, version (`version.h`), logging, destructor chain, perf helpers, read-only game queries, 4-controller button maps (`game/pad_map.h`), menu sound IDs |
| `src/stub/` | Plugin entry, REL glue, verified inline hooks + `sy_core` stub fix, dispatch, packed file reader, scene load policy (`load_policy.cpp`), drill swap guard, and module loader |
| `src/main/` | `match` module entry, attach/detach, lab orchestrator (`lab.cpp`), settings (`settings.*`), and extra hook table (`extra.*`) |
| `src/main/game/` | Match state, fighters, status IDs & compressed status names (`status_names.cpp`, compiled into `extra`), motion, body reads, trackers, frame advantage, technique timings, overlays, Code Menu guard, in-match Wii pad mapping, and frame freeze |
| `src/main/cpu/` | Single-TU CPU brain (`brain.h`, `options.cpp`, `options_di_sdi.hpp`, `options_tech.hpp`, `options_counters.hpp`), action tables, tech/DI/SDI/SHFFL/clatter/ledge logic, and scripted input source |
| `src/main/display/` | Scene layer toggles, stale-move clearing, game speed, camera modes, and P+ hitbox/collision `renderDebug` callers (`debug_draw.cpp`) |
| `src/main/gfx/` | 2D GX shapes, hardware scissoring (`pushScissor`/`popScissor`), GX state reset, and Brawl font rendering |
| `src/main/ui/` | Table-driven Lab Menu engine (`menu.*`, `lab_menu.*`), native styling (`style.*`), two-layer semantic & Colorblind Mode palettes (`state_colors.h`), HUD layout, Info Display (`info_display.cpp`, compiled into `extra`), compact hybrid OSDs (`osd.cpp`), Ledgedash HUD, v1->v2 Update Saved Settings modal, Brawl match timer, and watermark |
| `src/main/ui/pages/` | Lab Menu pages (one file per page, registered in `registry.cpp`) |
| `src/main/record/` | 12-slot HMN/CPU input recording, playback, Record on First Input, weighted random slots, mirroring, Frame Rewind, and seekbar HUD |
| `src/main/savestate/` | In-match RAM savestate snapshot/restore with real-Wii cache-tiled IRQ-yielding copy and verification tracing |
| `src/main/storage/` | Async SD card IO (`file_io.*`, also compiled into `menu`), file formats (`format.h`, `areas.*`), settings persistence (`settings_file.*`), and `.tmr` export/import (`recording_file.*`) |
| `src/menu/` | `menu` module: 3-tab Boot Menu launcher (`mode_select.*`), Quick Setup (`quick_setup.*`), session state, bests persistence (`bests_file.*`), Saved Lab Setups `.tmr` browser (`setup_browser.*`, `names.*`), and native Replay Vault SD `.bin`/`.brep` browser (`replay_vault.*`) |
| `src/menu/game/` | Training CSS handling and direct match launch (`training.*`, `select.*`) |
| `src/extra/` | Core `extra` sources (DI Display, PSA frame data & 11-thread inspector `psa_inspector*`/`psa_opcodes.*`, Frame Meter `frame_meter*`, stage geometry, PPlusAI recovery, Hitbox Heatmap & Colors, Grab Visualizer, Input Viewer, 45-fighter tech overlay `fighter_tech_overlay*`, UI assets, menu descriptions, core drill engines) plus mode-partitioned Slot-2 sources: `extra_replay` (`brep_player.*`, `replay_hud.*`, `replay_menu.*`), `extra_lab` (`study_tools.*`, `attack_editor.*`, `move_framedata.*`, `lab_aids.*`, `lab_tools.*`, `tms_streamer.*`, `hud_draw_lab.*`, `character_lab.*`, `fighter_kits.*`, `fighter_mechanics.*`, `item_spawn.*`, `olimar_lab.*`), `extra_scen` (`scenario_presets*`, `move_framedata.*`, `kb_solver_core.h`), `extra_drills` (`break_targets.*`, `drill_hud.*`, `drill_practice_driver.*`, `item_spawn.*`, `item_training.*`), `extra_char` (`char_training.*`, `olimar_lab.*`), curated UI (`curated_menu.*`, `curated_isolation.*`, `hud_draw_curated.*` in `extra_scen`/`extra_drills`/`extra_char`), and all-4-family shared services (`auto_fade.*`, `combo_lab.*`, `credits_modal.*`, `fighter_swap.*`, `ledge_pocket_draw.*`, `menu_summaries.*`, `movement_fx.*`, `pplus_tech_tracker.*`, `stage_options.*`, `theme_ini.*`, `input_timing_bar.*`) |
| `src/extra_replay/` | Replay-only `extra_replay` (`RPLY`) module entry point (`module.cpp`, `rel.cpp`) registering `ExtraReplayBridge` with `extra` |
| `src/extra2/` | Training Slot-2 module entry point (`module.cpp`, `rel.cpp`), compiled four ways via `TM_MODULE_EXTRA_LAB`, `TM_MODULE_EXTRA_SCEN`, `TM_MODULE_EXTRA_DRILLS`, and `TM_MODULE_EXTRA_CHAR`, registering `Extra2Bridge` with `extra` and `main` |

## Hooks and Runtime Patches

All permanent inline hooks run through `tm::hook` (`src/stub/hook.h`) inside the stub. Each hook verifies expected RSBE01 rev 2 / Project+ v3.2.1 instruction words before patching and aborts safely on mismatch:

| Address | Location | Purpose |
|---------|----------|---------|
| `0x8001792C` | End of frame rendering | Module `render` callback |
| `0x8002D0A4` | `gfSceneManager::changeNextScene` | Redirects `sqTraining -> sqReplay` when launching `Replays` from Boot Menu |
| `0x8002D248` | `gfSceneManager::process`, before scene `start()` | Scene module loading |
| `0x8002D288` | `gfSceneManager::process`, before scene `exit()` | Scene module unloading |
| `0x8002A274` | `gfPadSystem::updateSystem` | Module `pads` callback (menus, savestates) |
| `0x8002A7A8` | `gfPadSystem::updateGame` | Module `pads` callback (Frame Advance, game pad readers) |
| `0x8004AA70` | `ipSwitch::update` | Module `fighterPad` callback (capture and per-fighter button filtering) |
| `0x80764E9C` | `soControllerImpl::update` (`sora_melee`) | Module `fighterInput` callback (CPU control and recording playback injection) |
| `0x8083ABDC` | `Fighter::processFixCamera` (`sora_melee`) | Keeps overhead player/CPU cursors hidden while a fighter is hidden |
| `0x80946348` | `stLoaderPlayer::processBegin` (`sora_melee`) | Drill swap guard (blocks Code Menu character swaps while a drill is active) |
| `0x806DD600` | `sqBoot::setNext` (`sora_scene`) | Boot-to-Training / hold `X` or `Y` (GC/Classic) or `-` (Nunchuk/Wiimote) for Versus override |

In addition to the stub's 11 permanent inline hooks, `main`, `extra`, Slot-2 modules, and `menu` apply checked, reversible runtime patches (flushed with `DCFlushRange` + `ICInvalidateRange` and restored on rule clear or module detach):

- **`main` / `extra_replay`:** `src/main/game/brep_tramp.cpp` hosts the MEM1 trampoline buffers, dispatchers, and `brepRemoveAllHooks()` cleanup while `src/extra/brep_tramp_install.cpp` (`extra_replay`) installs reversible `.brep` replay playback trampolines at `0x8002A4F8` (`gfPadSystem::updateGame`), `0x8004AB30` (`ipSwitch::update`), `0x8002BA84` (`gfPadSystem::updateLow`), and a dynamic `stageCreate` RNG-seed hook, restoring all patched words cleanly on stop or detach.
- **`extra` / Training Slot-2:** `src/main/game/ready_go_skip.cpp` (`extra`) patches 3 instruction sites (`0x8095117C`, `0x80951238`, `0x8095136C` in `stOperatorReadyGo`) when `Skip Ready... Go!` is enabled; `src/main/game/training_controller.cpp` (Slot-2) patches 1 instruction site (`0x80962D0C`); and `src/main/game/training_damage.cpp` (Slot-2) patches 3 instruction sites (`0x80962594`, `0x809625BC`, `0x809625EC` in `stOperatorInfoTraining::processBegin`).
- **`menu`:** `src/menu/game/select.cpp` patches 10 code sites in `sora_menu_sel_char` (8 drill-restriction sites: `0x806834D0`, `0x8068AE7C`, `0x80689DD8`, `0x8068AE1C`, `0x806895E8`, `0x80683170`, `0x8068B814`, `0x806892BC`, plus 2 CSS best-score pill sites: `0x8068DC04`, `0x8068DC14`) alongside 8 layout-count table words at `0x806A0AFC` when a drill restricts Training's character select screen.

Because Project+'s Controller Input Lag Fix (`0x8002AD8C`) reads the port's system pad directly, per-fighter button suppression runs inside `ipSwitch::update` (and analog trigger variables LA-Float 36/37 are cleared when L or R is bound to Frame Advance). Inline hooks also validate and repair `sy_core.rel`'s reversed `r0`/`LR` restore sequence and route through `tmPreservingCall` to preserve volatile CR, CTR, XER, FPSCR, and floating-point registers.
