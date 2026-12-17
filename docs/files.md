# Files on the SD Card

Project+ Training Mode Mod (`P+TMM`) stores all of its persistent files in one folder next to the build's own files: `<MOD_PATCH_DIR>tm/`, which on Project+ is `/Project+/tm/`. The folder is created on the first save. Nothing else on the card is written.

All multi-byte numbers are big-endian, matching the Wii's native layout. Brawl's file library pads every write to a multiple of 32 bytes; readers use the exact byte length recorded in the header.

## Common Header (32 Bytes)

| Offset | Size | Field |
|--------|------|-------|
| `0x00` | 4 | Magic: `TMSF` (settings), `TMBF` (bests), or `TMRF` (recording); persistent `.tms` savestates use a separate 128-byte `TMSV` header |
| `0x04` | 2 | Format version for that file kind (`1` for settings; `1` or `2` RLE for recordings; `2` for bests) |
| `0x06` | 2 | Header size (`32`) |
| `0x08` | 4 | Logical file size before 32-byte write padding |
| `0x0C` | 4 | Checksum: 32-bit FNV-1a over bytes `0x10` through `size - 1` |
| `0x10` | 4 | Save sequence: `+1` per save for settings and bests (`0xFFFFFFFF` wraps to `1`); `0` for recordings |
| `0x14` | 12 | Zero |

A file whose magic, size bounds, or checksum fail validation is treated as *damaged*. A file with a higher format version is from a *newer* version and is never read; one with a lower format version is *older*.

## Settings: `settings-a.bin`, `settings-b.bin`

Brawl's file library has no atomic rename, so a save cannot be written to a temporary file and swapped in. Instead, `P+TMM` alternates writes between `settings-a.bin` and `settings-b.bin`, writing each save to whichever slot does not hold the newest valid file with a sequence number one higher. A power loss or interrupted write damages only the slot being written; on the next boot, the newest valid file is loaded.

After the 32-byte common header:

| Offset | Size | Field |
|--------|------|-------|
| `0x20` | 2 | Area count (`20` for full saves; `1` to `5` for Boot Menu Quick Setup partial saves) |
| `0x22` | 2 | Settings layout version of the writer (`main::kSettingsVersion`, currently `2`) |
| `0x24` | 4 | Zero |
| `0x28` | 8 each | Area table (up to `storage::kMaxAreas = 31` entries): `id` (1), `generation` (1), `used` bytes (2), file `offset` (4) |
| `...` | variable | Raw bytes of each stored area, each padded to a 4-byte boundary |

The maximum settings file buffer size is `storage::kSettingsFileCap = 1024` bytes (`areas.cpp` verifies at compile time that all 20 areas with their reserved tails fit within 1024 bytes).

### Stored Feature Areas (Layout v2)

Each area represents one feature struct inside `main::Settings`, written without its trailing `reserved` bytes (`areas.cpp`):

1. **General** (16 bytes, gen 1): P1 Damage/Lock, Frame Advance, Ledgedash HUD options, Camera Mode, Game Speed, Move Staling, DI Display, P1 Infinite Shield, Offline Versus opt-in, Frame Meter (`Off` / `On`, legacy enum clamped `0..1`), and native top-left Combo Counter HUD toggle.
2. **Controls** (16 bytes, gen 1): Frame Advance button and hold-delay ABI slot, Lab Menu Button ABI slot, D-Pad Left/Right/Up/Down bindings (including `Give Item` on D-Pad Up and Down), Frame Rewind Button, Allow P+ Code Menu toggle, Menu Style (`Sidebar` / `Top Tabs`), Skip Ready... Go!, Replay Takeover, Drill Success Sound, Drill Miss Sound, Hide Short Replays, and Snapback Filter.
3. **Display** (16 bytes, gen 1): Debug Overlay, Match HUD, Hitboxes, Fighter Models, Stage Collision, Stage Model, Effects, Hitbox Heatmap options, Grab / Tether Visualizer, Live Input Viewer, Hitbox Colors, DI Display guide mode, and Move Script (PSA) target.
4. **P1 Info Display (`kAreaInfoHmn`)** (10 bytes, gen 1): Preset, text size, and 8 row selections.
5. **CPU Info Display (`kAreaInfoCpu`)** (10 bytes, gen 1): Preset, text size, and 8 row selections.
6. **OSD Menu** (32 bytes, gen 1): Position, Shield/Hit Frame Advantage toggles and internal tolerance slot, 17 OSD toggles, Max Messages, OSD Style (`bgAlpha`: `Bare Text` / `Smoked` / `Solid`), Lab Menu accent, legacy OSD/Info background ABI slots (`bgColor`, `infoBgColor`, `infoBgAlpha`), Input Timing Bar mode, OSD Preset, Movement FX mode, Colorblind Mode, and Drill Auto OSDs toggle.
7. **CPU Options** (64 bytes, gen 2): CPU percent/lock (3 bytes) and `cpu::CpuOptions` (61 bytes: control, behavior, TDI, SDI/ASDI/Dual-Stick SDI, ground/air/shield counters and delay, Auto L-Cancel, SHFFL Timing, Per-Hit bypass / legacy multi-slot reversal byte, Shield Timing, infinite shields/health/angle, intangible, tech/get-up modes and weights, grab escape/release, controlled-by port, tech sound/trap/lockout/miss-wait, active Advanced Counter editor fields, offstage recovery, on-ledge option, clatter escape, adaptive mode, Fighter Tech OSD, and 12 trailing legacy multi-slot reversal ABI bytes).
8. **Recording** (42 bytes, gen 1): Player/CPU Random Percent, Player/CPU modes and 12-slot selectors, Mirrored playback, CPU Counter trigger, Loop, Auto-Restore, Wait on Restore (`startPaused`), Cancel on Input (`takeover`), 12-slot random weights (`hmnChance`/`cpuChance` + `hmnChanceExt`/`cpuChanceExt`), Slot Management fields, Record on First Input (`startOnFirstInput`), Respawn Auto-Drop, and Savestate RNG (`Exact` / `Fresh`).
9. **Player Color Overlays (`kAreaOverlayHmn`)** (18 bytes, gen 1): Preset and 17 state-group color choices.
10. **CPU Color Overlays (`kAreaOverlayCpu`)** (18 bytes, gen 1): Preset and 17 state-group color choices.
11. **Tech Invisibility** (3 bytes, gen 1): Mode, delay, and pre-tech aerial drift.
12. **CPU Tables** (98 bytes, gen 2): `ready` flag, 10 `AdvancedHit` pages (70 bytes), `poolReady`, three 64-bit Custom Counter Pool bitmasks (Ground, Air, Shield), and custom TDI stick X/Y.
13. **Character RNG** (4 bytes, gen 1): Peach Turnip, Peach Forward Smash, Mr. Game & Watch Judge, and Luigi Misfire.
14. **Stage Options** (8 bytes, gen 1): Stage Hazards, Moving Platforms mode, Fountain of Dreams Left/Right heights, Wolf Flash 3D Guide mode, Ledge-Grab Box, Lab Item choice (`Auto` or 8 universal items), and Lab Item Fuse (`Normal` / `Infinite`).
15. **Combo Trainer** (16 bytes, gen 3): Enable, Combo Reset (`Both Fighters`, `CPU Only`, `Load State`), Fix Position, Randomize Position, Ground Only, Randomize Damage, Recovery Trainer, Reset Timer Adjustment, Fixed Damage, 7-bit Overhead Indicators mask, Fixed Damage Mode, Reset Delay, Post-Hitstun Escape, Recovery Mixup, and Frame Numbers (`Off` / `Frame Adv` / `Always`).
16. **Fighter Mechanics** (32 bytes, gen 1): Per-fighter charge, resource, float, and Waddle Toss overrides, Ice Climbers Nana Throw, and bit-packed Olimar Lab Kit settings (legacy single-color/maturity, Pull Pool, Whistle Lead, per-color maturity, D-Pad Mode, 4-slot starting lineup with 4x 2-bit per-slot flower stages in bits 12..15, and 4 D-Pad preset IDs).
17. **OSD Presets** (16 bytes, gen 1): Three 32-bit saved OSD toggle masks (`Custom 1`, `Custom 2`, `Custom 3`), Movement FX Effect Style (`movementFxStyle`), RAR OSD, B-Reverse & Wavebounce OSD, and OSD flags (`Show CPU OSDs`, `Timing OSDs: Misses Only`, `OSD Stacking: Rolling`, `Fade Over Fighters`, and Wavedash `Short-Hop 1f Grace` opt-out bit `kOsdFlagWdNoShGrace`).
18. **Drill OSDs** (224 bytes, gen 1): Per-mode OSD override masks (`28` slots x `8` bytes: `addedMask` and `mutedMask`, covering drills `1..17`, scenarios `1..10`, and 1 spare slot) so tuning OSDs inside a dedicated drill or scenario never overwrites your Home Lab OSD toggles.
19. **Input Viewer** (8 bytes, gen 1): `InputViewerSettings` (`mode`: Show Action vs. Show Button; `labels`: button letters `Off`/`On`; `moveFrameData`: Frame Meter Move Frame Data `Off`/`Frame Adv`/`Always`; `hitboxArrows`: Hitbox Launch-Angle Arrows `Off`/`Frame Adv`/`Always`; `fighterTechOverlay`: Fighter-Specific Tech visual guides `Off`/`On`; `threatRange`: world-space Threat Range bubbles `Off`/`P1`/`CPU`/`Both`; `autoFade`: Fade Aids on Streak `Off`/`On` toggle backed by `kAutoFadeOff`/`kAutoFadeOn`; `threatTrigger`: CPU Proximity Trigger presets).
20. **Fighter Kits** (16 bytes, gen 1): `FighterKitsSettings` (Bowser Fire Breath, Wario-Man Waft, ZSS Flip Jump, Ike Quick Draw, Knuckles/Meta Knight/Pit/Charizard Glide, Olimar Shuffle on Reset, Ice Climbers Nana State/Start Offset/AI, Luigi Misfire Power and Cyclone Charge, Game & Watch Bucket Power, and Start Holding Item).

### Compatibility and Upgrades

- **Additive field rule:** New settings are always appended to the end of their area (taken from its `reserved` tail) so existing bytes keep their meaning. Reading copies `min(file.used, current.used)` bytes; newly added trailing fields keep their defaults; areas missing from the file or carrying a different `generation` reset to defaults; unknown areas are skipped. Every loaded value is then clamped to its row's valid range, sanitized, and checked against retired choice labels.
- **Upgrading from v1 (`layout < 2`):** When a valid layout v1 save is detected on the first Training match of a session, `P+TMM` holds the file intact and opens an interactive **Update Saved Settings** modal offering three choices: **Reset All to New Defaults (Recommended)**, **Reset Updated Options Only**, or **Keep Existing Settings**. If the match ends before a choice is confirmed, the prompt appears again on the next match.
- **Silent v2 upgrades:** Layout v2 files from earlier builds upgrade silently without a warning banner and queue a full v2 save automatically. This covers 16-, 17-, 18-, and 19-area v2 files (before `OsdPresets`, `DrillOsds`, `InputViewer`, and `FighterKits`), Boot Menu Quick Setup partial saves (1 to 5 areas: `General`, `Display`, `Osd`, and optionally `Cpu` and/or `OsdPresets`), and additive area growths on Area 1 (`General`: `15 -> 16`), Area 2 (`Controls`: `12/14 -> 16`), Area 6 (`Osd`: `30/31 -> 32`), Area 8 (`Recording`: `40 -> 42`), Area 14 (`StageOptions`: `4/5/6 -> 8`), Area 15 (`ComboTrainer` gen 3: `15 -> 16`), Area 17 (`OsdPresets`: `12/13/15 -> 16`), and Area 19 (`InputViewer`: `2/4/5 -> 8`). Earlier layout v2 enum layouts for `Input Timing Bar`, `Hitbox Colors` arrows, `DI Display`, and `Overhead Indicators` numbers migrate automatically on load.
- **Newer-version protection:** If the newest file on the card has `format > 1` or `layout > 2`, it is marked newer and ignored for the session, and `P+TMM` refuses to write either settings slot so the newer save stays untouched on SD. Even if a future version writes a file larger than `kSettingsFileCap` (1024 bytes), the reader verifies the actual on-card file size covers the header's `size` before treating it as newer rather than damaged.

### Session-Only Fields

Personal rig preferences (`Controls`, `Colorblind Mode`, `OSDs` and per-mode `Drill OSDs`, `Input Viewer`, `Input Timing Bar`, `Movement FX`, Player/CPU `Color Overlays`, `DI Display`, `Frame Meter`, `Combo Counter`, `Fighter-Specific Tech`, study `Off / Frame Adv / Always` prefs, `Respawn Auto-Drop`, `Savestate RNG`, and `CPU Tables` custom mixes) persist to SD. The following 19 field ranges (`kSessionOnly[]` in `src/main/storage/settings_file.cpp`) are always zeroed before writing and preserved untouched across loads so every fresh boot starts clean at vanilla defaults:

- `General`: P1 Damage, Lock P1 Damage, Frame Advance, Ledgedash HUD, Camera Mode, Game Speed, Move Staling (`On`), P1 Infinite Shield (`Until Hit`)
- `Display`: Debug Overlay, Match HUD, Hitboxes, Fighter Models, Stage Collision, Stage Model, Effects, Hitbox Heatmap options, Grab / Tether Visualizer, Move Script (PSA)
- `Info Display`: P1 and CPU Info Display (`info[0..1]`)
- `CPU`: CPU Damage, Lock CPU Damage, CPU AI (`Lab`), No Knockback (`intangible`), Controlled By (`controlledBy`)
- `Combo Trainer`: Enable (`comboTrainer.enabled`), Recovery Trainer (`comboTrainer.recoveryTrainer`)
- `Recording`: Player/CPU Random Percent and every live mode, slot, weight, and playback flag up to (excluding) `Respawn Auto-Drop` and `Savestate RNG`
- `Input Viewer`: `Threat Range` and `Proximity Trigger`
- Full session-only areas: `Tech Invisibility`, `Character RNG`, `Stage Options` (including Lab Items & Item Fuse), `Fighter Mechanics`, and `Fighter Kits`

Temporary overrides applied by an active **Scenario Preset** are also projected back to the pre-preset snapshot before saving, so activating a preset never overwrites your saved lab configuration.

### When Settings Are Read and Written

Settings are read once per session when the first Training match starts, into the stub's persistent session block. Writes run asynchronously when the Lab Menu closes, and only if the checksum of the saved view changed (or a reset/upgrade forced a write). On match exit, `settingsDetach()` drains any in-flight write and flushes one queued follow-up save (`s_again`) before unloading, so closing the menu and immediately leaving the match does not drop changes. A damaged file is not overwritten until a setting changes.

## Bests: `bests-a.bin`, `bests-b.bin`

Persistent overall and per-character drill/scenario personal bests use the same alternating two-file scheme as settings (`src/menu/bests_file.cpp`).

After the 32-byte common header (`TMBF`, format `2`; format `1` files remain readable and upgrade transparently on the next save):

| Offset | Size | Field |
|--------|------|-------|
| `0x20` | 2 | Slot count (`32`, `drills::kBestSlots`) |
| `0x22` | 2 | Scoring rules revision (`3`) |
| `0x24` | 2 | Fighter count (`56`, `drills::kPerCharBestFighters`, canonical `gmCharacterKind` slots) |
| `0x26` | 2 | Last launched Boot Menu mode (`u16 lastMode`: `0` = unset; bit 15 = valid, bits 8..11 = tab, bits 0..7 = row) |
| `0x28` | `2 * slotCount` | Overall best score per mode slot (`64` bytes; slot 0 unused; `0` means no score yet) |
| `0x68` | `2 * slotCount * fighterCount` | Per-character best matrix (`32 x 56` big-endian `u16` = `3,584` bytes; Nana maps to Ice Climbers) |

Total v2 logical file size is `3,688` bytes inside a `4,096`-byte buffer cap (`bests::kCap`). Bests are read once per session on Training's character select and written back only when an overall or per-character best improves, when the last launched Boot Menu mode changes, or when explicitly cleared via **Reset Data**. Newer-format best files (`format > 2`) are preserved untouched, including files larger than the 4,096-byte buffer cap when the on-card size covers the header's `size`. On a locked SD card, bests remain in memory for the session. **Reset Settings** does not clear bests.

## Recordings: `<P1>-<CPU>-<Stage>-MMDD-HHMM.tmr`

Exported recordings are named from the matchup, stage, and console calendar clock (`-2`, `-3`, and so on if the name already exists; legacy `YYMMDD-HHMMSS.tmr` files remain fully readable). Each export is written once under a new name, so an interrupted write leaves only that damaged file.

After the 32-byte common header (`TMRF`, format `1` raw frames or format `2` optional RLE runs + 12-slot support via `hmnSlotsHi`/`cpuSlotsHi`), a 64-byte `RecordingInfo` block holds the metadata listed by **Saved Lab Setups**:

| Offset | Size | Field |
|--------|------|-------|
| `0x20` | 32 | Name (filename without `.tmr`) |
| `0x40` | 4 | HMN: character kind, costume file, costume, character select icon |
| `0x44` | 4 | CPU: character kind, costume file, costume, character select icon |
| `0x48` | 2 | Stage kind |
| `0x4A` | 2 | Project+ matched alternate-stage button word at match start |
| `0x4C` | 2 | Length of the longest non-empty slot, in game frames |
| `0x4E` | 2 | Non-empty slot bitmasks: HMN (1 byte), CPU (1 byte) |
| `0x50` | 7 | Export timestamp: year (2), month, day, hour, minute, second |
| `0x57` | 1 | `1` if character-select costume bytes below were captured |
| `0x58` | 4 | Character-select `+5` and `+6` costume bytes for HMN and CPU |
| `0x5C` | 1 | Stage hazards flag (Project+ `m_isHazardOff`: `0` hazards on, `1` hazards off; `0` in older files) |
| `0x5D` | 2 | High slot bitmasks (`hmnSlotsHi`, `cpuSlotsHi`, bits 0-3 for slots 9-12 in v2; `0` in v1) |
| `0x5F` | 1 | Recording info flags (`bit 0 = kRecordingInfoFlagReplayMoment` `0x01` when exported from Match Replay Takeover; `0` otherwise) |

Following `RecordingInfo`:

1. `RecordingHead` (8 bytes): `areaCount` (2), `slotCount` (2), and byte offset of the placements block (4).
2. Three stored settings areas (`Recording`, `CPU Options`, and `CPU Tables`) using the same area table and payload layout as `settings-*.bin`.
3. Two 32-byte `Placement` records (HMN, then CPU): `x`, `y`, `z`, facing (`lr`), `damage`, and `shield` as big-endian floats, followed by `haveShield` (1 byte) and 7 zero bytes.
4. One block per exported slot: a 20-byte `SlotHead` (`side` with bit 7 `kSlotSideRle` in v2, `index` `0..5` in v1 or `0..11` in v2, `start`, `end`, four stick float-table counts, `(L, R)` pair count, and approximate-frame count), the float tables and `(L, R)` pairs, and either 8 bytes per raw frame or (when `kSlotSideRle` is set in v2) a `u32 runCount` followed by 10-byte `RleFrameRun` records padded to 4 bytes.

## Streaming Savestate Format (`.tms`, `TMSV` v1) & Share Codes

- **`.tms` (`src/main/savestate/tms_format.h`):** 128-byte big-endian DMA-aligned `TMSV` v1 header with compatibility hashes (`layoutHash`, `archivesHash`, `sndArcsHash`, `codesetSig`, `setup[14]`), header IEEE CRC-32, and chunked payload CRC-32 (up to `16 MiB` safety cap).
- **Share Codes (`src/main/storage/share_code.h`):** Composable Crockford Base32 (`XXXX-XXXX-...`) subset encoder over any non-empty mask of the 20 settings areas with optional zero-run RLE and CRC-16/CCITT-FALSE verification.
- `.tmr` v1/v2, `.tms` v1, `settings-*.bin`, `bests-*.bin`, and Share Codes are supported offline by `tools/tm_cli.py` and `tools/lab_studio/index.html` with full cross-parity host tests.

## Custom SD Themes & SD Replays

- **Custom SD Themes (`/Project+/tm/themes/custom.ini`, fallback `/Project+/tm/theme.ini`):** Optional plain-text `.ini` color overrides loaded when **Controls > Menu Accent** is set to **SD Custom** (parsed in `src/extra/theme_ini.*`).
- **SD Replays (`/Project+/replays/`):** Optional read-only folder scanned by Brawl's enhanced **Vault -> Replays** (`scReplay`) for Brawlback / Project+ `.bin` replays (including `YYYY-MM/` subfolders) and same-build Brawl Online `.brep` replays. P+TMM never modifies or deletes files in `/Project+/replays/`.

### Import Behavior and Validation

Importing a `.tmr` file starts a Training match with the recorded fighters, costumes, stage, alternate stage, and hazard flag, restores the recorded slots and settings areas (leaving CPU percent and lock alone), warps both fighters to their saved placements with their saved facing, damage, and shield, and establishes those positions as the recording start state.

Because `.tmr` files store placements and inputs rather than a full RAM savestate, imports do not restore the original match's RNG state, stale-move queues, animation frames, camera, items, projectiles, or fighter charges; fighters exported mid-air start in the air and fall from that position.

A `.tmr` file is rejected as damaged (leaving existing slots and settings untouched) if it is shorter than the headers and placements, fails its checksum or area bounds, or contains out-of-range slot headers, table indices, float palette values (non-finite or outside `-2..2`), or placement values (non-finite, position outside `-10000..10000`, facing outside `-1..1`, damage outside `0..999`, or shield outside `-200..200` when `haveShield` is non-zero).
