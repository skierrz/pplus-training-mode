# Known Limitations

This page documents what Project+ Training Mode Mod (`P+TMM`) cannot do, what is supported only in part, and what has not been exhaustively tested yet.

## Platform and Compatibility

- **Dolphin primary; Wii hardware testing status.** Automated testing runs in Dolphin, including a strict Wii-compatibility gauntlet (`make test-wii-torture` / `make test-wii-strict` with MMU enabled, Fastmem disabled, non-JIT / pure PowerPC `--interpreter` CPU core, synchronous DSP LLE, and 4-player MEM2 heap checks) alongside real-Wii safety measures (dynamic `OS_MEM2_END` MEM2 bounds checking via `game::isRamSpan`, split-stream REL loading cutting peak temp buffers to ~34-36 KiB, cache-tiled savestate restores with periodic IRQ yields and `OSDisableScheduler`, and `Heaps::Network`-allocated async SD DMA buffers). Earlier pre-releases booted, ran savestates, recorded inputs, and saved to SD on real Wii hardware, and recent builds maintain strict 60 Hz frame-budget compliance (`PERF=1 test-perf`), though physical Wii hardware re-benchmarking is still pending.
- **Offline only.** `P+TMM` modifies frame-by-frame gameplay execution and must not be loaded for netplay. As a safety guard, the stub refuses to load the match or extra modules whenever Project+ Netplay (`NETBOOST.GCT` or the Netplay VSync patch) is active, and opted-in offline Versus loads bind a dedicated read-only hook table (`kVsReadOnlyHooks`) that keeps mutating Training hooks NULL.
- **Not alongside ProjectPunch.** Project+ does not have enough free memory for both training plugins to run simultaneously. `P+TMM` folds in ProjectPunch's core training tools (with Wisp's blessing) so you only need one training plugin.
- **Project+ v3.2.1 primary target.** The mod targets NTSC-U Super Smash Bros. Brawl (`RSBE01` rev 2) running official Project+ v3.2.1. `RAM-EX` and BrawlEx custom modpacks (such as Project REX builds) are supported on a best-effort basis via `FighterTechqniq` slab fallback and custom fighter-slot preservation, though heavily customized codesets may still conflict.

## Training, Offline Versus, and Replay Matches

- **Final Smashes.** Final Smashes work in Training Mode on official Project+ v3.2.1 whenever input Recording is inactive (`FighterTechqniq` stays free until you start recording, import a `.tmr` recording, or enable Frame Advance with a Frame Rewind button bound). Saving or loading a savestate while a fighter holds or executes a Final Smash, or during a timed Final Smash transformation (Giga Bowser, Wario-Man), is refused.
- **Item heap reservations in Training and Versus.** In Training Mode, `P+TMM` co-locates `extra` and the active Training Slot-2 module (`extra_lab`, `extra_scen`, `extra_drills`, or `extra_char`) inside MEM2 `PokemonResource` (`1,024 KiB`, with an `AssistFigureResource` fallback for custom modpacks that fill `PokemonResource`). This leaves all four fighter heap sets free for 4-player Training, Code Menu character changes, and Fighter Swap, and leaves `AssistFigureResource` (`410 KiB`) free for 26 of 27 native Assist Trophies (Mr. Resetti stays disabled in Training because Brawl loads Resetti into `FighterTechqniq`, which is reserved for lazy input recording). In opted-in local offline Versus (Standard VS `sqVsMelee`, Special VS `sqSpMelee`, Rotation `sqQuMelee`, and Tourney `sqToMelee`), `P+TMM` loads `extra` into `PokemonResource` when Poke Balls are off, falls back to `AssistFigureResource` when Poke Balls are on and Assist Trophies are off, or loads `match` only if both are enabled. In `sqReplay`, `match`, `extra`, and `extra_replay` (`RPLY`) load into `PokemonResource` (or `AssistFigureResource` when Poke Balls are on and Assist Trophies are off), leaving `>= 600 KiB` free in `PokemonResource` so items-ON replays with preloaded Pokemon play cleanly.
- **Items are lightly tested.** Poke Balls remain disabled in Training while `extra` and the active Slot-2 module share `PokemonResource`; 26 of 27 Assist Trophies (all except Mr. Resetti) work natively in Training. **Item Training** and General Lab's **Stage & Cast > Items** exercise 8 verified items (plus native `Auto` pulls and `Item Fuse: Normal / Infinite` with a 4-item FIFO cap across all 45 fighters) cleanly with zero archive leaks, and automated savestate tests cover character-owned items (turnips, bombs, grenades, bananas, and similar); arbitrary stage/crate items are not exhaustively tested.
- **Same-build `.brep` replays only.** Native **Vault -> Replays** plays Wii Vault `.bin`, SD / Brawlback `.bin`, and Brawl Online `.brep` files recorded on the same Project+ build. Cross-build `.brep` replays are rejected up front (`"Different P+ version."`); if a same-build `.brep` hits a mid-replay checksum mismatch, playback pauses with an explicit `Continue Watching` / `Exit to Vault` dialog.

## Stage Options

- **Dynamic stages only.** Live **Stage Options** (under **Stage & Cast**) appear automatically on stages with supported live hazard or moving-platform controls: Fountain of Dreams, Dream Land, Smashville, Green Hill Zone, Dead Line, Luigi's Mansion, Delfino's Secret, Yoshi's Story, Yoshi's Island (Brawl), and other stages with animated moving collision platforms. On static stages such as Final Destination, Stage Options rows stay hidden automatically.

## Savestates

- **Three fighters at most (1-2 CPUs).** Savestates work in 2- or 3-fighter Training matches (1 or 2 CPUs; Ice Climbers count as one fighter entry, so Ice Climbers vs. Ice Climbers is supported). Saving is refused when 4 fighter entries (3 CPUs) are active.
- **Transformations and cross-form savestates.** Steady-state saves and loads work after transforming in-match (such as Zelda -> Sheik, Sheik -> Zelda, or Samus -> Zero Suit Samus). Saving or loading is refused during the transform animation itself and during timed Final Smash transformations (Giga Bowser and Wario-Man). A state saved in one form cannot be loaded after transforming into another form; the active fighter form is bound into the archive signature so cross-form loads fail closed.
- **RAM quick slots vs. `.tms` SD savestates.** In-match RAM quick slots stay in memory and clear when you leave the match unless you save a slot to SD under **Lab > Savestates > Save Slot to SD** (`.tms` `TMSV` v1 streaming files). Loading either a RAM slot or an SD `.tms` slot fails closed if the stage, fighters, costumes, codeset, loaded archives, or memory layout no longer match, because restored pointers would no longer align.
- **Savestate feedback.** Holding D-Pad Right saves once with a confirm sound and a brief tinted flash (flash omitted during Frame Advance). Loading plays the back sound. A refused save or load plays the error sound, and structural refusals (more than two CPUs / 4 fighters, mid-transformation or Final Smash, no room beside a recording's state, or a file or fighter form changed since the save) also post a red OSD message.
- **Audio is not saved.** Music and sound effects continue from their live playback positions when a state is loaded.

## Recording

- **One minute per slot.** Each of the 12 Player slots and 12 CPU slots holds up to 3,600 frames.
- **Session lifetime unless exported.** Recordings clear when the match ends unless you export them to `.tmr` files on SD.
- **Imported recordings are placement starts, not full savestates.** Importing restores both fighters' positions, facing, percent, and shield, and replays recorded inputs deterministically from that start. It does not restore the original match's RNG state, stale-move queues, items, projectiles, or fighter charges; a fighter exported in the air starts in the air and falls from there.

## DI Display

The predicted trajectory uses Project+'s own knockback, gravity, ASDI, and DI equations and matched real free-flight motion to within a thousandth of a unit in testing. Known approximations:

- **Landing marks can be off by a frame.** Exact foot height depends on the active animation, which the predictor does not play back.
- **Grazed ceilings can be missed.**
- **Post-contact dashed lines assume no tech.** Floor slides and bounces off upright walls or level ceilings are traced; slopes and corners stop the line because their bounce depends on details the predictor does not model. In testing, floor slides ended within one unit and ceiling bounces within two units of real motion.
- **Not modeled:** Wind, moving platforms, and follow-up hits.
- **CPU Random DI:** When a CPU uses Project+'s built-in Random DI, only the no-DI path is drawn because the angle is not chosen until launch.
- **Project+ Draw DI:** Project+'s built-in Draw DI is switched off while `P+TMM`'s DI Display is active so the two do not conflict.

## Stage & Cast (Fighter RNG, Mechanics, and Kits)

- **Universal Items + 25 supported cast-specific fighters (plus Wario-Man).** Under **Stage & Cast**, the **Items** submenu is available for all 45 fighters (with native `Auto` signature pulls for Peach, Link, Toon Link, Diddy Kong, R.O.B., and Snake). Cast-specific rows for Peach, Luigi, Mr. Game & Watch, Samus, Mewtwo, Lucario, Wario (and Wario-Man), Donkey Kong, Ivysaur, R.O.B., Lucas, Squirtle, Sheik, King Dedede, Snake, Ganondorf, Ice Climbers, Bowser, Zero Suit Samus, Ike, Knuckles, Meta Knight, Pit, Charizard, and the dedicated **Olimar** submenu appear automatically when that fighter is in the match. Fighter-specific 3D/2D visual guides (covering all 45 playable fighters, including Wolf Flash) live under **Display > Overlays & Bars > Fighter-Specific Tech**.
- **Luigi's Misfire.** Project+ tracks a counter across Side Specials: each non-misfire increments it, the seventh misfires, and standing still or misfiring re-rolls the count. `Always` and `Never` position the counter around that threshold; `Default` leaves it alone. Storing a misfire while charging still fires a normal Side Special on that release under `Always`.
- **Mr. Game & Watch's Judge.** Project+ pre-rolls the next Judge number during the previous Judge and never repeats either of the last two numbers. Returning to `Default` leaves one queued number before normal rolls resume.
- **Peach's Forward Smash.** Project+ cycles Golf Club, Frying Pan, and Tennis Racket deterministically rather than randomly. Returning to `Default` continues the cycle from the weapon you last forced.
- **Multi-CPU RNG:** Character RNG was verified in 1v1 matches (player and CPU) across emulator savestates, lab savestates, and recording playback, as well as 4-player Training matches (1 player + 3 simultaneous CPUs) for Peach, Mr. Game & Watch, and Luigi.

## Menu Sounds

- **Verified via sound-request instrumentation.** Automated tests run muted and verify that each menu press requests the expected Brawl menu sound ID and that the game accepts the request.

## CPU Options

- **Invisible tech animations use a fixed window.** Ground techs use Project+'s per-character first distinguishable frame; get-up and slip get-up windows are adapted from ProjectPunch.
- **Shield Counter = Grab while holding a throwable item:** In Brawl and Project+ 3.2.1, pressing Attack+Guard (including `Z`) from shield while holding a light throwable item always transitions to `Item_Throw` rather than `Catch`, so CPU Shield Counter = Grab throws the held item just as a human input does.
- **Perfect Shield timing limits:**
  - Cannot react to true frame-1 hitboxes (such as Shine or Rest), which hit on the same frame the move begins.
  - Misses point-blank attacks whose hitbox first appears on the exact hit frame (such as a close-range jab), because it inspects already-active hitboxes.
  - Can guard a sharply bouncing or arcing projectile as a normal shield rather than a powershield, because projectile prediction extrapolates one frame of motion linearly.

## Testing Scope

Most automated gameplay tests run Mario and Fox on Final Destination, with Battlefield for platforms. Because `P+TMM` reads parameters and collision data live from the game for whichever fighter and stage are loaded, other fighters and stages follow the same rules, though not every combination has an individual test case.

Savestates have the broadest roster coverage: every fighter was tested as the player on Final Destination across aerials, specials, items, projectiles, charges, and partners (including Nana, Pikmin, grenades, bombs, boomerangs, arrows, turnips, bananas, and Kirby copy abilities), plus 30 fighters as the CPU. Multi-stage savestate determinism was checked across Battlefield, Dream Land, Pokemon Stadium 2, Yoshi's Story, and seven additional dynamic/hazard stages (on Smashville, the Town Hall clock reads live system time after a load).

Not yet verified in automated tests: Nana acting independently of Popo, Brawl's native AI driving the CPU alongside all lab tools, and non-character stage/crate items.
