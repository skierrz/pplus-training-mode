# Full Feature Reference

Complete reference of modes, tools, visualizers, on-screen displays, cast controls, and persistence behavior in **Project+ Training Mode Mod (P+TMM)** for **Project+ v3.2.1** (offline).

For installation and 4-controller bindings, see [README.md](../README.md) and [docs/install.md](install.md). For release history, see [CHANGELOG.md](../CHANGELOG.md).

## Contents

- [Sensible Defaults and Persistence](#sensible-defaults-and-persistence)
- [Boot Mode Select and Curated Modes (18 Modes)](#boot-mode-select-and-curated-modes-18-modes)
- [Native Replay Vault and Live Takeover](#native-replay-vault-and-live-takeover)
- [Savestates and 12-Slot Input Recording](#savestates-and-12-slot-input-recording)
- [Programmable CPU, Recovery, and Combo Trainer](#programmable-cpu-recovery-and-combo-trainer)
- [Frame Data, Visualizers, Audio, and Themes](#frame-data-visualizers-audio-and-themes)
- [Study Tools, Lab Aids, and Inspection](#study-tools-lab-aids-and-inspection)
- [On-Screen Displays (21 OSDs)](#on-screen-displays-21-osds)
- [Stage, Cast, Universal Items, and Multi-Player](#stage-cast-universal-items-and-multi-player)

---

## Sensible Defaults and Persistence

**Training Lab** boots clean with vanilla Brawl/P+ match visuals intact:

- All 21 Home Lab OSDs, optional visualizers, particle cues, study telemetry (`Move Frame Data`, `Overhead Indicators > Frame Numbers`, `Launch-Angle Arrows`), world guides (`Threat Range`, `Proximity Trigger`, `Fighter-Specific Tech`), and fighter RNG/kit overrides default to **Off** or **Default**.
- Dedicated scenarios and skill drills enable only their relevant OSDs via **Drill Auto OSDs** (`On` by default) without modifying your Home Lab settings, and per-mode OSD tweaks save independently per mode.
- **Personal preferences vs. session-only settings:** Your personal rig (`Controls`, `Colorblind Mode`, `OSDs` and per-mode `Drill OSDs`, `Input Viewer`, `Input Timing Bar`, `Movement FX`, Player/CPU `Color Overlays`, `DI Display`, `Frame Meter`, `Combo Counter`, `Fighter-Specific Tech`, study `Off / Frame Adv / Always` settings, `Respawn Auto-Drop`, `Savestate RNG`, and `CPU Tables` custom mixes) saves automatically to `/Project+/tm/` on your SD card. Per-session match settings (19 field ranges in `kSessionOnly[]`, covering percents, frame advance, game speed, camera, match HUD, debug/collision tools, recording state, CPU AI/Controlled By, Combo Trainer/Recovery Trainer enable, stage/item overrides, and fighter RNG/mechanics/kits) always boot at vanilla defaults. See [docs/files.md](files.md) for the exact layout.
- **Safe resets and deletes:** There are no single-press destructive wipe hotkeys. Resetting settings, Personal Bests, or all data (`Quick Setup > Reset Data` or `Controls > Reset Data`) and deleting a saved `.tmr` setup (`Saved Lab Setups > Delete Setup`) require deliberate two-tap `A: Confirm`.

---

## Boot Mode Select and Curated Modes (18 Modes)

Training opens directly on a 3-tab Boot Mode Select menu before CSS (`L` / `R` switches tabs, `A` selects, `B` closes to CSS, `L + R` reopens):

- **All Modes (23 entries):** `Training Lab`, `Replays`, all 18 curated modes, plus `Quick Setup`, `Saved Lab Setups`, and `Credits` below a divider.
- **Scenarios (10 modes):** Focused matchup and defense setups running on the lab engine.
- **Tech & Arcade (8 modes):** Freeform skill drills, Item Training, and Break the Targets!.

Every curated mode provides a focused 4-tab pause menu (**Setup | Visuals | OSDs | Preferences**) with `Auto-Reset` and `Random Spacing` promoted onto **Setup**, match/stage knobs grouped under **Speed & Stage**, temporary mode isolation (never overwriting your Home Lab config), and `Start -> Z` Quick-Retry. Overall and per-character Personal Bests save automatically to SD (`bests-a.bin` / `bests-b.bin`, v2) and display on Boot Menu cards and the CSS best-score pill.

### Scenarios (10 Modes)

- **Combo Lab:** Hitstun-drop auto-resets, customizable CPU DI/tech/escape mixups, and a **CPU & Lab Setup** subpage.
- **Techchase:** Both **Offense** and **Defense** roles, with 4 CPU chaser styles on Defense and a **Tech Options** subpage on Offense.
- **Edgeguard:** Both **Offense** (edgeguarding recovering CPUs) and **Defense** (Recovery Practice) roles powered by 44-fighter PPlusAI recovery.
- **Shield Pressure:** Both **Offense** and **Defense** roles for shield pressure strings and out-of-shield punishes.
- **Grab Defense:** Grab/pummel mash-out, grab release, and throw-DI practice.
- **Shield Drop:** Platform shield-drop punishes with selectable CPU pressure (`Full Hop U-Air`, `SHFFL Aerial`, `Up-Tilt`, `Up-Smash`, `On Plat Pressure`, `Random Mix`, `Custom Mix` via **Edit Attack Mix**, or `Off`).
- **Ledgetech:** Loaded-CPU-driven edgeguard attacks calibrated across all 45 playable fighters (`F-Smash`, `D-Smash`, `D-Tilt`, `F-Tilt`, `Offstage D-Air`, `Ledge-Drop B-Air`, `Random`) for SDI and wall/ledge-tech survival.
- **Slide-Off:** Synced rep starts, tumble and grounded platform hit grading, and a toggleable frameless open-sky **Timing Cue** (`NOW!`, default `On`).
- **SDI Training:** Loaded-CPU filtered **Routine** covering all 45 fighters plus 10 instant-swap **Matchup Preset** drills that swap the active CPU matchup cleanly.
- **Crouch Cancel:** Four situations (`Close Pressure`, `CPU Dash-In`, `Attack vs Grab`, and live PSA `CC Cutoff %` powered by the knockback-cutoff solver), selectable CPU attacks, `Random Delay`, and `Random %`.

### Tech & Arcade (8 Modes)

- **L-Cancel:** 1P Solo CSS with optional **Practice Dummy** (`Off`, `Stationary CPU`, `Shielding CPU`, or `Moving CPU`) that ignores body pushbox shoving when stationary and repositions via `D-Pad Down`.
- **Wavedash:** Freeform wavedash timing and angle practice with a 3D stage-floor **Target Zone** pad, borderless Timing Bar, **Short-Hop 1f Grace** toggle (default `On`), and separate truthful **Timing** and **Zone** readouts.
- **Ledgedash:** Frameless open-sky 31-cell Block-Centered Ledgedash HUD synced with Colorblind Mode, tracking drop, air, landing, GALINT, and P+'s 5-ledgegrab limit.
- **Powershield:** Physical and projectile powershield timing practice.
- **Float & DJC:** Float-cancel and double-jump-cancel drills (filtered CSS for Peach, Mewtwo, Ness, Lucas, Yoshi, and Ganondorf).
- **Footstool:** Aerial footstool timing and follow-up practice.
- **Item Training:** 5 focuses (`Free Item Lab`, `Aerial Glide Toss`, `Ground Glide Toss`, `Plat Z-Drop`, `Z-Juggling`), 8 verified items plus native `Auto` pulls, `Item Fuse` (`Normal` / `Infinite`), and live focus switching (`L + D-Pad Up`) / refill (`D-Pad Right`).
- **Break the Targets!:** Arcade target drill (`Timed 30s`, `Timed 60s`, `Infinite`) using native Brawl bullseyes, frameless top HUD, and target-hit impact audio.

---

## Native Replay Vault and Live Takeover

Launch **Replays** right below **Training Lab** on **All Modes** (or via Brawl's native **Vault -> Replays**):

- **Multi-Format Streaming:** Browse native Wii Vault `.bin`, SD / Brawlback `.bin` (including long filenames and `YYYY-MM/` subfolders), and same-build Brawl Online `.brep` replays stored in `/Project+/replays/`.
- **Vault Controls & Hygiene:** Persistent `Takeover: On / Off` toggle in the Vault footer, `Hide Short Replays` (`<30s` default filter), up-front version check rejecting cross-build `.brep` files cleanly, and a mid-replay desync dialog (`Continue Watching` / `Exit to Vault`) if a same-build `.brep` checksum mismatches.
- **3-Tab Replay Pause Menu (`Start`):** **Playback | Visuals | OSDs**, with `Return to Watch` at Row 1 during Live Takeover, dynamic `Take Over: P1..P4` selector, `Lead-In`, `Auto-Retry`, `Brawl Pause`, and `Return to Vault`.
- **Watch & Live Takeover Controls:** In Watch mode, `Z` pauses, `R` steps `+1f` while paused (or holds `4x` fast-forward while playing), `X` / `Y` jumps stock markers, and `B` hides/shows the bottom feathered seekbar HUD. In Live Takeover, `D-Pad Left` (or `Start -> Z`) retries instantly, and any takeover moment can be exported as a `.tmr` training setup.

---

## Savestates and 12-Slot Input Recording

- **Savestates (`Lab > Savestates`):** Save and load mid-attack, in hitlag, during grabs, on ledge, and with projectiles or Ice Climbers active (up to 3 fighters / 1-2 CPUs). Supports up to 8 dynamic quick slots, `.tms` SD Save/Load, **Savestate RNG** (`Exact` / `Fresh`), and optional random percent variance on load.
- **12-Slot Input Recording (P1 and CPU):** Deterministic savestate-backed playback with automatic start-state capture on first Record, **Record on First Input** (`ARMED` HUD), compact `DRIVE CPU` pill, **Cancel on Input** (`Off` / `Player` / `CPU`), Smart D-Pad Left harmony, weighted random slot playback, mirrored playback, looping, **Edit Frame Inputs** (`Recording > Slots > Edit Frame Inputs`), Frame Rewind, and `.tmr` SD export/import under `/Project+/tm/` (with `Delete Setup` two-tap confirmation inside **Saved Lab Setups**).

---

## Programmable CPU, Recovery, and Combo Trainer

- **44-Fighter PPlusAI Recovery:** Pure C++ offstage recovery across all Project+ recovery families with stage-geometry awareness and 4 mixup profiles (`Mixed`, `Low`, `High`, `Direct`).
- **Counters, Reversals & Proximity Triggers:** Ground, air, shield, and on-ledge (`Cliff_Wait`) counters with custom delays, **Custom Mix** (`N Moves` / `N Active` summaries), 10-hit **Per-Hit Counters** tables, **SHFFL / FFL** pressure, **Auto L-Cancel**, **Adaptive CPU** habit tracking (`Track` / `Adaptive`), and spacing-reactive **CPU > Proximity Trigger** presets (`Approach Poke`, `Burst Dash`, `Anti-Air Jump`, `Ledge Trap`).
- **DI, Techs & Combo Trainer:** 10 Project+ DI modes (including live 2D **Custom** stick aiming via `Pick DI Angle`, `Survival`, `Combo`, and `Down & Away`), SDI, **Dual-Stick SDI**, ASDI, weighted tech/getup mixups, invisible techs, bury/stun/clatter mashing, and hitstun-drop **Combo Trainer** auto-resets with selectable **Combo Reset** (`Both Fighters`, `CPU Only`, `Load State`), fixed/random percent, recovery trainer loops, and post-hitstun escape options.

---

## Frame Data, Visualizers, Audio, and Themes

- **Unified Frame Meter (`Display > Frame Meter`):** Dual-row live timeline displaying startup, active strikes, active grabs/tethers, recovery/landing lag, stun/hitlag, intangibility/GALINT, signed frame advantage, and gated **Move Frame Data** (`Off` / `Frame Adv` / `Always`).
- **Hitboxes & DI Display:** Native P+ hitboxes/hurtboxes (`Classic`, `Sweetspots`, `Priority` hitbox color modes) and single-pass real-time **DI Display** (`Off`, `Live DI`, `Survival Guide`, `Surv + Combo`, `All (+ No DI)`).
- **Overlays & Cues (`Display > Overlays & Cues`):**
  - **Input Timing Bar:** Single-focus (`Off` / `L-Cancel` / `Wavedash`), borderless 21-cell bar with `4.0s` calm hold.
  - **Movement FX:** Native `ef_common` cues (`Off`, `Perfect Wavedash`, `Short Hop`, `Both`) in 5 styles (`Flash`, `Starlight`, `Blossom (Small)`, `Blossom`, `Warp Star`).
  - **Player Color Overlays & CPU Color Overlays:** Port-agnostic 17-state-group fighter tinting with built-in presets (including the ProjectPunch-adapted `Movement` preset).
  - **Overhead Indicators:** 4 grouped toggles (`Stun & Hitlag`, `Actionable (IASA)`, `Invincibility`, `DI Stick Ring`) driving 7 internal overhead indicators with unified completion flash, plus gated `Frame Numbers` (`Off` / `Frame Adv` / `Always`).
  - **Threat Range:** World-space spacing bubbles (`Off` / `P1` / `CPU` / `Both`).
  - **Fighter-Specific Tech:** 45-fighter character visual guides (3D rays, reach arcs, blast rings, armor/window cues, resource gauges).
- **HUD & Input Tools:** Native top-left **Combo Counter** (`Off` / `True` / `String (45f)`), direct **Match HUD** (`On` / `Timer Only` / `Off`), multi-controller **Input Viewer** (`Show Action` / `Show Button`, optional labels), and **Ledgedash HUD**.
- **Debug & Collision (`Display > Debug & Collision`):** **Launch-Angle Arrows** (`Off` / `Frame Adv` / `Always`), **Hitbox Heatmap** with Z-plane reach bounds, 3D **Grab / Tether Boxes**, **Ledge-Grab Box**, **Stage Collision**, **Move & Kill % Lab**, **Attack Stat Editor**, **Info Display**, and **Move Script (PSA)**.
- **Colorblind Mode (`Display > Colorblind Mode`):** `Off`, `Deuteran`, `Protan`, and `Tritan` synchronized across OSDs, Frame Meter, Ledgedash HUD, Drill HUDs, Overhead Indicators, DI Display, Input Timing Bar, and Color Overlays.
- **Menu Style, Accents, Audio & Controls (`Controls`):**
  - **Menu Style:** Switchable **Sidebar** (default, with hardware `GXSetScissor` highlight lens and active-override pills) and **Top Tabs** across 7 top-level categories (`Lab | CPU | Recording | Display | OSDs | Stage & Cast | Controls`).
  - **Menu Accent:** `P+ Teal`, `Brawl Navy`, `Subspace Violet`, `Crimson Steel`, and `SD Custom` (`/Project+/tm/themes/custom.ini`).
  - **Drill Audio:** Audited always-resident Heap-0 dry cues for **Drill Success Sound** (`Off`, `Confirm`, `Chime`, `Clang`, `Snap`; default `Confirm`) and **Drill Miss Sound** (`Off`, `Beep`, `Tick`, `Buzz`; default `Beep`).
  - **QoL & Hardware Controls:** OEM GameCube **Snapback Filter**, **Respawn Auto-Drop**, **Skip Ready... Go!**, **Allow P+ Code Menu** (`Off` default in Training), rebindable D-Pad shortcuts (including `Place CPU` and `Give Item`), and full 4-controller support (GameCube, Classic Controller, Wii Remote + Nunchuk, Sideways Wii Remote).

---

## Study Tools, Lab Aids, and Inspection

- **Move & Kill % Lab (`Display > Debug & Collision`):** Live frame data and kill-percent calculator against the active opponent and stage.
- **Attack Stat Editor (`Display > Debug & Collision`):** Live MEM2 hitbox stat editing with Undo/Redo, automatic restore on Fighter Swap, and `[ATKDIFF]` export.
- **Info Display (`Display > Debug & Collision`):** 34 selectable per-fighter metrics (position, state, velocity, sticks/triggers, ledge/intangibility, hitlag/hitstun, shield, ECB, jumps, walljumps, blastzones, damage, subaction, cancel flags, actionable, `Act In`, wall cling, and more), up to 8 rows per fighter with 5 presets (`None`, `Basic`, `Ledge`, `Combat`, `Frame Data`, plus `Custom`).
- **Move Script (PSA) Inspector (`Display > Debug & Collision`):** Read-only AnimCmd 11-thread and FSM inspector with live frame speed modifier and typed argument decoding.
- **Share Setup Code (`Lab`):** Crockford Base32 setup codes with a real-Wii 4x8 keypad for sharing lab setups across Dolphin and Wii.
- **Warm-Up Playlist (`Lab`):** 4 curated 4-stage playlists (`Movement & L-Cancel`, `Defense & Out of Shield`, `Recovery & Edgeguard`, `Custom 4-Stage`) with live Project+ v3.2.1 tech detectors and a top progress strip.
- **Tech Guide (`Lab`):** 22-entry in-game Project+ v3.2.1 reference (16 universal techniques + 6 character techniques across Movement, Defense, Offense, Recovery, and Items & Ledge).
- **Fade Aids on Streak (`OSDs`):** Automatically steps down visual aids (`Full Aids -> Reduced Aids -> Blind Flow`) as your streak builds.

---

## On-Screen Displays (21 OSDs)

Pure neutral monochrome popup cards (**OSD Style**: `Bare Text` / `Smoked` / `Solid`), **OSD Stacking** (`Pinned` default or `Rolling` FIFO), `4.0s` calm hold with a 3px shrinking bottom lifetime bar, configurable **OSD Position**, **Drill Auto OSDs**, **Fade Aids on Streak**, **Show CPU OSDs**, **Timing OSDs: Misses Only**, 4 built-in presets (**Off**, **Essentials**, **Movement**, **Defense**), 3 saved custom slots (**Custom 1**..**Custom 3**, plus **Custom**), and per-mode overrides.

1. **Wavedash** - timing, angle, and short-hop frames
2. **L-Cancel** - Project+ Auto L-Cancel rule and hitlag-aware grading
3. **Fastfall** - fastfall timing relative to apex
4. **Ledgedash** - GALINT, frames on ledge, and P+ 5-ledgegrab limit tracking
5. **Fighter Tech** - character-aware tech OSD across all 45 fighters
6. **Act OoS** - action out of shieldstun
7. **Shield Advantage** - on-shield frame advantage with PSA script lookahead
8. **Hit Advantage** - on-hit frame advantage
9. **Act Out of Lag** - first actionable frame out of landing/move lag
10. **Act Out of Air** - first actionable frame out of aerial recovery/tumble
11. **Powershield** - physical, reflect, and Light->Hard shield timing
12. **SDI** - smash DI input count and frame feedback
13. **Act Out of Hitstun** - first actionable frame out of hitstun
14. **Tech Lockout** - tech window and lockout timer feedback
15. **Mash Out** - grab/bury/stun breakout input speed
16. **Dashback** - direct dashback, Project+ Slow Turn, and missed dashback
17. **RAR** - Reverse Aerial Rush timing
18. **B-Reverse & Wavebounce** - B-Reverse and Wavebounce execution feedback
19. **JC & Pivot Grab** - jump-cancel and pivot grab execution
20. **Boost Grab & DACUS** - Boost Grab and DACUS (including hitlag Gatling DACUS)
21. **Glide Toss & Items** - Glide Toss, AGT, and item-throw timing

---

## Stage, Cast, Universal Items, and Multi-Player

- **Mid-Match Fighter Swap (`Stage & Cast`):** Swap fighters and costumes without leaving Training on an 8x6 Mini-CSS grid (`X`/`Y` cycles costume, BrawlEx custom slot support) with cleanup barriers and safe post-swap savestates.
- **Stage Controls (`Stage & Cast`):** Toggle **Stage Hazards**, control moving platforms (including Fountain of Dreams left/right heights, Yoshi's Story (Randall), Dream Land (Whispy Wind), Luigi's Mansion, Delfino's Secret, Smashville, Green Hill Zone, Yoshi's Island (Brawl), and more).
- **Universal Lab Items (`Stage & Cast > Items`):** Available for all 45 fighters with 8 verified universal items (`Banana`, `Peach Turnip`, `Link Bomb`, `Snake Grenade`, `Bob-omb`, `Mr. Saturn`, `Capsule`, `Home-Run Bat`) plus native `Auto` pulls for Peach, Diddy Kong, Link, Toon Link, R.O.B., and Snake; **Item Fuse** (`Normal` / `Infinite`), **Start Holding Item**, hardware-safe 4-item FIFO cap, and rebindable **Give Item** on D-Pad Up or Down.
- **25-Fighter Cast Tools (plus Wario-Man):** Filtered automatically to the active matchup:
  - **Olimar:** Full Pikmin Lab Kit (`B + D-Pad Pluck`, 16 `Lineup Presets`, 5-color Pull Pool, Whistle Lead, Pikmin Maturity lock, 4-slot Starting Lineup, and **Shuffle on Reset**).
  - **RNG & Mechanics:** Peach (Turnip, F-Smash, Float), Luigi (Misfire, Misfire Power, Cyclone), Mr. Game & Watch (Judge, Oil Panic, Bucket Power), Samus (Charge, Beam, Air Bombs), Mewtwo (Shadow Ball, Hover), Lucario (Aura, Sphere), Wario (Waft) and Wario-Man (Waft), Donkey Kong (Giant Punch), Ivysaur (Solarbeam), R.O.B. (Air Boosts, Gyro Charge, Beam), Lucas (Offense Up), Squirtle (Water Gun), Sheik (Needles), King Dedede (Waddle), Snake (Tranq Ammo, Cypher), Ganondorf (Float), Ice Climbers (Nana Throw, Nana State, Nana Start Offset, Nana AI), Bowser (Fire Breath), Zero Suit Samus (Flip Jump), Ike (Quick Draw), Knuckles (Glide), Meta Knight (Glide), Pit (Glide), and Charizard (Glide).
- **4-Player Training & Offline VS Displays:** Full 4-player Training support plus opt-in read-only displays in local Offline Versus (**Controls > Offline VS Displays**), rendering OSDs, Frame Meter, Info Display, and Move Script (PSA) with `extra` loaded into `PokemonResource` (or `AssistFigureResource` fallback when Poke Balls are on and Assist Trophies are off). Netplay stays 100% untouched.
