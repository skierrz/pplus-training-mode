# Known Limitations

This page lists what **Project+ Training Mode Mod (P+TMM)** cannot do, what works with caveats, and what has not been exhaustively tested yet. For technical memory and file-format details, see [internals.md](internals.md) and [files.md](files.md).

## Platform and Compatibility

- **Dolphin primary; physical Wii hardware status.** Automated testing runs in Dolphin, including strict Wii-compatibility checks (MMU, accurate CPU cache, DSP LLE, SyncGPU, 4-player memory checks, and 60 fps frame budgets). Physical Wii hardware is not thoroughly tested yet; console reports are welcome in the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ) or on GitHub Issues.
- **Offline only.** P+TMM changes frame-by-frame practice behavior and must not be used in netplay. As a safety guard, the plugin stays completely inactive whenever Project+ Netplay is running, and opt-in Offline Versus displays are strictly read-only.
- **Not alongside ProjectPunch.** Project+ does not have enough memory to run both training plugins at once. P+TMM carries over ProjectPunch's core training tools (with Wisp's blessing) so you only need one plugin in `Project+/pf/plugins/`.
- **Official Project+ v3.2.1 target.** P+TMM targets NTSC-U Super Smash Bros. Brawl (`RSBE01` rev 2) running official Project+ v3.2.1. Custom BrawlEx / RAM-EX modpacks are supported on a best-effort basis, though heavily modified codesets may still conflict.

## Training, Offline Versus, and Replay Matches

- **Poke Balls, Assist Trophies, and Final Smashes:**
  - **Poke Balls** stay disabled in Training Mode so P+TMM has enough room for drills, visualizers, and 4-player character swaps without touching fighter memory.
  - **26 of 27 Assist Trophies** work natively in Training Mode (Mr. Resetti stays disabled to leave room for input recording).
  - **Final Smashes** work in Training Mode whenever input Recording and Frame Rewind are inactive. Saving or loading a savestate while a fighter holds or uses a Final Smash, or during a timed Final Smash transformation (Giga Bowser, Wario-Man), is refused.
  - **Opt-in Offline Versus Displays:** Works cleanly when Poke Balls are off (or when Poke Balls are on and Assist Trophies are off). If both Poke Balls and Assist Trophies are enabled in Versus, extended displays stay off to avoid memory conflicts.
  - **Items in general:** **Item Training** and **Stage & Cast > Items** verify 8 universal items plus native character pulls (`Auto`) and `Item Fuse: Normal / Infinite` across all 45 fighters cleanly, and savestate tests cover character-owned items (turnips, bombs, grenades, bananas, and similar); arbitrary stage/crate items are not exhaustively tested.
- **Same-build `.brep` replays only:** Native **Vault -> Replays** plays Wii Vault `.bin`, SD / Brawlback `.bin`, and Brawl Online `.brep` files recorded on the same Project+ build. Cross-build `.brep` replays are rejected cleanly up front (`"Different P+ version."`); if a same-build `.brep` ever desyncs mid-replay, playback pauses with a clear `Continue Watching` / `Exit to Vault` prompt.

## Stage Options

- **Dynamic stages only:** Live **Stage Options** (under **Stage & Cast**) appear automatically on stages with supported live hazard or moving-platform controls: Fountain of Dreams, Dream Land, Smashville, Green Hill Zone, Dead Line, Luigi's Mansion, Delfino's Secret, Yoshi's Story, Yoshi's Island (Brawl), and other stages with animated moving platforms. On static stages like Final Destination, those rows stay hidden.

## Savestates

- **Up to three fighters (1-2 CPUs):** Savestates work in 2- or 3-fighter Training matches (Ice Climbers count as one fighter, so Ice Climbers vs. Ice Climbers works). Saving is refused when 4 fighters (3 CPUs) are active.
- **Transformations and cross-form loads:** Steady-state saves and loads work after transforming in-match (such as Zelda <-> Sheik or Samus <-> Zero Suit Samus). Saving or loading is refused mid-transformation and during timed Final Smash transformations (Giga Bowser, Wario-Man), and a state saved in one form cannot be loaded after switching forms.
- **Quick slots vs. SD savestates (`.tms`):** Quick slots clear when you leave the match unless you save them to SD under **Lab > Savestates > Save Slot to SD**. Loading a RAM or SD savestate is refused if the stage, fighters, costumes, or codeset no longer match.
- **Feedback & audio:** Holding D-Pad Right saves once with a confirm sound and brief flash (no flash during Frame Advance); loading plays the back sound; refused saves/loads play the error sound and post a red OSD explaining why. Music and sound effects are not rewound when loading a state.

## Recording

- **One minute per slot:** Each of the 12 Player slots and 12 CPU slots holds up to 3,600 frames (60 seconds).
- **Session lifetime unless exported:** Recordings clear when the match ends unless you export them as `.tmr` files on SD.
- **Imported `.tmr` setups are placement starts, not full savestates:** Importing restores both fighters' positions, facing, percent, and shield, and replays recorded inputs deterministically from there. It does not restore prior match RNG, stale-move queues, items, projectiles, or fighter charges; a fighter exported mid-air starts mid-air and falls from there.

## DI Display

The predicted trajectory uses Project+'s own knockback, gravity, ASDI, and DI physics. Known edge cases:

- **Landing marks can be off by a frame** because exact foot height depends on the active animation.
- **Grazed ceilings can be missed.**
- **Post-contact dashed lines assume no tech:** Floor slides and bounces off flat walls or level ceilings are traced; slopes and corners end the dashed line.
- **Not modeled:** Wind, moving platforms, and follow-up hits.
- **CPU Random DI:** When a CPU uses Project+'s built-in Random DI, only the no-DI path is shown because the angle is picked on launch.
- **Project+ Draw DI:** Project+'s built-in Draw DI switches off automatically while P+TMM's DI Display is active so the two do not overlap.

## Cast RNG and Mechanics (`Stage & Cast`)

- **Coverage:** Universal **Stage & Cast > Items** and **Fighter-Specific Tech** guides cover all 45 fighters. Dedicated cast RNG, charge, resource, float, glide, and kit rows appear automatically for 25 supported fighters plus Wario-Man (see [features.md](features.md#character-guides-lab-items-and-stage-controls)).
- **Luigi's Misfire:** Project+ counts non-misfires across Side Specials and guarantees a misfire on the seventh; standing still or misfiring re-rolls. `Always` and `Never` hold the counter at that threshold (`Default` leaves it alone). Storing a misfire while charging still fires a normal Side Special on that release under `Always`.
- **Mr. Game & Watch's Judge:** Project+ pre-rolls the next Judge number during the previous one and never repeats either of the last two numbers. Returning to `Default` leaves one queued number before normal rolls resume.
- **Peach's Forward Smash:** Project+ cycles Golf Club, Frying Pan, and Tennis Racket in order. Returning to `Default` continues the cycle from the weapon you last forced.

## CPU Options

- **Shield Counter = Grab while holding a light item:** In Brawl and Project+ v3.2.1, pressing Attack+Shield (or `Z`) out of shield while holding a light throwable item throws the item instead of grabbing, so a CPU set to Shield Counter = Grab throws its held item just as a human player does.
- **Invisible tech animations use a fixed window:** Ground techs use Project+'s per-character first distinguishable frame; get-up and slip get-up windows follow ProjectPunch.
- **Perfect Shield timing limits:**
  - Cannot react to frame-1 hitboxes (such as Shine or Rest), which hit on the same frame the move begins.
  - Misses point-blank moves whose hitbox first appears on the exact hit frame (such as a close-range jab).
  - May regular-shield sharply arcing or bouncing projectiles rather than powershielding them.

## Testing Scope

Most automated gameplay checks run Mario and Fox on Final Destination and Battlefield. Because P+TMM reads fighter parameters and stage collision live from the game for whichever matchup and stage are loaded, other fighters and stages follow the same rules, though not every combination has a dedicated automated test case.

Savestates have the widest roster coverage (tested across all 45 fighters as Player, 30 fighters as CPU, and 11 stages including dynamic/hazard stages; on Smashville, the Town Hall clock reads live system time after a load). Not yet covered in automated tests: Nana acting independently of Popo, Brawl's built-in AI driving the CPU alongside all lab tools, and arbitrary stage/crate items.
