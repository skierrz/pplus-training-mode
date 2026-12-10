"""Archetype x 18-Mode Strict-MMU Live-Physics Chaos Matrix (run through emu.py).

  make test-chaos-matrix [CHAOS_ARGS="--only 05-lcancel-olimar 18-item-training-diddy" | "--list" | "--jit"]

Slams high-complexity P+ fighter archetypes (Ice Climbers, Olimar, Zelda/Sheik
Down-B transform, Bowser, Squirtle, Peach, Mewtwo, Yoshi, Snake, Lucas, Diddy)
across all 18 curated Boot Launcher modes under Strict Wii MMU (CPUCore=5 Cached
Interpreter, MMU=True, Fastmem=False, PageTableFastmem=False, css_cache=False).

Each cell verifies:
  - Curated mode arms from the Boot Launcher ("All Modes" rows 2..19)
  - Extra MEM2 module loads cleanly into PokemonResource (1 block)
  - Real scripted combat/movement/special actions execute with advancing game_frame
    and finite in-bounds fighter physics (plus live Zelda -> Sheik transform check)
  - Heaps::Network largest contiguous free block stays >= 0x10BA20 (1,096,224 B)
  - Clean exit to Training CSS with extra unloaded (0 blocks), heap back to
    baseline, and zero OSPanic / Invalid read/write / log problem lines.
"""
import argparse
import math
import os
import re
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import drill_tests as DT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import wii_strict_tests as WS  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

# (cell_id, all_modes_row, solo, p1, cpu, stage, action_kind)
# Row indices match kAllModesIndices in src/menu/mode_select.cpp (rows 2..19; row 1 is Replays).
MATRIX = [
    ("01-combolab-squirtle",     2,  False, "squirtle",     "bowser",       "yoshis_story",      "combat"),
    ("02-techchase-sheik-ic",    3,  False, "sheik",        "ice_climbers", "battlefield",       "combat"),
    ("03-edgeguard-mewtwo-snake",4,  False, "mewtwo",       "snake",        "smashville",        "specials"),
    ("04-shieldpress-yoshi-oli", 5,  False, "yoshi",        "olimar",       "battlefield",       "combat"),
    ("05-lcancel-olimar",        6,  True,  "olimar",       "bowser",       "battlefield",       "olimar"),
    ("06-wavedash-ic",           7,  True,  "ice_climbers", "fox",          "pokemon_stadium_2", "wavedash"),
    ("07-ledgedash-mewtwo",      8,  True,  "mewtwo",       "fox",          "final_destination", "ledgedash"),
    ("08-powershield-lucas",     9,  False, "lucas",        "fox",          "final_destination", "shield"),
    ("09-btt-zelda-sheik",       10, True,  "zelda",        "fox",          "final_destination", "zelda_transform"),
    ("10-shielddrop-peach",      11, False, "peach",        "bowser",       "battlefield",       "shield"),
    ("11-ledgetech-snake",       12, False, "snake",        "marth",        "smashville",        "specials"),
    ("12-slideoff-squirtle",     13, False, "squirtle",     "marth",        "pokemon_stadium_2", "combat"),
    ("13-grabdef-bowser-ic",     14, False, "bowser",       "ice_climbers", "final_destination", "combat"),
    ("14-sdi-yoshi",             15, False, "yoshi",        "fox",          "yoshis_story",      "combat"),
    ("15-crouchcancel-olimar",   16, False, "olimar",       "fox",          "battlefield",       "olimar"),
    ("16-floathover-peach",      17, True,  "peach",        "fox",          "final_destination", "float"),
    ("17-footstool-falco",       18, False, "falco",        "fox",          "battlefield",       "combat"),
    ("18-item-training-diddy",   19, False, "diddy_kong",   "fox",          "battlefield",       "item_training"),
]

CELL_NAMES = [c[0] for c in MATRIX]


class ChaosError(RuntimeError):
    pass


def _ensure_all_modes_open(emu):
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    emu.wait_for("Training CSS", lambda: nav.scene(emu)[:2] == ("scSelctCharacter", "sqTraining"), 600, every=4)
    emu.wait_for("menu attached", lambda: "] menu: attached" in emu.log_text(), 240, every=4)
    if nav.drill_list_state(emu) != "open":
        emu.press(0, ["L", "R"], frames=4, after=8)
        emu.wait_for("drill list open", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
    emu.advance(6)
    DT.go_to_page(emu, "All Modes", "R")
    emu.advance(4)


def _arm_row(emu, row_idx):
    DT.go_to_row(emu, row_idx)
    emu.advance(4)
    pos = len(emu.log_text())
    pre_attaches = emu.log_text().count("] menu: attached")
    emu.press(0, ["A"], frames=4, after=8)
    emu.wait_for("drill list closed", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
    tail = emu.log_text()[pos:]
    if "drills: character select rebuilt" in tail:
        emu.wait_for(
            "CSS rebuild complete",
            lambda: emu.log_text().count("] menu: attached") > pre_attaches
            and nav.drill_list_state(emu) == "closed",
            360,
            every=2,
        )
    emu.advance(6)


def _run_action_script(emu, action_kind):
    """Execute real archetype-specific gameplay inputs for ~90-140 live frames."""
    if action_kind == "zelda_transform":
        # Down-B transform Zelda -> Sheik and verify active instance switches.
        g = CT.Game(emu)
        emu.hold(0, buttons=["B"], stick=(128, 28))
        emu.advance(6)
        emu.neutral(0)
        emu.wait_for("Zelda -> Sheik", lambda: g.entry(0)["kinds"][g.entry(0)["active"]] == 0x0E, 240, every=2)
        emu.advance(20)
        emu.press(0, ["X"], frames=3, after=8)
        emu.press(0, ["A"], stick=(228, 128), frames=4, after=14)
        return
    if action_kind == "ledgedash":
        # Drop from ledge, double-jump, and airdodge onto stage.
        emu.press(0, [], stick=(128, 28), frames=2, after=2)
        emu.press(0, ["X"], frames=2, after=5)
        emu.press(0, ["L"], stick=(210, 56), frames=4, after=24)
        emu.press(0, ["A"], frames=4, after=16)
        return
    if action_kind == "olimar":
        # Neutral-B Pikmin pluck + Side-B toss + short-hop aerial.
        emu.press(0, ["B"], frames=4, after=18)
        emu.press(0, ["B"], stick=(228, 128), frames=4, after=18)
        emu.press(0, ["X"], frames=2, after=6)
        emu.press(0, ["A"], stick=(128, 28), frames=3, after=14)
        emu.press(0, ["L"], frames=4, after=12)
        return
    if action_kind == "float":
        # Peach jump + hold down + jump to float + aerial.
        emu.press(0, ["X"], frames=3, after=5)
        emu.hold(0, buttons=["X"], stick=(128, 28))
        emu.advance(16)
        emu.press(0, ["A"], stick=(228, 128), frames=4, after=12)
        emu.neutral(0)
        emu.advance(18)
        return
    if action_kind == "wavedash":
        # Jump -> down-forward airdodge wavedash twice.
        for sx in (210, 46):
            emu.press(0, ["X"], frames=2, after=5)
            emu.press(0, ["L"], stick=(sx, 50), frames=3, after=22)
        return
    if action_kind == "shield":
        emu.hold(0, buttons=["L"])
        emu.advance(20)
        emu.press(0, ["L", "A"], frames=3, after=12)
        emu.neutral(0)
        emu.advance(20)
        emu.press(0, ["X"], frames=2, after=6)
        emu.press(0, ["A"], frames=3, after=16)
        return
    if action_kind == "item_training":
        # Give item via D-Pad Right, toss forward, jump + Z-catch/glide toss.
        emu.press(0, ["DRIGHT"], frames=3, after=14)
        emu.press(0, ["A"], stick=(228, 128), frames=3, after=16)
        emu.press(0, ["DRIGHT"], frames=3, after=12)
        emu.press(0, ["X"], frames=2, after=5)
        emu.press(0, ["L", "A"], stick=(228, 128), frames=3, after=16)
        emu.press(0, ["Z"], frames=3, after=12)
        return
    if action_kind == "specials":
        emu.press(0, ["B"], stick=(128, 28), frames=4, after=20)
        emu.press(0, ["B"], frames=4, after=18)
        emu.press(0, ["X"], frames=3, after=8)
        emu.press(0, ["A"], stick=(228, 128), frames=4, after=18)
        return
    # Default "combat": dash, jump aerial, tilt, shield.
    emu.hold(0, stick=(228, 128))
    emu.advance(14)
    emu.neutral(0)
    emu.press(0, ["X"], frames=2, after=6)
    emu.press(0, ["A"], stick=(228, 128), frames=4, after=16)
    emu.press(0, ["B"], frames=4, after=16)
    emu.press(0, ["L"], frames=6, after=12)


def _check_fighters_finite(emu, solo):
    g = CT.Game(emu)
    en0 = g.entry(0)
    f0 = g.fighter(en0)
    if not (math.isfinite(f0["x"]) and math.isfinite(f0["y"]) and abs(f0["x"]) < 2000.0 and abs(f0["y"]) < 2000.0):
        raise ChaosError(f"P1 non-finite/OOB position ({f0['x']}, {f0['y']})")
    if not solo:
        en1 = g.entry(1)
        f1 = g.fighter(en1)
        if not (math.isfinite(f1["x"]) and math.isfinite(f1["y"]) and abs(f1["x"]) < 2000.0 and abs(f1["y"]) < 2000.0):
            raise ChaosError(f"CPU non-finite/OOB position ({f1['x']}, {f1['y']})")
    return en0, f0


def cmd_test_chaos_matrix(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-chaos-matrix")
    ap.add_argument("rel")
    ap.add_argument("--only", nargs="+", choices=CELL_NAMES, default=CELL_NAMES)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--jit", action="store_true", help="use default JIT instead of Strict MMU Cached Interpreter")
    ap.add_argument("--keep-going", action="store_true")
    opts = ap.parse_args(rest)

    if opts.list:
        for name, row, solo, p1, cpu, stage, act in MATRIX:
            print(f"  {name:<26} row={row:>2} {'solo' if solo else '2P  '} {p1} vs {cpu} @ {stage} ({act})")
        return 0

    selected = [c for c in MATRIX if c[0] in opts.only]
    label = "test-chaos-matrix"
    t0 = time.monotonic()
    run_args = list(E.DETERMINISTIC_ARGS)
    if not opts.jit:
        run_args += [
            "-C", "Dolphin.Core.CPUCore=5",
            "-C", "Dolphin.Core.MMU=True",
            "-C", "Dolphin.Core.Fastmem=False",
            "-C", "Dolphin.Core.PageTableFastmem=False",
        ]
    mode_tag = "JIT" if opts.jit else "Strict-MMU (CPUCore=5, MMU=True, Fastmem=False)"
    print(f"=== [{label}] {len(selected)}/{len(MATRIX)} curated-mode cells | {mode_tag} ===")

    results = []
    failures = []
    log_path = ""
    try:
        with E.harness_run(E.headless_backend(), run_args, allow_null=True, css_cache=opts.jit) as (_proc, emu):
            log_path = emu.log_path
            nav.boot_to_training_css(emu, drill_list="keep")
            emu.wait_for("initial drill list open", lambda: nav.drill_list_state(emu) == "open", 300, every=4)

            for name, row_idx, solo, p1, cpu, stage, action_kind in selected:
                ct0 = time.monotonic()
                cell_pos = len(emu.log_text())
                try:
                    _ensure_all_modes_open(emu)
                    _arm_row(emu, row_idx)
                    nav.start_training_match(emu, p1, cpu, stage=stage, seed_rng=True)
                    emu.advance(30)

                    table = L.heap_table(emu)
                    poke = table.get("PokemonResource")
                    if poke is None or poke[2] < 1:
                        raise ChaosError(f"extra missing from PokemonResource ({poke})")

                    # Verify curated mode actually armed (not silently dropped back to Freeplay Lab).
                    cell_log = emu.log_text()[cell_pos:]
                    if not re.search(r"curated:|drills:.*armed|scenario_presets:|drill_practice:|combo_break_rush:|item_training:", cell_log):
                        raise ChaosError("curated mode did not emit arm/attach confirmation in log")
                    if "main: attached in scMelee" not in cell_log:
                        raise ChaosError("match module did not attach cleanly")

                    gf0 = nav.game_frame(emu)
                    en_before, f_before = _check_fighters_finite(emu, solo)
                    _run_action_script(emu, action_kind)
                    emu.advance(20)
                    gf1 = nav.game_frame(emu)
                    en_after, f_after = _check_fighters_finite(emu, solo)
                    if gf1 <= gf0 + 15:
                        raise ChaosError(f"game_frame stalled ({gf0} -> {gf1})")
                    if action_kind == "zelda_transform":
                        if en_after["active"] == en_before["active"]:
                            raise ChaosError(f"Zelda->Sheik transform did not switch active instance ({en_before['active']})")

                    # Exercise curated Start->Z quick reset under Strict-MMU and verify live recovery.
                    rst_pos = len(emu.log_text())
                    emu.press(0, ["START"], frames=3, after=14)
                    if "lab: menu opened" not in emu.log_text()[rst_pos:]:
                        raise ChaosError("Start->Z reset: START did not open curated pause menu")
                    emu.press(0, ["Z"], frames=3, after=24)
                    if "lab: menu closed" not in emu.log_text()[rst_pos:]:
                        raise ChaosError("Start->Z reset: Z did not trigger curated reset & close menu")
                    gf2 = nav.game_frame(emu)
                    _en_rst, f_after = _check_fighters_finite(emu, solo)
                    if gf2 <= gf1 + 10:
                        raise ChaosError(f"game_frame stalled after Start->Z reset ({gf1} -> {gf2})")

                    largest_net, total_net, _blocks, _alloc = WS._network_heap_stats(emu)
                    if largest_net < WS.MIN_COSTUME_FREE:
                        raise ChaosError(
                            f"Heaps::Network largest free {largest_net:#x} < {WS.MIN_COSTUME_FREE:#x}"
                        )

                    # Exercise a clean exit back to Training CSS and verify baseline unload.
                    exit_pos = len(emu.log_text())
                    nav.finish_training(emu)
                    emu.advance(35)
                    if nav.scene(emu)[:2] != ("scSelctCharacter", "sqTraining"):
                        raise ChaosError(f"did not return to sqTraining CSS: {nav.scene(emu)[:2]}")
                    poke_after = L.heap_table(emu).get("PokemonResource")
                    if poke_after is not None and poke_after[2] != 0:
                        raise ChaosError(f"PokemonResource leaked after exit: {poke_after}")
                    exit_log = emu.log_text()[exit_pos:]
                    if "back to baseline: NO" in exit_log:
                        raise ChaosError("heap reported back to baseline: NO")
                    bad = L.problems(emu.log_text()[cell_pos:])
                    if bad:
                        raise ChaosError(f"log problems: {bad[:3]}")

                    dt = time.monotonic() - ct0
                    detail = (
                        f"gf {gf0}->{gf1}->rst:{gf2}, P1=({f_after['x']:.1f},{f_after['y']:.1f}) st={f_after['status']:#x}, "
                        f"netFree={largest_net:#x} ({dt:.1f}s)"
                    )
                    print(f"  [PASS] {name:<26} {detail}", flush=True)
                    results.append((name, True, detail))
                except (ChaosError, WS.StrictError, nav.NavError, CT.CpuError, HarnessError, Timeout, ValueError) as exc:
                    dt = time.monotonic() - ct0
                    msg = f"{exc} ({dt:.1f}s)"
                    print(f"  [FAIL] {name:<26} {msg}", flush=True)
                    results.append((name, False, msg))
                    failures.append(f"{name}: {exc}")
                    if not opts.keep_going:
                        break
                    # Best-effort recovery to CSS for remaining cells.
                    try:
                        if nav.scene(emu)[0] == "scMelee":
                            nav.finish_training(emu)
                    except Exception:
                        break

        full_log = E.read_log(log_path)
        bad_all = L.problems(full_log)
        if bad_all:
            failures.append(f"global log problems: {bad_all[:3]}")
    except (OSError, HarnessError, Timeout, nav.NavError, ChaosError, ValueError) as exc:
        failures.append(str(exc))

    print(f"\n{label}: {sum(1 for _, ok, _ in results if ok)}/{len(selected)} passed in {time.monotonic() - t0:.1f}s")
    if failures:
        return L.report(log_path, "; ".join(failures[:3]), label)
    print(f"{label}: PASS")
    return 0
