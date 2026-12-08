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
DESC_REV_ACTION = "Secondary reversal action mixed with the primary trigger option."
DESC_REV_DELAY = "Actionable frame delay before this reversal slot fires."
DESC_REV_CHANCE = "Probability weight for this reversal slot versus Slot 1."
DESC_TECH_INVIS = "Hide models during techs, or Flash on the distinguishable frame."
DESC_TECH_DELAY = "Frames after the distinguishable tech frame before hiding model."
DESC_TECH_SOUND = "Play a sound cue when the CPU commits to a tech option."
DESC_TECH_DRIFT = "Drift horizontally in tumble before landing to mix up spacing."
DESC_RESET_TARGET = "Reset Both Fighters, CPU Only, or load your quick savestate."

TABLES = {
    "kGeneralDesc": [
        "Freeze gameplay and step one frame per advance press.",
        "Set P1 damage (Left/Right) or press A to reset to 0%.",
        "Resets P1 back to this percent after every hit.",
        "Add up to this much random P1 damage on each savestate load.",
        DESC_INFINITE_SHIELD,
        "Slow down gameplay to study timing and spacing.",
        "Switch between normal match camera, zoomed, or fixed view.",
        "Toggle P+ stale-move queue tracking for attack damage.",
        DESC_TRAINING_MENU,
        DESC_CREDITS,
        DESC_EXIT_CSS,
    ],
    "kScenariosDesc": [
        "Load a P+ practice scenario with auto-resetting positions.",
        "Auto-reset fighters when each rep finishes.",
        "Right, Left, Random, or Alternate (auto-mirrors each rep).",
        "Add spacing and percent jitter across reps (Off, Low, Med, High).",
        "CPU escape action during the post-hitstun Combo Lab reset window.",
        "Edit the Air Custom Counter Pool used when Combo Lab escapes.",
        "Wait this long after hitstun ends before warping (hits cancel timer).",
        "Set how the CPU angles survival, combo, or custom DI.",
        "Choose how the CPU techs knockdowns (or Random weights).",
        DESC_RESET_TARGET,
        "Start Techchase via Tumble Drop or Free Hit.",
        "Ground or Platform 1-4 (D-Pad Up/Down steps).",
        "Flashes the CPU when actionable instead of escaping.",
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
        "CPU Out-of-Shield punish option (including Custom Pool).",
        "Edit the Shield Custom Counter Pool used for CPU OoS counters.",
        "CPU attack to block and punish Out of Shield.",
        "Start P1 on Revival Platform or Instant Drop.",
        "Always Active holds the hitbox at ledge; Timed swings on approach.",
        "Offstage spawn position for Ledgetech.",
        "P1 double jump available or spent.",
        "CPU edgeguard attack for Ledgetech.",
        "Left, Right, Top, or Random platform (Up cycles).",
        "Active CPU shield pressure below platform, or Off.",
        "CPU spacing below the Shield Drop platform.",
        "Shield Drop CPU facing toward or away.",
        "Start P1 Knocked Down, Tumbling, or Standing on platform.",
        "Under-platform aerial or on-platform F-Tilt.",
        "Hold (Mash Out), Throw DI, or Stand for Grab Defense.",
        "Random 0-79% or Current P1 % on Grab resets.",
        "Auto (best for CPU fighter) or specific multi-hit move.",
        "Warp fighters back to the active scenario start.",
        "Reset this scenario's options and OSD overrides (keeps Lab and PBs).",
        "L + D-Pad Up or menu: switch Free, 10-Rep, and 20-Rep sets.",
        "Powershield CPU attack: Neutral B projectile or physical jab.",
        "Short-hop projectile height (Low, Mid, High, Ground, or Random).",
        "Delay between Powershield CPU attacks (Slow to Random).",
        "Which ledge Ledgedash snaps onto (D-Pad Right flips side).",
        "Auto-snap P1 back to ledge after each ledgedash or SD.",
        "Enforce P+ 5-grab ledgegrab limit or grant unlimited refresh.",
        "CPU target for L-Cancel hitlag practice (Off to Moving).",
        "CPU target for Float/Hover/DJC aerials (Off to Moving).",
        "Show the Wavedash Target Zone ribbon and streak tracker.",
        "Configure CPU anchor position, random spots, reset percent, and delay offset.",
        "Reset this drill's options and OSD overrides (keeps Lab and PBs).",
        "Exit the active practice drill and return to Training Lab.",
    ],
    "kCpuDesc": [
        "Set CPU damage (Left/Right) or press A to reset to 0%.",
        "Resets the CPU back to this percent after every hit.",
        "Add up to this much random CPU damage on each savestate load.",
        "Use Training Lab AI controls or Brawl's native Training CPU.",
        "Set what the CPU does while standing free in neutral.",
        "Set how the CPU angles survival, combo, or custom DI.",
        "Tilt C-Stick to aim DI live, or press A for Control Stick aim.",
        "Set how many Smash DI inputs the CPU performs during hitlag.",
        "Direction for CPU hitlag Smash DI inputs.",
        "Alternate stick angles each hitlag frame for faster CPU SDI.",
        "Stick direction held at hitlag end for Automatic Smash DI (ASDI).",
        "Configure ground, air, and shield counters, reversals, and SHFFL.",
        "Configure tech rolls, getups, traps, and tech invisibility.",
        DESC_INFINITE_SHIELD,
        "Target shield health held by CPU Infinite Shield (60 max).",
        "Angle the CPU's shield bubble while shielding.",
        "Prevent hits from launching the CPU (locks CPU damage to 0%).",
        "How fast the CPU mashes inputs to break out of grabs.",
        "Whether grab breaks leave the CPU grounded or airborne.",
        "CPU mash speed to escape bury, freeze, sleep, and status traps.",
        "Select native Game AI, P+ AI offstage recovery, or Off.",
        "How the CPU gets up after grabbing a stage ledge.",
        "Reposition the CPU fighter directly on stage with your stick.",
        "Hold the CPU frozen in place without advancing its state.",
        "Route another controller port directly into the CPU fighter.",
    ],
    "kRecordingDesc": [
        "Save starting positions to unlock input recording, playback, and 12 slots.",
        "Set Player 1 to Off, Record, Playback, or Re-Record inputs.",
        "Choose which P1 input slot records or plays back (or Random).",
        "Control, record, or play back input slots on the CPU fighter.",
        "Choose which CPU input slot records or plays back (or Random).",
        "Restart saved positions and playback automatically when done.",
        "Restore saved positions after playback ends or CPU counters.",
        "Inspect, edit, copy, delete, or weight saved recording slots.",
        "Flip playback left/right (locks P1/CPU mode and slot rows).",
        "When the CPU switches from playback back to counter AI.",
        "Hold playback frozen on restore until any live controller input.",
        "Let P1 or CPU interrupt playback by pressing controller inputs.",
        "Wait to begin recording until the first non-neutral input.",
        "Overwrite the saved recording positions with current states.",
        "Trim frames before the current playback frame and re-save start.",
        "Press A twice to clear saved positions and recording slots.",
        "Save the current setup and recorded input slots to the SD card.",
    ],
    "kDisplayDesc": [
        "Quickly switch between Default, Hitboxes (models/FX off), and Environment.",
        "Show live startup, active, and lag strip and choose who sits on top.",
        "Show move startup, active, and IASA numbers (Off, Frame Adv, or Always).",
        "Show live multi-controller sticks, triggers, and buttons.",
        "Show Action maps custom controls to GCC; Show Button shows physical buttons.",
        "Show button letters inside shapes, or Off for shape and color only.",
        "Combo hit counter: Off, True (0f gap), or String (up to 45f gap).",
        "Draw active attack hitboxes and hurtboxes on P1, CPU, or Both.",
        "Sweetspots (gold/blue/purple/cyan/green) or Priority (hitbox ID order).",
        "Draw slim live DI launch arc with optional hitstun-cached guides.",
        "Action Overlays, Input Timing Bar, Movement FX, and Fighter Bars.",
        "Toggle fighter models, stage model, effects, and match HUD.",
        "Customize Menu Accent, Colorblind Mode, and OSD or Info card styling.",
        "Launch arrows, heatmaps, grab/ledge boxes, stage collision, PSA, and Info.",
    ],
    "kOsdDesc": [
        "Apply a competitive OSD bundle or load a saved Custom slot.",
        "Toggle individual frame data and technique popup cards.",
        "Where OSDs stack (Sides uses left/right edges in 1v1).",
        "Limit how many notifications stack at once per player.",
        "Include CPU notifications alongside P1.",
        "Hide clean frame-1 hits and only show missed or late tech cards.",
        "Auto-show relevant OSDs in curated modes without changing Lab OSDs.",
        "Choose which Custom slot (1-3) receives your saved OSD layout.",
        "Save all current OSD toggle states into the selected Custom slot.",
    ],
    "kOsdIndividualDesc": [
        "Wavedash timing, airdodge angle, and short/full hop.",
        "L-cancel frame timing, misses, and session hit rate.",
        "Ledge hang frames, GALINT onstage, and 5-grab limit.",
        "First frame you act Out of Shield (OoS).",
        "Measured frame advantage after hitting a shield.",
        "Measured frame advantage after landing a clean hit.",
        "Character-specific P+ tech callouts (auto-adapts to your fighter).",
        "Powershield timing or how early a missed press occurred.",
        "Clean, slow, or missed dashback turnarounds.",
        "Reverse Aerial Rush turn speed, B-Air delay, and momentum.",
        "Frame-5 B-Reverse and Wavebounce momentum flips.",
        "Timing for boost grabs and Dash-Attack Canceled U-Smash.",
        "Timing for jump-canceled grabs and up-smashes.",
        "Frames after jump apex when you triggered a fastfall.",
        "Timing for grounded glide tosses and aerial item throws.",
        "Frames spent waiting after landing lag or autocancels.",
        "Timing for aerials, specials, and double jumps.",
        "Frames spent waiting after leaving hitstun or tumble.",
        "Smash DI shifts completed during each hitlag window.",
        "Alerts when an early tech press triggers the tech lockout timer.",
        "Grab breakout timer and mash speed per frame.",
        "Hit count and damage for true combos (and strings in String mode).",
    ],
    "kComboMetersDesc": [
        "Overhead bar showing remaining hitlag freeze frames.",
        "Overhead bar showing remaining hitstun frames during combos.",
        "Overhead bar showing remaining shieldstun frames.",
        "Overhead stick-direction ring drawn during hitlag.",
        "Overhead bar showing remaining frames until a move can be canceled.",
        "Overhead bar showing remaining ledge intangibility frames.",
        "Overhead bar showing dodge, respawn, or move invincibility frames.",
        "Show numeric frame counts beside Fighter Bars (Off, Frame Adv, or Always).",
    ],
    "kHudOverlaysDesc": [
        "Tint P1 by fighter state (lower rows override upper rows).",
        "Tint CPU by fighter state (lower rows override upper rows).",
        "Top timing strip for L-Cancel, Wavedash, or Actionable timing.",
        "Sparkle cue on Perfect Wavedash, Short Hop, or Both.",
        "Choose the visual particle effect for Movement FX.",
        "Toggle individual overhead state bars and optional Frame Numbers.",
        "Show the frame-by-frame ledgedash bar after ledge drops.",
        "Set how many frame cells the ledgedash bar displays.",
        "Highlight grounded actionable invincible frames on the bar.",
        "Show numeric GALINT, ledge hang frames, and airdodge angle.",
    ],
    "kStageCastDesc": [
        "Swap P1 or CPU fighters and costumes mid-match without CSS.",
        "Show inactive stage and fighter rows on Stage & Cast.",
        "Override dynamic stage hazards to Default, On, or Off.",
        "Cycle, freeze, or lock moving stage platforms to a preset.",
        "Set the Fountain of Dreams left platform to a fixed height.",
        "Set the Fountain of Dreams right platform to a fixed height.",
        "Force Peach vegetable pulls to a specific turnip face or item.",
        "Lock Peach F-Smash to Golf Club, Pan, or Racket.",
        "Keep Peach float available without needing to re-land.",
        "Force Luigi Green Missile to misfire Always, Never, or Default.",
        "Force Mr. Game & Watch Judge hammer to a fixed number (1-9).",
        "Lock Mr. Game & Watch Oil Panic bucket fill level.",
        "Hold Samus Charge Shot at Empty, Half, or Full charge.",
        "Lock Samus active beam mode to Plasma or Ice.",
        "Allow unlimited Samus aerial bombs without landing resets.",
        "Hold Mewtwo Shadow Ball at Empty, Half, or Full charge.",
        "Grant Mewtwo unlimited hover duration without landing resets.",
        "Hold Lucario stored Aura charges at 0, 1, or 2.",
        "Hold Lucario Aura Sphere at Empty or Full charge.",
        "Hold Wario Waft charge at Empty, Half, or Full.",
        "Hold Donkey Kong Giant Punch at Empty or Full charge.",
        "Hold Ivysaur Solarbeam / Synthesis charge at Empty, Half, or Full.",
        "Grant R.O.B. unlimited aerial Robo Burner boosts.",
        "Hold R.O.B. Gyro at Empty or Full spin charge.",
        "Lock R.O.B. Robo Beam laser charge to Uncharged, Normal, or Super.",
        "Lock Lucas Offense Up buff to Off or Charged.",
        "Hold Squirtle Water Gun at Empty or Full charge.",
        "Lock Sheik stored needle count to 0 or 6.",
        "Force King Dedede side special to Waddle Dee, Doo, or Gordo.",
        "Keep Snake Tranquilizer ammo stocked with unlimited shots.",
        "Allow Snake unlimited Cypher uses without landing resets.",
        "Grant Ganondorf unlimited aerial float duration.",
        "Force Ice Climbers Nana grab throws in a chosen direction.",
        "Show Wolf Flash angle lines, shorten ticks, and sweetspot ring.",
        "Configure Olimar pull pool, maturity, lineup, whistle, and presets.",
    ],
    "kControlsDesc": [
        "Hold to advance at normal speed.",
        "Works during Recording Playback in Frame Advance.",
        "Keep D-Pad Up as Taunt or disable it in Training Lab.",
        "Leave D-Pad Down normal or bind it to toggle Frame Advance.",
        "Bind D-Pad Left to load the quick savestate or turn Off.",
        "Hold D-Pad Right (0.2s) to save a quick savestate, or Off.",
        "Allow L+R+D-Pad Down to open the P+ Code Menu in Training.",
        "Switch live between Sidebar and Top Tabs layout.",
        "Jump straight into control when entering Training.",
        "Take over fighters live inside Brawl's local Replay Vault.",
        "Show read-only OSDs, Info, Ledgedash HUD, and PSA in Offline VS.",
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
        "Adjust transparency of the hitbox heatmap.",
        "Set how many active frames span each heatmap color band.",
        "Draw active grabboxes, tether lines, and item catch zones.",
        "Draw fighter ledge-grab boxes and stage snap pockets.",
        "Draw stage floor, wall, ceiling, and ledge collision geometry.",
        "Inspect live PSA move scripts and FSM timers (modding/debug).",
        "Configure live frame and physics stat rows for Player 1.",
        "Configure live frame and physics stat rows for the CPU.",
        "Show frame counters, scene info, and advantage debug text.",
    ],
    "kSceneVisDesc": [
        "Show or hide 3D character models for P1, CPU, or Both.",
        "Toggle rendering of the 3D stage background and geometry.",
        "Show or hide hit sparks, smoke, and visual particle effects.",
        "Show full Brawl HUD (On), top Timer Only (hides fighter plates), or Off.",
    ],
    "kComboTrainerDesc": [
        "Return the CPU to its anchor point when hitstun ends.",
        "Move the CPU to a random safe stage spot on each reset.",
        "Keep random combo resets on stage floor and platforms.",
        "Assign a random 0-99% CPU damage on every reset.",
        "Use CPU Damage or a custom percent when resets warp the CPU.",
        "Custom percent applied to the CPU on every reset.",
        "Fine-tune frames added to the post-hitstun reset window.",
    ],
    "kTechDesc": [
        "Choose how the CPU techs knockdowns (including To Center / To Ledge).",
        "Choose the CPU wakeup action (including roll To Center / To Ledge).",
        DESC_TECH_INVIS,
        DESC_TECH_DELAY,
        DESC_TECH_SOUND,
        "Simulate a mid-air press to test early or late tech lockouts.",
        "Min = shortest lockout between techs; Max = longest lockout.",
        DESC_TECH_DRIFT,
        "Configure random tech, wakeup, and missed-tech wait weights.",
    ],
    "kTechWeightsDesc": [
        "Weight for neutral tech in place (Random Tech).",
        "Weight for tech roll away (Random Tech).",
        "Weight for tech roll toward (Random Tech).",
        "Weight for missed-tech knockdown (Random Tech).",
        "Chance for the CPU to stay lying down before waking up.",
        "Weight for neutral getup (Random Getup).",
        "Weight for roll away wakeup (Random Getup).",
        "Weight for roll toward wakeup (Random Getup).",
        "Weight for getup attack (Random Getup).",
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
        "Open the frame-by-frame stick and button input editor.",
        "Press A twice to erase all recorded frames from this slot.",
        "Destination slot number for copying inputs.",
        "Duplicate the selected slot's inputs into the destination.",
        "Set random playback odds for recorded P1 slots.",
        "Set random playback odds for recorded CPU slots.",
    ],
    "kAlterDesc": [
        "Select which recorded frame of the slot to edit.",
        "Main control stick horizontal value (-80 to 80).",
        "Main control stick vertical value (-80 to 80).",
        "C-Stick horizontal value (-80 to 80).",
        "C-Stick vertical value (-80 to 80).",
        "Left analog trigger depth (0 to 150).",
        "Right analog trigger depth (0 to 150).",
        "Toggle Attack input.",
        "Toggle Special input.",
        "Toggle Jump input.",
        "Toggle Shield input.",
        "Toggle Smash flag.",
        "Toggle C-Stick flag.",
        "Toggle Up Taunt input.",
        "Toggle Side Taunt input.",
        "Toggle Down Taunt input.",
    ],
    "kSlotChancesDesc": [
        "Playback weight for Slot 1 when Random Slot is active.",
        "Playback weight for Slot 2 when Random Slot is active.",
        "Playback weight for Slot 3 when Random Slot is active.",
        "Playback weight for Slot 4 when Random Slot is active.",
        "Playback weight for Slot 5 when Random Slot is active.",
        "Playback weight for Slot 6 when Random Slot is active.",
        "Playback weight for Slot 7 when Random Slot is active.",
        "Playback weight for Slot 8 when Random Slot is active.",
        "Playback weight for Slot 9 when Random Slot is active.",
        "Playback weight for Slot 10 when Random Slot is active.",
        "Playback weight for Slot 11 when Random Slot is active.",
        "Playback weight for Slot 12 when Random Slot is active.",
    ],
    "kOverlaysDesc": [
        "Preset or Custom colors (lower rows override upper rows).",
        "Overlay color or sound while free to act.",
        "Overlay color or sound while in hitstun.",
        "Overlay color or sound during invincibility or intangibility.",
        "Overlay color or sound when actionable on ledge.",
        "Overlay color or sound after missing an aerial L-cancel.",
        "Overlay color or sound once aerial fastfall is available.",
        "Overlay color or sound during an aerial autocancel window.",
        "Overlay color or sound while crouching.",
        "Overlay color or sound while standing idle.",
        "Overlay color or sound while walking.",
        "Overlay color or sound during initial dash.",
        "Overlay color or sound while running.",
        "Overlay color or sound during a full hop.",
        "Overlay color or sound during a short hop.",
        "Overlay color or sound once a move reaches IASA frames.",
        "Overlay color or sound while in shieldstun.",
    ],
    "kInfoDesc": [
        "Fill all 8 info rows from a quick live stat preset.",
        "Choose Small, Medium, or Large text for this info panel.",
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
    "kThemeDesc": [
        "Choose the menu highlight color for the in-match Training Lab.",
        "Adjusts OSDs, Frame Meter, DI guides, Input Timing Bar, and Action Overlays.",
        "Background color preset for OSD notification cards.",
        "Adjust OSD card opacity from 0% (transparent) to 100% (solid).",
        "Background color preset for Info Display panels.",
        "Adjust Info Display opacity (adds drop shadow at low values).",
        "Dim peripheral HUD panels to 32% opacity whenever a fighter passes behind them.",
    ],
    "kReversalDesc": [
        "Choose On-Hit, On-Shield, On-Getup, or On-Ledge slots to edit.",
        "Primary Slot 1 reversal configured in CPU Counters, Tech, or Ledge.",
        DESC_REV_ACTION,
        DESC_REV_DELAY,
        DESC_REV_CHANCE,
        DESC_REV_ACTION,
        DESC_REV_DELAY,
        DESC_REV_CHANCE,
        DESC_REV_ACTION,
        DESC_REV_DELAY,
        DESC_REV_CHANCE,
        DESC_REV_ACTION,
        DESC_REV_DELAY,
        DESC_REV_CHANCE,
    ],
    "kCpuCountersDesc": [
        "Choose Off, Single, Custom Pool, Reversals, Per-Hit, or Adaptive.",
        "CPU reaction after grounded hitstun or knockdown.",
        "CPU reaction once airborne hitstun ends.",
        "CPU out-of-shield reaction after blocking a hit.",
        "Counter on First Gap or hold shield through a Full Move.",
        "Actionable frames before CPU counters or ledge getups fire.",
        "Edit Ground, Air, or Shield Custom Counter Pool moves.",
        "Customize unique CPU counter actions for individual combo hits.",
        "Configure weighted multi-slot reversals with per-slot delays.",
        "Track P1 habits with live HUD, or also bias CPU counters.",
        "Automatically L-cancel CPU aerial attacks before landing.",
        "Aerial and fastfall timing for CPU SHFFL and FFL actions.",
    ],
    "kCounterPoolDesc": [
        "Choose Ground, Air, or Shield Custom Counter Pool to edit.",
        "Shows if this pool is active; press A to enable for this trigger.",
        "Restore the default moves for this counter pool.",
        "Clear all moves in this counter pool.",
        "Include a no-counter wait chance in this Custom Counter Pool.",
    ] + ["Toggle this move in the active Custom Counter Pool."] * 58 + [
        "Include a no-counter wait chance in this Custom Counter Pool.",
    ] + ["Toggle this move in the active Custom Counter Pool."] * 34 + [
        "Include a no-counter wait chance in this Custom Counter Pool.",
    ] + ["Toggle this move in the active Custom Counter Pool."] * 48,
    "kOlimarDesc": [
        "Use D-pad for live B+D-Pad plucking or instant lineup presets.",
        "Allow Red Pikmin in Olimar's random Neutral-B pluck pool.",
        "Allow Yellow Pikmin in Olimar's random Neutral-B pluck pool.",
        "Allow Blue Pikmin in Olimar's random Neutral-B pluck pool.",
        "Allow White Pikmin in Olimar's random Neutral-B pluck pool.",
        "Allow Purple Pikmin in Olimar's random Neutral-B pluck pool.",
        "Force Down-B whistle and Put Lead Pikmin First to pick this color.",
        "Immediately move the selected color to lead (or cycle if Default).",
        "Set maturity lock for all 5 Pikmin colors at once.",
        "Lock Red Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Yellow Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Blue Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock White Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Purple Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Starting Pikmin in Slot 1 (lead) on match start and respawn.",
        "Starting Pikmin in Slot 2 on match start and respawn.",
        "Starting Pikmin in Slot 3 on match start and respawn.",
        "Starting Pikmin in Slot 4 on match start and respawn.",
        "Lineup preset spawned by pressing D-Pad Up in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Down in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Left in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Right in Presets mode.",
    ],
    "kRailDesc": [
        "Frame advance, P1 damage, speed, camera, and move staling.",
        "CPU damage, DI, SDI, tech habits, counters, shield, and recovery.",
        "Record, edit, loop, mirror, and export multi-slot inputs.",
        "Display presets, Frame Meter, hitboxes, DI Display, and Overlays & Bars.",
        "Toggle on-screen frame data cards, CPU OSD filter, and tech callouts.",
        "Fighter swap, active stage options, and character mechanics.",
        "Frame advance keys, D-pad shortcuts, menu style, and Replay Takeover.",
        "Press A twice to reset all Training Lab settings to defaults.",
        DESC_TRAINING_MENU,
        DESC_EXIT_CSS,
        DESC_CREDITS,
    ],
    "kCuratedDesc": [
        # 0..3: BTT sidebar categories
        "Mode, camera, restart, fighter swap, and More Setup.",
        "Display presets, Frame Meter, Input Viewer, hitboxes, and Overlays & Bars.",
        "OSD position, Max OSDs, and solo OSDs (shared).",
        "Menu theme, layout, D-Pad Up, and Infinite frame controls.",
        # 4: Reset BTT Settings
        "Reset BTT mode, camera, stage, and visuals (keeps Lab & PBs).",
        # 5..7: BTT Tab 0 custom rows
        "Timed 30s/60s chases PBs; Infinite unlocks speed & frame tools.",
        "Targets frames P1 and targets; Follow P1 uses solo 1P camera.",
        "Reset targets, timer, and P1 spawn immediately (or press Z).",
        # 8: BTT Fighter Swap warning
        "Warning: Swapping characters resets your current BTT run.",
        # 9..10: Display Preset & Models & Stage
        "Quickly switch between Default, Hitboxes (models/FX off), and Environment.",
        "Toggle fighter models, stage model, effects, and match HUD.",
        # 11..13: Shared Visuals (2P), OSDs (scoped), Prefs (general)
        "Display presets, Frame Meter, hitboxes, Overlays & Bars, and Models & Stage.",
        "OSD position, Max OSDs, and individual popup cards for this mode.",
        "Menu theme, layout style, safe D-Pad bindings, and frame controls.",
        # 14..18: Drill Tab-0 category descs
        "Practice mode, ledge side, ledgegrab limit, swap, and More Setup.",
        "Practice mode, target zone, fighter swap, and More Setup.",
        "Practice mode, practice dummy, fighter swap, and More Setup.",
        "Practice mode, practice dummy, Float/DJC swap, and More Setup.",
        "Practice mode, attack type, cadence, pacing, swap, and More Setup.",
        # 19..21: Scenario Tab-0 category descs (Combo, Techchase, Edgeguard)
        "Combo escape, DI, tech, reset rules, CPU setup, and swap.",
        "Techchase setup, position, escape, DI, Tech Options, and swap.",
        "Edgeguard launch, distance, recovery mixup, and More Setup.",
        # 22..24: Reset descs (Drill, Scenario, Fighter Swap generic)
        "Reset drill options, stage, and visuals (keeps Lab & PBs).",
        "Reset scenario options, stage, and visuals (keeps Lab & PBs).",
        "Warning: Swapping characters resets your current run.",
        # 25..29: Synthetic row descs
        "Reset positions and current rep streak immediately (or press Z).",
        "Still stands at spacing; Pace walks between projectile shots.",
        "Auto-reset, jitter, stage hazards, platforms, Game Speed, and Frame Advance.",
        "CPU options: DI, counters, tech weights, recovery, and ledge.",
        "Stage hazards, platforms, character RNG, and mechanics.",
        # 30..31: Tab-0 category descs (SDI Training, Ledgetech)
        "Classic P+ SDI drills, pass window, CPU swap, and More Setup.",
        "Below-ledge edgeguards, offstage spikes, CPU swing, and swap.",
        # 32..38: Synthetic row descs for SDI / Ledgetech
        "Scale setup timing, percents, and grading strictness.",
        "Pick a classic P+ SDI matchup or Custom for your current CPU.",
        "Direct fires U-Smash; D-Air Confirm chains D-Air into U-Smash.",
        "Below-Ledge drills edgeguards; Offstage Spike drills walltech.",
        "Pick a classic edgeguard matchup or Custom for any attack.",
        "Pick a classic offstage spike or Custom D-Air setup.",
        "Hot-swap the CPU fighter to this preset's matchup opponent.",
        # 39..43: Tab-0 category descs (Slide-Off, CC, Shield Drop, OoS, Grab)
        "Classic platform slide-off setups, CPU swap, and More Setup.",
        "Crouch Cancelling poke presets, P1 %, CPU swap, and More Setup.",
        "Platform choice, shield-drop pressure, spacing, and More Setup.",
        "Offense OoS pools, Defense late SHFFL/getup pressure, and More Setup.",
        "Mash breakout speed, throw DI grading, mixups, and More Setup.",
        # 44..49: Synthetic row descs for Slide-Off, CC, Grab
        "Pick a classic under-platform U-Air setup or Custom.",
        "Pick a classic P+ poke matchup or Custom for your current CPU.",
        "Choose which grounded poke the CPU uses, or Mix both.",
        "Set starting P1 damage % for crouch cancelling.",
        "Target throw DI direction (Auto grades Survival or Combo DI).",
        "Control pre-throw pummel count and hold delay mixups.",
        # 50: Tab-0 category desc for Footstool
        "Practice mode, quick reset, fighter swap, and More Setup.",
        # 51..53: Mode-tailored More Setup / CPU & Lab Setup / Tech Options descs
        "Stage hazards, platforms, Game Speed, and Frame Advance.",
        "Auto-reset, side, jitter, CPU/stage setup, camera, staling, and speed.",
        "Auto-reset, side, jitter, reaction timer, tech cues, drift, and weights.",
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
    ("kSceneVisDesc", "P_SCENE_VIS"),
    ("kComboTrainerDesc", "P_COMBO_TRAINER"),
    ("kTechDesc", "P_TECH"),
    ("kAdvCounterDesc", "P_ADVANCED_COUNTER"),
    ("kSlotsDesc", "P_SLOTS"),
    ("kAlterDesc", "P_ALTER_INPUTS"),
    ("kSlotChancesDesc", "P_HMN_CHANCES"),
    ("kSlotChancesDesc", "P_CPU_CHANCES"),
    ("kOverlaysDesc", "P_HMN_OVERLAYS"),
    ("kOverlaysDesc", "P_CPU_OVERLAYS"),
    ("kInfoDesc", "P_HMN_INFO"),
    ("kInfoDesc", "P_CPU_INFO"),
    ("kFighterSwapDesc", "P_FIGHTER_SWAP"),
    ("kThemeDesc", "P_THEME"),
    ("kReversalDesc", "P_REVERSALS"),
    ("kCpuCountersDesc", "P_CPU_COUNTERS"),
    ("kCounterPoolDesc", "P_COUNTER_POOL"),
    ("kOlimarDesc", "P_OLIMAR"),
    ("kOsdIndividualDesc", "P_OSD_INDIVIDUAL"),
    ("kTechWeightsDesc", "P_TECH_WEIGHTS"),
    ("kComboMetersDesc", "P_COMBO_METERS"),
    ("kHudOverlaysDesc", "P_HUD_OVERLAYS"),
    ("kResetDataDesc", "P_RESET_DATA"),
    ("kRailDesc", "P_COUNT (Category Rail entries)"),
    ("kCuratedDesc", "P_COUNT + 1 (Curated mode descriptions)"),
]


# Canonical NUL-separated string tables scraped directly from extra sources
# (single source of truth; order matches ExtraStrTable in extra/menu_descriptions.h).
EXTRA_STR_TABLES = [
    ("kExtraStrCurStrings", "src/extra/btt_menu.cpp", "kCurStrings"),
    ("kExtraStrDrillLive", "src/extra/drill_hud.cpp", "kLiveStr"),
    ("kExtraStrDrillMsg", "src/extra/drill_hud_core.h", "kMsg"),
    ("kExtraStrHudCpu", "src/extra/hud_draw.cpp", "kCpuLbl"),
    ("kExtraStrHudHints", "src/extra/hud_draw.cpp", "kHints"),
    ("kExtraStrSummaries", "src/extra/menu_summaries.cpp", "kSumStr"),
    ("kExtraStrInfoFmts", "src/main/ui/info_display.cpp", "kFmts"),
    ("kExtraStrScenTips", "src/extra/scenario_presets_core.inl", "kTips"),
    ("kExtraStrScenPlate", "src/extra/scenario_presets_core.inl", "kPlateStr"),
    ("kExtraStrRosterNames", "src/extra/fighter_swap.cpp", "kRosterNames"),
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
    return inc


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    out_path = root / "build" / "gen" / "menu_descriptions_data.inc"
    inc = generate_inc(root)
    return check_or_write(
        [(out_path, inc)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_menu_descriptions.py",
        ok_msg="menu_descriptions: up to date",
        wrote_msg=f"wrote {out_path} ({len(inc)} bytes)",
    )


if __name__ == "__main__":
    sys.exit(main())
