#!/usr/bin/env python3
"""Generate Canonical Huffman + LZSS compressed build/gen/menu_descriptions_data.inc.

Usage:
  python scripts/gen_menu_descriptions.py          # regenerate build/gen/menu_descriptions_data.inc
  python scripts/gen_menu_descriptions.py --check  # verify file is up to date
"""
import pathlib
import re
import sys

_SCRIPT_DIR = str(pathlib.Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from gen_codec import check_or_write, decode_huff_lzss, encode_huff_lzss, format_u8_array

DESC_TRAINING_MENU = "Switch directly to Brawl's built-in Training pause menu."
DESC_CREDITS = "View project credits and open-source licenses."
DESC_EXIT_CSS = "End this session and return to Mode Select and CSS."
DESC_INFINITE_SHIELD = "Off (normal), Until Hit (full until struck), or On (always full)."
DESC_TECH_INVIS = "Hide CPU during techs, or Flash on the distinguishable frame."
DESC_TECH_DELAY = "Frames after the distinguishable tech frame before hiding CPU."
DESC_TECH_SOUND = "Play a sound cue when the CPU commits to a tech option."
DESC_TECH_DRIFT = "Drift horizontally in tumble before landing to mix up spacing."
DESC_RESET_TARGET = "Reset Both Fighters, CPU Only, or load your quick savestate."

TABLES = {
    "kGeneralDesc": [
        "Set P1 damage (Left/Right) or press A to reset to 0%.",
        "Resets P1 back to this percent after every hit.",
        "Choose active savestate slot, save or load SD slots, and set RNG.",
        DESC_INFINITE_SHIELD,
        "Step frame-by-frame (rebind advance button in Controls).",
        "Slow down gameplay to study timing and spacing.",
        "Toggle P+ stale-move queue tracking for attack damage.",
        "Switch between normal match camera, zoomed, or fixed view.",
        "Auto-drop P1 off the respawn platform when stick and buttons are neutral.",
        "Encode or import compact Lab Setup Share Codes via SD or keypad.",
        "Run a 4-stage warm-up routine with automatic smooth stage advance.",
        "Browse compact Project+ 3.2.1b frame windows, inputs, and tech notes.",
        DESC_TRAINING_MENU,
        DESC_CREDITS,
        DESC_EXIT_CSS,
    ],
    "kScenariosDesc": [
        "Load a P+ practice scenario with auto-resetting positions.",
        "Auto-reset fighters when each rep finishes.",
        "Right, Left, Random, or Alternate (auto-mirrors each rep).",
        "Add horizontal spacing randomness across reps (Off, Low, Medium, High).",
        "CPU escape action during the post-hitstun Combo Lab reset window.",
        "Edit the Custom Air Mix used when Combo Lab escapes.",
        "Wait this long after hitstun ends before warping (hits cancel timer).",
        "Set how the CPU angles survival, combo, or custom DI.",
        "Choose how the CPU techs knockdowns (or Random weights).",
        DESC_RESET_TARGET,
        "Start Techchase via Tumble Drop or Free Hit.",
        "Ground, Platform 1-4, or Custom spot (D-Pad Up/Down steps).",
        "CPU escape on missed techchase: Flash, Spotdodge, Jab, Jump, Shield, Roll, None.",
        "Show reaction frames past the distinguishable frame on HUD.",
        DESC_TECH_INVIS,
        DESC_TECH_DELAY,
        DESC_TECH_SOUND,
        DESC_TECH_DRIFT,
        "CPU launch and throw DI for Techchase.",
        "Start Edgeguard via Launch or Offstage Spawn.",
        "Knockback launch strength for Edgeguard.",
        "Offstage spawn distance for Edgeguard.",
        "Offstage CPU double jump available or spent.",
        "P+ AI recovery profile (Mixed, Low, High, or Direct).",
        "Reset Edgeguard on safe onstage landing or ledge grab.",
        "Switch between Shield Pressure Offense and Out-of-Shield Defense.",
        "CPU Out-of-Shield punish option (including Custom Mix).",
        "Edit the Shield Custom Mix used for CPU OoS counters.",
        "CPU attack to block and punish Out of Shield.",
        "Start P1 on Revival Platform or Instant Drop.",
        "Always Active holds the hitbox at ledge; Timed swings on approach.",
        "Offstage spawn position for Ledgetech.",
        "P1 double jump available or spent.",
        "Attack the loaded CPU uses at the ledge (auto-spaced per fighter).",
        "Left, Right, Top, or Random platform (Up cycles).",
        "Active CPU shield pressure below platform, or Off.",
        "CPU spacing below the Shield Drop platform.",
        "Shield Drop CPU facing toward or away.",
        "Start P1 Standing, Knocked Down, or Tumbling on platform.",
        "Under-platform aerial or on-platform F-Tilt.",
        "Hold (Mash Out), Throw DI, or Stand for Grab Defense.",
        "Starting P1 damage on Grab resets (Random 0-79%, 20%, 65%, or 110%).",
        "Auto (best for CPU fighter) or specific multi-hit move.",
        "Warp fighters back to the active scenario start.",
        "Reset this scenario's options and OSD overrides (keeps Lab and PBs).",
        "Powershield CPU attack: Neutral B projectile or physical jab.",
        "Short-hop projectile height (Low, Mid, High, Ground, or Random).",
        "Delay between Powershield CPU attacks (Slow to Random).",
        "Which ledge Ledgedash snaps onto (D-Pad Left/Right flips side).",
        "Auto-snap P1 back to ledge after each ledgedash or SD.",
        "Enforce P+ 5-grab ledgegrab limit or grant unlimited refresh.",
        "CPU target for L-Cancel hitlag practice (Off to Moving).",
        "CPU target for Float/Hover/DJC aerials (Off to Moving).",
        "Show the 3D floor Target Zone pad for wavedash spacing.",
        "Warp CPU to a random safe stage spot on each Combo Lab reset.",
        "Assign a random 0-99% CPU damage on each Combo Lab reset.",
        "Reset this drill's options and OSD overrides (keeps Lab and PBs).",
        "Exit the active practice drill and return to Training Lab.",
    ],
    "kCpuDesc": [
        "Set CPU damage (Left/Right) or press A to reset to 0%.",
        "Resets the CPU back to this percent after every hit.",
        "Add up to this much random CPU damage on each savestate load.",
        "Set what the CPU does while standing free in neutral.",
        "Set how the CPU angles survival, combo, or custom DI.",
        "Tilt C-Stick to aim DI live, or press A for Control Stick aim.",
        "Set how many Smash DI inputs the CPU performs during hitlag.",
        "Direction for CPU hitlag Smash DI inputs.",
        "Alternate stick angles each hitlag frame for faster CPU SDI.",
        "Stick direction held at hitlag end for Automatic Smash DI (ASDI).",
        "Configure ground, air, and shield counters, mixes, and SHFFL.",
        "Configure tech rolls, getups, traps, and tech invisibility.",
        DESC_INFINITE_SHIELD,
        "Shield size held by Infinite Shield (Full, 75%, 50%, or 25%).",
        "Angle the CPU's shield bubble while shielding.",
        "Select P+ AI offstage recovery, native Game AI, or Off.",
        "How the CPU gets up after grabbing a stage ledge.",
        "CPU mash speed to break grabs, buries, freezes, and status traps.",
        "Whether grab breaks leave the CPU grounded or airborne.",
        "Trigger CPU pokes, dashes, anti-airs, or ledge traps on proximity.",
        "Prevent hits from launching the CPU (locks CPU damage to 0%).",
        "Reposition the CPU fighter directly on stage with your stick.",
        "Hold the CPU frozen in place without advancing its state.",
        "Use Training Lab AI controls or Brawl's native Training CPU.",
        "Route another controller port directly into the CPU fighter.",
    ],
    "kRecordingDesc": [
        "Save starting positions for recording, playback, and 12 slots.",
        "Set P1 to Record (auto-saves positions), Playback, or Re-Record.",
        "Pick which P1 slot records or plays back (or Random Mix).",
        "Control CPU directly, or Record, Playback, and Re-Record CPU slots.",
        "Pick which CPU slot records or plays back (or Random Mix).",
        "Choose Stop, Loop, Auto Restore, or Restore on Counter after playback.",
        "Flip playback left/right to practice both sides of a setup.",
        "When the CPU switches from playback back to counter AI.",
        "Hold playback frozen on restore until any live controller input.",
        "Let P1 or CPU cancel playback immediately on live controller input.",
        "Arm recording until your first non-neutral input (default On).",
        "Set playback odds across recorded slots when Random Mix is active.",
        "Inspect, copy, delete, or frame-edit saved recording slots.",
        "Save positions and recorded slots to SD as a Saved Lab Setup.",
        "Overwrite saved start positions with the fighters' current state.",
        "Cut frames before the current playback frame and re-save start.",
        "Press A twice to clear saved positions and all recording slots.",
    ],
    "kDisplayDesc": [
        "Draw active attack hitboxes and hurtboxes.",
        "Sweetspots (gold/blue/purple/cyan/green) or Priority (hitbox ID order).",
        "Draw slim live DI launch arc with optional hitstun-cached guides.",
        "Color Overlays, Input Timing Bar, Movement FX, and Overhead Indicators.",
        "Combo hit counter: Off, True (0f gap), or String (up to 45f gap).",
        "Show live multi-controller sticks, triggers, and buttons.",
        "Show Action maps custom controls to GCC; Show Button shows physical buttons.",
        "Show button letters inside shapes, or Off for shape and color only.",
        "Show live move startup, active, and lag frame strip.",
        "Show move startup, active, and IASA numbers (Off, Frame Adv, or Always).",
        "Show full Brawl HUD (On), top Timer Only (hides fighter plates), or Off.",
        "Adjusts OSDs, Frame Meter, DI guides, Input Timing Bar, and Color Overlays.",
        "Hitbox debug, models, stage collision, PSA, and Info Display.",
    ],
    "kOsdDesc": [
        "Apply a competitive OSD bundle, Custom 1-3 slot, or clear all OSDs.",
        "Press A to save active OSDs to this slot (Left/Right picks Custom 1-3).",
        "Toggle individual frame data and technique popup cards.",
        "Show All timing cards, or Misses Only to hide clean frame-1 hits.",
        "Include CPU notifications alongside P1.",
        "Auto-show relevant OSDs in curated modes without changing Lab OSDs.",
        "Pinned updates cards in place; Rolling stacks each rep newest on top.",
        "Where OSDs stack (Sides uses left/right edges in 1v1).",
        "Choose Bare Text, Smoked charcoal plate, or Solid OSD cards.",
        "Limit how many notifications stack at once per player.",
        "Dim peripheral HUD panels when a fighter passes behind them.",
        "Fade overlays, timing bar, OSDs, and drill audio on clean streaks; restore on misses.",
    ],
    "kOsdIndividualDesc": [
        "Wavedash timing, airdodge angle, and short/full hop.",
        "L-cancel frame timing, misses, and session hit rate.",
        "Frames after jump apex when you triggered a fastfall.",
        "Ledge hang frames, GALINT onstage, and 5-grab limit.",
        "Character-specific P+ tech callouts (auto-adapts to your fighter).",
        "First frame you act Out of Shield (OoS).",
        "Measured frame advantage after hitting a shield.",
        "Measured frame advantage after landing a clean hit.",
        "Frames spent waiting after landing lag or autocancels.",
        "Timing for aerials, specials, and double jumps.",
        "Powershield timing or how early a missed press occurred.",
        "Smash DI shifts completed during each hitlag window.",
        "Frames spent waiting after leaving hitstun or tumble.",
        "Alerts when an early tech press triggers the tech lockout timer.",
        "Grab breakout timer and mash speed per frame.",
        "Clean, slow, or missed dashback turnarounds.",
        "Reverse Aerial Rush turn speed, Bair delay, and momentum.",
        "Frame-5 B-Reverse and Wavebounce momentum flips.",
        "Timing for pivot grabs, jump-canceled grabs, and JC up-smashes.",
        "Timing for boost grabs and Dash-Attack Canceled U-Smash.",
        "Timing for grounded glide tosses and aerial item throws.",
    ],
    "kComboMetersDesc": [
        "Overhead indicator for remaining hitlag, hitstun, and shieldstun frames.",
        "Overhead indicator for remaining frames until a move can be canceled.",
        "Overhead indicator for ledge, dodge, respawn, and move invincibility.",
        "Overhead stick-direction ring drawn during hitlag.",
        "Show frame numbers on Overhead Indicators (Off, Frame Adv, or Always).",
    ],
    "kHudOverlaysDesc": [
        "Tint the player by fighter state (lower rows override upper rows).",
        "Tint CPU by fighter state (lower rows override upper rows).",
        "Top timing strip for L-Cancel or Wavedash.",
        "Sparkle cue on Perfect Wavedash, Short Hop, or Both.",
        "Choose the visual particle effect for Movement FX.",
        "Toggle overhead fighter indicators and optional Frame Numbers.",
        "Show the frame-by-frame ledgedash bar after ledge drops.",
        "Show numeric GALINT, ledge hang frames, and airdodge angle.",
        "Show fighter-specific visual guides for your active character.",
        "Show poke, burst dash, and anti-air threat range bubbles.",
    ],
    "kStageCastDesc": [
        "Swap P1 or CPU fighters and costumes mid-match without CSS.",
        "Override dynamic stage hazards to Default, On, or Off.",
        "Cycle, freeze, or lock moving stage platforms to a preset.",
        "Set the Fountain of Dreams left platform to a fixed height.",
        "Set the Fountain of Dreams right platform to a fixed height.",
        "Spawn items on any fighter, toggle infinite bomb fuses, or start holding.",
        "Force Peach vegetable pulls to a specific turnip face or item.",
        "Lock Peach F-Smash to Golf Club, Pan, or Racket.",
        "Keep Peach float available without needing to re-land.",
        "Control Luigi misfire, Stored Ready, or random within 1-4 uses on reset.",
        "Lock Luigi misfire damage tier from 27% down to 15%.",
        "Keep Luigi aerial Cyclone always charged for full rising lift.",
        "Lock G&W Judge to 1-9, or roll Odd, Even, or No Repeat on reset.",
        "Lock Mr. Game & Watch Oil Panic bucket fill level.",
        "Override Oil Panic stored damage (12%, 24%, 36%, or 60% max).",
        "Hold Samus Charge Shot at Empty, Half, or Full charge.",
        "Lock Samus active beam mode to Plasma or Ice.",
        "Allow unlimited Samus aerial bombs without landing resets.",
        "Hold Mewtwo Shadow Ball at Empty, Half, or Full charge.",
        "Grant Mewtwo unlimited hover duration without landing resets.",
        "Hold Lucario stored Aura charges at 0, 1, or 2.",
        "Hold Lucario Aura Sphere at Empty or Full charge.",
        "Hold Wario Waft charge at Empty, Half, or Full.",
        "Hold Wario-Man Waft charge at Empty, Half, or Full.",
        "Hold Donkey Kong Giant Punch at Empty or Full charge.",
        "Hold Ivysaur Solarbeam and Synthesis charge at Empty, Half, or Full.",
        "Grant R.O.B. unlimited aerial Robo Burner boosts.",
        "Hold R.O.B. Gyro at Empty or Full spin charge.",
        "Lock R.O.B. Robo Beam laser charge to Uncharged, Normal, or Super.",
        "Lock Lucas Offense Up buff to Off or Charged.",
        "Hold Squirtle Water Gun at Empty or Full charge.",
        "Lock Sheik stored needle count to 0 or 6.",
        "Force King Dedede side special to Waddle Dee, Doo, or Gordo.",
        "Keep Snake Tranquilizer ammo stocked with unlimited shots.",
        "Keep Snake Cypher Unlimited or lock its mid-air decay level (1-6).",
        "Grant Ganondorf unlimited aerial float duration.",
        "Force Ice Climbers Nana grab throws in a chosen direction.",
        "Auto-revive Nana after a KO, or keep Popo solo without Nana.",
        "Warp Nana to a desync offset behind Popo or near stage edge on reset.",
        "Let Nana follow normally or hold her current spot for desync setups.",
        "Hold Bowser Fire Breath flame meter Empty or Always Ready.",
        "Allow Zero Suit Samus unlimited aerial Flip Jumps without landing.",
        "Charge Ike Quick Draw to Holdable Full (safe hold) or Instant Full.",
        "Allow Knuckles unlimited aerial glides without landing resets.",
        "Allow Meta Knight unlimited aerial glides without landing resets.",
        "Allow Pit unlimited glide fuel and aerial glides without landing.",
        "Allow Charizard unlimited aerial glides without landing resets.",
        "Configure Olimar Pull colors, maturity, lineup, shuffle, and presets.",
    ],
    "kControlsDesc": [
        "Button that steps one frame ahead in Frame Advance (hold to play).",
        "Step back 1 frame in Freeplay or Recording Playback Frame Advance.",
        "Keep D-Pad Up as Taunt, bind Give Item (Lab), or set to None.",
        "Place CPU (2P), toggle Frame Advance, Give Item (Lab), or None.",
        "Bind D-Pad Left to load the quick savestate or set to None.",
        "Hold D-Pad Right (0.2s) to save a quick savestate, or None.",
        "Switch live between Sidebar and Top Tabs layout.",
        "Choose the Lab Menu palette, or load /Project+/tm/themes/custom.ini.",
        "Sound cue played on clean reps in Drills and Scenarios (silent in Lab).",
        "Sound cue played on missed reps in Drills and Scenarios (silent in Lab).",
        "Jump straight into control when entering Training.",
        "Take over fighters live inside Brawl's local Replay Vault.",
        "Hide SD replays under 30 seconds in Vault's SD Replays browser.",
        "Suppress OEM GameCube stick snapback on fast release (0f dashback lag).",
        "Show read-only OSDs, Info, Ledgedash HUD, and PSA in Offline VS.",
        "Allow L+R+D-Pad Down to open the P+ Code Menu in Training.",
        "Reset Lab settings, Personal Bests, or all P+TMM data safely.",
    ],
    "kResetDataDesc": [
        "Reset all Lab, CPU, Display, OSD, and Controls settings (keeps PBs & recordings).",
        "Clear all per-character drill and scenario Personal Bests (keeps settings & recordings).",
        "Reset both settings and Personal Bests (exported SD recordings stay safe).",
    ],
    "kDebugDesc": [
        "Draw knockback angle arrows on hitboxes (Off, Frame Adv, or Always).",
        "Accumulate persistent attack coverage across frames.",
        "Draw the outer reach box around the hitbox heatmap.",
        "Draw active grabboxes, tether lines, and item catch zones.",
        "Draw fighter ledge-grab boxes and stage snap pockets.",
        "Draw stage floor, wall, ceiling, and ledge collision geometry.",
        "Show or hide 3D character models.",
        "Toggle rendering of the 3D stage background and geometry.",
        "Show or hide hit sparks, smoke, and visual particle effects.",
        "Inspect live PSA move scripts and FSM timers (modding/debug).",
        "Configure live frame and physics stat rows for Player 1.",
        "Configure live frame and physics stat rows for the CPU.",
        "Inspect move frame data, Kill %, and Crouch Cancel cutoffs.",
        "Edit P1 move hitbox stats live in RAM with Kill % preview and diff log.",
        "Show frame counters, scene info, and advantage debug text.",
    ],
    "kTechDesc": [
        "Choose how the CPU techs knockdowns (including To Center / To Ledge).",
        "Choose the CPU wakeup action (including roll To Center / To Ledge).",
        DESC_TECH_INVIS,
        DESC_TECH_DELAY,
        DESC_TECH_SOUND,
        "Simulate an early mid-air tech press to trigger a tech lockout.",
        DESC_TECH_DRIFT,
        "Configure random tech, wakeup, and missed-tech wait weights.",
    ],
    "kTechWeightsDesc": [
        "Weight for neutral tech in place (Random Tech).",
        "Weight for tech roll away (Random Tech).",
        "Weight for tech roll toward (Random Tech).",
        "Weight for missed-tech knockdown (Random Tech).",
        "Weight for neutral getup (Random Getup).",
        "Weight for roll away wakeup (Random Getup).",
        "Weight for roll toward wakeup (Random Getup).",
        "Weight for getup attack (Random Getup).",
        "Chance for the CPU to stay lying down before waking up.",
    ],
    "kAdvCounterDesc": [
        "Select which hit number in a combo (1-10) to customize.",
        "Use Default counter, turn Off, or set Custom actions here.",
        "Custom grounded counter action for this hit number.",
        "Custom airborne counter action for this hit number.",
        "Custom out-of-shield counter action for this hit number.",
        "Actionable frame delay before the custom grounded counter.",
        "Actionable frame delay before the custom airborne counter.",
        "Actionable frame delay before the custom shield counter.",
    ],
    "kSlotsDesc": [
        "Choose whether to manage Player 1 or CPU recording slots.",
        "Select which recording slot (1-12) to inspect or modify.",
        "Destination slot number for copying inputs.",
        "Duplicate the selected slot's inputs (2-tap A if destination is filled).",
        "Press A twice to erase all recorded frames from this slot.",
        "Open the frame-by-frame stick and button input editor.",
    ],
    "kFrameEditorDesc": [
        "Select which recorded frame of the slot to edit.",
        "Main control stick horizontal value (-80 to 80).",
        "Main control stick vertical value (-80 to 80).",
        "C-Stick horizontal value (-80 to 80).",
        "C-Stick vertical value (-80 to 80).",
        "Toggle Attack input.",
        "Toggle Special input.",
        "Toggle Jump input.",
        "Toggle Shield input.",
    ],
    "kSlotOddsDesc": [
        "Choose whether to edit Player 1 or CPU Random Mix slot weights.",
        "Playback weight for Slot 1 when Random Mix is active.",
        "Playback weight for Slot 2 when Random Mix is active.",
        "Playback weight for Slot 3 when Random Mix is active.",
        "Playback weight for Slot 4 when Random Mix is active.",
        "Playback weight for Slot 5 when Random Mix is active.",
        "Playback weight for Slot 6 when Random Mix is active.",
        "Playback weight for Slot 7 when Random Mix is active.",
        "Playback weight for Slot 8 when Random Mix is active.",
        "Playback weight for Slot 9 when Random Mix is active.",
        "Playback weight for Slot 10 when Random Mix is active.",
        "Playback weight for Slot 11 when Random Mix is active.",
        "Playback weight for Slot 12 when Random Mix is active.",
        "Reset all recorded slots on this side to equal Random Mix odds.",
    ],
    "kOverlaysDesc": [
        "Off, Actionable, Audio Cues, Movement, or Custom overlay preset.",
        "Overlay color or sound while free to act.",
        "Overlay color or sound once a move reaches IASA frames.",
        "Overlay color or sound while in hitstun.",
        "Overlay color or sound while in shieldstun.",
        "Overlay color or sound during invincibility or intangibility.",
        "Overlay color or sound when actionable on ledge.",
        "Overlay color or sound after missing an aerial L-cancel.",
        "Overlay color or sound once aerial fastfall is available.",
        "Overlay color or sound during an aerial autocancel window.",
        "Overlay color or sound while standing idle.",
        "Overlay color or sound while crouching.",
        "Overlay color or sound while walking.",
        "Overlay color or sound during initial dash.",
        "Overlay color or sound while running.",
        "Overlay color or sound during a full hop.",
        "Overlay color or sound during a short hop.",
    ],
    "kInfoDesc": [
        "Fill all 8 info rows from a quick live stat preset.",
        "Live frame or physics stat shown in Row 1.",
        "Live frame or physics stat shown in Row 2.",
        "Live frame or physics stat shown in Row 3.",
        "Live frame or physics stat shown in Row 4.",
        "Live frame or physics stat shown in Row 5.",
        "Live frame or physics stat shown in Row 6.",
        "Live frame or physics stat shown in Row 7.",
        "Live frame or physics stat shown in Row 8.",
    ],
    "kFighterSwapDesc": [
        "Select a new character to load into Player 1 mid-match.",
        "Select the costume color for the swapped Player 1.",
        "Select a new character to load into the CPU mid-match.",
        "Select the costume color for the swapped CPU.",
        "Reload the chosen fighters in place without leaving the match.",
    ],
    "kCpuCountersDesc": [
        "Choose Off, Single Action, Custom Mix, Per-Hit, or Adaptive.",
        "CPU reaction after grounded hitstun or knockdown.",
        "CPU reaction once airborne hitstun ends.",
        "CPU out-of-shield reaction after blocking a hit.",
        "Hold shield through a Full Move, or counter on First Gap.",
        "Actionable frames before CPU counters or ledge getups fire.",
        "Edit moves for Ground, Air, and Shield mixes.",
        "Customize unique CPU counter actions for individual combo hits.",
        "Track P1 habits with live HUD, or also bias CPU counters.",
        "Aerial and fastfall timing for CPU SHFFL and FFL actions.",
    ],
    "kCounterPoolDesc": [
        "Choose Ground, Air, or Shield Custom Mix to edit.",
        "Restore the default moves for this counter mix.",
        "Clear all moves in this counter mix.",
        "Include a no-counter wait chance in this Custom Mix.",
    ] + ["Toggle this move in the active Custom Mix."] * 57 + [
        "Include a no-counter wait chance in this Custom Mix.",
    ] + ["Toggle this move in the active Custom Mix."] * 34 + [
        "Include a no-counter wait chance in this Custom Mix.",
    ] + ["Toggle this move in the active Custom Mix."] * 47,
    "kOlimarDesc": [
        "Use D-Pad for live B+D-Pad plucking or instant lineup presets.",
        "Allow Red Pikmin in Olimar's random Neutral-B Pull colors.",
        "Allow Yellow Pikmin in Olimar's random Neutral-B Pull colors.",
        "Allow Blue Pikmin in Olimar's random Neutral-B Pull colors.",
        "Allow White Pikmin in Olimar's random Neutral-B Pull colors.",
        "Allow Purple Pikmin in Olimar's random Neutral-B Pull colors.",
        "Force Down-B whistle to call this Pikmin color to the front.",
        "Set maturity lock for all 5 Pikmin colors at once.",
        "Starting Pikmin in Slot 1 (lead) on match start and respawn.",
        "Starting Pikmin in Slot 2 on match start and respawn.",
        "Starting Pikmin in Slot 3 on match start and respawn.",
        "Starting Pikmin in Slot 4 on match start and respawn.",
        "Randomize Olimar's 4-Pikmin lineup from active Pull colors on resets.",
        "Lineup preset spawned by pressing D-Pad Up in Lineup Presets mode.",
        "Lineup preset spawned by pressing D-Pad Down in Lineup Presets mode.",
        "Lineup preset spawned by pressing D-Pad Left in Lineup Presets mode.",
        "Lineup preset spawned by pressing D-Pad Right in Lineup Presets mode.",
    ],
    "kRailDesc": [
        "Frame advance, P1 damage, speed, camera, and move staling.",
        "CPU damage, DI, SDI, tech habits, counters, shield, and recovery.",
        "Record, edit, loop, mirror, and export multi-slot inputs.",
        "Frame Meter, Input Viewer, Hitboxes, DI Display, and Overlays & Cues.",
        "Toggle on-screen frame data cards, OSD style, and tech callouts.",
        "Fighter swap, active stage options, and character mechanics.",
        "Frame advance keys, D-pad shortcuts, menu style, and Replay Takeover.",
        "Press A twice to reset all Training Lab settings to defaults.",
        DESC_TRAINING_MENU,
        DESC_EXIT_CSS,
        DESC_CREDITS,
    ],
    "kCuratedDesc": [
        # 0..3: BTT sidebar categories
        "Mode, camera, restart, fighter swap, and Speed & Stage.",
        "Frame Meter, Input Viewer, Hitboxes, Overlays & Cues, and Debug.",
        "OSD style, position, Max OSDs, and solo OSDs for BTT.",
        "Menu style, accent, drill audio, D-Pad Up, and frame controls.",
        # 4: Reset BTT Settings
        "Reset BTT mode, camera, stage, and visuals (keeps Lab & PBs).",
        # 5..7: BTT Tab 0 custom rows
        "Timed 30s/60s chases PBs; Infinite unlocks speed & frame tools.",
        "Targets frames P1 and targets; Follow P1 uses solo 1P camera.",
        "Reset targets, timer, and P1 spawn immediately (or press Z).",
        # 8: BTT Fighter Swap warning
        "Warning: Swapping characters resets your current BTT run.",
        # 9..10: Techchase Defense Speed & Stage + Character Training fallback
        "Side, Game Speed, Frame Advance, and stage options when available.",
        "Fighter-specific drill setup, reset, swap, and Speed & Stage.",
        # 11..13: Shared Visuals (2P), OSDs (scoped), Prefs (general)
        "Frame Meter, Input Viewer, Hitboxes, DI Display, and Overlays & Cues.",
        "OSD style, position, Max OSDs, and popup cards for this mode.",
        "Menu style, accent, drill audio, safe D-Pad bindings, and frame controls.",
        # 14..18: Drill Tab-0 category descs
        "Ledge side, auto-reset, ledgegrab limit, swap, and Speed & Stage.",
        "Target zone, 1f grace, reset, fighter swap, and Speed & Stage.",
        "Practice dummy, quick reset, fighter swap, and Speed & Stage.",
        "Practice dummy, quick reset, Float & DJC swap, and Speed & Stage.",
        "Attack mode, shot height, cadence, pacing, swap, and Speed & Stage.",
        # 19..21: Scenario Tab-0 category descs (Combo, Techchase, Edgeguard)
        "Combo escape, DI, tech, reset rules, CPU setup, and swap.",
        "Techchase setup, position, escape, DI, Tech Options, and swap.",
        "Edgeguard launch, distance, recovery mixup, and Speed & Stage.",
        # 22..24: Reset descs (Drill, Scenario, Fighter Swap generic)
        "Reset drill options, stage, and visuals (keeps Lab & PBs).",
        "Reset scenario options, stage, and visuals (keeps Lab & PBs).",
        "Warning: Swapping characters resets your current run.",
        # 25..29: Synthetic row descs
        "Restart the drill, positions, and streak immediately.",
        "Still stands at spacing; Pace walks between projectile shots.",
        "Damage, Random %, Game Speed, Frame Advance, and stage options.",
        "CPU options: DI, counters, tech weights, recovery, and ledge.",
        "Stage hazards, platforms, character RNG, and mechanics.",
        # 30..31: Tab-0 category descs (SDI Training, Ledgetech)
        "Loaded-CPU routine, instant matchup presets, difficulty, and Speed & Stage.",
        "CPU attack, swing timing, spawn position, and Speed & Stage.",
        # 32..38: Synthetic row descs for SDI / Ledgetech
        "Scale setup timing, percents, and grading strictness.",
        "Pick a classic P+ SDI matchup or Custom for your current CPU.",
        "Direct fires U-Smash; Dair Confirm chains Dair into U-Smash.",
        "Below-Ledge drills edgeguards; Offstage Spike drills walltech.",
        "Pick a classic edgeguard matchup or Custom for any attack.",
        "Pick a classic offstage spike or Custom Dair setup.",
        "Hot-swap the CPU fighter to this preset's matchup opponent.",
        # 39..43: Tab-0 category descs (Slide-Off, CC, Shield Drop, OoS, Grab)
        "Classic platform slide-off setups, CPU swap, and Speed & Stage.",
        "Crouch Cancel situations, CPU attacks, P1 %, and Speed & Stage.",
        "Platform choice, shield-drop pressure, spacing, and Speed & Stage.",
        "Offense OoS mixes, Defense SHFFL or getup pressure, and Speed & Stage.",
        "Mash breakout speed, throw DI grading, mixups, and Speed & Stage.",
        # 44..49: Synthetic row descs for Slide-Off, CC, Grab
        "Pick a classic under-platform Uair setup or Custom.",
        "Choose Close Pressure, CPU Dash-In, Attack vs Grab, or CC Cutoff %.",
        "Choose which moves the CPU throws for you to crouch cancel.",
        "Set starting P1 damage % for crouch cancel reps.",
        "Target throw DI direction (Auto grades Survival or Combo DI).",
        "Control pre-throw pummel count and hold delay mixups.",
        # 50: Tab-0 category desc for Footstool
        "CPU behavior, quick reset, fighter swap, and Speed & Stage.",
        # 51..53: Mode-tailored Speed & Stage / CPU & Lab Setup / Tech Options descs
        "Game Speed, Frame Advance, and stage options when available.",
        "Side, Random %, CPU/stage setup, camera, staling, and speed.",
        "Side, placement, Random %, reaction timer, cues, weights, and speed.",
        # 54..59: Item Training Tab-0 & synthetic row descs
        "Focus, item, fuse timer, auto-refill, dummy, and Speed & Stage.",
        "Choose Free Item Lab, AGT, Ground Glide Toss, Plat Z-Drop, or Z-Juggling.",
        "Auto uses your fighter's signature item (or Banana Peel / Bat).",
        "On Empty refills 20f after an item despawns; Manual uses D-Pad Right.",
        "Park the CPU offstage or spawn a standing, shielding, or juggle dummy.",
        "Reset positions, streaks, and item (Z: Restart, D-Pad Right: Give Item).",
        # 60..61: Techchase custom spot independent placement rows
        "Move CPU freely to pin a custom knockdown spot (A or D-Pad Right).",
        "Move P1 freely to pin a custom start spot (A or D-Pad Right).",
        # 62..67: Mode-tailored Speed & Stage + Random % + Random Delay
        "Random %, P1 damage, Game Speed, Frame Advance, and stage options.",
        "Start, double jump, side, Random %, Game Speed, and stage options.",
        "Random %, Game Speed, Frame Advance, and stage options.",
        "P1 start, Random %, Game Speed, Frame Advance, and stage options.",
        "Randomize starting damage per rep (Off, +-6%, +-14%, or +-25%).",
        "Add random 8-36f timing mixup before the CPU swings at shield.",
        # 68..70: Edgeguard Role Offense/Defense + CPU Edgeguard + P1 Double Jump
        "Offense practices edgeguarding the CPU; Defense practices recovering.",
        "Pick how the CPU edgeguards your recovery, or Mix all four.",
        "Whether P1 starts offstage with a double jump available.",
        # 71..73: Techchase Role Offense/Defense + CPU Style + CPU Reaction
        "Offense practices covering CPU techs; Defense practices escaping CPU techchases.",
        "CPU pursuit style: Reaction Grab, Delayed Regrab, Punish Attack, or Mixup.",
        "Human-realistic CPU reaction delay before chasing your tech option (14-22f).",
        # 74..77: Crouch Cancel Random Delay + Speed & Stage + Item Fuse descriptions
        "Add varied 10-38f timing mixup before the CPU swings or grabs.",
        "Random Delay, Game Speed, Frame Advance, and stage options.",
        "Random %, Random Delay, Game Speed, Frame Advance, and stage options.",
        "Infinite stops Grenades, Bombs, and Bob-ombs from exploding on a timer.",
        # 78: Wavedash Short-Hop 1f Grace toggle
        "Count 1f late short-hop wavedashes as perfect for sound and streak.",
        # 79..85: Shield Drop Edit Attack Mix subpage
        "Choose which attacks appear in Shield Drop Custom Mix.",
        "Include below-platform full-hop U-Air in Custom Mix.",
        "Include below-platform SHFFL aerial in Custom Mix.",
        "Include below-platform Up-Tilt in Custom Mix.",
        "Include below-platform Up-Smash in Custom Mix.",
        "Include on-platform SHFFL D-Air in Custom Mix.",
        "Include on-platform F-Tilt in Custom Mix.",
        # 85..96: SDI Routine, Matchup Preset >, and 10 curated matchup drills
        "Multi-hit or follow-up SDI routine for the currently loaded CPU.",
        "Pick a classic P+ matchup drill (swaps CPU automatically on confirm).",
        "Swap CPU to Fox and practice escaping U-Throw -> U-Air hit 2.",
        "Swap CPU to Fox and practice SDI out of SHFFL Drill -> Shine.",
        "Swap CPU to Lucas and practice SDI against Offense Up U-Smash.",
        "Swap CPU to Lucas and practice SDI out of D-Air -> Offense Up U-Smash.",
        "Swap CPU to Squirtle and practice survival SDI on U-Smash.",
        "Swap CPU to Sonic and practice SDI out of multi-hit U-Smash.",
        "Swap CPU to Peach and practice SDI out of multi-hit D-Smash.",
        "Swap CPU to Pikachu and practice SDI against U-Air follow-ups.",
        "Swap CPU to Meta Knight and practice SDI out of Mach Tornado.",
        "Swap CPU to Ness and practice SDI up-and-away out of PK Fire.",
        # 97: Slide-Off Open-Sky Timing Cue toggle
        "Show open-sky Ready and NOW! timing cue above the platform.",
    ],
    "kSavestatesDesc": [
        "Pick active quick savestate slot (1-8) for quick save and load.",
        "Save the current match freeze-frame into the selected slot on resume.",
        "Load the saved freeze-frame from the selected slot on resume.",
        "Save the selected savestate slot to the SD card.",
        "Load the saved SD slot into memory and restore on resume.",
        "Exact keeps captured RNG seeds; Fresh re-seeds RNG on each state load.",
        "Add up to this much random P1 damage on each savestate load.",
    ],
    "kLabItemsDesc": [
        "Auto uses your fighter's signature item (or Banana Peel fallback).",
        "Hand the selected item to P1, or drop it in front if hands are full.",
        "Infinite stops Grenades, Bombs, and Bob-ombs from exploding on a timer.",
        "Hand P1 the selected item automatically on match start and resets.",
        "Remove items spawned by Training Mode without touching fighter articles.",
    ],
}

# Indexed by ui::pages::PageId, plus P_COUNT for Category Rail entries.
PAGE_TABLES = [
    ("kGeneralDesc", "P_GENERAL"),
    ("kCpuDesc", "P_CPU"),
    ("kRecordingDesc", "P_RECORDING"),
    ("kDisplayDesc", "P_DISPLAY"),
    ("kOsdDesc", "P_OSD_MENU"),
    ("kStageCastDesc", "P_STAGE_CAST"),
    ("kControlsDesc", "P_CONTROLS"),
    ("kScenariosDesc", "P_SCENARIOS"),
    ("kDebugDesc", "P_DEBUG"),
    ("kTechDesc", "P_TECH"),
    ("kAdvCounterDesc", "P_ADVANCED_COUNTER"),
    ("kSlotsDesc", "P_SLOTS"),
    ("kFrameEditorDesc", "P_FRAME_EDITOR"),
    ("kSlotOddsDesc", "P_SLOT_ODDS"),
    ("kOverlaysDesc", "P_P1_OVERLAYS"),
    ("kOverlaysDesc", "P_CPU_OVERLAYS"),
    ("kInfoDesc", "P_P1_INFO"),
    ("kInfoDesc", "P_CPU_INFO"),
    ("kFighterSwapDesc", "P_FIGHTER_SWAP"),
    ("kCpuCountersDesc", "P_CPU_COUNTERS"),
    ("kCounterPoolDesc", "P_COUNTER_POOL"),
    ("kOlimarDesc", "P_OLIMAR"),
    ("kOsdIndividualDesc", "P_OSD_INDIVIDUAL"),
    ("kTechWeightsDesc", "P_TECH_WEIGHTS"),
    ("kComboMetersDesc", "P_COMBO_METERS"),
    ("kHudOverlaysDesc", "P_HUD_OVERLAYS"),
    ("kResetDataDesc", "P_RESET_DATA"),
    ("kSavestatesDesc", "P_SAVESTATES"),
    ("kLabItemsDesc", "P_LAB_ITEMS"),
    ("kRailDesc", "P_COUNT (Category Rail entries)"),
    ("kCuratedDesc", "P_COUNT + 1 (Curated mode descriptions)"),
]


# Canonical NUL-separated string tables scraped directly from extra sources
# (single source of truth; order matches ExtraStrTable in extra/menu_descriptions.h).
EXTRA_STR_TABLES = [
    ("kExtraStrCurStrings", "src/extra/curated_menu.cpp", "kCurStrings"),
    ("kExtraStrDrillLive", "src/extra/drill_hud.cpp", "kLiveStr"),
    ("kExtraStrDrillMsg", "src/extra/drill_hud_core.h", "kMsg"),
    ("kExtraStrHudCpu", "src/extra/hud_draw_lab.cpp", "kCpuLbl"),
    ("kExtraStrHudHints", "src/extra/hud_draw_curated.cpp", "kHints"),
    ("kExtraStrSummaries", "src/extra/menu_summaries.cpp", "kSumStr"),
    ("kExtraStrInfoFmts", "src/main/ui/info_display.cpp", "kFmts"),
    ("kExtraStrScenTips", "src/extra/scenario_presets_core.inl", "kTips"),
    ("kExtraStrScenPlate", "src/extra/scenario_presets_core.inl", "kPlateStr"),
    ("kExtraStrRosterNames", "src/extra/fighter_swap.cpp", "kRosterNames"),
    ("kExtraStrReplayHud", "src/extra/replay_hud.cpp", "kReplayHudStr"),
    ("kExtraStrSynthNames", "src/extra/curated_menu.cpp", "kSynthNames"),
    ("kExtraStrSynthChoices", "src/extra/curated_menu.cpp", "TM_LABELS:kSynthChoiceBlob"),
    ("kExtraStrTechNames", "src/extra/pplus_tech_tracker.cpp", "kTechMenuNames"),
    ("kExtraStrFighterTech", "src/extra/fighter_tech_eval.h", "kFteStr"),
    ("kExtraStrTechOverlay", "src/extra/fighter_tech_overlay_core.h", "kTechOverlayDescs"),
]

# Exact Credits string order matching src/common/credits_modal.h and scripts/gen_menu_strings.py.
CREDITS_MACROS = [
    "TM_CREDITS_TITLE",
    "TM_CREDITS_SUBTITLE",
    "TM_CREDITS_LICENSE",
    "TM_CREDITS_N0", "TM_CREDITS_R0A", "TM_CREDITS_R0B",
    "TM_CREDITS_N1", "TM_CREDITS_R1A", None,
    "TM_CREDITS_N2", "TM_CREDITS_R2A", None,
    "TM_CREDITS_N3", "TM_CREDITS_R3A", "TM_CREDITS_R3B",
    "TM_CREDITS_N4", "TM_CREDITS_R4A", None,
    "TM_CREDITS_N5", "TM_CREDITS_R5A", "TM_CREDITS_R5B",
    "TM_CREDITS_N6", "TM_CREDITS_R6A", None,
    "TM_CREDITS_N7", "TM_CREDITS_R7A", None,
    "TM_CREDITS_N8", "TM_CREDITS_R8A", None,
    "TM_CREDITS_N9", "TM_CREDITS_R9A", None,
]


def _extract_credits_table(root: pathlib.Path) -> list[str]:
    text = (root / "src/common/credits_modal.h").read_text(encoding="utf-8")
    defs = {}
    for m in re.finditer(r'^\s*#define\s+(TM_CREDITS_\w+)\s+"((?:\\.|[^"\\])*)"', text, re.MULTILINE):
        defs[m.group(1)] = m.group(2)
    items = []
    for name in CREDITS_MACROS:
        if name is None:
            items.append("")
        else:
            if name not in defs:
                raise ValueError(f"Missing {name} in src/common/credits_modal.h")
            items.append(defs[name])
    return items


def _extract_nul_table(root: pathlib.Path, rel_path: str, var_name: str) -> list[str]:
    text = (root / rel_path).read_text(encoding="utf-8")
    m = re.search(rf"\bstatic\s+const\s+char\s+{re.escape(var_name)}\s*\[\s*\]\s*=", text)
    if not m:
        raise ValueError(f"Could not find {var_name}[] in {rel_path}")
    i = m.end()
    n = len(text)
    chunks = []
    while i < n:
        ch = text[i]
        if ch == ";":
            break
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            i += 2
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                i += 1
            i += 2
            continue
        if ch == '"':
            i += 1
            buf = []
            while i < n and text[i] != '"':
                if text[i] == "\\" and i + 1 < n:
                    nxt = text[i + 1]
                    if nxt == "0":
                        buf.append("\x00")
                        i += 2
                    elif nxt == "n":
                        buf.append("\n")
                        i += 2
                    elif nxt == '"':
                        buf.append('"')
                        i += 2
                    elif nxt == "\\":
                        buf.append("\\")
                        i += 2
                    else:
                        raise ValueError(f"Unsupported escape \\{nxt} in {rel_path}:{var_name}")
                else:
                    buf.append(text[i])
                    i += 1
            if i >= n or text[i] != '"':
                raise ValueError(f"Unterminated string literal in {rel_path}:{var_name}")
            chunks.append("".join(buf))
            i += 1
            continue
        i += 1
    if not chunks:
        raise ValueError(f"Empty string table {var_name} in {rel_path}")
    joined = "".join(chunks)
    items = joined.split("\x00")
    for s in items:
        for ch in s:
            b = ord(ch)
            if b < 0x20 or b >= 0x7F:
                raise ValueError(f"Non-printable ASCII byte {b:#x} in {rel_path}:{var_name} ({s!r})")
    return items


def _extract_tm_labels(root: pathlib.Path, rel_path: str, var_name: str) -> list[str]:
    text = (root / rel_path).read_text(encoding="utf-8")
    m = re.search(rf"TM_LABELS_BEGIN\(\s*{re.escape(var_name)}\s*\)(.*?)TM_LABELS_END", text, re.DOTALL)
    if not m:
        raise ValueError(f"Could not find TM_LABELS_BEGIN({var_name}) in {rel_path}")
    items = re.findall(r'TM_L\(\s*"((?:\\.|[^"\\])*)"\s*\)', m.group(1))
    if not items:
        raise ValueError(f"Empty TM_LABELS block {var_name} in {rel_path}")
    for s in items:
        for ch in s:
            b = ord(ch)
            if b < 0x20 or b >= 0x7F:
                raise ValueError(f"Non-printable ASCII byte {b:#x} in {rel_path}:{var_name} ({s!r})")
    return items


def generate_inc(root: pathlib.Path):
    uniq_tables = []
    for t, _ in PAGE_TABLES:
        if t not in uniq_tables:
            uniq_tables.append(t)

    row_strings = []
    table_span = {}
    for t in uniq_tables:
        start = len(row_strings)
        for s in TABLES[t]:
            for ch in s:
                b = ord(ch)
                if b < 0x20 or b >= 0x7F:
                    raise ValueError(f"Non-printable ASCII byte {b:#x} in {s!r}")
            row_strings.append(s)
        table_span[t] = (start, len(TABLES[t]))

    extra_spans = []
    for enum_name, rel_path, var_name in EXTRA_STR_TABLES:
        if var_name.startswith("TM_LABELS:"):
            items = _extract_tm_labels(root, rel_path, var_name[len("TM_LABELS:"):])
        else:
            items = _extract_nul_table(root, rel_path, var_name)
        start = len(row_strings)
        row_strings.extend(items)
        extra_spans.append((enum_name, start, len(items)))
    cred_items = _extract_credits_table(root)
    extra_spans.append(("kExtraStrCredits", len(row_strings), len(cred_items)))
    row_strings.extend(cred_items)

    raw = b"".join(s.encode("ascii") + b"\x00" for s in row_strings)
    if len(raw) > 65535:
        raise ValueError(f"Raw stream {len(raw)} exceeds u16 offset range")
    comp = encode_huff_lzss(raw)
    if decode_huff_lzss(comp, len(raw)) != raw:
        raise AssertionError("Huffman+LZSS round-trip mismatch in menu descriptions")

    page_rows = []
    for idx, (t, cmt) in enumerate(PAGE_TABLES):
        start, count = table_span[t]
        comma = "," if idx + 1 < len(PAGE_TABLES) else " "
        page_rows.append(f"        {{{start:3d}, {count:2d}}}{comma} // {cmt}")

    extra_rows = []
    for idx, (enum_name, start, count) in enumerate(extra_spans):
        comma = "," if idx + 1 < len(extra_spans) else " "
        extra_rows.append(f"        {{{start:3d}, {count:2d}}}{comma} // {enum_name}")

    inc = f"""// Generated by scripts/gen_menu_descriptions.py - do not edit by hand.
// Included inside namespace tm::extra by src/extra/menu_descriptions.cpp.
    enum {{
        kRowCount = {len(row_strings)},
        kRawBytes = {len(raw)},
        kCompBytes = {len(comp)}
    }};

    // Canonical Huffman + LZSS packed NUL-terminated description & UI strings ({len(comp)} B vs {len(raw)} B raw).
    static const u8 kDescComp[kCompBytes] = {{
{format_u8_array(comp)}
    }};

    // Indexed by ui::pages::PageId, plus P_COUNT (Rail) and P_COUNT + 1 (Curated).
    static const DescSpan kTables[P_COUNT + 2] = {{
{chr(10).join(page_rows)}
    }};

    // Indexed by ExtraStrTable (extra/menu_descriptions.h).
    static const DescSpan kExtraTables[kExtraStrTableCount] = {{
{chr(10).join(extra_rows)}
    }};
"""
    backing_bytes = (len(raw) + len(row_strings) * 2 + 31) & ~31
    size_inc = f"""// Generated by scripts/gen_menu_descriptions.py - do not edit by hand.
// Exact 32-byte-aligned backing size for tm::extra::MenuDescNet ({len(raw)} B text + {len(row_strings)} * 2 B offsets).
    enum {{
        kMenuDescBackingBytes = {backing_bytes},
        kMenuDescBackingWords = {backing_bytes // 4}
    }};
"""
    return inc, size_inc


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    out_path = root / "build" / "gen" / "menu_descriptions_data.inc"
    size_path = root / "build" / "gen" / "menu_descriptions_size.inc"
    inc, size_inc = generate_inc(root)
    return check_or_write(
        [(out_path, inc), (size_path, size_inc)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_menu_descriptions.py",
        ok_msg="menu_descriptions: up to date",
        wrote_msg=f"wrote {out_path} ({len(inc)} bytes) + {size_path.name}",
    )


if __name__ == "__main__":
    sys.exit(main())
