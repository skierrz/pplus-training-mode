"""Noninterference hyperproperty proof suite (run through emu.py).

  make test-noninterference [NONINTERFERENCE_ARGS="--only vs-bit-exact lab-isolation"]

Two live Dolphin hyperproperties on deterministic single-core execution:

  1. vs-bit-exact (Offline Versus Read-Only Noninterference):
     Runs an identical 2-player Offline Versus (sqVsMelee) Mario vs Fox combat
     script twice from the exact same RNG seed (0x805A00BC) and frame start:
       Run A: general.offlineVersus = 0 (Displays OFF -> no match/extra loaded)
       Run B: general.offlineVersus = 1 (Displays ON  -> kVsReadOnlyHooks active
              with OSDs, Info Display, and PSA Inspector enabled in VS!)
     Samples (game_frame, g_mtRand, P1 & P2 exact x/y/lr/status/damage/hitlag/
     hitstun/shield) every 15 frames across 180 frames of live combat and asserts
     BIT-FOR-BIT EQUALITY across Run A and Run B (0 divergence).

  2. lab-isolation (Curated Mode Enter -> Mutate -> Exit General Lab Invariance):
     Mutates General Lab Layer-2 settings (percents, CPU TDI/options, OSDs,
     Action Log, Info Display, Combo Trainer, Stage Options), captures all 728 B
     of live main::Settings, exits to CSS, enters multiple Curated Modes
     (Ledgedash, Combo Lab, Shield Drop, Break the Targets!), plays live frames,
     exits back to General Lab, and asserts strict byte-for-byte preservation of
     every Layer-2 Lab setting area.
"""
import argparse
import os
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import drill_tests as DT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import torture_tests as TT  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

RNG_SEED_ADDR = 0x805A00BC
SETTINGS_SIZE = 728  # sizeof(main::Settings)
SCENARIOS = ["vs-bit-exact", "lab-isolation"]

# Layer-2/3 Home Lab areas that curated modes MUST restore byte-for-byte on
# General Lab return (matching src/extra/curated_isolation_core.h & settings.h).
# Layer-1 Global Personal Setup prefs (osd toggles/presets, overlay_hmn,
# hitboxColorMode, inputViewer P1 bit, comboTrainer.meterNumbers,
# inputViewerOpts) are intentionally preserved across modes and verified
# separately below.
LAYER2_LAB_RANGES = [
    ("general_lab_core",  8,  13),  # playerPercent..playerInfiniteShields (skipping offlineVersus)
    ("general_lab_tail", 22,   2),  # actionLog, comboCounter
    ("display_l2_head",  40,  12),  # debugOverlay..grabVisualizer (52 inputViewer P1 bit & 53 hitboxColorMode are Layer-1)
    ("display_l2_tail",  54,   2),  # diVectorMode, psaInspector
    ("info_hmn",         56,  10),
    ("info_cpu",         72,  10),
    ("cpu",             120,  64),
    ("recording",       184,  40),
    ("overlay_cpu",     268,  18),
    ("tech_invis",      288,   3),
    ("character_rng",   292,   4),
    ("cpu_tables",      296,  98),
    ("stage_options",   400,   8),
    ("combo_trainer_l2",416,  15),  # excludes meterNumbers at 431 (Layer-1)
    ("fighter_mech",    432,  32),
    ("fighter_kits",    712,  16),
]


class NoninterferenceError(RuntimeError):
    pass


def _sample_vs_state(emu, g):
    en0 = g.entry(0)
    en1 = g.entry(1)
    f0 = g.fighter(en0)
    f1 = g.fighter(en1)
    return {
        "frame": nav.game_frame(emu),
        "rng": emu.u32(RNG_SEED_ADDR),
        "p0": (
            struct.pack(">fff", f0["x"], f0["y"], f0["lr"]).hex(),
            f0["status"],
            struct.pack(">ff", f0["damage"], f0["shield"]).hex(),
            f0["hitlag"],
            f0["hitstun"],
        ),
        "p1": (
            struct.pack(">fff", f1["x"], f1["y"], f1["lr"]).hex(),
            f1["status"],
            struct.pack(">ff", f1["damage"], f1["shield"]).hex(),
            f1["hitlag"],
            f1["hitstun"],
        ),
    }


def _drive_deterministic_vs_script(emu):
    """Run 180 deterministic frame-stepped frames of 2P Offline VS combat, sampling every 15 frames."""
    g = CT.Game(emu)
    samples = []
    # Deterministic timeline of (start_f, end_f, p0_btns, p0_stick, p1_btns, p1_stick).
    script = [
        (0,   20, [],      (228, 128), [],      (28, 128)),  # both dash inward
        (20,  26, ["X"],   (228, 128), ["L"],   (128, 128)), # P1 jump, P2 shield
        (26,  42, ["A"],   (228, 128), ["L"],   (128, 128)), # P1 fair on P2 shield
        (42,  65, [],      (128, 128), ["A"],   (28, 128)),  # P2 retaliates
        (65,  85, ["B"],   (128, 128), ["X"],   (28, 128)),  # P1 fireball, P2 jump
        (85, 115, [],      (228, 128), ["A"],   (128, 28)),  # P2 dair, P1 advances
        (115,145, ["A"],   (128, 228), [],      (28, 128)),  # P1 up-tilt
        (145,180, ["L"],   (128, 128), ["B"],   (128, 128)), # P1 shield, P2 laser
    ]
    emu.h.call("pause")
    try:
        emu.neutral(0)
        emu.neutral(1)
        # Step to an exact shared game_frame so Run A and Run B are frame-locked from gf=1..405.
        target_gf = 225
        for _ in range(120):
            gf = nav.game_frame(emu)
            if gf >= target_gf:
                break
            emu.h.call("frame_advance", n=1)
        if nav.game_frame(emu) != target_gf:
            raise NoninterferenceError(f"failed to lock exact start game_frame {target_gf} (got {nav.game_frame(emu)})")
        samples.append(_sample_vs_state(emu, g))
        for f in range(180):
            p0b, p0s, p1b, p1s = [], (128, 128), [], (128, 128)
            for a, b, b0, s0, b1, s1 in script:
                if a <= f < b:
                    p0b, p0s, p1b, p1s = b0, s0, b1, s1
                    break
            emu.hold(0, buttons=p0b, stick=p0s)
            emu.hold(1, buttons=p1b, stick=p1s)
            emu.h.call("frame_advance", n=1)
            if (f + 1) % 15 == 0:
                samples.append(_sample_vs_state(emu, g))
        emu.neutral(0)
        emu.neutral(1)
    finally:
        emu.h.call("resume")
    return samples


def _enter_seeded_vs_match(emu, displays_on):
    """Configure offlineVersus in Training Lab, exit to VS CSS, start seeded Mario vs Fox FD."""
    nav.boot_to_training_css(emu, drill_list="close")
    nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
    emu.advance(20)
    lab = LT.Lab(emu, [])
    cfg = lab.find_settings()
    # Set offlineVersus flag + enable read-only displays (OSDs, Info, PSA,
    # Fighter-Specific Tech) while paused so Run A and Run B take identical
    # frames before VS CSS and never flip Brawl's pre-frame-1 VS spawn order.
    emu.h.call("pause")
    try:
        emu.h.call("write_mem", addr=cfg + TT.S_OFFLINE_VS, hex="01" if displays_on else "00")
        if displays_on:
            emu.h.call("write_mem", addr=cfg + TT.S_OSD_FA_SHIELD, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_OSD_FA_HIT, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_OSD_WAVEDASH, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_HMN_INFO_SIZE, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_HMN_INFO_ROWS, hex="0102030405060708")
            emu.h.call("write_mem", addr=cfg + TT.S_HITBOXES, hex="03")
            emu.h.call("write_mem", addr=cfg + TT.S_DI_DISPLAY, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_DI_VECTOR, hex="03")
            emu.h.call("write_mem", addr=cfg + TT.S_HEATMAP, hex="03")
            emu.h.call("write_mem", addr=cfg + TT.S_GRAB_VIZ, hex="03")
            emu.h.call("write_mem", addr=cfg + TT.S_INPUT_VIEWER, hex="03")
            emu.h.call("write_mem", addr=cfg + TT.S_ACTION_LOG, hex="01")
            emu.h.call("write_mem", addr=cfg + TT.S_PSA, hex="01")
            emu.h.call("write_mem", addr=cfg + 708, hex="01")  # inputViewerOpts.fighterTechOverlay
    finally:
        emu.h.call("resume")
    emu.advance(4)
    nav.finish_training(emu)
    emu.advance(30)

    TT.training_css_to_versus_css(emu)
    for port, ch in ((0, "mario"), (1, "fox")):
        area = nav.css_area(emu, port)
        if not area or area["kind"] == 0:
            emu.press(port, ["A"], frames=4, after=10)
            emu.wait_for(f"VS P{port + 1} join",
                         lambda p=port: (nav.css_area(emu, p) or {}).get("kind") in (1, 2), 180, every=2)
        emu.advance(5)
        if (nav.css_area(emu, port) or {}).get("held"):
            nav.drop_own_token(emu, port, ch)
    emu.advance(10)
    pos = len(emu.log_text())
    nav.press_until(emu, "VS stage select", ["START"], lambda: nav.scene(emu)[0] == "scSelStage", 600)
    nav.pick_stage(emu, "final_destination")
    # Seed RNG before scMelee rolls fighter spawn sides, then again at frame 1.
    emu.h.call("pause")
    try:
        for addr, value in nav.RNG_SEEDS:
            emu.h.call("write_mem", addr=addr, hex="13579bdf" if len(value) == 8 else value)
    finally:
        emu.h.call("resume")
    nav.seed_match_rng(emu, seed=0x13579BDF)
    nav.wait_match_start(emu)
    tail = emu.log_text()[pos:]
    loaded_mtch = "module MTCH: loaded" in tail
    loaded_xtra = "module XTRA: loaded" in tail
    if displays_on and not (loaded_mtch and loaded_xtra):
        raise NoninterferenceError(f"Displays=ON did not load MTCH/XTRA in Offline VS (mtch={loaded_mtch}, xtra={loaded_xtra})")
    if not displays_on and (loaded_mtch or loaded_xtra):
        raise NoninterferenceError(f"Displays=OFF unexpectedly loaded MTCH/XTRA in Offline VS (mtch={loaded_mtch}, xtra={loaded_xtra})")
    return _drive_deterministic_vs_script(emu)


def run_vs_bit_exact():
    print("=== [vs-bit-exact] Offline VS Displays=OFF vs Displays=ON bit-exact noninterference ===")
    run_args = E.DETERMINISTIC_ARGS + ["-C", "Dolphin.Core.SIDevice1=6"]
    with E.harness_run(E.headless_backend(), run_args, allow_null=True, css_cache=False) as (_p, emu):
        log_off = emu.log_path
        samples_off = _enter_seeded_vs_match(emu, displays_on=False)
        bad_off = L.problems(emu.log_text())
        if bad_off:
            raise NoninterferenceError(f"Displays=OFF run had log problems: {bad_off[:3]}")
    print(f"  Run A (Displays=OFF): {len(samples_off)} frames sampled, end gf={samples_off[-1]['frame']}, rng={samples_off[-1]['rng']:#010x}")

    with E.harness_run(E.headless_backend(), run_args, allow_null=True, css_cache=False) as (_p, emu):
        log_on = emu.log_path
        samples_on = _enter_seeded_vs_match(emu, displays_on=True)
        bad_on = L.problems(emu.log_text())
        if bad_on:
            raise NoninterferenceError(f"Displays=ON run had log problems: {bad_on[:3]}")
    print(f"  Run B (Displays=ON ): {len(samples_on)} frames sampled, end gf={samples_on[-1]['frame']}, rng={samples_on[-1]['rng']:#010x}")

    if len(samples_off) != len(samples_on):
        raise NoninterferenceError(f"sample count mismatch: {len(samples_off)} vs {len(samples_on)}")
    for idx, (a, b) in enumerate(zip(samples_off, samples_on)):
        if a != b:
            raise NoninterferenceError(f"divergence at sample {idx} (gf {a['frame']} vs {b['frame']}):\n  OFF={a}\n  ON ={b}")
    # Confirm non-trivial physics actually occurred (fighters moved and/or traded hits).
    if samples_off[0]["p0"] == samples_off[-1]["p0"] and samples_off[0]["p1"] == samples_off[-1]["p1"]:
        raise NoninterferenceError("VS combat script produced zero fighter motion (placebo guard)")
    print(f"  [PASS] vs-bit-exact: {len(samples_off)}/{len(samples_off)} samples BIT-FOR-BIT IDENTICAL (g_mtRand + P1/P2 physics)")
    return log_on


def run_lab_isolation():
    print("=== [lab-isolation] Curated Mode enter -> mutate -> exit General Lab invariance ===")
    with E.harness_run(E.headless_backend(), E.DETERMINISTIC_ARGS, allow_null=True, css_cache=True) as (_p, emu):
        log_path = emu.log_path
        nav.boot_to_training_css(emu, drill_list="close")
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(25)
        lab = LT.Lab(emu, [])
        cfg = lab.find_settings()

        # Mutate distinct Layer-2 General Lab settings across multiple areas.
        mutations = [
            (LT.SET_PLAYER_PERCENT, "0037"),  # 55%
            (LT.SET_LOCK_PLAYER, "01"),
            (LT.SET_CPU_PERCENT, "004d"),     # 77%
            (LT.SET_LOCK_CPU, "01"),
            (TT.S_ACTION_LOG, "01"),
            (TT.S_COMBO_CTR, "01"),
            (TT.S_DI_DISPLAY, "01"),
            (TT.S_HITBOXES, "03"),
            (TT.S_ENV_COLL, "01"),
            (TT.S_HEATMAP, "03"),
            (TT.S_GRAB_VIZ, "03"),
            (TT.S_INPUT_VIEWER, "01"),        # P1 only (CPU bit=0; CPU bit is Layer-2)
            (TT.S_DI_VECTOR, "03"),
            (TT.S_PSA, "01"),
            (TT.S_OSD_FA_SHIELD, "01"),
            (TT.S_OSD_WAVEDASH, "01"),
            (TT.S_CPU_TDI, "03"),             # Survival DI
            (TT.S_CPU_ADAPTIVE, "01"),
            (400, "01"),                      # stageOptions.hazards
            (416, "01"),                      # comboTrainer.enabled
            (426, "15"),                      # comboTrainer.enabledMeters (Layer-2)
            (431, "02"),                      # comboTrainer.meterNumbers (Layer-1)
            (115, "02"),                      # osd.timingMeter (Layer-1)
            (477, "01"),                      # osdPresets.rarOsd (Layer-1)
            (478, "01"),                      # osdPresets.bReverseOsd (Layer-1)
            (479, "01"),                      # osdPresets.flags (Layer-1)
            (706, "02"),                      # inputViewerOpts.moveFrameData (Layer-1)
            (707, "02"),                      # inputViewerOpts.hitboxArrows (Layer-1)
            (712, "02"),                      # fighterKits.bowserFireball (Layer-3)
            (723, "01"),                      # fighterKits.icNanaAi (Layer-3)
        ]
        for off, hx in mutations:
            emu.h.call("write_mem", addr=cfg + off, hex=hx)
        emu.advance(6)
        baseline = emu.read(cfg, SETTINGS_SIZE)

        # Exit General Lab -> cycle through all 17 Curated Modes across every
        # curated family (Scenarios, Skill Drills, Break the Targets!) -> return to General Lab.
        # Row indices match kAllModesIndices in src/menu/drill_list.cpp (rows 2..18; row 1 is Replays).
        curated_rows = [
            ("Combo Lab",          2,  False, "mario",  "fox",    "battlefield"),
            ("Techchase",          3,  False, "sheik",  "fox",    "battlefield"),
            ("Edgeguard",          4,  False, "marth",  "fox",    "final_destination"),
            ("Shield Pressure",    5,  False, "fox",    "mario",  "battlefield"),
            ("L-Cancel",           6,  False, "fox",    "bowser", "battlefield"),
            ("Wavedash",           7,  True,  "luigi",  "fox",    "pokemon_stadium_2"),
            ("Ledgedash",          8,  True,  "fox",    "fox",    "final_destination"),
            ("Powershield",        9,  False, "mario",  "fox",    "final_destination"),
            ("Break the Targets!", 10, True,  "mewtwo", "fox",    "final_destination"),
            ("Shield Drop",        11, False, "marth",  "fox",    "battlefield"),
            ("Ledgetech",          12, False, "fox",    "marth",  "final_destination"),
            ("Slide-Off",          13, False, "marth",  "fox",    "battlefield"),
            ("Grab Defense",       14, False, "mario",  "fox",    "final_destination"),
            ("Multi-Hit SDI",      15, False, "fox",    "mario",  "yoshis_story"),
            ("Crouch Cancelling",  16, False, "falco",  "fox",    "final_destination"),
            ("Float / Hover",      17, True,  "peach",  "fox",    "final_destination"),
            ("Footstool",          18, False, "falco",  "fox",    "battlefield"),
            ("Character Training", 20, False, "ness",   "fox",    "battlefield"),
        ]
        for title, row_idx, _solo, p1, cpu, stage in curated_rows:
            nav.finish_training(emu)
            emu.advance(30)
            emu.wait_for("CSS", lambda: nav.scene(emu)[:2] == ("scSelctCharacter", "sqTraining"), 400, every=4)
            if nav.drill_list_state(emu) != "open":
                emu.press(0, ["L", "R"], frames=4, after=8)
                emu.wait_for("drill list open", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
            emu.advance(6)
            DT.go_to_page(emu, "All Modes", "R")
            DT.go_to_row(emu, row_idx)
            emu.advance(4)
            pos = len(emu.log_text())
            pre_att = emu.log_text().count("] menu: attached")
            emu.press(0, ["A"], frames=4, after=8)
            emu.wait_for(f"{title} closed list", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
            if "drills: character select rebuilt" in emu.log_text()[pos:]:
                emu.wait_for(f"{title} CSS rebuild",
                             lambda: emu.log_text().count("] menu: attached") > pre_att
                             and nav.drill_list_state(emu) == "closed", 360, every=2)
            nav.start_training_match(emu, p1, cpu, stage=stage, seed_rng=True)
            emu.advance(35)
            if row_idx == 20:
                # Character Training opens the 1-tap Drill Picker on entry; confirm to start the drill.
                emu.press(0, ["A"], frames=4, after=14)
            # Open curated pause menu (Master-Detail starts in Category 0 pane),
            # mutate top mode-local row with Right, then trigger Start->Z quick reset.
            mpos = len(emu.log_text())
            emu.press(0, ["START"], frames=3, after=14)
            if "lab: menu opened" not in emu.log_text()[mpos:]:
                raise NoninterferenceError(f"{title}: START did not open curated pause menu")
            emu.press(0, [], stick=(228, 128), frames=3, after=10)
            # Mutate Layer-2 Display/Stage/Combo bytes (including CPU bit of
            # inputViewer) inside the curated session to prove bidirectional
            # isolation: Layer-2 curated edits MUST NOT leak back into Home Lab.
            cur_cfg = lab.find_settings()
            emu.h.call("write_mem", addr=cur_cfg + TT.S_HITBOXES, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_ENV_COLL, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_HEATMAP, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_GRAB_VIZ, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_INPUT_VIEWER, hex="03")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_DI_VECTOR, hex="01")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_PSA, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_ACTION_LOG, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_COMBO_CTR, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + TT.S_DI_DISPLAY, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + 400, hex="00")
            emu.h.call("write_mem", addr=cur_cfg + 426, hex="00")
            # On the final curated mode, intentionally edit 3 Layer-1 Global
            # Personal Setup prefs to verify they DO persist back to Home Lab.
            if row_idx == curated_rows[-1][1]:
                emu.h.call("write_mem", addr=cur_cfg + 431, hex="01")  # meterNumbers: 2 -> 1
                emu.h.call("write_mem", addr=cur_cfg + 477, hex="00")  # rarOsd: 1 -> 0
                emu.h.call("write_mem", addr=cur_cfg + 706, hex="01")  # moveFrameData: 2 -> 1
            emu.press(0, ["Z"], frames=3, after=20)
            if "lab: menu closed" not in emu.log_text()[mpos:]:
                raise NoninterferenceError(f"{title}: Z quick-reset did not close curated pause menu")
            emu.press(0, ["X"], frames=2, after=6)
            emu.press(0, ["A"], frames=4, after=20)
            print(f"  exercised curated mode + Start->Z reset: {title}", flush=True)

        # Exit final curated mode -> select Row 0 (Training Lab) -> re-enter General Lab.
        nav.finish_training(emu)
        emu.advance(30)
        if nav.drill_list_state(emu) != "open":
            emu.press(0, ["L", "R"], frames=4, after=8)
            emu.wait_for("drill list open for Lab return", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
        emu.advance(6)
        DT.go_to_page(emu, "All Modes", "R")
        DT.go_to_row(emu, 0)
        emu.advance(4)
        pos = len(emu.log_text())
        pre_att = emu.log_text().count("] menu: attached")
        emu.press(0, ["A"], frames=4, after=8)
        emu.wait_for("Lab armed", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
        if "drills: character select rebuilt" in emu.log_text()[pos:]:
            emu.wait_for("Lab CSS rebuild",
                         lambda: emu.log_text().count("] menu: attached") > pre_att
                         and nav.drill_list_state(emu) == "closed", 360, every=2)
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(25)
        cfg_after = lab.find_settings()
        after = emu.read(cfg_after, SETTINGS_SIZE)

        diffs = []
        for area_name, off, ln in LAYER2_LAB_RANGES:
            b0 = baseline[off:off + ln]
            b1 = after[off:off + ln]
            if b0 != b1:
                diffs.append(f"{area_name}[{off}..{off+ln}]: {b0.hex()} != {b1.hex()}")
        # Bit 1 (CPU bit) of display.inputViewer (offset 52) is Layer-2; bit 0 (P1) is Layer-1.
        if (baseline[TT.S_INPUT_VIEWER] & ~1) != (after[TT.S_INPUT_VIEWER] & ~1):
            diffs.append(f"display.inputViewer CPU bit: {baseline[TT.S_INPUT_VIEWER]:#x} != {after[TT.S_INPUT_VIEWER]:#x}")
        if diffs:
            raise NoninterferenceError("General Lab Layer-2/3 settings mutated after curated modes:\n  " + "\n  ".join(diffs))

        # Verify Layer-1 Global Personal Setup persistence (edited prefs persisted, untouched prefs preserved).
        l1_expected = [
            ("comboTrainer.meterNumbers", 431, 0x01),
            ("osdPresets.rarOsd",         477, 0x00),
            ("inputViewerOpts.moveFD",    706, 0x01),
            ("osd.timingMeter",           115, 0x02),
            ("osdPresets.bReverseOsd",    478, 0x01),
            # 0x01 (kOsdFlagShowCpu) | 0x18 (kOsdOnboardGraduated=3 after curated menu opens)
            ("osdPresets.flags",          479, 0x19),
            ("inputViewerOpts.arrows",    707, 0x02),
            ("inputViewerOpts.techOvly",  708, 0x00),
            ("display.inputViewer P1",    TT.S_INPUT_VIEWER, 0x01),
        ]
        l1_diffs = [f"{name}[{off}]: got {after[off]:#x}, want {want:#x}"
                    for name, off, want in l1_expected if after[off] != want]
        if l1_diffs:
            raise NoninterferenceError("Layer-1 Global Personal Setup prefs failed to persist:\n  " + "\n  ".join(l1_diffs))
        nav.finish_training(emu)
        emu.advance(30)
        bad = L.problems(emu.log_text())
        if bad:
            raise NoninterferenceError(f"lab-isolation log problems: {bad[:3]}")
        print(f"  [PASS] lab-isolation: all {len(LAYER2_LAB_RANGES)} Layer-2/3 Lab areas preserved byte-for-byte + {len(l1_expected)} Layer-1 Global prefs verified across {len(curated_rows)} curated modes + Start->Z resets")
        return log_path


def cmd_test_noninterference(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-noninterference")
    ap.add_argument("rel")
    ap.add_argument("--only", nargs="+", choices=SCENARIOS, default=SCENARIOS)
    ap.add_argument("--list", action="store_true")
    opts = ap.parse_args(rest)

    if opts.list:
        for s in SCENARIOS:
            print(" ", s)
        return 0

    label = "test-noninterference"
    t0 = time.monotonic()
    last_log = ""
    try:
        if "vs-bit-exact" in opts.only:
            last_log = run_vs_bit_exact()
        if "lab-isolation" in opts.only:
            last_log = run_lab_isolation()
    except (NoninterferenceError, nav.NavError, CT.CpuError, LT.LabError, HarnessError, Timeout, OSError, ValueError) as exc:
        return L.report(last_log, str(exc), label)

    print(f"time: {time.monotonic() - t0:.1f}s")
    print(f"{label}: PASS")
    return 0
