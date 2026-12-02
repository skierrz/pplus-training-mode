"""Standalone headless Dolphin verification helper for CPU AI hardening.

Exercises:
  - Perfect Shield parabolic projectile prediction (Peach turnip arc, Mario
    bouncing fireball) plus straight-line laser regression parity (Fox laser).
  - PPlusAI offstage recovery and Counter Action sanity across representative
    P+ 3.2.1b archetypes (Quick Attack, Teleport, Tether/Flip, PK Thunder,
    Boost Up-B, Wall-Climb, Aura Cancel).

Usage (with Dolphin / SD_FOLDER configured in environment like emu.py):
  py -3.10 scripts/cpu_roster_hardening_check.py build/TrainingMode.rel [--only NAME ...] [--list]
"""
import argparse
import os
import sys
import time

sys.dont_write_bytecode = True
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import cpu_tests as CT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import plugin_input as PI  # noqa: E402
import recovery_combo_tests as RC  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

# (gmCharacterKind, CSS icon id) from BrawlHeaders gm/gm_lib.h and nav.CSS_ID.
CHARS = {
    "mario": (0x00, 0x00),
    "fox": (0x07, 0x07),
    "peach": (0x0D, 0x0D),
    "pikachu": (0x08, 0x08),
    "sheik": (0x0F, 0x0F),
    "zero_suit_samus": (0x04, 0x04),
    "lucas": (0x1B, 0x19),
    "ivysaur": (0x22, 0x2C),
    "olimar": (0x1A, 0x18),
    "lucario": (0x24, 0x20),
    "rob": (0x26, 0x22),
    "knuckles": (0x35, 0x30),
    "sonic": (0x2B, 0x27),
}

RECOVERY_ARCHETYPES = (
    "pikachu",
    "sheik",
    "zero_suit_samus",
    "lucas",
    "rob",
    "knuckles",
    "sonic",
    "lucario",
    "ivysaur",
    "olimar",
)

ALL_SCENARIOS = [
    "ps-peach-turnip-arc",
    "ps-mario-fireball-arc",
    "ps-fox-laser-linear",
] + [f"rec-{name}" for name in RECOVERY_ARCHETYPES]


class CheckError(RuntimeError):
    pass


def scenario_ps_peach_turnip(r):
    """Perfect Shield against a lobbed Peach turnip arc (Peach P1 vs Fox CPU)."""
    res = CT.Result("ps-peach-turnip-arc")
    CT.ps_save_state(r, "hardening-ps-turnip")

    def fire_turnip_lob(i, _rows):
        if i == 0:
            r.emu.hold(0, buttons=["B"], stick=(128, 0))
        elif i == 3:
            r.emu.neutral(0)
        elif i == 45:
            # Up-forward diagonal throw produces a steep parabolic arc.
            r.emu.hold(0, buttons=["A"], stick=(225, 225))
        elif i == 48:
            r.emu.neutral(0)

    CT.ps_projectile_check(r, res, "Peach lobbed turnip", "hardening-ps-turnip",
                           fire_turnip_lob, frames=140, place=(-25.0, 22.0), check_early=45)
    return res


def scenario_ps_mario_fireball(r):
    """Perfect Shield against Mario's arcing/bouncing fireball (Mario P1 vs Fox CPU)."""
    res = CT.Result("ps-mario-fireball-arc")
    CT.ps_save_state(r, "hardening-ps-fireball")
    CT.ps_projectile_check(r, res, "Mario fireball", "hardening-ps-fireball",
                           CT.ps_fire_b(r), frames=120, place=(-25.0, 25.0))
    return res


def scenario_ps_fox_laser(r):
    """Perfect Shield straight-line parity check (Fox P1 laser vs Mario CPU)."""
    res = CT.Result("ps-fox-laser-linear")
    CT.ps_save_state(r, "hardening-ps-laser")
    CT.ps_projectile_check(r, res, "Fox laser", "hardening-ps-laser",
                           CT.ps_fire_b(r), frames=80, place=(-30.0, 30.0))
    return res


def scenario_recovery_and_counter(r, fighter_name):
    """PPlusAI offstage recovery + grounded Counter Action sanity for one archetype."""
    res = CT.Result(f"rec-{fighter_name}")
    RC.write_combo_settings(r.emu, r.opt.base, enabled=0)
    RC.configure_lab_cpu(r, RC.RECOVERY_PPLUS_AI)
    r.opt.cpu_percent(0, False)
    r.emu.advance(10)
    RC.wait_cpu_grounded_center(r)

    # 1. Grounded Counter Action sanity (Jab out of hitstun / neutral cue check).
    en = r.g.entry(CT.CPU)
    r.opt.set(control=CT.LAB, behavior=0, tdi=CT.TDI["None"], sdiAmount=0,
              counterGround=13, counterAir=1, counterShield=1, counterDelay=0,
              tech=CT.TECH["In Place"], getup=CT.GETUP["Stand"], grabEscape=0)
    RC.write_cpu_recovery(r.emu, r.opt.base, RC.RECOVERY_PPLUS_AI)
    CT.put_fighter(r, r.g.entry(CT.P1), -12.0, 0.0)
    CT.put_fighter(r, en, 4.0, 0.0)
    r.emu.advance(4)
    r.emu.hold(0, buttons=["A"])
    r.emu.advance(3)
    r.emu.neutral(0)
    saw_counter = False
    for _ in range(90):
        r.emu.advance(1)
        f = r.g.fighter(en)
        if f["status"] == CT.STATUS["Attack"]:
            saw_counter = True
            break
    res.row("grounded Jab counter fires cleanly", "Attack (0x24)", str(saw_counter), saw_counter)

    # 2. PPlusAI offstage recovery check (AI stays silenced and CPU returns to stage).
    RC.configure_lab_cpu(r, RC.RECOVERY_PPLUS_AI)
    r.opt.cpu_percent(0, False)
    CT.put_fighter(r, r.g.entry(CT.P1), -45.0, 0.0)
    CT.put_fighter(r, en, 40.0, 0.0)
    r.emu.advance(8)
    RC.wait_cpu_grounded_center(r)

    if fighter_name == "lucas":
        start_f = RC.walk_cpu_offstage(r, target_x=98.0, spend_dj=True, target_y=-16.0, max_frames=320)
    else:
        start_f = RC.walk_cpu_offstage(r, target_x=104.0)
    res.check(f"started offstage (x={start_f['x']:.1f}, y={start_f['y']:.1f}, air={start_f['air']})",
              start_f["air"] and start_f["x"] >= 88.0)

    slot = en["slot"]
    ai_silenced = True
    saw_move = False
    returned = False
    died = False
    max_status = 0
    for _ in range(420):
        r.emu.advance(1)
        f = r.g.fighter(en)
        st = f["status"]
        if r.g.ai_flag(slot) != 0:
            ai_silenced = False
        if st in CT.GONE:
            died = True
            break
        if st >= 0x112 or st in (CT.STATUS["Jump_Aerial"], 0x0D, 0x84, 0x85, 0x7F):
            saw_move = True
            if st > max_status:
                max_status = st
        if not f["air"] and abs(f["x"]) <= RC.FD_EDGE_X and st not in (CT.STATUS["Cliff_Catch"], CT.STATUS["Cliff_Wait"]):
            returned = True
            break

    res.row("AI stays silenced during PPlusAI", "0", "0" if ai_silenced else "nonzero", ai_silenced)
    res.row("triggered recovery jump/special", "True", f"{saw_move} (maxSt={max_status:#x})", saw_move)
    res.row("returned on stage without KO", f"|x|<={RC.FD_EDGE_X:.1f}",
            f"returned={returned} died={died}", returned and not died)
    return res


def main(argv=None):
    ap = argparse.ArgumentParser(prog="cpu_roster_hardening_check.py")
    ap.add_argument("rel", nargs="?", default="build/TrainingMode.rel",
                    help="Path to built TrainingMode.rel (installed by caller or emu.py)")
    ap.add_argument("--only", nargs="*", default=None, help="Run only named scenarios")
    ap.add_argument("--list", action="store_true", help="List available scenarios and exit")
    opts = ap.parse_args(argv)

    wanted = [s for s in ALL_SCENARIOS if not opts.only or s in opts.only]
    if opts.list:
        for s in wanted:
            print(s)
        return 0
    if not wanted:
        E.die(f"no scenarios matched --only {opts.only!r}")

    label = "cpu-roster-hardening"
    backend = E.headless_backend()
    t0 = time.monotonic()
    why, step, log_path, results = "", "boot", "", []

    def run_one(name, fn):
        try:
            res = fn()
        except (KeyError, IndexError, TypeError, ValueError, AttributeError,
                ZeroDivisionError, CT.CpuError, CheckError) as exc:
            res = CT.Result(name)
            res.check(f"{name} stopped: {exc!r}", False)
        res.key = name
        print(f"{res.name}: {'PASS' if res.ok else 'FAIL'}", flush=True)
        for line in res.lines:
            print("  " + line, flush=True)
        results.append(res)

    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            r = CT.Runner(emu)
            current_pair = None

            def ensure_pair(p1_name, cpu_name):
                nonlocal current_pair
                emu.h.call("resume")
                if current_pair != (p1_name, cpu_name):
                    if nav.scene(emu)[0] == "scMelee":
                        nav.finish_training(emu)
                    nav.start_quick_match(emu, "final_destination",
                                          p1=CHARS[p1_name], cpu=CHARS[cpu_name])
                    emu.advance(45)
                    current_pair = (p1_name, cpu_name)
                r.refresh()

            try:
                step = "boot"
                nav.boot_to_training_css(emu)

                if "ps-peach-turnip-arc" in wanted:
                    step = "ps-peach-turnip-arc"
                    ensure_pair("peach", "fox")
                    run_one(step, lambda: scenario_ps_peach_turnip(r))

                if "ps-mario-fireball-arc" in wanted:
                    step = "ps-mario-fireball-arc"
                    ensure_pair("mario", "fox")
                    run_one(step, lambda: scenario_ps_mario_fireball(r))

                if "ps-fox-laser-linear" in wanted:
                    step = "ps-fox-laser-linear"
                    ensure_pair("fox", "mario")
                    run_one(step, lambda: scenario_ps_fox_laser(r))

                for fighter in RECOVERY_ARCHETYPES:
                    name = f"rec-{fighter}"
                    if name not in wanted:
                        continue
                    step = name
                    ensure_pair("mario", fighter)
                    run_one(name, lambda f=fighter: scenario_recovery_and_counter(r, f))

                step = "finish"
                emu.h.call("resume")
                if nav.scene(emu)[0] == "scMelee":
                    nav.finish_training(emu)
                emu.advance(40)
            except (Timeout, nav.NavError, HarnessError, CT.CpuError, LT.LabError, PI.InputError, CheckError) as exc:
                why = f"{step}: {exc}"
    except (OSError, HarnessError, Timeout, ValueError) as exc:
        why = why or f"{step}: {exc}"

    log = E.read_log(log_path) if log_path else ""
    bad = L.problems(log)
    for line in bad:
        print(f"problem: {line}")
    if not why and bad:
        why = "problem lines in the log"
    if not why:
        why = CT.cpu_report(log)
    print(f"time: {time.monotonic() - t0:.1f}s")
    if not why and not all(res.ok for res in results):
        why = "a scenario failed: " + ", ".join(res.name for res in results if not res.ok)
    if not why and not results:
        why = "no scenario ran"
    if why:
        return L.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
