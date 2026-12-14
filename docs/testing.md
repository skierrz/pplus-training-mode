# Testing

Project+ Training Mode Mod (`P+TMM`) has three verification layers organized into four execution tiers so day-to-day commits stay fast while deep fuzzing and release gates catch subtle bugs:

1. **Release readiness gate (`make verify-release`):** builds all three configurations (`Normal`, `PERF=1`, `TELEMETRY=0`) enforcing zero warnings, every memory budget (including `PERF=1` `main` headroom `>= 512 B` and `TEMP_BUDGET=65536`), and PowerPC stack ceilings (`analyze_ppc_stack.py --check`) on every build; runs `check_guardrails.py --require-elfs` on `build`, `build/perf`, and `build/release`; scrubs all nine compiled `TELEMETRY=0` ELFs (`.symtab` mangled symbols + `.text` PPC `lis`/`addi`/`ori` immediates + `.rodata`/`.data`/`.sdata`/`.sdata2`) and `build/release/TrainingMode.rel`; runs `make check-host HOST_ARGS="--require-compiler"`; and verifies all five generated tables (`scripts/gen_*.py --check`, same freshness check as `make check-gen`).
2. **Host tests & fuzzers (`make check-host`, `make fuzz-host`, `make fuzz-deep`, `make fuzz-godmode`):** compiles pure logic, UI, storage, layout, and text-fit modules natively as 32-bit C++ using Visual Studio (`cl`, Windows) or `g++ -m32` / `clang++ -m32` (Linux, with `--asan`, `--ubsan`, and `--asan-ubsan` sanitizer modes) and incremental dependency caching, executing in ~2 s with no emulator. `make fuzz-host` runs all 77 property, shrinking, Wii-hardware, and adversarial fuzz tests (`--fuzz`, across 23 groups) under ASan and MSVC `/RTCsu` (ASan only on Linux, where `/RTCsu` is MSVC-only) plus hostile CLI codec fuzzing (`test_tm_cli_fuzz.py`), codec parity (`verify_codecs.py`), and PPC stack/profile analyzer checks. GitHub Actions (`.github/workflows/ci.yml`) runs both Windows MSVC (ASan + `/RTCsu`) and Linux 32-bit GCC (ASan + UBSan) on pushes to `main`, `dev`, `wii-hardening`, `feat/**`, and `fix/**` and on pull requests to `main` and `dev`.
3. **Dolphin integration tests (`make test-*`):** runs Project+ v3.2.1 in Brawl Online's Dolphin build via its automation harness, driving menus and matches with scripted inputs and checking RAM, OSReport logs, and screenshots.

All Dolphin tests run inside an isolated project-only Dolphin user directory protected by OS file locks (`scripts/emu.py`) so your normal Dolphin settings, saves, and SD cards are never touched. Global headless concurrency is bounded by `EMU_MAX_CONCURRENT` (default `3`), and sibling sandboxes can share CSS boot savestates safely via `EMU_CSS_CACHE_DIR`.

## Verification Tiers (Size Verification to Blast Radius)

| Tier | When to Run | Commands | Target Time |
|------|-------------|----------|-------------|
| **Tier 0: Fast Commit Loop** | Every local commit or code edit | `make -j4 && make check-host` (or `SLOT2=<mod> make -j4` when iterating on one Slot-2 family) | ~3-5 s |
| **Tier 1: PR / Feature CI** | Push to feature branch / PR (automated in `.github/workflows/ci.yml`) | Full host suite + 77 `--fuzz` tests under ASan / `/RTCsu` (Windows) and ASan+UBSan (Linux) + `test_tm_cli_fuzz.py` + `make check-gen` + `tm_doctor.py --host-only` + `emu.py self-check` (locally: `make check-host && make fuzz-host`) | ~30-90 s |
| **Tier 2: Pre-Merge Deep Verification** | Before merging feature work into `dev` | `make fuzz-deep` (2 seeds x 10,000 iterations ASan+RTC + 2,000-iter CLI fuzz) + affected Dolphin suites + `make test-wii-strict` + `make test-noninterference` | ~5-15 min |
| **Tier 3: Release / Stress Gate** | Before cutting a release or after core engine / savestate / allocator changes | `make verify-release VERIFY_RELEASE_ARGS="--clean"`, `make fuzz-godmode` (3 seeds x 50,000 iterations), `make test-wii-torture`, `make test-torture`, `make test-chaos-matrix`, `make test-replay-takeover`, `make test-storage`, `make test-savestate`, `make PERF=1 test-perf`, `make test-release-smoke RELEASE_SMOKE_ARGS="--strict-wii"`, `make TELEMETRY=0 test-card CARD=<path>` | ~30-60 min |

Rule of thumb: keep Tier 0 fast so local iteration stays effortless, run Tier 2 Dolphin suites proportional to the files you changed, and reserve Tier 3 for pre-release sign-off or high-risk core changes (savestates, heaps, hooks, storage formats, or module packing).

## Release Readiness Gate

Run this before cutting a release:

```sh
make verify-release
```

Pass `VERIFY_RELEASE_ARGS="--clean"` for a clean rebuild of all three configurations, or `VERIFY_RELEASE_ARGS="--host-dump path/to/mem1.bin"` to include real-RAM host tests.

## Host Tests (`make check-host`)

`make check-host` invokes `tests/host/build.py`, which runs in order:

1. Regenerates any stale compressed tables (`gen_psa_opcodes.py`, `gen_page_strings.py`, `gen_menu_descriptions.py`, `gen_status_names.py`, `gen_menu_strings.py` into `build/gen/`; `make check-gen` and `make verify-release` run strict `--check` freshness verification).
2. Runs five Python verification scripts in parallel before the C++ binary:
   - `tests/host/test_pack_rel.py` (packed `.rel` writer/reader and far-call trampoline checks).
   - `tests/host/test_perf_budget.py` (performance benchmark parser and budget checks).
   - `tests/host/test_ppc_stack_and_profile.py` (PowerPC stack and profile analyzer unit checks).
   - `tests/host/test_tm_cli.py` (CLI Share Codes, `.tmr`, `.tms`, `.brep`, `.tmpack`, SD `bests`/`settings` `sd.raw`, and `atk format` checks).
   - `tests/host/check_guardrails.py` (static CI guardrails on `--build-dir`, defaulting to `build/` under `make check-host` and run across `build`, `build/perf`, and `build/release` with `--require-elfs` by `verify_release.py`):
     - **ABI, menu-test parity & hooks:** Python/C++ settings, area ABI, and Boot Menu / Quick Setup / Lab page row-constant parity (`check_menu_test_sync`), `ExtraHooks` ABI sync and `kVsReadOnlyHooks` NULL checks across `src/main/extra.h` and `src/extra/module.cpp`, balanced `#pragma force_active` / `dont_inline` pairs, 4-family Slot-2 `#ifdef` exhaustiveness (`src/extra2/module.cpp` and `drill_practice_driver.h`), MWCC/host fighter-table parity, and canonical Wii RAM addresses in `src/shared/pplus_addrs.h`.
     - **PowerPC ELF & stack safety:** per-function stack ceilings (`<= 512 B` `stub`, `<= 768 B` `menu`, `<= 1,024 B` `main`/`extra`/Slot-2) and whole-program call-graph ceilings via `scripts/analyze_ppc_stack.py`, zero `STB_WEAK @LOCAL@` symbols, zero external `R_PPC_REL24` calls in all six MEM2 packed blocks (`XTRA`, `RPLY`, `XLAB`, `XSCN`, `XDRL`, `XCHR`), and Broadway ELF hygiene (forbidden opcodes such as `dcbz`/`dcbz_l`/`lwarx`/`stwcx.`/`lsw*`/`stsw*`/`sc`/`rfi`/`mtmsr`/`tlbie`/raw cache ops/dynamic or non-8-byte-aligned stack updates, empty `.sdata*`/`.sbss*`, supported reloc types, and `.ctors` ceilings).
     - **Wii hardware & gameplay source hygiene:** Broadway `0x93600000` MEM2 ceiling check, `DCFlushRange` before `ICInvalidateRange`, unsigned `OSGetTick()` wraparound subtraction, `kCharWriterTexCache` invalidation alongside `GX_TEXMAP0`, `getSumSpeed(0)` / `ATTRIBUTE_MASK_NONE` velocity-mask guard (0 returns `(0, 0)`), and dead-rule/missing-file enforcement in `tests/host/text_rules.py`.
3. Compiles `MOD_SOURCES` plus `tests/host/host/*.cpp` and `tests/host/tests/*.cpp` as 32-bit C++ (`cl` on Windows -> `build/host/host_tests.exe`, or `g++ -m32` / `clang++ -m32` on Linux -> `build/host/host_tests`, with per-mode incremental object caching) and executes every C++ host test suite.

Key host coverage:

- **Menu, settings, and credits:** row bounds/defaults/alignment, `Option::desc == NULL` in `main` (descriptions live in `extra/menu_descriptions.cpp`), per-option/page/area resets, match-only vs. persistent fields, clamping, disabled/hidden row skipping, scrolling, random-input fuzzing, and the shared Credits modal (`test_menu.cpp`, `test_settings_reset.cpp`, `test_credits.cpp`).
- **Storage, bests, and recordings:** dual-slot alternation, checksum/bounds refusal, v1 -> v2 upgrade modal and silent v2 upgrades, oversized `kNewer` protection, area extension/generation resets, sequence wraparound, and `.tmr` validation (`test_storage.cpp`, `test_bests.cpp`).
- **Layout, themes, and text fit:** 5% CRT safe-area containment across 4:3 and 16:9, HUD non-overlap, Colorblind Mode and OSD theme palettes, Frame Meter classification, and checking every drawn string literal in `src/` against Brawl's font metrics (`test_hud_layout.cpp`, `test_osd_system.cpp`, `test_frame_meter.cpp`, `test_text_fit.cpp`, `text_rules.py`).
- **Core gameplay and extra logic:** PSA script walking and opcode decoding, overlay and tech invisibility rules, CPU actions/techs/SHFFL/reversals and state-machine helpers, PPlusAI recovery, Combo Trainer, Hitbox Heatmap, Grab Visualizer, Scenario Presets, Fighter Swap, Stage Options, Olimar Lab Kit, Character RNG, Fighter Mechanics, offline Versus load policy, Code Menu patching, REL loader safety, and engine bugfix regressions (`test_frame_data.cpp`, `test_psa_inspector.cpp`, `test_cpu_*.cpp`, `test_pplus_recovery.cpp`, `test_combo_trainer.cpp`, `test_olimar_lab.cpp`, `test_policy_and_select.cpp`, `test_engine_bugfixes.cpp`, `test_loader.cpp`, `test_hook.cpp`, and more).
- **4-controller support (8-port GC + Wii):** button mapping, hot-swap/disconnect recovery, slow-mo press latching, and per-controller prompts across GameCube, Classic, Nunchuk, and Sideways Wii Remote (`test_drill_list.cpp`, `test_wii_lab.cpp`, `test_wii_savestate.cpp`, `test_wii_display.cpp`).
- **Wii-hardware adversarial fuzzing (`--fuzz`):** Broadway MEM1/MEM2/IOS boundary checks, DSP LLE bipartite sound handle reconciliation, PowerPC inline-stub repair and code-probe C2/`OSModuleInfo` resolution, structure-aware packed `.rel` mutation, 32-bit `OSGetTick()` wraparound arithmetic, 512 B SDHC sector tears and `readSDFile` status-code leak checks, 8-port Wiimote / slow-mo disconnect chaos, and GX NaN/Inf hitbox launch-arrow and heatmap sanitization (`test_fuzz_wii_hardware.cpp`).

Useful flags:

- `HOST_ARGS="--only PATTERN"` to filter tests
- `HOST_ARGS="--log"` to print diagnostic details
- `HOST_ARGS="--dump PATH"` or `HOST_DUMP=PATH` to run memory-dump tests against a captured game RAM dump

## Dolphin Test Prerequisites and Setup

To run `make test-*` targets locally:

- Brawl Online's Dolphin build supporting `--harness-port`.
- Your NTSC-U Brawl disc image (`RSBE01` rev 2).
- The Project+ v3.2.1 Offline Launcher DOL and SD card image (`sd.raw`).
- Python 3.8 or newer (standard library plus Pillow for screenshot verification).
- About 5 GB of free disk space for `SD_FOLDER` and `SD_IMAGE`.

Setup:

1. Copy `local.mk.example` to `local.mk` and fill in the emulator paths (unquoted, forward slashes, kept outside the repository).
2. Extract the SD image once:

   ```sh
   make sd-folder
   ```

## Dolphin Targets

Most suites accept a per-target `*_ARGS` variable (shown in parentheses below) so you can run a targeted `--only` slice instead of the entire suite, for example `make test-osds OSDS_ARGS="--only sdi-pad"` or `make test-cpu CPU_ARGS="--only c1"`.

### Core and Lifecycle

| Command | Effect |
|---------|--------|
| `make install` | Build and copy `TrainingMode.rel` into `SD_FOLDER`'s `pf/plugins/` |
| `make run` | Install and launch Dolphin interactively on a writable SD copy (`sd-run.raw`) |
| `make test-load` | Unattended boot: stub loads, hooks install, packed modules verify, no match module loaded |
| `make test-match` | Enter and exit a Training match: match/extra load, watermark draws, clean unload back to heap baseline (`MATCH_ARGS`) |
| `make test-stress` | Back-to-back Training matches across characters checking heap baselines and tracker observers (`STRESS_ARGS`) |
| `make test-reject KIND=...` | Install broken plugin files (`badversion`, `corrupt`, `truncated`) and verify clean rejection |
| `make test-big-file` | Verify ranged SD loading on a 1 MiB padded `.rel` file |
| `make test-boot` | Boot shortcuts, multi-port Training Menu hand-over, and Versus exclusion (`BOOT_ARGS`) |
| `make test-extra-heaps` | Verify `OverlayFighter3`/`OverlayFighter4` stay free and `PokemonResource` holds `extra` + the active Slot-2 module while `AssistFigureResource` stays free for native Assist Trophies (`EXTRA_HEAPS_ARGS`) |
| `make test-fighter-sets` | Verify Code Menu 3rd- and 4th-fighter loads succeed with `extra` in `PokemonResource` |
| `make test-fighter-sets-no-extra` | Verify 3rd- and 4th-fighter loads work cleanly when `extra` fails verification and is skipped |
| `make test-noninterference` | Verify bit-exact Offline VS noninterference (`vs-bit-exact`) and curated Layer-2/3 Lab invariance + Layer-1 persistence (`lab-isolation`) (`NONINTERFERENCE_ARGS`) |
| `make test-storage` | Multi-boot writable SD tests for settings persistence, bests, export/import, browser, and locked card (`STORAGE_ARGS`) |
| `make test-card CARD=...` | Validate a ready-made `sd.raw` image end to end (`CARD_ARGS`) |
| `make test-release-smoke` | Cold-boot the stripped `TELEMETRY=0` shipping binary (`build/release/TrainingMode.rel`) in Dolphin through Training Lab, real-controller Fighter Swap, D-pad savestates, clean exit, and Offline Versus, restoring `$(REL)` afterward (`RELEASE_SMOKE_ARGS`, supports `--strict-mmu` and `--strict-wii`) |
| `make test-sounds` | Verify menu sound requests across Boot Menu, Saved Lab Setups browser, and Lab Menu |
| `make test-harness` | Verify batched harness reads equal unbatched reads (`HARNESS_ARGS`) |
| `make match-compare` | Pixel-compare a default plugin match against a plugin-free baseline outside overlay regions |

### Gameplay, CPU, Savestates, and Recording

| Command | Effect |
|---------|--------|
| `make test-lab` | Drive the Lab Menu, Info Display, percent locks, D-Pad bindings, Frame Advance, timer, and Exit (`LAB_ARGS`) |
| `make test-displays` | Scripted attacks verifying fighter trackers and on-hit/on-shield frame advantage (`DISPLAYS_ARGS`) |
| `make test-osds` | Scripted techniques verifying OSDs, Ledgedash HUD, color overlays, and tech invisibility (`OSDS_ARGS`) |
| `make test-drills` | Boot Menu launcher on CSS, direct match launches, and character select handling (`DRILLS_ARGS`) |
| `make test-select` | Character/stage selection rules and costume handling (`SELECT_ARGS`) |
| `make test-cpu` | CPU behaviors, DI/SDI/ASDI, tech/get-up, counters, shields, grab escape, and Move/Freeze CPU (`CPU_ARGS`) |
| `make test-controls` | Frame Advance across all button bindings, verifying clean fighter input suppression (`CONTROLS_ARGS`) |
| `make test-di` | Compare DI Display predicted trajectories, slides, and bounces against real fighter motion (`DI_ARGS`) |
| `make test-frames` | Compare PSA frame data (`Act In` and shield advantage lookahead) against actual actionable frames (`FRAMES_ARGS`) |
| `make test-savestate` | Save/load determinism, replays, D-Pad bindings, refusals, and multi-character sweeps (`SAVESTATE_ARGS`) |
| `make test-charges` | Verify fighter charge and resource preservation across savestates (`CHARGES_ARGS`) |
| `make test-record` | Recording, playback, slot weights, mirrored playback, Edit Frame Inputs, and Frame Rewind (`RECORD_ARGS`) |
| `make test-rng` | Peach turnip/forward smash, Mr. Game & Watch Judge, and Luigi Misfire (`RNG_ARGS`) |
| `make test-fighter-mechanics` | Per-fighter charge, resource, float, Waddle Toss, Olimar Lab Kit (`FIGHTER_MECH_ARGS="--only olimar-lab"`), and Wolf Flash overrides (`FIGHTER_MECH_ARGS`) |
| `make test-stage-options` | Live hazards, platform freeze/presets, and Fountain of Dreams heights (`STAGE_OPTIONS_ARGS`) |
| `make test-recovery-combo` | 44-fighter PPlusAI recovery and Combo Trainer resets and floating meters (`RECOVERY_COMBO_ARGS`) |
| `make test-scenarios` | Unified Scenario Presets, auto-resets, left/right side spawns, and SD snapshot isolation (`SCENARIOS_ARGS`) |
| `make test-fighter-swap` | Mid-match fighter and costume swaps, cleanup barriers, and post-swap savestates (`FIGHTER_SWAP_ARGS`) |
| `make test-match-hud` | Brawl's native match timer across lab matches, pause, HUD toggles, and savestates (`MATCH_HUD_ARGS`) |
| `make test-code-menu` | Project+ Code Menu shortcut blocking by default and live toggling (`CODE_MENU_ARGS`) |
| `make test-replay-takeover` | External bridge + Netplay gate (`ext-bridge`) and opt-in local Vault `sqReplay` rolling keyframe capture, Start modal, live takeover, and Return-to-Watch restore (`vault-sqreplay`) (`REPLAY_TAKEOVER_ARGS`) |

### Visuals, Inspection, Drills, and Feature Suites

| Command | Effect |
|---------|--------|
| `make test-display` | Display Options (HUD, Hitboxes, Models, Stage Collision, Stage Model, Effects) and General Camera/Speed/Staling (`DISPLAY_ARGS`) |
| `make test-grab-visualizer` | 3D grab, search/tether, and item-pickup collision overlays (`GRAB_VIZ_ARGS`) |
| `make test-psa-inspector` | Live PSA AnimCmd 11-thread & FSM Inspector in 16:9 and 4:3 (`PSA_ARGS`) |
| `make test-hud-theme-meter` | `Controls > Menu Accent` presets and Custom SD `.ini` Themes (`/Project+/tm/themes/custom.ini`), Input Timing Bar (`TMTM`), and 16:9 / 4:3 multi-HUD stress layouts (`HUD_THEME_METER_ARGS`) |
| `make test-char-training` | Character Training (`XCHR`): filtered CSS rebuild, 21-fighter / 19-drill suite via `TMCX`, 1-tap Drill Picker, `Start -> Z` retry, `D-Pad Left` reset, mid-match Fighter Swap rebind, dual-drill switching (G&W, Ice Climbers, Lucas), and clean LIFO unload (`CHAR_TRAINING_ARGS`) |
| `make test-study-tools` | Study Tools (`TMSM`: Move & Kill % Lab, Attack Stat Editor live MEM2 patch + undo, Share Setup Code), Lab Aids (`TMWB`/`TMAF`: Tech Guide, Warm-Up Playlist, Fade Aids on Streak, Threat Range, Proximity Trigger), and Techchase Defense (`TMSC`) (`STUDY_TOOLS_ARGS`) |
| `make test-heatmap-cc` | Record on First Input, CC hitstun, and Hitbox Heatmap (`HEATMAP_CC_ARGS`) |
| `make test-cpu-ledge-adaptive` | On-Ledge options, clatter escape, Adaptive CPU, and 45-fighter Tech Tracker (`CPU_LEDGE_ADAPTIVE_ARGS`) |
| `make test-ledge-wall-ics` | Ledge 5-grab limit, walljump/cling info rows, and Ice Climbers Nana Throw (`LEDGE_WALL_ICS_ARGS`) |
| `make test-drill-engines` | Skill drill backend engine verification across `core`, `hover-ps`, and `pplus-tech` groups (`DRILL_ENGINES_ARGS`, e.g. `--group core`) |
| `make test-skill-drills-ui` | Boot Menu and Drill HUD visual/UI flows (`SKILL_DRILLS_UI_ARGS`) |
| `make test-frame-meter` | Live Frame Meter / Action Log P1/CPU tracking and multi-HUD stress layouts (`FRAME_METER_ARGS`) |
| `make test-break-targets` | Break the Targets! (FD Timed 30s + Infinite, Battlefield targets, scoring, solo standby, shield refill, and aspect checks) (`BREAK_TARGETS_ARGS`) |
| `make audit-visuals` | Capture dual-aspect (`16:9` and `4:3`) UI/HUD screenshot audit matrix (`VISUAL_AUDIT_ARGS`) |

### Strict Wii Compatibility, Performance, and Torture Suites

| Command | Effect |
|---------|--------|
| `make test-wii-strict` | Core 4 real-Wii hardware-accuracy checks (`--tier core`: `strict-mmu`, `strict-dsp-lle`, `strict-4p-heap-frag`, `strict-ps-zoom`): Cached Interpreter (`--interpreter` for Pure Interpreter), `MMU=True`, `Fastmem=False`, `PageTableFastmem=False`, `AccurateCPUCache=True`, `LowDCBZHack=False`, `FPRF=True`, `AccurateNaNs=True`, `RAMOverrideEnable=False`, synchronous DSP LLE (`-a LLE`, `DSPHLE=False`, `DSPThread=False`), real disc timing (`FastDiscSpeed=False` on `strict-mmu`), 4-player MEM2 heap fragmentation, and Powershield / soloZoomCam checks (`WII_STRICT_ARGS`) |
| `make test-wii-torture` | Full 8-scenario real-Wii hardware torture gauntlet (`--tier all`): all 4 core scenarios plus real D3D (`SyncGPU=True`, `SyncOnSkipIdle=True`, `BBoxEnable=True`, `EFBAccessEnable=True`, `SafeTextureCacheColorSamples=0`) simultaneous HUD overlays, multi-slot Snake/Olimar/Zelda-Sheik DSP LLE savestate + Frame-Decrement Rewind + SD export storm, Replay Takeover TMRB under strict MMU/LLE, and scripted 2 GC + 2 emulated Wiimote hot-plug (Classic/Nunchuk/Sideways) + slow-mo flow (`WII_TORTURE_ARGS`) |
| `make PERF=1 test-perf` | Emulated Wii per-frame CPU and render benchmarks across overlays, savestates, and recording (`PERF_ARGS`, requires `PERF=1`) |
| `make test-torture` | 14-category live Dolphin stress and torture suite (`TORTURE_ARGS`, e.g. `--bucket 1..5` or `--case <name>`) |
| `make test-roster-sweep` | Shorthand for Torture Bucket 5: full 45-fighter swap/costume sweep (`cat12`) and live `MenuDef` + `menuScratch()` disjointness guard (`cat13`) (`ROSTER_SWEEP_ARGS`) |
| `make test-chaos-matrix` | 18 curated modes (All Modes rows 2-19) x complex fighter archetypes under Strict Wii MMU (`CHAOS_ARGS`; Character Training row 20 is covered by `test-char-training`) |

## Harness Architecture Notes

- **Fast in-place SD patching, OS locks & launch guards (`scripts/emu.py`):** By default (`EMU_FAST_SD_PATCH=1`), `make install` and `scripts/emu.py` patch `TrainingMode.rel` directly inside `sd.raw` via `scripts/fatimage.py` (with full readback verification) instead of repacking the full 2 GiB FAT32 image, cutting installs to roughly 0.05 s; set `EMU_FAST_SD_PATCH=0` to force a full folder repack. Cross-platform OS file locks protect `.sandbox.lock`, `.sd.lock`, `.css-cache.lock`, and the global Dolphin slot pool (`EMU_MAX_CONCURRENT`, default `3`), while writable card copies use PID-scoped filenames with live-PID orphan sweeps. Up to 6 CSS boot savestates are cached per sandbox (`CSS_CACHE_MAX_PER_SANDBOX = 6`), or up to 16 distinct builds across sandboxes via `EMU_CSS_CACHE_DIR`. Pre-launch host guards check free RAM (`EMU_MIN_FREE_MB`, default `1500`) and sandbox disk headroom (`EMU_MIN_FREE_DISK_MB`, default `1000` or `6000` when copying an image).
- **Frame-exact scripted input (`scripts/plugin_input.py`):** Harness pad injection has roughly 1 frame of latency. Timing-sensitive tests write frame-exact scripts directly into the extra module's script control block (`src/main/cpu/script_source.*`, linked into `extra` via `INFO_EXTRA_SRCS`) so an input scheduled for frame `N` executes on exact game frame `N`.
- **Batched reads (`scripts/harness.py`):** Dolphin's automation harness processes pipelined requests in order on a paused frame. `Emu.watch()`, `Emu.step()`, `Emu.trace()`, and `Emu.advance_until()` batch memory reads alongside `frame_advance` to keep frame-by-frame tests fast and deterministic.
