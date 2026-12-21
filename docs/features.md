# Full Feature Reference

Complete guide to every mode, drill, replay tool, visualizer, on-screen display, cast control, and setting in **Project+ Training Mode Mod (P+TMM)** for **Project+ v3.2.1** (offline).

For installation and controller bindings, see [README.md](../README.md) and [docs/install.md](install.md). For release history, see [CHANGELOG.md](../CHANGELOG.md).

## Contents

- [18 Curated Modes and Drills](#18-curated-modes-and-drills)
- [Replay Vault and Live Takeover](#replay-vault-and-live-takeover)
- [Savestates and 12-Slot Recording](#savestates-and-12-slot-recording)
- [Programmable CPU and Combo Lab](#programmable-cpu-and-combo-lab)
- [Live 60 fps Visuals, Frame Meter, and 21 OSDs](#live-60-fps-visuals-frame-meter-and-21-osds)
- [Character Guides, Lab Items, and Stage Controls](#character-guides-lab-items-and-stage-controls)
- [Frame-Data and Hitbox Study Tools](#frame-data-and-hitbox-study-tools)
- [Controllers, Audio, Themes, and What Saves Automatically](#controllers-audio-themes-and-what-saves-automatically)

---

## 18 Curated Modes and Drills

Training opens directly on a 3-tab **Boot Menu** before character select (`L` / `R` switches tabs, `A` selects, `B` closes to CSS, `L + R` reopens):

- **All Modes (23 entries):** `Training Lab`, `Replays`, all 18 curated modes, plus `Quick Setup`, `Saved Lab Setups`, and `Credits` below a divider.
- **Scenarios (10 modes):** Focused matchup and defense setups running on the lab engine.
- **Tech & Arcade (8 modes):** Freeform skill drills, Item Training, and Break the Targets!.

Every curated mode opens a focused 4-tab pause menu (**Setup | Visuals | OSDs | Preferences**) with `Auto-Reset` and `Random Spacing` right on **Setup**, stage and speed options under **Speed & Stage**, and `Start -> Z` Quick-Retry. Mode settings stay isolated from your Training Lab setup, and overall plus per-character **Personal Bests** save automatically to your SD card and appear on Boot Menu cards and the CSS best-score pill.

### Scenarios (10 Modes)

- **Combo Lab:** Hitstun-drop auto-resets, customizable CPU DI/tech/escape mixups, and a **CPU & Lab Setup** subpage.
- **Techchase:** Both **Offense** (with a **Tech Options** subpage) and **Defense** (with 4 CPU chaser styles).
- **Edgeguard:** Both **Offense** (edgeguarding recovering CPUs) and **Defense** (Recovery Practice) powered by 44-fighter offstage recovery AI.
- **Shield Pressure:** Both **Offense** and **Defense** for shield pressure strings and out-of-shield punishes.
- **Grab Defense:** Grab/pummel mash-out, grab release, and throw-DI practice.
- **Shield Drop:** Platform shield-drop punishes with selectable CPU pressure (`Full Hop U-Air`, `SHFFL Aerial`, `Up-Tilt`, `Up-Smash`, `On Plat Pressure`, `Random Mix`, `Custom Mix` via **Edit Attack Mix**, or `Off`).
- **Ledgetech:** Calibrated edgeguard attacks driven by whichever of the 45 fighters you pick as the CPU (`F-Smash`, `D-Smash`, `D-Tilt`, `F-Tilt`, `Offstage D-Air`, `Ledge-Drop B-Air`, `Random`) for SDI and wall/ledge-tech survival.
- **Slide-Off:** Synced rep starts, tumble and grounded platform hit grading, and a toggleable open-sky **Timing Cue** (`NOW!`, default `On`).
- **SDI Training:** Per-fighter **CPU Attack** options tailored to all 45 fighters, plus 10 instant-swap **Matchup Presets** that switch the CPU fighter for you automatically.
- **Crouch Cancel:** Four real match situations (`Close Pressure`, `CPU Dash-In`, `Attack vs Grab`, and live `CC Cutoff %` calculated against the active matchup), selectable CPU attacks, `Random Delay`, and `Random %`.

### Tech & Arcade (8 Modes)

- **L-Cancel:** Solo character select with an optional **Practice Dummy** (`Off`, `Stationary CPU`, `Shielding CPU`, or `Moving CPU`) that stays planted without pushing you aside when stationary and repositions via `D-Pad Down`.
- **Wavedash:** Freeform wavedash timing and spacing practice with a 3D stage-floor **Target Zone** pad, borderless Timing Bar, **Short-Hop 1f Grace** toggle (default `On`), and separate **Timing** and **Zone** readouts.
- **Ledgedash:** Frameless open-sky 31-frame Ledgedash HUD synced with Colorblind Mode, showing drop, air, landing, GALINT, and Project+'s 5-ledgegrab limit.
- **Powershield:** Physical and projectile powershield timing practice.
- **Float & DJC:** Float-cancel and double-jump-cancel drills (filtered character select for Peach, Mewtwo, Ness, Lucas, Yoshi, and Ganondorf).
- **Footstool:** Aerial footstool timing and follow-up practice.
- **Item Training:** 5 focuses (`Free Item Lab`, `Aerial Glide Toss`, `Ground Glide Toss`, `Plat Z-Drop`, `Z-Juggling`), 8 items plus native `Auto` pulls, `Item Fuse` (`Normal` / `Infinite`), and in-match focus switching (`L + D-Pad Up`) and refill (`D-Pad Right`).
- **Break the Targets!:** Arcade target drill (`Timed 30s`, `Timed 60s`, `Infinite`) using native Brawl bullseyes, a clean top HUD, and crisp target-hit audio.

---

## Replay Vault and Live Takeover

Launch **Replays** right under **Training Lab** on **All Modes** (or via Brawl's native **Vault -> Replays**):

- **Browse All Your Replays in One Place:** Watch Wii Vault `.bin`, SD / Brawlback `.bin` (including long filenames and `YYYY-MM/` date subfolders), and same-build Brawl Online `.brep` replays placed in `/Project+/replays/`.
- **Vault Filters & Safeguards:** Persistent `Takeover: On / Off` toggle in the Vault footer, `Hide Short Replays` (`<30s` default filter), automatic rejection of cross-build `.brep` replays up front, and a clear mid-replay prompt (`Continue Watching` / `Exit to Vault`) if a same-build replay ever desyncs.
- **3-Tab Replay Pause Menu (`Start`):** **Playback | Visuals | OSDs**, with **Return to Watch** at Row 1 during Live Takeover, `Take Over: P1..P4` port selection, `Lead-In`, `Auto-Retry`, `Brawl Pause`, and `Return to Vault`.
- **Watch & Takeover Controls:** In Watch mode, `Z` pauses, `R` steps `+1f` while paused (or holds `4x` fast-forward), `X` / `Y` jumps between stocks, and `B` hides or shows the bottom seekbar HUD. In Live Takeover, `D-Pad Left` (or `Start -> Z`) retries the moment instantly, and you can export any takeover spot as a shareable `.tmr` setup.
- **Brawl Online stock markers:** With Takeover on, the Vault scans the selected SD replay’s fighter data at launch, so X and Y can select stocks before the first KO. This can add load time. Missing, unsupported or incomplete data falls back to marking stocks during playback. Rewinding still requires an available snapshot.

---

## Savestates and 12-Slot Recording

- **Savestates (`Lab > Savestates`):** Save and load cleanly mid-attack, in hitlag, during grabs, on ledge, and with projectiles or Ice Climbers active (up to 3 fighters / 1-2 CPUs). Includes up to 8 quick slots, SD Save/Load for keeping states between sessions, **Savestate RNG** (`Exact` / `Fresh`), and optional random percent variance on load.
- **12-Slot Input Recording (Player and CPU):** Deterministic savestate-backed playback with automatic start capture on first Record, **Record on First Input** (`ARMED` indicator), compact `DRIVE CPU` indicator, **Cancel on Input** (`Off` / `Player` / `CPU`), Smart D-Pad Left harmony, weighted random slot playback, mirrored playback, looping, per-frame editing (**Recording > Slots > Edit Frame Inputs**), Frame Rewind, and shareable `.tmr` setups under `/Project+/tm/` (browse and manage under **Saved Lab Setups**).

---

## Programmable CPU and Combo Lab

- **44-Fighter Offstage Recovery:** Pure C++ Project+ recovery AI across all recovery families with stage awareness and 4 mixup styles (`Mixed`, `Low`, `High`, `Direct`).
- **Counters, Reversals & Proximity Triggers:** Ground, air, shield, and on-ledge counters with custom delays, **Custom Mix** (`N Moves` / `N Active` summaries), 10-hit **Per-Hit Counters** tables, **SHFFL / FFL** pressure, **Auto L-Cancel**, **Adaptive CPU** habit tracking (`Track` / `Adaptive`), and spacing-reactive **CPU > Proximity Trigger** presets (`Approach Poke`, `Burst Dash`, `Anti-Air Jump`, `Ledge Trap`).
- **DI, Techs & Combo Trainer:** 10 Project+ DI modes (including live 2D **Custom** stick aiming via `Pick DI Angle`, `Survival`, `Combo`, and `Down & Away`), SDI, **Dual-Stick SDI**, ASDI, weighted tech and getup mixups, invisible techs, bury/stun/clatter mashing, and hitstun-drop **Combo Trainer** auto-resets (**Combo Reset**: `Both Fighters`, `CPU Only`, or `Load State`, plus fixed/random percent, recovery trainer loops, and post-hitstun escape options).

---

## Live 60 fps Visuals, Frame Meter, and 21 OSDs

- **Unified Frame Meter (`Display > Frame Meter`):** Dual-row live timeline showing startup, active hits, active grabs/tethers, recovery and landing lag, stun/hitlag, intangibility/GALINT, signed frame advantage, and optional **Move Frame Data** (`Off` / `Frame Adv` / `Always`).
- **Hitboxes & DI Display:** Native Project+ hitboxes and hurtboxes (`Classic`, `Sweetspots`, `Priority` color modes) and live single-pass **DI Display** arcs (`Off`, `Live DI`, `Survival Guide`, `Surv + Combo`, `All (+ No DI)`).
- **Overlays & Cues (`Display > Overlays & Cues`):**
  - **Input Timing Bar:** Single-focus (`Off` / `L-Cancel` / `Wavedash`) borderless 21-cell bar with a calm `4.0s` hold.
  - **Movement FX:** Particle cues for **Perfect Wavedash**, **Short Hop**, or **Both** in 5 styles (`Flash`, `Starlight`, `Blossom (Small)`, `Blossom`, `Warp Star`).
  - **Player Color Overlays & CPU Color Overlays:** Port-agnostic character state tinting across 17 action groups with built-in presets (including the ProjectPunch-adapted `Movement` preset).
  - **Overhead Indicators:** 4 grouped toggles (`Stun & Hitlag`, `Actionable (IASA)`, `Invincibility`, `DI Stick Ring`) with unified completion flash, plus optional `Frame Numbers` (`Off` / `Frame Adv` / `Always`).
  - **Threat Range:** World-space spacing bubbles (`Off` / `P1` / `CPU` / `Both`).
  - **Fighter-Specific Tech:** 45-fighter character visual guides (rays, reach arcs, blast rings, armor/window cues, and resource gauges).
- **HUD & Input Tools:** Native top-left **Combo Counter** (`Off` / `True` / `String (45f)`), direct **Match HUD** (`On` / `Timer Only` / `Off`), multi-controller **Input Viewer** (`Show Action` / `Show Button`, optional labels), and **Ledgedash HUD**.
- **Colorblind Mode (`Display > Colorblind Mode`):** `Off`, `Deuteran`, `Protan`, and `Tritan` synced across OSDs, Frame Meter, Ledgedash HUD, Drill HUDs, Overhead Indicators, DI Display, Input Timing Bar, and Color Overlays.

### 21 On-Screen Displays (`OSDs`)

Clean neutral monochrome cards (**OSD Style**: `Bare Text` / `Smoked` / `Solid`), **OSD Stacking** (`Pinned` default or `Rolling`), `4.0s` hold with a bottom countdown bar, configurable **OSD Position**, **Drill Auto OSDs**, **Fade Aids on Streak** (`Full Aids -> Reduced Aids -> Blind Flow`), **Show CPU OSDs**, **Timing OSDs: Misses Only**, 4 built-in presets (**Off**, **Essentials**, **Movement**, **Defense**), 3 saved custom slots (**Custom 1**..**Custom 3**, plus **Custom**), and per-mode overrides.

1. **Wavedash** - timing, angle, and short-hop frames
2. **L-Cancel** - Project+ Auto L-Cancel rule and hitlag-aware grading
3. **Fastfall** - fastfall timing relative to apex
4. **Ledgedash** - GALINT, frames on ledge, and P+ 5-ledgegrab limit tracking
5. **Fighter Tech** - character-aware tech OSD across all 45 fighters
6. **Act OoS** - action out of shieldstun
7. **Shield Advantage** - on-shield frame advantage
8. **Hit Advantage** - on-hit frame advantage
9. **Act Out of Lag** - first actionable frame out of landing or move lag
10. **Act Out of Air** - first actionable frame out of aerial recovery or tumble
11. **Powershield** - physical, reflect, and Light->Hard shield timing
12. **SDI** - smash DI input count and frame feedback
13. **Act Out of Hitstun** - first actionable frame out of hitstun
14. **Tech Lockout** - tech window and lockout timer feedback
15. **Mash Out** - grab, bury, and stun breakout speed
16. **Dashback** - direct dashback, Project+ Slow Turn, and missed dashback
17. **RAR** - Reverse Aerial Rush timing
18. **B-Reverse & Wavebounce** - B-Reverse and Wavebounce execution feedback
19. **JC & Pivot Grab** - jump-cancel and pivot grab execution
20. **Boost Grab & DACUS** - Boost Grab and DACUS (including hitlag Gatling DACUS)
21. **Glide Toss & Items** - Glide Toss, AGT, and item-throw timing

---

## Character Guides, Lab Items, and Stage Controls

- **Mid-Match Fighter Swap (`Stage & Cast`):** Switch fighters and costumes without leaving Training on an 8x6 Mini-CSS grid (`X`/`Y` cycles costume, with BrawlEx custom slot support).
- **Stage Controls (`Stage & Cast`):** Toggle **Stage Hazards** and control moving platforms (including Fountain of Dreams left/right heights, Yoshi's Story (Randall), Dream Land (Whispy Wind), Luigi's Mansion, Delfino's Secret, Smashville, Green Hill Zone, Yoshi's Island (Brawl), and more).
- **Universal Lab Items (`Stage & Cast > Items`):** Available for all 45 fighters with 8 items (`Banana`, `Peach Turnip`, `Link Bomb`, `Snake Grenade`, `Bob-omb`, `Mr. Saturn`, `Capsule`, `Home-Run Bat`) plus native `Auto` pulls for Peach, Diddy Kong, Link, Toon Link, R.O.B., and Snake; **Item Fuse** (`Normal` / `Infinite`), **Start Holding Item**, and rebindable **Give Item** on D-Pad Up or Down.
- **25-Fighter Cast Controls (plus Wario-Man):** Filtered automatically to whoever is in your match:
  - **Olimar:** Full Pikmin Lab Kit in General Lab and Combo Lab (`Start Slot 1-4` lineup with per-slot `Leaf / Bud / Flower` stage locks, global `Pikmin Maturity` lock, auto-reapply on menu edit and Combo Lab resets, 5-color Pull Pool, Whistle Lead, `B + D-Pad Pluck`, 16 `Lineup Presets`, and **Shuffle on Reset** in General Lab).
  - **RNG, Charges & Mechanics:** Peach (Turnip, F-Smash, Float), Luigi (Misfire, Misfire Power, Cyclone), Mr. Game & Watch (Judge, Oil Panic, Bucket Power), Samus (Charge, Beam, Air Bombs), Mewtwo (Shadow Ball, Hover), Lucario (Aura, Sphere), Wario (Waft) and Wario-Man (Waft), Donkey Kong (Giant Punch), Ivysaur (Solarbeam), R.O.B. (Air Boosts, Gyro Charge, Beam), Lucas (Offense Up), Squirtle (Water Gun), Sheik (Needles), King Dedede (Waddle), Snake (Tranq Ammo, Cypher), Ganondorf (Float), Ice Climbers (Nana Throw, Nana State, Nana Start Offset, Nana AI), Bowser (Fire Breath), Zero Suit Samus (Flip Jump), Ike (Quick Draw), Knuckles (Glide), Meta Knight (Glide), Pit (Glide), and Charizard (Glide).
- **4-Player Training & Offline VS Displays:** Full 4-player Training support plus opt-in read-only displays in local Offline Versus (**Controls > Offline VS Displays**, rendering OSDs, Frame Meter, Info Display, and Move Script (PSA)). Netplay stays completely untouched.

---

## Frame-Data and Hitbox Study Tools

Everything for deep labbing and frame-data inspection lives cleanly inside **Display > Debug & Collision** (or **Lab** for playlists and guides), staying out of your way until you want it:

- **Move & Kill % Lab (`Display > Debug & Collision`):** Live frame data and kill-percent calculator against the active opponent and stage.
- **Attack Stat Editor (`Display > Debug & Collision`):** Live in-match hitbox stat editing with Undo/Redo, automatic restore on Fighter Swap, and diff export.
- **Collision Visualizers (`Display > Debug & Collision`):** **Launch-Angle Arrows** (`Off` / `Frame Adv` / `Always`), **Hitbox Heatmap** with reach bounds, 3D **Grab / Tether Boxes**, **Ledge-Grab Box**, and **Stage Collision**.
- **Info Display (`Display > Debug & Collision`):** 34 selectable per-fighter metrics (position, state, velocity, sticks/triggers, ledge/intangibility, hitlag/hitstun, shield, ECB, jumps, walljumps, blastzones, damage, subaction, cancel flags, actionable, `Act In`, wall cling, and more), up to 8 rows per fighter with 5 presets (`None`, `Basic`, `Ledge`, `Combat`, `Frame Data`, plus `Custom`).
- **Move Script (PSA) (`Display > Debug & Collision`):** Read-only animation-script and frame-speed inspector for checking exact move scripts live.
- **Warm-Up Playlist (`Lab`):** 4 curated 4-stage warm-up routines (`Movement & L-Cancel`, `Defense & Out of Shield`, `Recovery & Edgeguard`, `Custom 4-Stage`) with live Project+ v3.2.1 rep tracking.
- **Tech Guide (`Lab`):** 22-entry in-game Project+ v3.2.1 quick reference (16 universal techniques + 6 character techniques across Movement, Defense, Offense, Recovery, and Items & Ledge).
- **Share Setup Code (`Lab`):** Short text setup codes with a controller keypad for sharing lab setups between Dolphin and Wii.

---

## Controllers, Audio, Themes, and What Saves Automatically

- **7-Category Lab Menu & Layouts:** Organized into `Lab | CPU | Recording | Display | OSDs | Stage & Cast | Controls`, switchable between **Sidebar** (default) and **Top Tabs** under **Controls > Menu Style**, with active override badges.
- **4-Controller Support:** Full parity across GameCube, Classic Controller, Wii Remote + Nunchuk, and Sideways Wii Remote.
- **Drill Audio & Menu Themes (`Controls`):** Choice of **Drill Success Sound** (`Off`, `Confirm`, `Chime`, `Clang`, `Snap`; default `Confirm`) and **Drill Miss Sound** (`Off`, `Beep`, `Tick`, `Buzz`; default `Beep`), OEM GameCube **Snapback Filter**, **Respawn Auto-Drop**, **Skip Ready... Go!**, **Allow P+ Code Menu** (`Off` default in Training), and 5 **Menu Accent** options (`P+ Teal`, `Brawl Navy`, `Subspace Violet`, `Crimson Steel`, and `SD Custom` via `/Project+/tm/themes/custom.ini`).
- **Clean Defaults & Automatic SD Saving:** **Training Lab** starts clean at vanilla Project+ visuals. Your personal preferences (controls, menu style/accent, colorblind mode, OSDs, Input Viewer, Timing Bar, Movement FX, Color Overlays, DI Display, Frame Meter, Combo Counter, Fighter-Specific Tech, Respawn Auto-Drop, Savestate RNG, and CPU custom mixes), Personal Bests, and exported `.tmr` setups save automatically to `/Project+/tm/`. Per-session match settings (damage, game speed, frame advance, camera, match HUD, hitboxes/debug overlays, CPU AI, recording state, stage/item overrides, and fighter RNG/mechanics/kits) start fresh every session. See [docs/files.md](files.md) for the exact SD file layout.
- **Safe Resets and Deletes:** No single-press wipe hotkeys; resetting settings/Personal Bests (`Quick Setup > Reset Data` or `Controls > Reset Data`) and deleting a saved setup (`Saved Lab Setups > Delete Setup`) require two-tap `A: Confirm`.
