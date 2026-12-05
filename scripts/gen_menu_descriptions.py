#!/usr/bin/env python3
"""Generate Canonical Huffman + LZSS compressed build/gen/menu_descriptions_data.inc.

Usage:
  python scripts/gen_menu_descriptions.py          # regenerate build/gen/menu_descriptions_data.inc
  python scripts/gen_menu_descriptions.py --check  # verify file is up to date
"""
import pathlib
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
DESC_REV_DELAY = "Actionable frame delay before the Slot 2 reversal fires."
DESC_REV_CHANCE = "Probability weight for Slot 2 versus primary Slot 1."
DESC_TECH_INVIS = "Hide models during techs, or Flash on the distinguishable frame."
DESC_TECH_DELAY = "Frames after the distinguishable tech frame before hiding model."
DESC_TECH_SOUND = "Play a sound cue when the CPU commits to a tech option."
DESC_TECH_DRIFT = "Drift horizontally in tumble before landing to mix up spacing."
DESC_RESET_TARGET = "Reset P1 + CPU, CPU Only, or load your saved quick savestate."

TABLES = {
    "kGeneralDesc": [
        "Freeze gameplay and step one frame per advance press.",
        "Set P1 damage (Left/Right) or press A to reset to 0%.",
        "Keep Player 1 locked at the chosen damage percentage.",
        "Add up to this much random P1 damage on each savestate load.",
        DESC_INFINITE_SHIELD,
        "Run match gameplay at full speed or slow-motion ratios.",
        "Switch between normal match camera, zoomed, or fixed view.",
        "Toggle P+ stale-move queue tracking for attack damage.",
        "Configure frame advance, D-pad bindings, and menu layout.",
        "Restore all Training Lab settings to default values.",
        DESC_TRAINING_MENU,
        DESC_CREDITS,
        DESC_EXIT_CSS,
    ],
    "kScenariosDesc": [
        "Load a P+ practice scenario with auto-resetting positions.",
        "Auto-reset fighters when the drill completes.",
        "Right, Left, or Random spawn side.",
        "CPU escape action during the post-hitstun Combo Lab reset window.",
        "Edit the Air Custom Counter Pool used when Combo Lab escapes.",
        "Wait this long after hitstun ends before warping (hits cancel timer).",
        "Set how the CPU angles survival, combo, or custom DI (Trajectory DI).",
        "Choose how the CPU techs knockdowns (or Random weights).",
        DESC_RESET_TARGET,
        "Start Techchase via Tumble Drop or Free Hit.",
        "Ground or Platform 1-4 (D-Pad Up/Down steps).",
        "Flashes the CPU when they become actionable instead of escaping.",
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
        "P+ AI recovery profile (Mixed/Low/High/Direct).",
        "Reset Edgeguard on safe onstage landing or on ledge grab.",
        "Switch between Shield Pressure Offense and Out-of-Shield Defense.",
        "CPU Out-of-Shield punish option (including Custom Pool).",
        "Edit the Shield Custom Counter Pool used for CPU OoS counters.",
        "CPU attack to block and punish Out of Shield.",
        "Start P1 on Revival Platform or Instant Drop.",
        "Hold Active freezes hitbox at ledge, or Timed.",
        "Offstage spawn position for Ledgetech.",
        "P1 double jump available or spent.",
        "CPU edgeguard attack for Ledgetech.",
        "Left, Right, Top, or Random platform (Up cycles).",
        "Active CPU shield pressure below platform, or Off.",
        "CPU spacing below Shield Drop platform.",
        "Shield Drop CPU facing toward or away.",
        "Start P1 Knocked Down, Tumbling, or Standing on platform.",
        "Under-platform aerial or on-platform F-Tilt.",
        "Hold (Mash Out), Throw DI, or Stand for Grab Defense.",
        "Random 0-79% or Current P1 % on Grab resets.",
        "Auto (best for CPU fighter) or specific multi-hit move.",
        "Warp fighters back to the active scenario start.",
        "Reset this scenario's options and OSD overrides (keeps Lab and PBs).",
        "L + D-Pad Up or menu: switch Free, 10-Rep, and 20-Rep practice.",
        "Powershield CPU attack: Neutral B projectile or physical jab.",
        "Short-hop projectile height (Low, Mid, High, Ground, or Random).",
        "Delay between Powershield CPU attacks (Slow to Random).",
        "Which ledge Ledgedash snaps onto (D-Pad Right flips side).",
        "Auto-snap P1 back to ledge after each ledgedash or SD.",
        "Enforce P+ 5-grab ledgegrab limit or grant unlimited refresh.",
        "CPU target for L-Cancel hitlag practice (Off to Moving).",
        "CPU target for Float/Hover/DJC aerials (Off to Moving).",
        "Show the GX Wavedash Target Zone ribbon and streak tracker.",
        "Hitstun auto-reset, recovery looping, and 3D meters.",
        "Launch the P+ Float / Hover & DJC character drill.",
        "Reset this drill's options and OSD overrides (keeps Lab and PBs).",
        "Exit the active practice drill and return to Training Lab.",
    ],
    "kCpuDesc": [
        "Set CPU damage (Left/Right) or press A to reset to 0%.",
        "Hold the CPU at its configured damage after every hit.",
        "Add up to this much random CPU damage on each savestate load.",
        "Use Training Lab AI controls or Brawl's native Training CPU.",
        "Set what the CPU does while standing free in neutral.",
        "Configure CPU DI (Trajectory DI), hitlag SDI, and ASDI.",
        "Configure ground/air/shield counters, reversals, and SHFFL.",
        "Configure tech rolls, getups, traps, and tech invisibility.",
        "Configure CPU shield regen, tilt, no-knockback, and mash.",
        "Select native Game AI, P+ AI offstage recovery, or Off.",
        "Choose how the CPU gets up after grabbing a stage ledge.",
        "Reposition the CPU fighter directly on stage with your stick.",
        "Hold the CPU frozen in place without advancing its state.",
        "Route another controller port directly into the CPU fighter.",
    ],
    "kRecordingDesc": [
        "Save a starting savestate to unlock input recording, playback, and 6 slots.",
        "Set Player 1 to Off, Record, Playback, or Re-Record inputs.",
        "Choose which P1 input slot records or plays back (or Random).",
        "Control, record, or play back input slots on the CPU fighter.",
        "Choose which CPU input slot records or plays back (or Random).",
        "Restart saved positions and playback automatically when done.",
        "Restore saved positions after playback ends or CPU counters.",
        "Inspect, edit, copy, delete, or weight saved recording slots.",
        "Configure mirrored playback, counters, start options, and SD export.",
    ],
    "kDisplayDesc": [
        "Show live dual-fighter frame strip and choose who sits on top.",
        "Show live multi-controller sticks, triggers, and buttons.",
        "Actions maps remapped controls to GCC; Raw Pad shows physical inputs.",
        "Show button letters inside shapes, or Off for shape and color only.",
        "Show Brawl's top-left combo hit counter (default On in Combo Lab).",
        "Draw active attack hitboxes and hurtboxes on P1, CPU, or Both.",
        "Color active hitboxes by property or priority ID.",
        "Draw real-time launch arc, Trajectory DI, Smash DI, and ASDI vectors.",
        "Preview preset DI angles on the live DI compass and arc.",
        "Configure hitbox heatmaps, grab/tether boxes, and stage collision.",
        "Configure P1/CPU state overlays, floating meters, and ledgedash HUD.",
        "Customize Menu Accent, OSD, and Info Display colors and opacity.",
        "Info Displays, PSA Debugger, Debug Overlay, HUD, and model toggles.",
    ],
    "kOsdDesc": [
        "Apply a competitive OSD bundle or load a saved Custom slot.",
        "Choose which Custom slot (1-3) receives your saved OSD layout.",
        "Save all current OSD toggle states into the selected Custom slot.",
        "Choose where OSDs stack (Sides uses left/right edges in 1v1).",
        "Limit how many notifications display at once per player.",
        "3D timing bar above fighters (independent of text OSD toggles).",
        "Show a native sparkle cue on Perfect Wavedash or Short Hop.",
        "Choose the visual particle style for Tech Sparkle cues.",
        "Auto-show relevant OSDs in dedicated drills without changing Lab OSDs.",
        "Toggle individual frame data and technique OSD readouts.",
    ],
    "kOsdIndividualDesc": [
        "Show wavedash timing, airdodge angle, and short/full hop.",
        "Report L-cancel frame timing, misses, and session success rate.",
        "Report ledge hang, GALINT (ledge intangibility), and 5-grab limit.",
        "Display the first frame you act Out of Shield (OoS).",
        "Display measured frame advantage on shield after hitting shield.",
        "Display measured frame advantage after landing a clean hit.",
        "Allow extra idle frames when measuring frame advantage.",
        "Report successful, slow, or missed dashback turnarounds.",
        "Show powershield timing or how early a missed press occurred.",
        "Report how quickly you act after landing lag or autocancels.",
        "Show frame timing for aerials, specials, and double jumps.",
        "Show how soon you acted after leaving hitstun or tumble.",
        "Report timing frames for jump-canceled grabs and up-smashes.",
        "Show how many frames after apex you triggered a fastfall.",
        "Show timing for boost grabs and Dash-Attack Canceled U-Smash.",
        "Count smash DI shifts completed during each hitlag window.",
        "Alert when an early tech press triggers the tech lockout timer.",
        "Show hit count and total damage when a true combo finishes.",
        "Display grab breakout timer and mash rate per frame.",
        "Display timing frames for glide tosses and aerial item throws.",
        "Post on-screen callouts for 44-fighter P+ signature techs.",
        "Report Reverse Aerial Rush turn speed, B-Air delay, and momentum.",
        "Report Frame-5 B-Reverse, Wavebounce momentum flips, and timing.",
    ],
    "kRecManageDesc": [
        "Flip playback left/right (locks P1/CPU mode and slot rows).",
        "Set when the CPU switches from playback back to counter AI.",
        "Hold playback frozen on restore until any live controller input.",
        "Let P1 or CPU interrupt playback by pressing controller inputs.",
        "Wait to begin recording until the first non-neutral input.",
        "Overwrite the saved recording positions with current states.",
        "Trim frames before the current playback frame and re-save start.",
        "Press A twice to clear saved positions and recording slots.",
        "Save the current setup and recorded input slots to the SD card.",
    ],
    "kCollisionDesc": [
        "Accumulate persistent attack coverage overlays across frames.",
        "Draw the outer reach bounding box around the hitbox heatmap.",
        "Adjust transparency of the accumulated hitbox heatmap overlay.",
        "Set how many active frames span each heatmap color band.",
        "Visualize active grabboxes, tether lines, and item catch zones.",
        "Draw character-accurate 3D ledge-grab boxes and stage snap pockets.",
        "Draw stage floor, wall, ceiling, and ledge collision geometry.",
    ],
    "kHudOverlaysDesc": [
        "Color-code P1 fighter states (lower rows override upper rows).",
        "Color-code CPU fighter states (lower rows override upper rows).",
        "Choose which 3D floating state meters render above fighters.",
        "Show ledgedash timeline bar and GALINT (ledge intangibility) readout.",
        "Show read-only OSDs, Info, Ledgedash HUD, and PSA in Offline VS.",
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
        "Lock R.O.B. Robo Beam laser charge to Uncharged, Normal, Super.",
        "Lock Lucas Offense Up buff to Off or Charged.",
        "Hold Squirtle Water Gun at Empty or Full charge.",
        "Lock Sheik stored needle count to 0 or 6.",
        "Force King Dedede side special to Waddle Dee, Doo, or Gordo.",
        "Keep Snake Tranquilizer ammo stocked with unlimited shots.",
        "Allow Snake unlimited Cypher uses without landing resets.",
        "Grant Ganondorf unlimited aerial float duration.",
        "Force Ice Climbers Nana grab throws in a chosen direction.",
        "Show Wolf Flash 3D angle lines, shorten ticks, and sweetspot ring.",
        "Configure Olimar pull pool, maturity, lineup, whistle, and presets.",
    ],
    "kControlsDesc": [
        "Choose the button that steps one frame during Frame Advance.",
        "Frames to hold Advance or Rewind before repeating continuously.",
        "Step back a frame (needs Frame Advance + Recording Playback).",
        "Keep D-Pad Up as Taunt or disable it during Training Lab.",
        "Leave D-Pad Down normal or bind it to toggle Frame Advance.",
        "Bind D-Pad Left to load the quick savestate or disable it.",
        "Hold D-Pad Right (0.2s) to save a quick savestate, or Off.",
        "Allow L+R+D-Pad Down to open the P+ Code Menu in Training.",
        "Switch live between Sidebar and Top Tabs layout.",
        "Reset Lab settings, Personal Bests, or all P+TMM data safely.",
    ],
    "kResetDataDesc": [
        "Reset all Lab, CPU, Display, OSD, and Controls settings (keeps PBs & recordings).",
        "Clear all per-character drill and scenario Personal Bests (keeps settings & recordings).",
        "Reset both settings and Personal Bests (exported SD recordings stay safe).",
    ],
    "kDebugDesc": [
        "Configure live frame and physics telemetry rows for Player 1.",
        "Configure live frame and physics telemetry rows for the CPU.",
        "For modding/debugging (not normal training): PSA threads & FSM.",
        "Show frame counters, scene info, and advantage debug text.",
        "Show or hide Brawl's match timer, damage percents, and tags.",
        "Show or hide 3D character models for P1, CPU, or Both.",
        "Toggle rendering of the 3D stage background and geometry.",
        "Show or hide hit sparks, smoke, and visual particle effects.",
    ],
    "kComboTrainerDesc": [
        "Enable automatic combo reset tracking and recovery looping.",
        "Return the CPU to its anchor point when hitstun ends.",
        DESC_RESET_TARGET,
        "Wait this long after hitstun ends before warping (hits cancel timer).",
        "CPU escape action during the post-hitstun Combo Lab reset window.",
        "Open Trajectory DI, Custom 2D DI Angle, Smash DI, and ASDI options.",
        "Move the CPU to a random safe stage spot on each reset.",
        "Constrain random combo resets to grounded floor and platforms.",
        "Assign a random 0-99% CPU damage value on every reset.",
        "Use CPU Damage or a custom percentage when resets warp the CPU.",
        "Set the custom damage applied to the CPU on every reset.",
        "Fine-tune frames added to the post-hitstun reset window.",
        "Loop offstage CPU spawns with P+ AI for edgeguard drills.",
        "Bias P+ AI offstage recovery mixups (Mixed, Low, High, Direct).",
    ],
    "kComboMetersDesc": [
        "Show remaining hitlag freeze frames above the fighter.",
        "Show remaining hitstun frames as a 3D meter during combos.",
        "Show remaining shieldstun frames above a shielding fighter.",
        "Render the 3D directional influence vector ring during hitlag.",
        "Highlight remaining frames until interruptible action opens.",
        "Show remaining ledge invincibility frames above the fighter.",
        "Show remaining dodge, respawn, or move invincibility frames.",
    ],
    "kTechDesc": [
        "Choose how the CPU techs knockdowns (or Random weights).",
        "Choose the CPU wakeup action after a missed tech.",
        DESC_TECH_INVIS,
        DESC_TECH_DELAY,
        DESC_TECH_SOUND,
        "Simulate a bad mid-air press to test early/late tech lockouts.",
        "Choose early or late timing inside the valid CPU tech window.",
        DESC_TECH_DRIFT,
        "Configure random tech, wakeup, and missed-tech wait weights.",
    ],
    "kTechWeightsDesc": [
        "Weight for neutral tech in place when Tech is set to Random.",
        "Weight for tech roll away when Tech is set to Random.",
        "Weight for tech roll toward when Tech is set to Random.",
        "Weight for missed tech knockdown when Tech is set to Random.",
        "Chance for the CPU to stay lying down before waking up.",
        "Weight for neutral getup when Getup is set to Random.",
        "Weight for roll away wakeup when Getup is set to Random.",
        "Weight for roll toward wakeup when Getup is set to Random.",
        "Weight for getup attack when Getup is set to Random.",
    ],
    "kAdvCounterDesc": [
        "Select which hit number in a combo (1-10) to customize.",
        "Use Default counter, turn Off, or set Custom actions here.",
        "Custom grounded counter action for the selected hit index.",
        "Custom airborne counter action for the selected hit index.",
        "Custom out-of-shield counter action for the selected hit.",
        "Actionable frame delay before the custom grounded counter.",
        "Actionable frame delay before the custom airborne counter.",
        "Actionable frame delay before the custom shield counter.",
    ],
    "kSlotsDesc": [
        "Choose whether to manage Player 1 or CPU recording slots.",
        "Select which recording slot (1-6) to inspect or modify.",
        "Open the frame-by-frame stick and button input editor.",
        "Press A twice to erase all recorded frames from this slot.",
        "Select the destination slot number for copying inputs.",
        "Duplicate the selected slot's inputs into the destination.",
        "Set random playback weights and bonus damage for P1 slots.",
        "Set random playback weights and bonus damage for CPU slots.",
    ],
    "kAlterDesc": [
        "Select which recorded frame of the slot to edit.",
        "Set main control stick horizontal value (-80 to 80).",
        "Set main control stick vertical value (-80 to 80).",
        "Set C-Stick horizontal value (-80 to 80) for this frame.",
        "Set C-Stick vertical value (-80 to 80) for this frame.",
        "Set left analog trigger depth (0 to 150) for this frame.",
        "Set right analog trigger depth (0 to 150) for this frame.",
        "Toggle the Attack button input on this recorded frame.",
        "Toggle the Special button input on this recorded frame.",
        "Toggle the Jump button input on this recorded frame.",
        "Toggle the Shield button input on this recorded frame.",
        "Toggle the Smash flag on this recorded frame.",
        "Toggle the C-Stick button flag on this recorded frame.",
        "Toggle Up Taunt input on this recorded frame.",
        "Toggle Side Taunt input on this recorded frame.",
        "Toggle Down Taunt input on this recorded frame.",
    ],
    "kSlotChancesDesc": [
        "Selection weight for Slot 1 during random slot playback.",
        "Selection weight for Slot 2 during random slot playback.",
        "Selection weight for Slot 3 during random slot playback.",
        "Selection weight for Slot 4 during random slot playback.",
        "Selection weight for Slot 5 during random slot playback.",
        "Selection weight for Slot 6 during random slot playback.",
        "Selection weight for Slot 7 during random slot playback.",
        "Selection weight for Slot 8 during random slot playback.",
        "Selection weight for Slot 9 during random slot playback.",
        "Selection weight for Slot 10 during random slot playback.",
        "Selection weight for Slot 11 during random slot playback.",
        "Selection weight for Slot 12 during random slot playback.",
        "Add up to this much random damage on each restore or load.",
    ],
    "kOverlaysDesc": [
        "Preset or Custom colors (lower rows override upper rows).",
        "Overlay color or cue while the fighter is free to act.",
        "Overlay color or cue while the fighter is in hitstun.",
        "Overlay color or cue during invincibility or intangibility.",
        "Overlay color or cue when actionable while hanging on ledge.",
        "Overlay color or cue after missing an aerial L-cancel.",
        "Overlay color or cue once aerial fastfall becomes available.",
        "Overlay color or cue during an aerial autocancel window.",
        "Overlay color or cue while the fighter is crouching.",
        "Overlay color or cue while standing idle.",
        "Overlay color or cue while walking on the ground.",
        "Overlay color or cue during the initial dash animation.",
        "Overlay color or cue while running across the stage.",
        "Overlay color or cue during a full-hop jump arc.",
        "Overlay color or cue during a short-hop jump arc.",
        "Overlay color or cue once a move reaches its IASA frames.",
        "Overlay color or cue while locked in shieldstun.",
    ],
    "kInfoDesc": [
        "Fill all 8 info rows from a quick telemetry preset.",
        "Choose Small, Medium, or Large text for this info panel.",
        "Pick the live frame or physics readout shown in Row 1.",
        "Pick the live frame or physics readout shown in Row 2.",
        "Pick the live frame or physics readout shown in Row 3.",
        "Pick the live frame or physics readout shown in Row 4.",
        "Pick the live frame or physics readout shown in Row 5.",
        "Pick the live frame or physics readout shown in Row 6.",
        "Pick the live frame or physics readout shown in Row 7.",
        "Pick the live frame or physics readout shown in Row 8.",
    ],
    "kLedgedashDesc": [
        "Show the frame-by-frame ledgedash timing bar after ledge drops.",
        "Set how many frame cells the ledgedash timeline displays.",
        "Color grounded actionable invulnerable frames on the bar.",
        "Display numeric GALINT (ledge intangibility), ledge hang, and angle.",
    ],
    "kFighterSwapDesc": [
        "Select a new character to load into Player 1 mid-match.",
        "Select the costume color index for the swapped Player 1.",
        "Select a new character to load into the CPU mid-match.",
        "Select the costume color index for the swapped CPU.",
        "Reload the chosen fighters in place without leaving the match.",
    ],
    "kThemeDesc": [
        "Choose the background color preset for OSD notification cards.",
        "Adjust OSD card opacity from transparent (0%) to solid (100%).",
        "Choose the chrome accent palette for the in-match Training Lab.",
        "Choose the background color preset for Info Display panels.",
        "Adjust Info Display opacity with drop shadow at low values.",
        "Adjusts OSD, Frame Meter, Ledgedash, and HUD colors for colorblindness.",
    ],
    "kReversalDesc": [
        "Enable weighted multi-slot reversals across all four triggers.",
        "Choose On-Hit, On-Shield, On-Getup, or On-Ledge slots to edit.",
        "Primary Slot 1 reversal configured in CPU Counters / Tech / Ledge.",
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
    "kCpuDiDesc": [
        "Set how the CPU angles survival, combo, or custom DI (Trajectory DI).",
        "Tilt C-Stick to aim DI live, or press A for Control Stick aim.",
        "Set how many smash DI shifts the CPU inputs during hitlag.",
        "Choose the direction for CPU hitlag smash DI inputs.",
        "Alternate stick angles each hitlag frame for faster CPU SDI.",
        "Stick direction held at hitlag end for Automatic Smash DI (ASDI).",
    ],
    "kCpuCountersDesc": [
        "Choose Off, Single, Custom Pool, Reversals, Per-Hit, or Adaptive.",
        "Choose the CPU reaction after grounded hitstun or knockdown.",
        "Choose the CPU reaction once airborne hitstun ends.",
        "Choose the CPU out-of-shield reaction after blocking a hit.",
        "Counter on First Gap or hold shield through a Full Move.",
        "Actionable frames before CPU counters or ledge getups fire.",
        "Edit Ground/Air/Shield pool moves (select Custom Pool in Counter Mode).",
        "Customize unique CPU counter actions for individual combo hits.",
        "Configure weighted multi-slot reversals with per-slot delays.",
        "Track P1 habits with live HUD, or also bias CPU counter options.",
        "Automatically L-cancel CPU aerial attacks before landing.",
        "Set aerial and fastfall timing for CPU SHFFL and FFL actions.",
    ],
    "kCpuDefenseDesc": [
        DESC_INFINITE_SHIELD,
        "Set the target shield health held by CPU Infinite Shield (60 max).",
        "Angle the CPU's shield bubble while shielding.",
        "Prevent hits from launching the CPU (locks CPU damage to 0%).",
        "Set how fast the CPU mashes inputs to break out of grabs.",
        "Choose whether grab breaks leave the CPU grounded or airborne.",
        "Set CPU mash rate to escape bury, freeze, sleep, and status traps.",
    ],
    "kCounterPoolDesc": [
        "Choose Ground, Air, or Shield Custom Counter Pool to edit.",
        "Shows if this pool is active; press A to enable for this trigger.",
        "Restore the curated default moves for this counter pool.",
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
        "Force Down-B whistle and Move Lead Now to place this color first.",
        "Immediately move the selected color to lead (or cycle if Default).",
        "Set maturity lock for all 5 Pikmin colors at once.",
        "Lock Red Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Yellow Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Blue Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock White Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Lock Purple Pikmin maturity to Default, Leaf, Bud, or Flower.",
        "Set starting Pikmin in Slot 1 (lead) on match start and respawn.",
        "Set starting Pikmin in Slot 2 on match start and respawn.",
        "Set starting Pikmin in Slot 3 on match start and respawn.",
        "Set starting Pikmin in Slot 4 on match start and respawn.",
        "Lineup preset spawned by pressing D-Pad Up in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Down in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Left in Presets mode.",
        "Lineup preset spawned by pressing D-Pad Right in Presets mode.",
    ],
    "kRailDesc": [
        "Frame advance, Player 1 damage, speed, camera, and controls.",
        "One-click P+ practice presets and Combo Trainer settings.",
        "CPU damage, DI, SDI, tech habits, counters, and recovery AI.",
        "Record, edit, loop, mirror, and export multi-slot inputs.",
        "Hitboxes, heatmaps, DI vectors, overlays, and info panels.",
        "Toggle on-screen frame data and technique notifications.",
        "Fighter swap, active stage options, and character mechanics.",
        "Press A twice to reset all Training Lab settings to defaults.",
        DESC_TRAINING_MENU,
        DESC_EXIT_CSS,
        DESC_CREDITS,
    ],
    "kCuratedDesc": [
        # 0..3: BTT sidebar categories
        "Mode, camera, restart, fighter swap, stage, and Infinite tools.",
        "Display presets, solo P1 aids, hitboxes, overlays, and scene.",
        "OSD position, timing bar, sparkle, and solo OSDs (shared).",
        "Menu theme, layout, D-Pad Up, and Infinite frame controls.",
        # 4: Reset BTT Settings
        "Reset BTT mode, camera, stage, and visuals (keeps Lab & PBs).",
        # 5..7: BTT Tab 0 custom rows
        "Timed 30s/60s chases PBs; Infinite unlocks speed & frame tools.",
        "Targets frames P1 and targets; Follow P1 uses solo 1P camera.",
        "Reset targets, timer, and P1 spawn immediately (or press Z).",
        # 8: BTT Fighter Swap warning
        "Warning: Swapping characters resets your current BTT run.",
        # 9..10: Display Preset & Scene Visibility
        "Visual presets: Default, Hitboxes (models/FX off), or Env.",
        "Toggle fighter models, stage model, effects, and match HUD.",
        # 11..13: Shared Visuals (2P), OSDs (scoped), Prefs (general)
        "Display presets, hitboxes, overlays, info panels, and scene.",
        "OSD position, timing bar, tech sparkle, and individual OSDs.",
        "Menu theme, layout style, safe D-Pad bindings, and frame tools.",
        # 14..18: Drill Tab-0 category descs
        "Practice mode, ledge snap, invuln limit, swap, and stage.",
        "Practice mode, target zone, fighter swap, stage, and speed.",
        "Practice mode, target dummy, fighter swap, stage, and speed.",
        "Practice mode, target dummy, Float/DJC swap, and stage.",
        "Practice mode, attack type, cadence, pacing, swap, and stage.",
        # 19..21: Scenario Tab-0 category descs (Combo, Techchase, Edgeguard)
        "Combo escape, DI, tech, reset rules, CPU setup, and swap.",
        "Techchase setup, position, escape, DI, mixups, and stage.",
        "Edgeguard launch, distance, mixup, CPU %, and stage.",
        # 22..24: Reset descs (Drill, Scenario, Fighter Swap generic)
        "Reset drill options, stage, and visuals (keeps Lab & PBs).",
        "Reset scenario options, stage, and visuals (keeps Lab & PBs).",
        "Warning: Swapping characters resets your current run.",
        # 25..29: Synthetic row descs
        "Reset positions and current rep streak immediately (or press Z).",
        "Still stands at spacing; Pace walks between projectile shots.",
        "Open additional setup and match options for this mode.",
        "CPU options: DI, counters, tech weights, recovery, and ledge.",
        "Stage hazards, platforms, character RNG, and mechanics.",
        # 30..31: Tab-0 category descs (SDI Training, Ledgetech)
        "Canonical SDI drills, leniency, CPU hot-swap, and stage.",
        "Below-ledge edgeguards, offstage spikes, timing, and CPU swap.",
        # 32..38: Synthetic row descs for SDI / Ledgetech
        "Scale setup timing, percents, and grading strictness.",
        "Pick a canonical P+ SDI setup or Custom for current CPU.",
        "Direct fires U-Smash; D-Air Confirm chains D-Air to U-Smash.",
        "Below-Ledge drills edgeguards; Offstage Spike drills walltech.",
        "Pick a canonical edgeguard setup or Custom for any attack.",
        "Pick a canonical offstage spike or Custom D-Air setup.",
        "Hot-swap the CPU fighter to this preset's canonical opponent.",
        # 39..43: Tab-0 category descs (Slide-Off, CC, Shield Drop, OoS, Grab)
        "Canonical platform slide-off drills, edge spacing, and CPU swap.",
        "Canonical poke presets, P1 %, punish flash, and CPU swap.",
        "Platform choice, height-matched pressure, spacing, and stage.",
        "Offense OoS pools, Defense late SHFFL/getup pressure, and stage.",
        "Mash breakout speed, throw DI grading, mixups, and stage.",
        # 44..49: Synthetic row descs for Slide-Off, CC, Grab
        "Pick a canonical under-platform U-Air preset or Custom setup.",
        "Pick a canonical P+ poke preset or Custom for current CPU.",
        "Choose primary poke, secondary poke, or mixed pokes.",
        "Set starting P1 damage % for crouch cancel and floorhug.",
        "Target throw DI direction (Auto grades Survival or Combo DI).",
        "Control pre-throw pummel count and hold delay mixups.",
        # 50: Tab-0 category desc for Footstool & AGT
        "Practice mode, quick reset, fighter swap, stage, and speed.",
    ],
}

# Indexed by ui::pages::PageId, plus P_COUNT for Category Rail entries.
PAGE_TABLES = [
    ("kGeneralDesc", "P_GENERAL"),
    ("kScenariosDesc", "P_SCENARIOS"),
    ("kCpuDesc", "P_CPU"),
    ("kRecordingDesc", "P_RECORDING"),
    ("kDisplayDesc", "P_DISPLAY"),
    ("kOsdDesc", "P_OSD_MENU"),
    ("kStageCastDesc", "P_STAGE_CAST"),
    ("kControlsDesc", "P_CONTROLS"),
    ("kDebugDesc", "P_DEBUG"),
    ("kComboTrainerDesc", "P_COMBO_TRAINER"),
    ("kComboMetersDesc", "P_COMBO_METERS"),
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
    ("kLedgedashDesc", "P_LEDGEDASH_HUD"),
    ("kFighterSwapDesc", "P_FIGHTER_SWAP"),
    ("kThemeDesc", "P_THEME"),
    ("kReversalDesc", "P_REVERSALS"),
    ("kCpuDiDesc", "P_CPU_DI"),
    ("kCpuCountersDesc", "P_CPU_COUNTERS"),
    ("kCpuDefenseDesc", "P_CPU_DEFENSE"),
    ("kCounterPoolDesc", "P_COUNTER_POOL"),
    ("kOlimarDesc", "P_OLIMAR"),
    ("kOsdIndividualDesc", "P_OSD_INDIVIDUAL"),
    ("kTechWeightsDesc", "P_TECH_WEIGHTS"),
    ("kRecManageDesc", "P_REC_MANAGE"),
    ("kCollisionDesc", "P_COLLISION"),
    ("kHudOverlaysDesc", "P_HUD_OVERLAYS"),
    ("kResetDataDesc", "P_RESET_DATA"),
    ("kRailDesc", "P_COUNT (Category Rail entries)"),
    ("kCuratedDesc", "P_COUNT + 1 (Curated mode descriptions)"),
]


def generate_inc():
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

    inc = f"""// Generated by scripts/gen_menu_descriptions.py - do not edit by hand.
// Included inside namespace tm::extra by src/extra/menu_descriptions.cpp.
    enum {{
        kRowCount = {len(row_strings)},
        kRawBytes = {len(raw)},
        kCompBytes = {len(comp)}
    }};

    // Canonical Huffman + LZSS packed NUL-terminated description strings ({len(comp)} B vs {len(raw)} B raw).
    static const u8 kDescComp[kCompBytes] = {{
{format_u8_array(comp)}
    }};

    // Indexed by ui::pages::PageId, plus P_COUNT (Rail) and P_COUNT + 1 (Curated).
    static const DescSpan kTables[P_COUNT + 2] = {{
{chr(10).join(page_rows)}
    }};
"""
    return inc


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    out_path = root / "build" / "gen" / "menu_descriptions_data.inc"
    inc = generate_inc()
    return check_or_write(
        [(out_path, inc)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_menu_descriptions.py",
        ok_msg="menu_descriptions: up to date",
        wrote_msg=f"wrote {out_path} ({len(inc)} bytes)",
    )


if __name__ == "__main__":
    sys.exit(main())
