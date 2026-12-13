"""Permanent Dolphin regression suite for Character Training (extra_char / XCHR):

  test-char-training REL [--only NAME ...] [--list] [--keep-going]

Exercises the XCHR Slot-2 module lifecycle, filtered Character Training CSS,
Character Training drills via TMCX RAM telemetry, Start -> Z quick-retry,
D-Pad Left instant reset, live mid-match Fighter Swap inside XCHR, dual-drill
switching (G&W Bucket Brake -> Judge Parity, Ice Climbers Handoff -> Belay),
and clean LIFO module unload back to baseline.

Scenarios:
  ness-pkt2        Filtered CSS rebuild, Ness PKT2 active/overlay/standby,
                   Start -> Z warp, graded Panel B result, D-Left reset.
  link-and-luigi   Link Bomb Recovery (ItemEx spawn + Z-drop respawn) and
                   Luigi Misfire Store (LA-Basic[91]/LA-Basic[53] guard + Side-B grade).
  fox-swap-and-zss Fox Side-B Shorten live grade, then mid-match Fighter Swap
                   inside XCHR (Fox -> Ganondorf) verifying charTrainingOnFighterSwap
                   rebind, followed by ZSS Tether & CPU ledge-hog verification.
  gnw-dual-and-ics Mr. Game & Watch Bucket Brake -> Judge Parity dual-drill switch
                   + live Judge grade, Ice Climbers Handoff -> Belay switch (Nana
                   present), and clean LIFO unload back to baseline.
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

MAGIC_TMCX = b"TMCX"  # 0x544D4358
TMCX_SIZE = 0x60

SCENARIOS = [
    "ness-pkt2",
    "link-and-luigi",
    "fox-swap-and-zss",
    "gnw-dual-and-ics",
    "lucas-magnet-and-tlink",
]


class CharTrainingError(RuntimeError):
    pass


def find_extra_char_base(emu):
    hits = re.findall(r"module XCHR: loaded .*? at ([0-9a-fA-F]{8})", emu.log_text())
    if not hits:
        raise CharTrainingError("module XCHR load line not found in Dolphin log")
    return int(hits[-1], 16)


def find_tmcx(emu):
    base = find_extra_char_base(emu)
    scan_len = 0x50000
    chunk = 0x8000
    for off in range(0, scan_len, chunk):
        data = emu.read(base + off, min(chunk, scan_len - off))
        pos = 0
        while True:
            idx = data.find(MAGIC_TMCX, pos)
            if idx < 0:
                break
            if (idx % 4) == 0:
                return base + off + idx
            pos = idx + 1
    raise CharTrainingError(f"TMCX debug block not found near XCHR base 0x{base:08x}")


def read_tmcx(emu, addr):
    raw = emu.read(addr, TMCX_SIZE)
    (
        magic, frame, active, drill_id, rep_phase, solo_standby, ov_forced, last_out,
        streak, best_streak, attempts, warps, sfx, bombs, ft_kind, l91, l53,
        nana_pres, panel_valid, picker_open, ready_hover,
    ) = struct.unpack(">IIBBBBBBHHHIIIiiiBBBB", raw[:0x30])
    v0 = raw[0x30:0x48].split(b"\x00", 1)[0].decode("ascii", "replace")
    v1 = raw[0x48:0x60].split(b"\x00", 1)[0].decode("ascii", "replace")
    return {
        "magic": magic, "frame": frame, "active": active, "drillId": drill_id,
        "repPhase": rep_phase, "soloStandby": solo_standby, "overlayForced": ov_forced,
        "lastOutcome": last_out, "streak": streak, "bestStreak": best_streak,
        "attempts": attempts, "warpCount": warps, "sfxCount": sfx, "bombSpawns": bombs,
        "ftKind": ft_kind, "luigiLa91": l91, "luigiLa53": l53, "nanaPresent": nana_pres,
        "panelValid": panel_valid, "pickerOpen": picker_open, "readyHover": ready_hover,
        "panelVal0": v0, "panelVal1": v1,
    }


class Runner:
    def __init__(self, emu, keep_going=False):
        self.e = emu
        self.keep_going = keep_going
        self.results = []
        self.failures = []
        self.step_name = "boot"
        self.in_css = False

    def check(self, ok, name, detail):
        if ok:
            self.results.append((name, detail))
        else:
            self.failures.append(f"{name}: {detail}")
            if not self.keep_going:
                raise CharTrainingError(f"{name}: {detail}")

    def ensure_char_css(self, check_grid=False):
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
        DT.go_to_row(e, DT.ALL_MODES_CHAR_TRAINING)
        e.advance(6)
        pos = len(e.log_text())
        pre_att = e.log_text().count("] menu: attached")
        e.press(0, ["A"], frames=4, after=8)
        e.wait_for("char training list closed", lambda: nav.drill_list_state(e) == "closed", 180, every=2)
        if "drills: character select rebuilt" in e.log_text()[pos:]:
            e.wait_for(
                "char training CSS rebuilt",
                lambda: e.log_text().count("] menu: attached") > pre_att
                and nav.drill_list_state(e) == "closed",
                360,
                every=2,
            )
        e.advance(10)
        if check_grid:
            m = re.search(
                r"select: built for drill (\d+): (\d+) area\(s\),.*allowed ([0-9a-fA-F]+) ([0-9a-fA-F]+)",
                e.log_text()[pos:],
            )
            p1_bits = bin(int(m.group(3), 16)).count("1") if m else 0
            cpu_mask = int(m.group(4), 16) if m else 0
            self.check(
                m is not None and int(m.group(1)) == 20 and int(m.group(2)) == 2
                and p1_bits == 20 and cpu_mask == 0xFFFFFFFFFFFFFFFF,
                "char-training-filtered-css",
                f"match={bool(m)} drill={m.group(1) if m else None} p1_icons={p1_bits} cpu_mask=0x{cpu_mask:x}",
            )

    def enter_drill(self, p1, cpu, stage, check_grid=False, picker_down=0, keep_picker=False):
        self.ensure_char_css(check_grid=check_grid)
        self.e.mark(f"char-training: {p1} vs {cpu} on {stage}")
        nav.start_training_match(self.e, p1, cpu, stage=stage, seed_rng=True)
        self.e.advance(16)
        tmcx = find_tmcx(self.e)
        self.e.wait_for(
            f"{p1} 1-tap drill picker open",
            lambda: read_tmcx(self.e, tmcx)["pickerOpen"] == 1,
            120,
            every=2,
        )
        if not keep_picker:
            for _ in range(picker_down):
                self.e.press(0, ["DDOWN"], frames=3, after=8)
            self.e.press(0, ["A"], frames=3, after=10)
            self.e.wait_for(
                f"{p1} drill picker dismissed",
                lambda: read_tmcx(self.e, tmcx)["pickerOpen"] == 0,
                90,
                every=2,
            )
            self.e.advance(28)
        return tmcx


def sc_ness_pkt2(t):
    e = t.e
    tmcx = t.enter_drill("ness", "fox", "battlefield", check_grid=True)
    d0 = read_tmcx(e, tmcx)
    t.check(
        d0["active"] == 1 and d0["drillId"] == 8 and d0["soloStandby"] == 1 and d0["overlayForced"] == 1,
        "ness-pkt2-init",
        f"active={d0['active']} drill={d0['drillId']} standby={d0['soloStandby']} ov={d0['overlayForced']}",
    )

    # Start -> Z quick-retry warps Ness cleanly.
    e.press(0, ["START"], frames=3, after=12)
    pre_w = read_tmcx(e, tmcx)["warpCount"]
    e.press(0, ["Z"], frames=3, after=14)
    w_after = read_tmcx(e, tmcx)["warpCount"]
    t.check(w_after > pre_w, "ness-start-z-retry", f"warps {pre_w} -> {w_after}")

    # Let Ness fall to blast zone -> Panel B result + SFX commit.
    e.advance(140)
    d_res = read_tmcx(e, tmcx)
    t.check(
        d_res["attempts"] >= 1 and d_res["panelValid"] == 1 and d_res["sfxCount"] >= 1,
        "ness-pkt2-grade",
        f"attempts={d_res['attempts']} panelValid={d_res['panelValid']} sfx={d_res['sfxCount']} val0={d_res['panelVal0']!r}",
    )

    # D-Pad Left instant reset increments warpCount.
    pre_w2 = read_tmcx(e, tmcx)["warpCount"]
    e.press(0, ["DLEFT"], frames=3, after=12)
    w2 = read_tmcx(e, tmcx)["warpCount"]
    t.check(w2 > pre_w2, "ness-dleft-reset", f"warps {pre_w2} -> {w2}")

    # Start -> Tab 0 row 5 ("Switch Drill") reopens Picker cleanly; B closes back to drill.
    e.press(0, ["START"], frames=3, after=12)
    e.press(0, ["A"], frames=3, after=8)
    for _ in range(5):
        e.press(0, ["DDOWN"], frames=2, after=5)
    e.press(0, ["A"], frames=3, after=10)
    e.wait_for("ness switch-drill picker open", lambda: read_tmcx(e, tmcx)["pickerOpen"] == 1, 90, every=2)
    t.check(read_tmcx(e, tmcx)["pickerOpen"] == 1, "ness-switch-drill-reopen", "pickerOpen=1")
    e.press(0, ["B"], frames=3, after=10)
    e.wait_for("ness switch-drill picker close", lambda: read_tmcx(e, tmcx)["pickerOpen"] == 0, 90, every=2)
    t.check(read_tmcx(e, tmcx)["pickerOpen"] == 0, "ness-switch-drill-b-back", "pickerOpen=0")


def sc_link_and_luigi(t):
    e = t.e
    # Link Bomb Recovery: ItemEx bomb spawns on entry and respawns cleanly after Z-drop + D-Left reset.
    tmcx = t.enter_drill("link", "fox", "pokemon_stadium_2")
    dl = read_tmcx(e, tmcx)
    t.check(
        dl["drillId"] == 7 and dl["soloStandby"] == 1 and dl["bombSpawns"] >= 1,
        "link-bomb-init",
        f"drill={dl['drillId']} standby={dl['soloStandby']} bombs={dl['bombSpawns']}",
    )
    e.press(0, ["Z"], frames=3, after=10)
    pre_b = read_tmcx(e, tmcx)["bombSpawns"]
    e.press(0, ["DLEFT"], frames=3, after=14)
    post_b = read_tmcx(e, tmcx)["bombSpawns"]
    t.check(post_b > pre_b, "link-bomb-respawn", f"bombs {pre_b} -> {post_b}")

    # Luigi Misfire Store: LA-Basic[91] in 4..7, Wait guard LA-Basic[53]==1 holds across 25f, Side-B commits Panel B.
    tmcx = t.enter_drill("luigi", "fox", "final_destination")
    d1 = read_tmcx(e, tmcx)
    e.advance(25)
    d2 = read_tmcx(e, tmcx)
    t.check(
        d1["drillId"] == 5 and d1["soloStandby"] == 1 and 4 <= d1["luigiLa91"] <= 7
        and d1["luigiLa53"] == 1 and d2["luigiLa91"] == d1["luigiLa91"],
        "luigi-misfire-guard",
        f"drill={d1['drillId']} la91={d1['luigiLa91']}->{d2['luigiLa91']} la53={d1['luigiLa53']}",
    )
    e.hold(0, buttons=["B"], stick=(228, 128))
    e.advance(20)
    e.neutral(0)
    e.advance(35)
    d_lr = read_tmcx(e, tmcx)
    t.check(
        d_lr["attempts"] >= 1 and d_lr["panelValid"] == 1,
        "luigi-misfire-grade",
        f"attempts={d_lr['attempts']} panelValid={d_lr['panelValid']} val0={d_lr['panelVal0']!r}",
    )


def sc_fox_swap_and_zss(t):
    e = t.e
    # Fox Side-B Shorten live grade.
    tmcx = t.enter_drill("fox", "falco", "battlefield")
    df0 = read_tmcx(e, tmcx)
    t.check(
        df0["active"] == 1 and df0["drillId"] == 10 and df0["soloStandby"] == 1,
        "fox-shorten-init",
        f"active={df0['active']} drill={df0['drillId']} standby={df0['soloStandby']}",
    )
    e.press(0, ["DLEFT"], frames=3, after=26)
    g = CT.Game(e)
    h_st = g.fighter(g.entry(0))
    sb_x = 228 if h_st["x"] < 0.0 else 28
    e.hold(0, buttons=["B"], stick=(sb_x, 128))
    e.advance(6)
    e.neutral(0)
    e.advance(42)
    df1 = read_tmcx(e, tmcx)
    t.check(
        df1["attempts"] >= 1 and df1["panelValid"] == 1,
        "fox-shorten-grade",
        f"attempts={df1['attempts']} panelValid={df1['panelValid']} val0={df1['panelVal0']!r}",
    )

    # Live mid-match Fighter Swap inside XCHR: Fox (0x06, drill 10) -> Ganondorf (0x14, drill 13).
    # Tab 0: 5 rows + Switch Drill (5) + Stage & Speed (6) + Reset Rep (7) + Fighter Swap (8).
    e.press(0, ["START"], frames=3, after=12)
    e.press(0, ["A"], frames=3, after=8)
    for _ in range(8):
        e.press(0, ["DDOWN"], frames=2, after=5)
    e.press(0, ["A"], frames=3, after=10)       # Enter Fighter Swap
    e.press(0, ["DRIGHT"], frames=3, after=8)   # P1 Fighter: Fox -> Ganondorf
    e.press(0, ["DDOWN"], frames=2, after=5)    # P1 Costume
    e.press(0, ["DDOWN"], frames=2, after=5)    # Apply Swap
    e.press(0, ["A"], frames=3, after=12)       # Apply Swap closes menu and reloads P1
    e.wait_for(
        "XCHR live swap Fox -> Ganondorf",
        lambda: read_tmcx(e, tmcx)["ftKind"] == 0x14 and read_tmcx(e, tmcx)["drillId"] == 13,
        360,
        every=4,
    )
    e.wait_for(
        "Ganon post-swap picker open",
        lambda: read_tmcx(e, tmcx)["pickerOpen"] == 1,
        120,
        every=2,
    )
    e.press(0, ["A"], frames=3, after=10)
    e.wait_for(
        "Ganon post-swap picker dismissed",
        lambda: read_tmcx(e, tmcx)["pickerOpen"] == 0,
        90,
        every=2,
    )
    e.advance(16)
    dg = read_tmcx(e, tmcx)
    t.check(
        dg["active"] == 1 and dg["ftKind"] == 0x14 and dg["drillId"] == 13 and dg["soloStandby"] == 0,
        "fox-live-swap-ganon",
        f"active={dg['active']} ft={dg['ftKind']:#x} drill={dg['drillId']} standby={dg['soloStandby']}",
    )

    # ZSS Tether & Ledge-Hog Survival: CPU hangs on ledge (0x73..0x75) while soloStandby==0.
    tmcx_z = t.enter_drill("zero_suit_samus", "fox", "pokemon_stadium_2")
    e.press(0, ["DLEFT"], frames=3, after=12)
    dz = read_tmcx(e, tmcx_z)
    gz = CT.Game(e)
    cpu_st = gz.fighter(gz.entry(1))
    t.check(
        dz["drillId"] == 11 and dz["soloStandby"] == 0 and cpu_st["status"] in (0x73, 0x74, 0x75),
        "zss-tether-cpu-ledgehog",
        f"drill={dz['drillId']} standby={dz['soloStandby']} cpuStatus={cpu_st['status']:#x}",
    )


def sc_gnw_dual_and_ics(t):
    e = t.e
    # Mr. Game & Watch: Bucket Brake (14) -> controller Tab 0 Row 0 switch -> Judge Parity (15) + live grade.
    tmcx = t.enter_drill("game_and_watch", "fox", "battlefield")
    dg0 = read_tmcx(e, tmcx)
    t.check(
        dg0["drillId"] == 14 and dg0["soloStandby"] == 1,
        "gnw-bucket-init",
        f"drill={dg0['drillId']} standby={dg0['soloStandby']}",
    )
    e.press(0, ["START"], frames=3, after=12)
    e.press(0, ["A"], frames=3, after=8)
    e.press(0, ["DRIGHT"], frames=3, after=10)
    e.press(0, ["START"], frames=3, after=22)
    dg1 = read_tmcx(e, tmcx)
    t.check(
        dg1["drillId"] == 15 and dg1["soloStandby"] == 0,
        "gnw-dual-switch-judge",
        f"drill={dg1['drillId']} standby={dg1['soloStandby']}",
    )
    e.hold(0, buttons=["B"], stick=(228, 128))
    e.advance(6)
    e.neutral(0)
    e.advance(20)
    e.press(0, ["L"], frames=4, after=12)
    dg2 = read_tmcx(e, tmcx)
    t.check(
        dg2["attempts"] >= 1 and dg2["panelValid"] == 1,
        "gnw-judge-grade",
        f"attempts={dg2['attempts']} panelValid={dg2['panelValid']} val0={dg2['panelVal0']!r}",
    )

    # Ice Climbers: Handoff Loop (6) -> Belay Recovery (18) with Nana present, then clean LIFO unload.
    tmcx_ic = t.enter_drill("ice_climbers", "fox", "battlefield")
    di0 = read_tmcx(e, tmcx_ic)
    t.check(
        di0["drillId"] == 6 and di0["soloStandby"] == 0 and di0["nanaPresent"] == 1,
        "ic-handoff-init",
        f"drill={di0['drillId']} standby={di0['soloStandby']} nana={di0['nanaPresent']}",
    )
    e.press(0, ["START"], frames=3, after=12)
    e.press(0, ["A"], frames=3, after=8)
    e.press(0, ["DRIGHT"], frames=3, after=10)
    e.press(0, ["START"], frames=3, after=22)
    di1 = read_tmcx(e, tmcx_ic)
    t.check(
        di1["drillId"] == 18 and di1["soloStandby"] == 1 and di1["nanaPresent"] == 1,
        "ic-dual-switch-belay",
        f"drill={di1['drillId']} standby={di1['soloStandby']} nana={di1['nanaPresent']}",
    )

    unload_pos = len(e.log_text())
    nav.finish_training(e)
    e.advance(25)
    utail = e.log_text()[unload_pos:]
    t.check(
        "back to baseline: yes" in utail and "back to baseline: NO" not in utail,
        "xchr-clean-lifo-unload",
        "XCHR, extra, and main unloaded cleanly back to baseline",
    )


def sc_lucas_magnet_and_tlink(t):
    e = t.e
    # Lucas 2-drill Picker: Down -> A launches Magnet Juggling (drillId == 19, soloStandby == 0).
    tmcx = t.enter_drill("lucas", "fox", "battlefield", picker_down=1)
    dl = read_tmcx(e, tmcx)
    t.check(
        dl["active"] == 1 and dl["drillId"] == 19 and dl["soloStandby"] == 0,
        "lucas-picker-magnet-init",
        f"active={dl['active']} drill={dl['drillId']} standby={dl['soloStandby']}",
    )
    # Switch back to PKT2 via Tab 0 Row 0 ("Drill") choice row.
    e.press(0, ["START"], frames=3, after=12)
    e.press(0, ["A"], frames=3, after=8)
    e.press(0, ["DLEFT"], frames=3, after=10)
    e.press(0, ["START"], frames=3, after=22)
    dl2 = read_tmcx(e, tmcx)
    t.check(
        dl2["drillId"] == 8 and dl2["soloStandby"] == 1,
        "lucas-dual-switch-pkt2",
        f"drill={dl2['drillId']} standby={dl2['soloStandby']}",
    )

    # Toon Link Bomb Recovery: ItemEx 0x5B bomb spawns in hand on entry!
    tmcx_tl = t.enter_drill("toon_link", "fox", "pokemon_stadium_2")
    dtl = read_tmcx(e, tmcx_tl)
    t.check(
        dtl["active"] == 1 and dtl["drillId"] == 7 and dtl["soloStandby"] == 1 and dtl["bombSpawns"] >= 1,
        "toon-link-bomb-spawn",
        f"active={dtl['active']} drill={dtl['drillId']} standby={dtl['soloStandby']} bombs={dtl['bombSpawns']}",
    )


DISPATCH = {
    "ness-pkt2": sc_ness_pkt2,
    "link-and-luigi": sc_link_and_luigi,
    "fox-swap-and-zss": sc_fox_swap_and_zss,
    "gnw-dual-and-ics": sc_gnw_dual_and_ics,
    "lucas-magnet-and-tlink": sc_lucas_magnet_and_tlink,
}


def cmd_test_char_training(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-char-training")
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
        E.die("emu.py test-char-training requires REL unless --list is given")
    selected = opts.only if opts.only else list(SCENARIOS)
    unknown = [n for n in selected if n not in DISPATCH]
    if unknown:
        E.die(f"unknown scenario(s) {unknown}; available: {SCENARIOS}")

    label = "test-char-training"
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
            except (Timeout, nav.NavError, HarnessError, CharTrainingError,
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
    sys.exit(cmd_test_char_training(sys.argv[1:]))
