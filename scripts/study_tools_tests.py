"""Permanent Dolphin regression suite for Study Tools, Lab Aids, and Techchase Defense:

  test-study-tools REL [--only NAME ...] [--list] [--keep-going]

Covers extra_lab (XLAB) Study Tools modals (Move & Kill % Lab, Attack Stat Editor
with live MEM2 PSA patching, Share Setup Code), Tech Guide modal, Warm-Up Playlist
with live wavedash progression, Auto-Fade Aids tier step-down, 2D Threat Range
and Proximity Trigger firing, plus extra_scen (XSCN) Techchase Defense role and
clean LIFO module unload.

Scenarios:
  study-tools-modals     Sensible defaults, Move & Kill % Lab (modal 1), Attack
                         Stat Editor live MEM2 edit (modal 2, dirtyCount >= 1),
                         and Share Setup Code generation (modal 3, shareLen > 0).
  tech-guide-warmup-fade Tech Guide (modal 4), Auto-Fade Aids enable (TMAF),
                         Warm-Up Playlist (modal 5) live Fox wavedash progression
                         triggering Fade Aids step-down, and routine completion.
  threat-range-proximity Threat Range: Both (TMWB) + Proximity Trigger: Approach
                         Poke live firing when Fox enters Marth's poke bubble.
  techchase-defense      XSCN Techchase Role: Defense live CPU punish (damage > 0),
                         live Tech In-Place + Spotdodge escape (TMSC.comps++),
                         and clean LIFO unload back to baseline.
"""
import argparse
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import drill_tests as DT  # noqa: E402
import emu as E  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

MAGIC_TMWB = b"TMWB"  # 0x544D5742
MAGIC_TMAF = b"TMAF"  # 0x544D4146
MAGIC_TMSM = 0x544D534D
MAGIC_TMSC = b"TMSC"

SCENARIOS = [
    "study-tools-modals",
    "tech-guide-warmup-fade",
    "threat-range-proximity",
    "techchase-defense",
]


class StudyToolsError(RuntimeError):
    pass


def find_module_base(emu, tag):
    hits = re.findall(rf"module {tag}: loaded .*? at ([0-9a-fA-F]{{8}})", emu.log_text())
    if not hits:
        raise StudyToolsError(f"module {tag} load line not found in Dolphin log")
    return int(hits[-1], 16)


def find_magic_near(emu, base, magic, scan_len=0x50000):
    chunk = 0x8000
    for off in range(0, scan_len, chunk):
        data = emu.read(base + off, min(chunk, scan_len - off))
        pos = 0
        while True:
            idx = data.find(magic, pos)
            if idx < 0:
                break
            if (idx % 4) == 0:
                return base + off + idx
            pos = idx + 1
    raise StudyToolsError(f"{magic!r} block not found near 0x{base:08x}")


def find_tmsm(emu, since_pos=0):
    hits = re.findall(r"study_tools: debug block at ([0-9a-fA-F]{8})", emu.log_text()[since_pos:])
    if not hits:
        hits = re.findall(r"study_tools: debug block at ([0-9a-fA-F]{8})", emu.log_text())
    if not hits:
        raise StudyToolsError("study_tools TMSM debug block address not found in log")
    return int(hits[-1], 16)


def read_tmsm(emu, addr):
    raw = emu.read(addr, 0x20)
    (
        magic, open_modal, p1_kind, sub_id,
        startup, faf, kill_no_di, kill_surv_di, cc_tumble,
        dirty_count, share_len, draw_calls,
    ) = struct.unpack(">IIiiHHhhhHHH", raw)
    return {
        "magic": magic, "openModal": open_modal, "p1FtKind": p1_kind, "subId": sub_id,
        "startup": startup, "faf": faf, "killNoDi": kill_no_di, "killSurvDi": kill_surv_di,
        "ccTumble": cc_tumble, "dirtyCount": dirty_count, "shareLen": share_len,
        "drawCalls": draw_calls,
    }


def read_tmwb(emu, addr):
    raw = emu.read(addr, 0x20)
    magic, frame, tr, tt, az, lfa, tfc, bdc, wp, wpr, wsi, wpp, wsr, wtr, wdc = struct.unpack(
        ">IIBBBBIIBBBBHHI", raw
    )
    return {
        "magic": magic, "frame": frame, "threatRangeMode": tr, "threatTriggerMode": tt,
        "activeZone": az, "lastFiredAction": lfa, "triggerFireCount": tfc, "bubbleDrawCount": bdc,
        "warmupPhase": wp, "warmupPreset": wpr, "warmupStageIdx": wsi, "warmupPassPct": wpp,
        "warmupStageReps": wsr, "warmupTotalReps": wtr, "warmupDrawCount": wdc,
    }


def read_tmaf(emu, addr):
    raw = emu.read(addr, 0x10)
    magic, en, tier, pct, trans, reps, changes = struct.unpack(">IBBBBII", raw)
    return {
        "magic": magic, "enabled": en, "tier": tier, "rollingPct": pct,
        "lastTrans": trans, "totalReps": reps, "tierChanges": changes,
    }


def read_tmsc(emu, addr):
    raw = emu.read(addr, 0x50)
    magic, frame, _scratch, resets, comps = struct.unpack(">IIIII", raw[:20])
    preset = raw[0x3C]
    return {"magic": magic, "frame": frame, "resets": resets, "comps": comps, "preset": preset}


def tap(emu, btn, frames=3, after=6):
    emu.press(0, [btn], frames=frames, after=after)


def open_rail_category(emu, cat_idx, reset_row=True):
    tap(emu, "START", frames=3, after=12)
    hits = re.findall(r"lab: menu opened .*? main row (\d+), rail (\d+)", emu.log_text())
    cur = int(hits[-1][0]) if hits else 0
    in_rail = (int(hits[-1][1]) == 1) if hits else True
    if not in_rail:
        tap(emu, "B", frames=3, after=8)
    delta = cat_idx - cur
    if delta == 0 and reset_row:
        # Step away and back on the rail so the category page always starts at row 0.
        step_away = "DDOWN" if cat_idx == 0 else "DUP"
        step_back = "DUP" if cat_idx == 0 else "DDOWN"
        tap(emu, step_away, frames=2, after=5)
        tap(emu, step_back, frames=2, after=5)
    else:
        btn = "DDOWN" if delta > 0 else "DUP"
        for _ in range(abs(delta)):
            tap(emu, btn, frames=2, after=5)
    tap(emu, "A", frames=3, after=8)
    return True


def close_lab_menu(emu):
    tap(emu, "START", frames=3, after=12)


class Runner:
    def __init__(self, emu, keep_going=False):
        self.e = emu
        self.keep_going = keep_going
        self.results = []
        self.failures = []
        self.step_name = "boot"
        self.lab_ptrs = None

    def check(self, ok, name, detail):
        if ok:
            self.results.append((name, detail))
        else:
            self.failures.append(f"{name}: {detail}")
            if not self.keep_going:
                raise StudyToolsError(f"{name}: {detail}")

    def ensure_general_lab(self):
        if self.lab_ptrs is not None and nav.scene(self.e)[0] == "scMelee":
            return self.lab_ptrs
        e = self.e
        e.neutral(0)
        if nav.scene(e)[0] == "scMelee":
            nav.finish_training(e)
            e.advance(25)
        if nav.scene(e)[0] != "scSelctCharacter":
            nav.boot_to_training_css(e, drill_list="keep")
        e.wait_for("menu attached", lambda: "] menu: attached" in e.log_text(), 240, every=4)
        if nav.drill_list_state(e) != "open":
            e.press(0, ["L", "R"], frames=4, after=8)
            e.wait_for("drill list open", lambda: nav.drill_list_state(e) == "open", 180, every=2)
        e.advance(6)
        DT.go_to_page(e, "All Modes", "R")
        DT.go_to_row(e, 0)  # Training Lab
        tap(e, "A", frames=3, after=10)
        e.wait_for("drill list closed", lambda: nav.drill_list_state(e) == "closed", 180, every=2)
        mpos = len(e.log_text())
        e.mark("study-tools: General Lab Fox vs Marth on Battlefield")
        nav.start_training_match(e, "fox", "marth", stage="battlefield", seed_rng=True)
        e.advance(20)
        xlab = find_module_base(e, "XLAB")
        self.lab_ptrs = {
            "tmwb": find_magic_near(e, xlab, MAGIC_TMWB),
            "tmaf": find_magic_near(e, xlab, MAGIC_TMAF),
            "tmsm": find_tmsm(e, mpos),
        }
        return self.lab_ptrs


def sc_study_tools_modals(t):
    e = t.e
    ptrs = t.ensure_general_lab()
    wb0 = read_tmwb(e, ptrs["tmwb"])
    af0 = read_tmaf(e, ptrs["tmaf"])
    sm0 = read_tmsm(e, ptrs["tmsm"])
    t.check(
        sm0["magic"] == MAGIC_TMSM and sm0["openModal"] == 0
        and wb0["threatRangeMode"] == 0 and wb0["threatTriggerMode"] == 0
        and wb0["warmupPhase"] == 0 and af0["enabled"] == 0,
        "wave-b-sensible-defaults",
        f"openModal={sm0['openModal']} tr={wb0['threatRangeMode']} tt={wb0['threatTriggerMode']} "
        f"wp={wb0['warmupPhase']} af={af0['enabled']}",
    )

    # Display (rail 3) -> Debug & Collision (row 8) -> Move & Kill % Lab (row 11).
    open_rail_category(e, 3)
    for _ in range(8):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "A", frames=3, after=8)  # Enter Debug & Collision
    for _ in range(11):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "A", frames=3, after=14)  # Open Move & Kill % Lab (modal 1)
    sm1 = read_tmsm(e, ptrs["tmsm"])
    t.check(
        sm1["openModal"] == 1 and sm1["startup"] > 0 and sm1["faf"] > 0 and sm1["killNoDi"] >= 0,
        "study-move-kill-lab-modal",
        f"modal={sm1['openModal']} sub={sm1['subId']} startup={sm1['startup']} faf={sm1['faf']} "
        f"kill={sm1['killNoDi']}/{sm1['killSurvDi']}",
    )
    tap(e, "B", frames=3, after=10)  # Back to Debug & Collision (cursor stays on row 11)

    # Move down 1 -> row 12 = Attack Stat Editor (modal 2); edit Damage -> dirtyCount >= 1.
    tap(e, "DDOWN", frames=2, after=5)
    tap(e, "A", frames=3, after=14)
    sm2a = read_tmsm(e, ptrs["tmsm"])
    tap(e, "DDOWN", frames=2, after=5)  # Hitbox
    tap(e, "DDOWN", frames=2, after=5)  # Damage
    tap(e, "DRIGHT", frames=3, after=8)  # +1% live MEM2 PSA patch
    sm2b = read_tmsm(e, ptrs["tmsm"])
    t.check(
        sm2a["openModal"] == 2 and sm2b["openModal"] == 2 and sm2b["dirtyCount"] >= 1,
        "study-attack-editor-live-patch",
        f"modal={sm2b['openModal']} dirty={sm2a['dirtyCount']}->{sm2b['dirtyCount']}",
    )
    # Undo live patch cleanly via DLEFT and verify dirtyCount returns to 0.
    tap(e, "DLEFT", frames=3, after=8)
    sm2c = read_tmsm(e, ptrs["tmsm"])
    t.check(
        sm2c["openModal"] == 2 and sm2c["dirtyCount"] == 0,
        "study-attack-editor-undo",
        f"modal={sm2c['openModal']} dirty={sm2b['dirtyCount']}->{sm2c['dirtyCount']}",
    )
    tap(e, "B", frames=3, after=10)
    tap(e, "B", frames=3, after=8)  # Debug & Collision -> Display
    tap(e, "B", frames=3, after=8)  # Display -> Left Rail

    # Move up 3 on rail (Display -> Lab) -> row 9 = Share Setup Code (modal 3).
    for _ in range(3):
        tap(e, "DUP", frames=2, after=4)
    tap(e, "A", frames=3, after=8)
    for _ in range(9):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "A", frames=3, after=14)
    sm3 = read_tmsm(e, ptrs["tmsm"])
    t.check(
        sm3["openModal"] == 3 and sm3["shareLen"] > 0,
        "study-share-code-modal",
        f"modal={sm3['openModal']} shareLen={sm3['shareLen']}",
    )
    tap(e, "B", frames=3, after=10)
    close_lab_menu(e)


def sc_tech_guide_warmup_fade(t):
    e = t.e
    ptrs = t.ensure_general_lab()

    # Lab (rail 0) -> row 11 = Tech Guide (modal 4).
    open_rail_category(e, 0)
    for _ in range(11):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "A", frames=3, after=14)
    sm4 = read_tmsm(e, ptrs["tmsm"])
    t.check(sm4["openModal"] == 4, "wave-b-tech-guide-modal", f"modal={sm4['openModal']}")
    tap(e, "R", frames=3, after=6)
    tap(e, "B", frames=3, after=10)
    close_lab_menu(e)

    # OSDs (rail 4) -> visible row 10 (Save to Custom hidden when Preset == Off) = Fade Aids on Streak: On.
    open_rail_category(e, 4)
    for _ in range(10):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "DRIGHT", frames=2, after=6)
    close_lab_menu(e)
    e.advance(6)
    af1 = read_tmaf(e, ptrs["tmaf"])
    t.check(af1["enabled"] == 1, "wave-b-fade-aids-on", f"enabled={af1['enabled']} tier={af1['tier']}")

    # Lab (rail 0) -> row 10 = Warm-Up Playlist (modal 5) -> Start Routine.
    open_rail_category(e, 0)
    for _ in range(10):
        tap(e, "DDOWN", frames=2, after=4)
    tap(e, "A", frames=3, after=14)
    sm5 = read_tmsm(e, ptrs["tmsm"])
    t.check(sm5["openModal"] == 5, "wave-b-warmup-modal", f"modal={sm5['openModal']}")
    tap(e, "DDOWN", frames=2, after=6)
    tap(e, "A", frames=3, after=18)  # Start Routine auto-closes menus
    wb1 = read_tmwb(e, ptrs["tmwb"])
    t.check(wb1["warmupPhase"] == 1, "wave-b-warmup-running", f"phase={wb1['warmupPhase']}")

    # Perform real Fox wavedashes until Warm-Up reps climb and Fade Aids steps down to tier >= 1.
    got_reps = False
    got_fade_step = False
    for idx in range(26):
        sx = 216 if (idx & 1) == 0 else 40
        e.press(0, ["X"], frames=2, after=2)
        e.hold(0, buttons=["L"], stick=(sx, 64))
        e.advance(4)
        e.neutral(0)
        e.advance(14)
        wb_c = read_tmwb(e, ptrs["tmwb"])
        af_c = read_tmaf(e, ptrs["tmaf"])
        if wb_c["warmupStageReps"] >= 5:
            got_reps = True
        if af_c["tier"] >= 1:
            got_fade_step = True
            break
    t.check(got_reps, "wave-b-warmup-live-reps", f"TMWB={read_tmwb(e, ptrs['tmwb'])}")
    t.check(got_fade_step, "wave-b-fade-aids-tier-step", f"TMAF={read_tmaf(e, ptrs['tmaf'])}")

    # Reopen Warm-Up modal (Lab remembers row 10) and skip all 4 stages -> Complete (phase 3).
    open_rail_category(e, 0)
    tap(e, "A", frames=3, after=14)
    tap(e, "DDOWN", frames=2, after=5)
    tap(e, "DDOWN", frames=2, after=5)  # Skip Stage
    for _ in range(4):
        tap(e, "A", frames=3, after=6)
    tap(e, "B", frames=3, after=10)
    close_lab_menu(e)
    e.advance(8)
    wb_done = read_tmwb(e, ptrs["tmwb"])
    t.check(wb_done["warmupPhase"] == 3, "wave-b-warmup-complete", f"phase={wb_done['warmupPhase']}")

    # Turn Fade Aids back Off.
    open_rail_category(e, 4)
    for _ in range(11):
        tap(e, "DDOWN", frames=2, after=3)
    tap(e, "DLEFT", frames=2, after=6)
    close_lab_menu(e)


def sc_threat_range_proximity(t):
    e = t.e
    ptrs = t.ensure_general_lab()

    # Display (rail 3) -> Overlays & Bars (row 2) -> Threat Range (row 7) -> Both (3).
    open_rail_category(e, 3)
    tap(e, "DDOWN", frames=2, after=5)
    tap(e, "DDOWN", frames=2, after=5)
    tap(e, "A", frames=3, after=8)
    for _ in range(7):
        tap(e, "DDOWN", frames=2, after=4)
    for _ in range(3):
        tap(e, "DRIGHT", frames=2, after=5)
    close_lab_menu(e)
    e.advance(6)
    wb_tr = read_tmwb(e, ptrs["tmwb"])
    t.check(
        wb_tr["threatRangeMode"] == 3 and wb_tr["bubbleDrawCount"] > 0,
        "wave-b-threat-range-both",
        f"threatRangeMode={wb_tr['threatRangeMode']} draws={wb_tr['bubbleDrawCount']}",
    )

    # CPU (rail 1) -> Proximity Trigger (row 16) -> Approach Poke (1).
    open_rail_category(e, 1)
    for _ in range(16):
        tap(e, "DDOWN", frames=2, after=3)
    tap(e, "DRIGHT", frames=2, after=6)
    close_lab_menu(e)
    e.advance(6)
    wb_pt0 = read_tmwb(e, ptrs["tmwb"])
    t.check(
        wb_pt0["threatTriggerMode"] == 1,
        "wave-b-proximity-trigger-armed",
        f"threatTriggerMode={wb_pt0['threatTriggerMode']}",
    )

    # Walk Fox toward Marth until Proximity Trigger fires Approach Poke.
    e.press(0, ["DDOWN"], frames=4, after=10)
    g = CT.Game(e)
    for _ in range(90):
        p1s = g.fighter(g.entry(0))
        cpus = g.fighter(g.entry(1))
        sx = 200 if cpus["x"] > p1s["x"] else 56
        e.hold(0, buttons=[], stick=(sx, 128))
        e.advance(2)
        if read_tmwb(e, ptrs["tmwb"])["triggerFireCount"] >= 1:
            break
    e.neutral(0)
    e.advance(4)
    wb_pt1 = read_tmwb(e, ptrs["tmwb"])
    t.check(
        wb_pt1["triggerFireCount"] >= 1 and wb_pt1["lastFiredAction"] == 1,
        "wave-b-proximity-trigger-fired",
        f"fires={wb_pt1['triggerFireCount']} lastAction={wb_pt1['lastFiredAction']}",
    )


def sc_techchase_defense(t):
    e = t.e
    if nav.scene(e)[0] == "scMelee":
        nav.finish_training(e)
        e.advance(25)
        t.lab_ptrs = None
    if nav.scene(e)[0] != "scSelctCharacter":
        nav.boot_to_training_css(e, drill_list="keep")
    e.wait_for("menu attached", lambda: "] menu: attached" in e.log_text(), 240, every=4)
    if nav.drill_list_state(e) != "open":
        e.press(0, ["L", "R"], frames=4, after=8)
        e.wait_for("drill list open", lambda: nav.drill_list_state(e) == "open", 180, every=2)
    e.advance(6)
    DT.go_to_page(e, "Scenarios", "R")
    DT.go_to_row(e, 1)  # Techchase
    tap(e, "A", frames=3, after=10)
    e.wait_for("drill list closed", lambda: nav.drill_list_state(e) == "closed", 180, every=2)
    e.mark("study-tools: Techchase Defense Fox vs Falcon on Battlefield")
    nav.start_training_match(e, "fox", "captain_falcon", stage="battlefield", seed_rng=True)
    e.advance(20)

    xscn = find_module_base(e, "XSCN")
    tmsc = find_magic_near(e, xscn, MAGIC_TMSC)
    sc0 = read_tmsc(e, tmsc)
    t.check(sc0["preset"] == 2, "techchase-scen-init", f"preset={sc0['preset']}")

    # Switch Role: Offense -> Defense on Tab 0 Row 0.
    tap(e, "START", frames=3, after=12)
    tap(e, "A", frames=3, after=8)
    tap(e, "DRIGHT", frames=3, after=10)
    close_lab_menu(e)
    e.advance(10)

    # Rep 1: missed tech -> CPU Falcon pursues and lands real hit.
    e.press(0, ["DLEFT"], frames=4, after=2)
    g = CT.Game(e)
    punished_dmg = 0.0
    for _ in range(70):
        e.advance(2)
        dmg = g.fighter(g.entry(0))["damage"]
        if dmg > 0.0:
            punished_dmg = dmg
            break
    t.check(punished_dmg > 0.0, "techchase-def-cpu-punish", f"foxDamage={punished_dmg:.1f}")

    # Rep 2: Tech In-Place (L during DamageFly) + buffered Spotdodge -> TMSC.comps++.
    e.press(0, ["DLEFT"], frames=4, after=2)
    base_comps = read_tmsc(e, tmsc)["comps"]
    teched = False
    for _ in range(110):
        st = g.fighter(g.entry(0))["status"]
        if not teched and st in (0x45, 0x46, 0x49):
            e.hold(0, buttons=["L"], stick=(128, 128))
            e.advance(2)
            e.neutral(0)
            teched = True
        elif st == 0x60:
            e.hold(0, buttons=["L"], stick=(128, 128))
            e.advance(1)
        elif st in (0x1A, 0x1B):
            e.hold(0, buttons=["L"], stick=(128, 0))
            e.advance(1)
        else:
            e.neutral(0)
            e.advance(1)
        if read_tmsc(e, tmsc)["comps"] > base_comps:
            e.neutral(0)
            e.advance(4)
            break
    e.neutral(0)
    end_comps = read_tmsc(e, tmsc)["comps"]
    t.check(end_comps > base_comps, "techchase-def-clean-escape", f"comps {base_comps} -> {end_comps}")

    # Clean LIFO unload back to baseline.
    unload_pos = len(e.log_text())
    nav.finish_training(e)
    e.advance(25)
    utail = e.log_text()[unload_pos:]
    t.check(
        "back to baseline: yes" in utail and "back to baseline: NO" not in utail,
        "xscn-clean-lifo-unload",
        "XSCN, extra, and main unloaded cleanly back to baseline",
    )


DISPATCH = {
    "study-tools-modals": sc_study_tools_modals,
    "tech-guide-warmup-fade": sc_tech_guide_warmup_fade,
    "threat-range-proximity": sc_threat_range_proximity,
    "techchase-defense": sc_techchase_defense,
}


def cmd_test_study_tools(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-study-tools")
    ap.add_argument("rel", nargs="?", default=None)
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--keep-going", action="store_true")
    opts = ap.parse_args(rest)
    if opts.list:
        for name in SCENARIOS:
            print(name)
        return 0
    if not opts.rel:
        E.die("emu.py test-study-tools requires REL unless --list is given")
    selected = opts.only if opts.only else list(SCENARIOS)
    unknown = [n for n in selected if n not in DISPATCH]
    if unknown:
        E.die(f"unknown scenario(s) {unknown}; available: {SCENARIOS}")

    label = "test-study-tools"
    backend = E.headless_backend()
    t0 = time.monotonic()
    why, log_path = "", ""
    t = None
    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            t = Runner(emu, keep_going=opts.keep_going)
            try:
                for name in selected:
                    t.step_name = name
                    DISPATCH[name](t)
            except (Timeout, nav.NavError, HarnessError, StudyToolsError,
                    struct.error, KeyError, TypeError, IndexError, ValueError) as exc:
                why = f"{t.step_name}: {type(exc).__name__}: {exc}"
            finally:
                try:
                    emu.neutral(0)
                    emu.h.call("resume")
                except (OSError, HarnessError, ValueError, Timeout):
                    pass
    except (OSError, HarnessError, Timeout, ValueError) as exc:
        why = why or f"{t.step_name if t else 'boot'}: {exc}"

    print()
    for name, detail in (t.results if t else []):
        print(f"ok  {name}: {detail}")
    for line in (t.failures if t else []):
        print(f"FAIL {line}")
    bad = L.problems(E.read_log(log_path)) if log_path else []
    for line in bad:
        print(f"problem: {line}")
    if not why and t and t.failures:
        why = f"{len(t.failures)} check(s) failed"
    if not why and bad:
        why = "problem lines in the log"
    print(f"time: {time.monotonic() - t0:.1f}s")
    if why:
        return L.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(cmd_test_study_tools(sys.argv[1:]))
