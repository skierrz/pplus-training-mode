"""End-to-end Dolphin smoke test for the shipping TELEMETRY=0 release binary
(build/release/TrainingMode.rel), run through emu.py (`make test-release-smoke`).

  test-release-smoke REL [--restore RESTORE_REL] [--keep-installed]

Unlike normal dev suites (which run on TELEMETRY=1 and inspect TMDB/TMFS/TMSS
RAM debug blocks), this suite boots the actual stripped shipping release REL
with zero debug telemetry hooks:
  1. Verifies the REL image contains none of the stripped telemetry block magics
     (TMDB, TMFS, TMBR, TMSS, TMPD, TMDR, TMSC).
  2. Cold-boots (css_cache=False) from Project+ Offline Launcher into Training
     CSS -> drill list opens -> Training Lab match (Mario vs Fox on FD).
  3. Verifies zero debug/test block log lines, PokemonResource holds the extra
     module, and the game clock advances cleanly.
  4. Drives Lab Menu (Start) -> Stage & Cast -> Fighter Swap via real
     controller input only (Mario -> Peach) and verifies P1's fighter kind
     updates in ftEntryManager (0x00 -> 0x0D) without using TMFS.
  5. Drives real D-pad Savestate save + load and verifies game_frame rewinds
     and resumes cleanly.
  6. Exits Training cleanly back to Training CSS (verifying heap baseline),
     navigates to Offline Versus (sqVsMelee), runs a Peach vs Fox match, exits
     cleanly, and asserts zero Dolphin/OSPanic/log problems.
  7. Restores --restore REL (default build/TrainingMode.rel) into the sandbox
     in a finally block so normal dev runs remain unaffected.
"""
import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as C  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import torture_tests as TT  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

STRIPPED_MAGICS = (b"TMDB", b"TMFS", b"TMBR", b"TMSS", b"TMPD", b"TMDR", b"TMSC")
TELEMETRY_LOG_RE = re.compile(r"(?:debug block|test block at|tracker trace)", re.I)

FT_MARIO = 0x00
FT_PEACH = 0x0C  # ftKind (gmCharacterKind 0x0D maps to ftKind 0x0C)


class ReleaseSmokeError(RuntimeError):
    pass


def _p1_kind(emu):
    g = C.Game(emu)
    en = g.entry(0)
    return en["kinds"][en["active"]]


def _check_rel_is_stripped(rel_path):
    if not os.path.isfile(rel_path):
        raise ReleaseSmokeError(f"release REL not found: {rel_path} (run `make TELEMETRY=0` or `verify_release.py`)")
    with open(rel_path, "rb") as f:
        data = f.read()
    found = [m.decode("ascii") for m in STRIPPED_MAGICS if m in data]
    if found:
        raise ReleaseSmokeError(f"{rel_path} still contains telemetry magics {found}; build with TELEMETRY=0")
    return len(data)


def _real_dpad_savestate_roundtrip(emu):
    # Default D-pad bindings (savestate_tests.py): D-pad Right saves after
    # 12 frames held (with a 24-frame lockout after any save), D-pad Left
    # loads on press.
    gf0 = nav.game_frame(emu)
    pos = len(emu.log_text())
    emu.press(0, ["DRIGHT"], frames=24, after=12)
    m_save = emu.wait_for(
        "D-pad savestate save log",
        lambda: re.search(r"savestate: saved frame (\d+):", emu.log_text()[pos:]),
        180, every=2,
    )
    saved_frame = int(m_save.group(1))
    if saved_frame < gf0:
        raise ReleaseSmokeError(f"saved frame {saved_frame} predates gf0 {gf0}")
    emu.advance(40)
    gf_after_advance = nav.game_frame(emu)
    if gf_after_advance <= saved_frame + 15:
        raise ReleaseSmokeError(f"clock did not advance after save ({saved_frame} -> {gf_after_advance})")

    pos_load = len(emu.log_text())
    emu.press(0, ["DLEFT"], frames=6, after=8)
    m_load = emu.wait_for(
        "D-pad savestate load log",
        lambda: re.search(r"savestate: loaded frame (\d+)", emu.log_text()[pos_load:]),
        180, every=2,
    )
    loaded_frame = int(m_load.group(1))
    if loaded_frame != saved_frame:
        raise ReleaseSmokeError(f"loaded frame {loaded_frame} != saved frame {saved_frame}")
    gf_post = nav.game_frame(emu)
    emu.advance(15)
    gf_resumed = nav.game_frame(emu)
    if gf_resumed <= gf_post:
        raise ReleaseSmokeError(f"clock stalled after savestate load ({gf_post} -> {gf_resumed})")
    return saved_frame, gf_post, gf_resumed


def _real_fighter_swap_mario_to_peach(emu):
    # Open Lab Menu with Start and confirm gameplay tasks are held frozen
    # (gfTaskScheduler STOP_TASKS bit; g_GameFrame.frameCounter keeps ticking).
    pos = len(emu.log_text())
    emu.press(0, ["START"], frames=3, after=10)
    emu.wait_for(
        "Lab Menu open log",
        lambda: re.search(LT.MENU_OPENED, emu.log_text()[pos:]),
        180, every=2,
    )
    sched = emu.ptr(nav.TASK_SCHEDULER)
    if sched is None or (emu.u8(sched + nav.SCHEDULER_FLAGS) & nav.SCHEDULER_STOP_TASKS) == 0:
        raise ReleaseSmokeError("gameplay tasks were not held frozen while Lab Menu open")

    # Master-Detail opens inside Lab options pane: B focuses Category Rail (0 = Lab),
    # Down x6 -> Stage & Cast (6), A -> enters Stage & Cast on row 0 (Fighter Swap),
    # A -> enters Fighter Swap on row 0 (P1 Fighter).
    emu.press(0, ["B"], frames=2, after=5)
    for _ in range(LT.MAIN_STAGE_CAST):
        emu.press(0, [], stick=LT.DOWN, frames=2, after=4)
    emu.press(0, ["A"], frames=3, after=6)
    emu.press(0, ["A"], frames=3, after=8)

    # Alphabetical ROSTER index: Mario = 20, Peach = 27 -> 7 Right taps.
    for _ in range(7):
        emu.press(0, [], stick=LT.RIGHT, frames=2, after=3)
    # Row 0 -> Row 4 (Apply Swap).
    for _ in range(4):
        emu.press(0, [], stick=LT.DOWN, frames=2, after=4)

    pos_swap = len(emu.log_text())
    emu.press(0, ["A"], frames=3, after=10)
    emu.wait_for(
        "Fighter Swap complete (Mario -> Peach)",
        lambda: re.search(r"swap: complete after (\d+) frames", emu.log_text()[pos_swap:]),
        480, every=4,
    )
    emu.advance(30)
    kind_now = _p1_kind(emu)
    if kind_now != FT_PEACH:
        raise ReleaseSmokeError(f"P1 fighter kind after swap is {kind_now}, expected Peach ({FT_PEACH:#x})")
    return kind_now


def cmd_test_release_smoke(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-release-smoke")
    ap.add_argument("rel", help="path to TELEMETRY=0 release TrainingMode.rel")
    ap.add_argument("--restore", default="", help="REL to re-install in the sandbox after finishing")
    ap.add_argument("--keep-installed", action="store_true", help="do not restore --restore REL afterward")
    ap.add_argument("--strict-mmu", action="store_true",
                    help="run under Cached Interpreter with MMU=True, Fastmem=False, PageTableFastmem=False, AccurateCPUCache=True")
    ap.add_argument("--strict-wii", action="store_true",
                    help="run under full real-Wii profile (strict MMU + AccurateCPUCache + synchronous DSP LLE + real disc speed)")
    opts = ap.parse_args(rest)

    label = "test-release-smoke"
    t0 = time.monotonic()
    res = C.Result(label)
    log_path = ""
    why = ""
    step = "static-check"
    installed_release = False

    try:
        rel_bytes = _check_rel_is_stripped(opts.rel)
        res.row("release REL stripped of telemetry magics", "0 magics", f"clean ({rel_bytes:,} B)", True)

        step = "install-release"
        E.cmd_install(opts.rel)
        installed_release = True

        step = "cold-boot-and-training"
        # Use 2 pads so the Versus hop at the end can join P1 + P2 cleanly.
        run_args = E.DETERMINISTIC_ARGS + ["-C", "Dolphin.Core.SIDevice1=6"]
        if opts.strict_mmu or opts.strict_wii:
            run_args += [
                "-C", "Dolphin.Core.CPUCore=5",
                "-C", "Dolphin.Core.MMU=True",
                "-C", "Dolphin.Core.Fastmem=False",
                "-C", "Dolphin.Core.PageTableFastmem=False",
                "-C", "Dolphin.Core.AccurateCPUCache=True",
                "-C", "Dolphin.Core.LowDCBZHack=False",
                "-C", "Dolphin.Core.FPRF=True",
                "-C", "Dolphin.Core.AccurateNaNs=True",
                "-C", "Dolphin.Core.RAMOverrideEnable=False",
            ]
        if opts.strict_wii:
            run_args += [
                "-a", "LLE",
                "-C", "Dolphin.Core.DSPHLE=False",
                "-C", "Dolphin.Core.DSPThread=False",
                "-C", "Dolphin.Core.FastDiscSpeed=False",
            ]
        with E.harness_run(E.headless_backend(), run_args, allow_null=True, css_cache=False) as (_proc, emu):
            log_path = emu.log_path
            boot_pos = len(emu.log_text())
            nav.boot_to_training_css(emu)
            res.row("cold boot to Training CSS (TELEMETRY=0)", "scSelctCharacter / sqTraining",
                    str(nav.scene(emu)[:2]), nav.scene(emu)[:2] == ("scSelctCharacter", "sqTraining"))

            step = "training-match"
            nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
            emu.advance(45)
            kind0 = _p1_kind(emu)
            res.row("P1 starts as Mario in Training match", hex(FT_MARIO),
                    hex(kind0) if kind0 is not None else "None", kind0 == FT_MARIO)

            table = L.heap_table(emu)
            poke = table.get("PokemonResource")
            assist = table.get("AssistFigureResource")
            poke_ok = poke is not None and poke[2] == 1
            assist_ok = assist is not None and assist[2] == 1
            res.row("extra/extra2 loaded in PokemonResource & AssistFigureResource",
                    "1 block / 1 block", f"poke={poke}, assist={assist}", poke_ok and assist_ok)

            match_log = emu.log_text()[boot_pos:]
            telem_hits = TELEMETRY_LOG_RE.findall(match_log)
            res.row("zero telemetry debug blocks logged", "0", str(telem_hits[:4] or 0), not telem_hits)

            step = "fighter-swap"
            kind1 = _real_fighter_swap_mario_to_peach(emu)
            res.row("real-controller Fighter Swap (Mario -> Peach)", hex(FT_PEACH), hex(kind1), kind1 == FT_PEACH)

            step = "savestate-roundtrip"
            saved_f, post_f, resumed_f = _real_dpad_savestate_roundtrip(emu)
            res.row("D-pad savestate save/load + clock resume",
                    "rewind & advance", f"saved={saved_f} post={post_f} resumed={resumed_f}", True)

            step = "training-exit"
            exit_pos = len(emu.log_text())
            nav.finish_training(emu)
            emu.advance(45)
            at_css = nav.scene(emu)[:2] == ("scSelctCharacter", "sqTraining")
            table_after = L.heap_table(emu)
            poke_after = table_after.get("PokemonResource")
            assist_after = table_after.get("AssistFigureResource")
            unloaded_ok = (poke_after is None or poke_after[2] == 0) and (assist_after is None or assist_after[2] == 0)
            exit_log = emu.log_text()[exit_pos:]
            baseline_ok = "back to baseline: yes" in exit_log
            res.row("clean Training exit + extra2/extra/match LIFO unload", "sqTraining, baseline yes",
                    f"{nav.scene(emu)[:2]}, poke={poke_after}, assist={assist_after}, base={baseline_ok}",
                    at_css and unloaded_ok and baseline_ok)

            step = "versus-smoke"
            TT.training_css_to_versus_css(emu)
            for port, ch in ((0, "peach"), (1, "fox")):
                area = nav.css_area(emu, port)
                if not area or area["kind"] == 0:
                    emu.press(port, ["A"], frames=4, after=10)
                    emu.wait_for(f"VS player {port + 1} join",
                                 lambda p=port: (nav.css_area(emu, p) or {}).get("kind") in (1, 2), 180, every=2)
                emu.advance(5)
                if (nav.css_area(emu, port) or {}).get("held"):
                    nav.drop_own_token(emu, port, ch)
            emu.advance(10)
            nav.press_until(emu, "VS stage select", ["START"], lambda: nav.scene(emu)[0] == "scSelStage", 600)
            nav.pick_stage(emu, "final_destination")
            nav.wait_match_start(emu)
            vf0 = nav.game_frame(emu)
            emu.advance(30)
            vf1 = nav.game_frame(emu)
            res.row("Offline Versus match runs cleanly", "clock advancing", f"{vf0} -> {vf1}", vf1 > vf0)

            # Exit VS match cleanly via Pause (Start) -> L+R+A+Start (No Contest).
            left_melee = False
            for _attempt in range(3):
                emu.hold(0, buttons=["START"])
                emu.advance(18)
                emu.neutral(0)
                emu.advance(8)
                emu.hold(0, buttons=["L", "R", "A", "START"])
                emu.advance(12)
                emu.neutral(0)
                for _ in range(30):
                    emu.advance(4)
                    if nav.scene(emu)[0] != "scMelee":
                        left_melee = True
                        break
                if left_melee:
                    break
            res.row("Offline Versus match exited cleanly", "left scMelee", nav.scene(emu)[0], left_melee)

        full_log = E.read_log(log_path)
        bad = L.problems(full_log)
        res.row("zero Dolphin/OSPanic/log problem lines", "0", str(bad[:3] or 0), not bad)
        if "back to baseline: NO" in full_log:
            res.row("heap returned to baseline on unload", "YES", "NO", False)
    except (OSError, HarnessError, Timeout, nav.NavError, ReleaseSmokeError, C.CpuError, ValueError) as e:
        why = f"{step}: {e}"
    finally:
        if installed_release and opts.restore and not opts.keep_installed:
            if os.path.isfile(opts.restore):
                print(f"restoring sandbox plugin: {opts.restore}")
                E.cmd_install(opts.restore)

    print()
    print(f"{'stage':<20} {'check':<48} {'expected':<28} observed")
    for name, what, exp, obs, ok in res.table:
        print(f"{'' if ok else '!'}{name:<19} {what[:48]:<48} {exp[:28]:<28} {obs}")
    print(f"time: {time.monotonic() - t0:.1f}s")

    if not why and not res.ok:
        why = "one or more release smoke checks failed"
    if why:
        return L.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0
