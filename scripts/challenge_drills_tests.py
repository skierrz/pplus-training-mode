"""Unified Dolphin test suite for Break the Targets! and Action Log
(run through emu.py):

  test-challenge-drills REL [--group break-targets|rush-log|all]
                            [--only NAME ...] [--aspect 16:9|4:3|both]
                            [--evidence-dir DIR] [--list] [--keep-going]

Aliases in emu.py / Makefile:
  test-break-targets    --group break-targets  (5 scenarios, D3D)
  test-rush-log         --group rush-log       (4 scenarios, D3D)

Groups:
  break-targets:
    break-targets        Break the Targets! CMPR bullseye, chain, standby, toggle
    wavedash-zone-shield Wavedash target zone + solo CPU standby + P1 shield refill
    lcancel-shield       L-Cancel solo P1 shield refill + normal lab drain on exit
    ledgedash-standby    Ledgedash solo CPU standby
    fod-5x-leak          5x Ice Climbers vs Olimar on FoD (+0 B heap leak)

  rush-log:
    combo-break-fd       Timed 30s + Free Practice Break the Targets! on FD
    combo-break-bf       Battlefield platform-aware Break the Targets! + HUD shot
    action-log-p1-cpu    Action Log P1/CPU/Off transitions and TMAL ring buffer
    action-log-multihud  Action Log + Info Display + Input Viewer + DI + PSA HUD
"""
import argparse
import os
import re
import shutil
import struct
import sys
import time

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import charge_tests as CT  # noqa: E402
import display_options_tests as DO  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import plugin_input as PI  # noqa: E402
import skill_drills_ui_tests as SD  # noqa: E402
import test_common as TC  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

# Re-export TMBR constants/helpers from test_common for callers.
TMBR_MAGIC = TC.TMBR_MAGIC
TMBR_SIZE = TC.TMBR_SIZE
TMBR_CMD_OFF = TC.TMBR_CMD_OFF
RUSH_BLOCK_RE = TC.RUSH_BLOCK_RE
read_tmbr = TC.read_tmbr


def find_block(emu, rx, since_pos, label):
    return TC.find_debug_block(emu, rx, label, since_pos=since_pos, synced=False)


# Action Log RAM debug block ("TMAL").
TMAL_MAGIC = 0x544D414C  # "TMAL"
TMAL_SIZE = 0x18 + 8 * 18
LOG_BLOCK_RE = re.compile(r"action_log: debug block at ([0-9a-f]{8})")

# main::Settings offsets used by Break the Targets! / Action Log checks.
S_FRAME_ADVANCE = TC.SET_FRAME_ADVANCE
S_DI_DISPLAY = 19
S_ACTION_LOG = 22
S_INPUT_VIEWER = 52
S_DI_VECTOR = 54
S_PSA_INSPECTOR = 55
S_INFO_HMN_SIZE = 57
S_INFO_HMN_ROWS = TC.SET_HMN_INFO_ROWS


class ChallengeDrillsError(RuntimeError):
    pass


Stream3Error = ChallengeDrillsError
ToolsTestError = ChallengeDrillsError


# ---- shared block readers ----------------------------------------------------

def read_tmal(emu, addr):
    raw = emu.read(addr, TMAL_SIZE)
    hdr = struct.unpack_from(">IIBBBBIIi", raw, 0)
    entries = []
    for i in range(8):
        off = 0x18 + i * 18
        status, mkind, frames, cls, _pad, label_raw = struct.unpack_from(">hhHBB10s", raw, off)
        label = label_raw.split(b"\x00", 1)[0].decode("ascii", errors="replace")
        entries.append({
            "status": status,
            "motionKind": mkind,
            "frames": frames,
            "stateClass": cls,
            "label": label,
        })
    return {
        "magic": hdr[0],
        "version": hdr[1],
        "targetMode": hdr[2],
        "trackedSlot": hdr[3],
        "count": hdr[4],
        "totalTransitions": hdr[6],
        "drawCalls": hdr[7],
        "lastFrame": hdr[8],
        "entries": entries,
    }


def read_shield_health(emu, fighter_ptr):
    """Reads LA-Float[3] (shield health, 0..60) via soWorkManageModule."""
    acc = emu.ptr(fighter_ptr + 0x60)
    mods = emu.ptr(acc + 0xD8)
    work = emu.ptr(mods + 0x64)
    la = emu.ptr(work + 0x20)
    flts = emu.ptr(la + 0x14)
    return struct.unpack(">f", emu.read(flts + 3 * 4, 4))[0]


def heap_free_used(tbl, name):
    rec = tbl.get(name)
    if not rec:
        return (-1, -1, -1)
    start, end, blocks, used = rec
    return ((end - start) - used, used, blocks)


def copy_evidence(shot_path, evidence_dir, filename):
    if not evidence_dir or not shot_path:
        return
    os.makedirs(evidence_dir, exist_ok=True)
    shutil.copy2(shot_path, os.path.join(evidence_dir, filename))


# ==============================================================================
# Group 2: Break the Targets!, Solo CPU Standby, Shield Refill, FoD 5x Leak
# ==============================================================================

class BreakTargetsRunner:
    def __init__(self, emu, evidence_dir=None, keep_going=False):
        self.e = emu
        self.evidence_dir = evidence_dir
        self.keep_going = keep_going
        self.results = []
        self.failures = []
        self.shots = []
        self.settings = None
        self.tmbr = None
        self.tmpd = None
        self.tmdh = None

    def check(self, ok, name, detail):
        if ok:
            self.results.append((name, detail))
            print(f"  PASS {name}: {detail}")
        else:
            self.failures.append(f"{name}: {detail}")
            print(f"  FAIL {name}: {detail}")
            if not self.keep_going:
                raise Stream3Error(f"{name}: {detail}")

    def rush_cmd(self, val):
        TC.write_u8(self.e, self.tmbr + TMBR_CMD_OFF, val)

    def activate_rush(self, mode, max_frames=60):
        want_active = 1 if mode != 0 else 0
        self.rush_cmd(mode)
        for _ in range(max_frames):
            TC.step(self.e, 1)
            st = read_tmbr(self.e, self.tmbr)
            if st["active"] == want_active and st["mode"] == mode:
                TC.step(self.e, 4)
                return read_tmbr(self.e, self.tmbr)
        return read_tmbr(self.e, self.tmbr)

    def set_u8(self, offset, val):
        TC.write_u8(self.e, self.settings + offset, val)

    def snap_paused(self, name, out_filename=None):
        e = self.e
        self.set_u8(LT.SET_FRAME_ADVANCE, 1)
        TC.step(e, 1)
        e.h.call("resume")
        e.advance(3)
        shot_path, sw, sh = e.screenshot(name)
        self.shots.append((shot_path, sw, sh))
        print(f"  SHOT {out_filename or name}: {shot_path} ({sw}x{sh})")
        if out_filename:
            copy_evidence(shot_path, self.evidence_dir, out_filename)
        e.h.call("pause")
        self.set_u8(LT.SET_FRAME_ADVANCE, 0)
        TC.step(e, 1)
        return shot_path

    def back_to_css(self):
        e = self.e
        e.neutral(0)
        if nav.scene(e)[0] == "scMelee":
            try:
                e.h.call("resume")
            except HarnessError:
                pass
            nav.finish_training(e)
        if nav.scene(e)[0] != "scSelctCharacter":
            nav.boot_to_training_css(e)

    def start_quick(self, stage="battlefield", p1=(0x00, 0x00), cpu=(0x07, 0x07), aspect="16:9"):
        e = self.e
        self.back_to_css()
        LT.set_aspect(e, aspect, lambda _m: None)
        pos = len(e.log_text())
        nav.start_quick_match(e, stage=stage, p1=p1, cpu=cpu, seed_rng=True, drill=0xFF)
        e.neutral(0)
        self.settings = TC.find_settings(e)
        self.set_u8(LT.SET_FRAME_ADVANCE, 0)
        self.set_u8(S_ACTION_LOG, 0)
        self.set_u8(S_INPUT_VIEWER, 0)
        self.set_u8(S_PSA_INSPECTOR, 0)
        self.set_u8(S_DI_DISPLAY, 0)
        for off, val in DO.CPU_STILL.items():
            self.set_u8(off, val)
        e.h.call("pause")
        TC.step(e, 18)
        self.tmbr = TC.find_debug_block(e, RUSH_BLOCK_RE, "TMBR", since_pos=pos, synced=False)
        self.tmpd = SD.find_tmpd(e, pos)
        self.tmdh = SD.find_tmdh(e, pos)
        p1_ref = TC.fighter_by_player(e, 0)
        cpu_ref = TC.fighter_by_player(e, 1)
        if p1_ref is None or cpu_ref is None:
            raise Stream3Error("fighters not found after match start")
        return p1_ref, cpu_ref

    def toggle_wd_target_zone_via_menu(self):
        e = self.e
        e.h.call("resume")
        e.neutral(0)
        lab = LT.Lab(e, [])
        lab.open_menu()
        # Wavedash opens directly on Tab 0 ("Wavedash"); enter pane and toggle row 1 ("Target Zone").
        lab.tap(["A"])
        lab.down(1)
        lab.tap(stick=LT.RIGHT)
        lab.close_menu()
        e.advance(10)
        e.h.call("pause")
        TC.step(e, 6)


def run_break_targets(t, aspect):
    e = t.e
    tag_name = "4x3" if aspect == "4:3" else "16x9"
    _p1, cpu = t.start_quick(stage="battlefield", aspect=aspect)
    cpu_ptr = cpu["fighter"]

    s1 = t.activate_rush(3)
    p1_tmpd = SD.read_tmpd(e, t.tmpd)
    cpu_st = TC.read_fighter_full(e, cpu_ptr)
    t.check(
        s1["magic"] == TMBR_MAGIC
        and s1["active"] == 1
        and s1["mode"] == 3
        and s1["activeTargets"] == 2
        and s1["stagePlatforms"] >= 3
        and s1["texLoaded"] == 1
        and s1["cpuHidden"] == 1
        and p1_tmpd["cpuInStandby"] == 1
        and cpu_st["y"] > 120.0
        and cpu_st["status"] not in (TC.ST_DEAD, TC.ST_REBIRTH, TC.ST_STANDBY),
        f"btt-active-{tag_name}",
        f"tex={s1['texLoaded']} hidden={s1['cpuHidden']}/{p1_tmpd['cpuInStandby']} "
        f"cpuY={cpu_st['y']:.1f} st={cpu_st['status']:#x} targets={s1['activeTargets']}",
    )

    ko_seen = False
    cs = cpu_st
    for _ in range(180):
        TC.step(e, 1)
        cs = TC.read_fighter_full(e, cpu_ptr)
        if cs["status"] in (TC.ST_DEAD, TC.ST_REBIRTH, TC.ST_STANDBY):
            ko_seen = True
            break
    t.check(not ko_seen, f"btt-no-ko-loop-{tag_name}", f"180f standby cpuY={cs['y']:.1f} st={cs['status']:#x}")

    t.snap_paused(f"stream3-01-btt-active-{tag_name}", f"01-break-the-targets-active-{tag_name}.png")

    e.neutral(0)
    TC.step(e, 4)
    t.rush_cmd(0xFE)
    TC.step(e, 2)
    e.hold(0, ["A"])
    TC.step(e, 3)
    e.neutral(0)
    TC.step(e, 18)

    t.rush_cmd(0xFE)
    TC.step(e, 2)
    e.hold(0, ["A"])
    shatter_captured = False
    for _ in range(12):
        TC.step(e, 1)
        cur = read_tmbr(e, t.tmbr)
        if cur["breaks"] >= 2:
            e.neutral(0)
            TC.step(e, 3)
            t.snap_paused(f"stream3-02-btt-shatter-{tag_name}", f"02-break-the-targets-shatter-{tag_name}.png")
            shatter_captured = True
            break
    e.neutral(0)
    TC.step(e, 10)
    s2 = read_tmbr(e, t.tmbr)
    t.check(
        shatter_captured
        and s2["breaks"] >= 2
        and s2["score"] >= 300
        and s2["multiplier"] >= 2
        and s2["chainFrames"] > 0
        and s2["lastSfxOk"] == 1
        and s2["lastVfxOk"] == 1,
        f"btt-hit-shatter-{tag_name}",
        f"breaks={s2['breaks']} score={s2['score']} mult=x{s2['multiplier']} "
        f"sfx={s2['lastSfxOk']} vfx={s2['lastVfxOk']} shot={shatter_captured}",
    )

    def snap_menu(name, out_filename):
        e.advance(10)
        shot_path, sw, sh = e.screenshot(name)
        t.shots.append((shot_path, sw, sh))
        print(f"  SHOT {out_filename}: {shot_path} ({sw}x{sh})")
        copy_evidence(shot_path, t.evidence_dir, out_filename)
        return shot_path

    if aspect == "16:9":
        # Undocumented L+D-Up must no longer silently wipe/cycle an active BTT run.
        modes = [read_tmbr(e, t.tmbr)["mode"]]
        e.hold(0, ["L", "DUP"])
        TC.step(e, 3)
        e.neutral(0)
        TC.step(e, 6)
        modes.append(read_tmbr(e, t.tmbr)["mode"])
        t.check(modes == [3, 3], "btt-l-up-blocked", f"modes={modes}")

        tbl_before = L.heap_table(e)
        net_used_before = heap_free_used(tbl_before, "Network")[1]
        s_t0 = t.activate_rush(0)
        s_t1 = t.activate_rush(3)
        tbl_after = L.heap_table(e)
        net_used_after = heap_free_used(tbl_after, "Network")[1]
        t.check(
            s_t0["active"] == 0 and s_t0["texLoaded"] == 0
            and s_t1["active"] == 1 and s_t1["texLoaded"] == 1
            and net_used_after == net_used_before,
            "btt-midmatch-toggle-zero-burn",
            f"tex={s_t0['texLoaded']}->{s_t1['texLoaded']} netUsed={net_used_before}->{net_used_after}B",
        )

        # Break 1 target so Start -> Z fast-restart can verify score/breaks reset to 0.
        e.neutral(0)
        TC.step(e, 4)
        t.rush_cmd(0xFE)
        TC.step(e, 2)
        e.hold(0, ["A"])
        TC.step(e, 4)
        e.neutral(0)
        TC.step(e, 10)
        pre_restart = read_tmbr(e, t.tmbr)
        t.check(pre_restart["breaks"] >= 1, "btt-pre-z-restart-hit", f"breaks={pre_restart['breaks']} score={pre_restart['score']}")

        # Drive live 4-category BTT curated menu in 16:9:
        # Tab 0 (with Fighter Swap & greyed-out Timed discovery), Fighter Swap warning,
        # Tab 1 Visuals (Display Preset + zero scroll + Scene Visibility), Tab 2 OSDs,
        # Tab 3 Preferences (4-tab Top Tabs parity) + Start -> Z fast-restart!
        e.h.call("resume")
        e.neutral(0)
        lab = LT.Lab(e, [])
        lab.open_menu()
        snap_menu("stream3-03-btt-menu-tab0-16x9", "03-btt-menu-tab0-16x9.png")
        lab.tap(["A"])          # Enter Tab 0 (Mode)
        lab.tap(stick=LT.LEFT)  # Infinite -> Timed 60s: Game Speed & Frame Advance show greyed out
        snap_menu("stream3-03b-btt-menu-timed-grey-16x9", "03b-btt-menu-timed-grey-16x9.png")
        lab.tap(stick=LT.RIGHT) # Back to Infinite
        lab.tap(stick=LT.DOWN)  # Camera
        lab.tap(stick=LT.DOWN)  # Restart Run
        lab.tap(stick=LT.DOWN)  # Fighter Swap (directly on Tab 0!)
        lab.tap(["A"])          # Open Fighter Swap -> warm gold run-reset warning
        snap_menu("stream3-06-btt-menu-fighterswap-16x9", "06-btt-menu-fighterswap-16x9.png")
        lab.tap(["B"])          # Back to Tab 0
        lab.tap(["B"])          # Back to Sidebar
        lab.tap(stick=LT.DOWN)  # Visuals (8 rows, zero scroll, Display Preset + Scene Visibility)
        snap_menu("stream3-04-btt-menu-visuals-16x9", "04-btt-menu-visuals-16x9.png")
        lab.tap(["A"])          # Enter Visuals (cursor 0 = Display Preset)
        lab.tap(stick=LT.RIGHT) # Default -> Hitboxes (Scene Visibility shows "2 Hidden")
        snap_menu("stream3-04b-btt-menu-visuals-hitboxes-16x9", "04b-btt-menu-visuals-hitboxes-16x9.png")
        lab.tap(stick=LT.LEFT)  # Back to Default
        lab.tap(["B"])          # Back to Sidebar
        lab.tap(stick=LT.DOWN)  # OSDs (Home Lab parity: Position, Max, Timing Bar, Tech Sparkle, Individual OSDs)
        snap_menu("stream3-05-btt-menu-osds-16x9", "05-btt-menu-osds-16x9.png")
        lab.tap(stick=LT.DOWN)  # Preferences
        lab.tap(["A"])          # Enter Preferences
        lab.tap(stick=LT.DOWN)  # Menu Style
        lab.tap(stick=LT.RIGHT) # Sidebar -> 4-tab Top Tabs (Targets | Visuals | OSDs | Prefs)
        snap_menu("stream3-07-btt-menu-toptabs-16x9", "07-btt-menu-toptabs-16x9.png")
        lab.tap(stick=LT.LEFT)  # Restore Sidebar
        lab.tap(["B"])          # Back to Sidebar
        lab.tap(["Z"])          # Start -> Z must fast-restart BTT without Brawl Training!
        e.advance(12)
        post_z = read_tmbr(e, t.tmbr)
        t.check(
            not nav.training_paused(e) and post_z["active"] == 1 and post_z["breaks"] == 0 and post_z["score"] == 0,
            "btt-start-z-restart-16x9",
            f"trainingPaused={nav.training_paused(e)} breaks={post_z['breaks']} score={post_z['score']}",
        )

        # Deactivating BTT cleanly restores CPU out of standby back onto the stage floor.
        e.h.call("pause")
        TC.step(e, 2)
        s_off = t.activate_rush(0)
        TC.step(e, 10)
        p_off = SD.read_tmpd(e, t.tmpd)
        cpu_restored = TC.read_fighter_full(e, cpu_ptr)
        t.check(
            s_off["active"] == 0
            and s_off["texLoaded"] == 0
            and s_off["cpuHidden"] == 0
            and p_off["cpuInStandby"] == 0
            and abs(cpu_restored["y"]) < 60.0,
            "btt-restore-on-deactivate",
            f"active={s_off['active']} tex={s_off['texLoaded']} standby={p_off['cpuInStandby']} "
            f"cpu=({cpu_restored['x']:.1f},{cpu_restored['y']:.1f})",
        )
    else:
        # In 4:3 active BTT: capture Sidebar & Top Tabs menu shots, verify Start -> Z
        # fast-restart (no Brawl Training), then reopen and verify Start -> Up -> A exit.
        e.h.call("resume")
        e.neutral(0)
        lab = LT.Lab(e, [])
        lab.open_menu()
        snap_menu("stream3-08-btt-menu-tab0-4x3", "08-btt-menu-tab0-4x3.png")
        lab.tap(["Z"])
        e.advance(12)
        post_z = read_tmbr(e, t.tmbr)
        t.check(
            not nav.training_paused(e) and post_z["active"] == 1 and post_z["breaks"] == 0 and post_z["score"] == 0,
            f"btt-start-z-restart-{tag_name}",
            f"trainingPaused={nav.training_paused(e)} breaks={post_z['breaks']} score={post_z['score']}",
        )
        lab.open_menu()
        lab.tap(stick=LT.UP)
        e.advance(4)
        e.press(0, ["A"], frames=2, after=2)
        e.wait_for(
            "Training CSS after BTT Sidebar wrap exit",
            lambda: nav.scene(e)[0] == "scSelctCharacter",
            60 * 15,
            every=5,
        )
        t.check(nav.scene(e)[0] == "scSelctCharacter", f"btt-wrap-exit-{tag_name}", f"scene={nav.scene(e)[0]}")


def run_wavedash_zone_and_shield(t, aspect):
    e = t.e
    tag_name = "4x3" if aspect == "4:3" else "16x9"
    sd = SD.Runner(e)
    sd.ensure_page_open("Tech & Arcade")
    p1, cpu, _tmdh = sd.arm_skill_drill_and_enter(1, 2, "fox", "mario", aspect=aspect)
    t.settings = sd.settings
    t.tmpd = sd.tmpd
    e.h.call("pause")
    TC.step(e, 6)

    t.toggle_wd_target_zone_via_menu()
    p0 = SD.read_tmpd(e, t.tmpd)

    p1_ptr = p1["fighter"]
    cpu_ptr = cpu["fighter"]
    cpu_st = TC.read_fighter_full(e, cpu_ptr)
    t.check(
        p0["activeDrill"] == 2 and p0["cpuInStandby"] == 1 and cpu_st["y"] > 120.0
        and p0["wdZoneActive"] == 1 and p0["drawCalls"] > 0,
        f"wd-standby-zone-{tag_name}",
        f"drill={p0['activeDrill']} standby={p0['cpuInStandby']} cpuY={cpu_st['y']:.1f} "
        f"wdZone={p0['wdZoneActive']} draws={p0['drawCalls']}",
    )

    t.snap_paused(f"stream3-04-wd-zone-{tag_name}", f"04-wavedash-floor-zone-hidden-cpu-{tag_name}.png")

    if aspect == "16:9":
        t.set_u8(20, 0)
        broke = False
        min_sh = 999.0
        e.hold(0, ["L"])
        for _ in range(240):
            TC.step(e, 1)
            sh = read_shield_health(e, p1_ptr)
            if sh < min_sh:
                min_sh = sh
            if TC.read_fighter_full(e, p1_ptr)["status"] == TC.ST_SHIELD_BREAK_FLY:
                broke = True
                break
        e.neutral(0)
        TC.step(e, 6)
        t.check(not broke and min_sh >= 58.0, "wd-p1-shield-full-240f", f"broke={broke} minShield={min_sh:.2f}")


def run_lcancel_shield(t):
    e = t.e
    sd = SD.Runner(e)
    sd.ensure_page_open("Tech & Arcade")
    p1, _cpu, tmdh = sd.arm_skill_drill_and_enter(0, 3, "mario", "fox", aspect="16:9")
    t.settings = sd.settings
    t.tmpd = sd.tmpd
    e.h.call("pause")
    TC.step(e, 6)

    t.set_u8(20, 0)
    p1_ptr = p1["fighter"]
    broke = False
    min_sh = 999.0
    e.hold(0, ["L"])
    for _ in range(220):
        TC.step(e, 1)
        sh = read_shield_health(e, p1_ptr)
        if sh < min_sh:
            min_sh = sh
        if TC.read_fighter_full(e, p1_ptr)["status"] == TC.ST_SHIELD_BREAK_FLY:
            broke = True
            break
    e.neutral(0)
    TC.step(e, 6)
    t.check(not broke and min_sh >= 58.0, "lcancel-p1-shield-full-220f", f"broke={broke} minShield={min_sh:.2f}")

    e.h.call("resume")
    e.neutral(0)
    SD.trigger_force_complete(e, tmdh)
    e.wait_for("lcancel modal open", lambda: SD.read_tmdh(e, tmdh)["modalOpen"] == 1, 120, every=2)
    e.advance(6)
    e.press(0, ["START"], frames=4, after=10)
    t.check(
        SD.read_tmdh(e, tmdh)["modalOpen"] == 1 and SD.read_tmdh(e, tmdh)["activeDrill"] == 3,
        "lcancel-modal-start-blocked",
        f"modal={SD.read_tmdh(e, tmdh)['modalOpen']} drill={SD.read_tmdh(e, tmdh)['activeDrill']}",
    )
    e.press(0, ["B"], frames=4, after=8)
    e.wait_for("lcancel modal B -> CSS", lambda: nav.scene(e)[0] == "scSelctCharacter", 600, every=5)
    e.advance(10)
    p1_lab, _cpu_lab = t.start_quick(stage="battlefield", aspect="16:9")
    p1_ptr = p1_lab["fighter"]
    # L-Cancel's curated isolation restored Home Lab's playerInfiniteShields = 1 (Until Hit).
    # Explicitly turn it Off in Normal Lab to verify shield drains normally outside drills.
    t.set_u8(20, 0)
    TC.step(e, 6)
    p0_after = SD.read_tmpd(e, t.tmpd)
    sh_before = read_shield_health(e, p1_ptr)
    e.hold(0, ["L"])
    TC.step(e, 70)
    sh_after = read_shield_health(e, p1_ptr)
    e.neutral(0)
    TC.step(e, 4)
    t.check(
        p0_after["activeDrill"] == 0 and sh_before >= 58.0 and sh_after < sh_before - 10.0,
        "normal-lab-shield-drains",
        f"drill={p0_after['activeDrill']} before={sh_before:.2f} after70f={sh_after:.2f}",
    )


def run_ledgedash_standby(t):
    e = t.e
    sd = SD.Runner(e)
    sd.ensure_page_open("Tech & Arcade")
    _p1, cpu, _tmdh = sd.arm_skill_drill_and_enter(2, 1, "fox", "mario", aspect="16:9")
    t.settings = sd.settings
    t.tmpd = sd.tmpd
    e.h.call("pause")
    TC.step(e, 24)
    p0 = SD.read_tmpd(e, t.tmpd)
    cpu_st = TC.read_fighter_full(e, cpu["fighter"])
    t.check(
        p0["activeDrill"] == 1 and p0["cpuInStandby"] == 1 and cpu_st["y"] > 120.0,
        "ledgedash-standby-active",
        f"drill={p0['activeDrill']} standby={p0['cpuInStandby']} cpuY={cpu_st['y']:.1f}",
    )
    t.snap_paused("stream3-05-ledgedash-hidden-cpu-16x9", "05-ledgedash-hidden-cpu-16x9.png")


def run_fod_5x_leak(t):
    """5 consecutive Ice Climbers vs Olimar matches on Fountain of Dreams
    with Break the Targets! activated, broken, deactivated, and detached -> +0 B leak."""
    e = t.e
    t.back_to_css()
    e.advance(20)
    net_used_css = []
    inmatch_net_free = []

    for cycle in range(1, 6):
        t.start_quick(stage=0x1F, p1=TC.CHARS["ice_climbers"], cpu=TC.CHARS["olimar"], aspect="16:9")
        s1 = t.activate_rush(3)
        tbl_on = L.heap_table(e)
        net_free, net_used, net_blk = heap_free_used(tbl_on, "Network")
        stg_free, _stg_used, _ = heap_free_used(tbl_on, "StageResource")
        inmatch_net_free.append(net_free)
        e.neutral(0)
        TC.step(e, 24)
        s2 = read_tmbr(e, t.tmbr)
        for _attempt in range(3):
            if s2["breaks"] >= 1:
                break
            t.rush_cmd(0xFE)
            TC.step(e, 2)
            e.hold(0, ["A"])
            TC.step(e, 4)
            e.neutral(0)
            TC.step(e, 18)
            s2 = read_tmbr(e, t.tmbr)
        s3 = t.activate_rush(0)
        t.check(
            s1["texLoaded"] == 1 and s1["cpuHidden"] == 1 and s2["breaks"] >= 1
            and s3["active"] == 0 and s3["texLoaded"] == 0 and s3["cpuHidden"] == 0,
            f"fod-cycle-{cycle}-btt",
            f"tex={s1['texLoaded']}->{s3['texLoaded']} breaks={s2['breaks']} "
            f"netFreeOn={net_free}B netUsedOn={net_used}B({net_blk}blk) stgFreeOn={stg_free}B",
        )
        unload_pos = len(e.log_text())
        t.back_to_css()
        e.advance(20)
        utail = e.log_text()[unload_pos:]
        tbl_css = L.heap_table(e)
        c_free, c_used, c_blk = heap_free_used(tbl_css, "Network")
        net_used_css.append(c_used)
        t.check(
            "back to baseline: yes" in utail and "back to baseline: NO" not in utail,
            f"fod-cycle-{cycle}-unload",
            f"cssNetUsed={c_used}B cssNetFree={c_free}B blk={c_blk}",
        )

    delta = net_used_css[-1] - net_used_css[0]
    t.check(
        len(net_used_css) == 5 and all(v == net_used_css[0] for v in net_used_css),
        "fod-5x-zero-byte-leak",
        f"cssNetUsed={net_used_css} delta={delta:+d} B inMatchNetFree={inmatch_net_free}",
    )


# ==============================================================================
# Group 3: Combo-Break Rush and Action Log
# ==============================================================================

class RushLogRunner:
    def __init__(self, emu, aspect=None, keep_going=False):
        self.e = emu
        self.aspect = aspect
        self.suffix = "-4x3" if aspect == "4:3" else "-16x9"
        self.keep_going = keep_going
        self.results = []
        self.failures = []
        self.shots = []
        self.step_name = "boot"
        self.settings = None
        self.tmbr = None
        self.tmal = None
        self.stage = None

    def check(self, ok, name, detail):
        if ok:
            self.results.append((name, detail))
        else:
            self.failures.append(f"{name}: {detail}")
            if not self.keep_going:
                raise ToolsTestError(f"{name}: {detail}")

    def set_u8(self, offset, val):
        TC.write_u8(self.e, self.settings + offset, val)

    def set_u16(self, offset, val):
        TC.write_u16(self.e, self.settings + offset, val)

    def rush_cmd(self, val):
        TC.write_u8(self.e, self.tmbr + TMBR_CMD_OFF, val)

    def activate_rush(self, mode, max_frames=60):
        want_active = 1 if mode != 0 else 0
        self.rush_cmd(mode)
        for _ in range(max_frames):
            TC.step(self.e, 1)
            st = read_tmbr(self.e, self.tmbr)
            if st["active"] == want_active and st["mode"] == mode:
                TC.step(self.e, 4)
                return read_tmbr(self.e, self.tmbr)
        return read_tmbr(self.e, self.tmbr)

    def snap(self, name):
        self.set_u8(S_FRAME_ADVANCE, 1)
        TC.step(self.e, 1)
        self.e.h.call("resume")
        self.e.advance(2)
        self.shots.append(self.e.screenshot(name + self.suffix))
        self.e.h.call("pause")
        self.set_u8(S_FRAME_ADVANCE, 0)
        TC.step(self.e, 1)

    def start_match(self, stage="final_destination"):
        e = self.e
        e.neutral(0)
        if nav.scene(e)[0] == "scMelee":
            e.h.call("resume")
            nav.finish_training(e)
        if nav.scene(e)[0] != "scSelctCharacter":
            nav.boot_to_training_css(e)
        if self.aspect:
            LT.set_aspect(e, self.aspect, lambda _msg: None)
        pos = len(e.log_text())
        e.mark(f"tools: mario vs fox on {stage}")
        nav.start_quick_match(e, stage=stage, seed_rng=True, drill=0xFF)
        e.neutral(0)
        self.settings = TC.find_settings(e)
        self.set_u8(S_ACTION_LOG, 0)
        self.set_u8(S_INPUT_VIEWER, 0)
        self.set_u8(S_PSA_INSPECTOR, 0)
        self.set_u8(S_DI_DISPLAY, 0)
        self.set_u8(S_FRAME_ADVANCE, 0)
        for off, val in DO.CPU_STILL.items():
            self.set_u8(off, val)
        self.set_u16(LT.SET_CPU_PERCENT, 0)
        self.set_u8(LT.SET_LOCK_CPU, 1)
        e.h.call("pause")
        TC.step(e, 20)
        self.tmbr = TC.find_debug_block(e, RUSH_BLOCK_RE, "combo_break_rush", since_pos=pos, synced=False)
        self.tmal = TC.find_debug_block(e, LOG_BLOCK_RE, "action_log", since_pos=pos, synced=False)
        self.stage = stage

    def hit_snapped_capsule(self):
        e = self.e
        e.neutral(0)
        TC.step(e, 6)
        self.rush_cmd(0xFE)
        TC.step(e, 2)
        e.hold(0, buttons=["A"], stick=TC.NEUTRAL)
        TC.step(e, 3)
        e.neutral(0)
        TC.step(e, 24)


def sc_combo_break_fd(t):
    e = t.e
    t.start_match("final_destination")
    s0 = read_tmbr(e, t.tmbr)
    t.check(s0["magic"] == TMBR_MAGIC and s0["active"] == 0, "fd-idle", f"magic={s0['magic']:#x} act={s0['active']}")

    s1 = t.activate_rush(1)
    valid_spawns = sum(1 for r in s1["targetR"][:2] if r >= 3.5)
    t.check(
        s1["active"] == 1
        and s1["mode"] == 1
        and s1["activeTargets"] == 2
        and valid_spawns == 2
        and s1["timerFrames"] > 0
        and s1["shapeOk"] == 1
        and s1["draw3dCalls"] > 0
        and s1["draw2dCalls"] > 0,
        "fd-timed-spawn",
        f"act={s1['activeTargets']} validR={valid_spawns} timer={s1['timerFrames']} "
        f"d3d={s1['draw3dCalls']} d2d={s1['draw2dCalls']}",
    )

    t.hit_snapped_capsule()
    s2 = read_tmbr(e, t.tmbr)
    t.hit_snapped_capsule()
    s3 = read_tmbr(e, t.tmbr)
    t.check(
        s2["breaks"] >= 1
        and s3["breaks"] >= 2
        and s3["score"] > s2["score"]
        and s3["multiplier"] >= 2
        and s3["chainFrames"] > 0
        and s3["bestScore"] >= s3["score"],
        "fd-hitbox-break-chain",
        f"b2={s2['breaks']}/{s2['score']} b3={s3['breaks']}/{s3['score']} "
        f"mult=x{s3['multiplier']} chain={s3['chainFrames']} best={s3['bestScore']}",
    )

    t.rush_cmd(3)
    TC.step(e, 6)
    sf = read_tmbr(e, t.tmbr)
    t.rush_cmd(1)
    TC.step(e, 6)
    sb = read_tmbr(e, t.tmbr)
    t.check(
        sf["active"] == 1
        and sf["mode"] == 3
        and sf["timerFrames"] == 0
        and sf["activeTargets"] == 2
        and sf["bestScore"] == 0
        and sb["mode"] == 1
        and sb["bestScore"] >= s3["score"],
        "fd-free-practice",
        f"mode={sf['mode']} timer={sf['timerFrames']} targets={sf['activeTargets']} "
        f"freeBest={sf['bestScore']} timed30Best={sb['bestScore']}",
    )

    t.rush_cmd(0)
    TC.step(e, 4)
    so = read_tmbr(e, t.tmbr)
    t.check(so["active"] == 0 and so["mode"] == 0, "fd-deactivate", f"active={so['active']} mode={so['mode']}")


def sc_combo_break_bf(t):
    e = t.e
    t.start_match("battlefield")
    s1 = t.activate_rush(1)
    t.check(
        s1["active"] == 1 and s1["stagePlatforms"] >= 3 and s1["activeTargets"] == 2,
        "bf-platform-aware-spawns",
        f"plats={s1['stagePlatforms']} targets={s1['activeTargets']} y={s1['targetY'][:2]}",
    )

    t.hit_snapped_capsule()
    t.hit_snapped_capsule()
    TC.step(e, 16)
    s2 = read_tmbr(e, t.tmbr)
    t.check(
        s2["breaks"] >= 2 and s2["multiplier"] >= 2 and s2["draw3dCalls"] > 0 and s2["draw2dCalls"] > 0,
        "bf-live-rush-hud",
        f"breaks={s2['breaks']} score={s2['score']} mult=x{s2['multiplier']} d3d={s2['draw3dCalls']}",
    )
    t.snap("combo-break-rush")
    t.rush_cmd(0)
    TC.step(e, 2)


def sc_action_log_p1_cpu(t):
    e = t.e
    if t.stage != "final_destination" or t.tmal is None:
        t.start_match("final_destination")
    t.rush_cmd(0)
    t.set_u8(S_ACTION_LOG, 0)
    TC.step(e, 4)
    d0 = read_tmal(e, t.tmal)
    t.check(d0["magic"] == TMAL_MAGIC and d0["targetMode"] == 0, "action-log-off", f"magic={d0['magic']:#x}")

    t.set_u8(S_ACTION_LOG, 1)
    TC.step(e, 4)
    e.hold(0, stick=(240, 128))
    TC.step(e, 10)
    e.hold(0, buttons=["Y"], stick=(240, 128))
    TC.step(e, 6)
    e.hold(0, buttons=["A"], stick=(240, 128))
    TC.step(e, 4)
    e.neutral(0)
    TC.step(e, 34)

    dp1 = read_tmal(e, t.tmal)
    labels = [x["label"] for x in dp1["entries"][:dp1["count"]]]
    t.check(
        dp1["targetMode"] == 1
        and dp1["trackedSlot"] != 0xFF
        and dp1["count"] >= 4
        and dp1["totalTransitions"] >= 4
        and dp1["drawCalls"] > 0,
        "action-log-p1-transitions",
        f"count={dp1['count']} total={dp1['totalTransitions']} draws={dp1['drawCalls']} labels={labels}",
    )
    t.snap("action-log-p1")

    t.set_u8(S_ACTION_LOG, 2)
    TC.step(e, 6)
    dcpu = read_tmal(e, t.tmal)
    t.set_u8(S_ACTION_LOG, 0)
    TC.step(e, 4)
    doff1 = read_tmal(e, t.tmal)
    TC.step(e, 4)
    doff2 = read_tmal(e, t.tmal)
    t.check(
        dcpu["targetMode"] == 2
        and dcpu["trackedSlot"] != 0xFF
        and dcpu["trackedSlot"] != dp1["trackedSlot"]
        and doff2["targetMode"] == 0
        and doff2["drawCalls"] == doff1["drawCalls"],
        "action-log-cpu-and-off",
        f"p1Slot={dp1['trackedSlot']} cpuSlot={dcpu['trackedSlot']} offDraws={doff1['drawCalls']}->{doff2['drawCalls']}",
    )


def sc_action_log_multihud(t):
    e = t.e
    if t.tmal is None:
        t.start_match("final_destination")
    t.rush_cmd(0)
    t.set_u8(S_ACTION_LOG, 1)
    t.set_u8(S_INPUT_VIEWER, 1)
    t.set_u8(S_DI_DISPLAY, 1)
    t.set_u8(S_DI_VECTOR, 3)  # All + No-DI guides (0..3 valid range)
    t.set_u8(S_PSA_INSPECTOR, 1)
    t.set_u8(S_INFO_HMN_SIZE, 2)
    for r in range(6):
        t.set_u8(S_INFO_HMN_ROWS + r, r + 1)

    e.hold(0, stick=(240, 128))
    TC.step(e, 8)
    e.hold(0, buttons=["Y"], stick=(240, 128))
    TC.step(e, 5)
    e.hold(0, buttons=["A"], stick=(240, 128))
    TC.step(e, 4)
    e.neutral(0)
    TC.step(e, 18)

    dm = read_tmal(e, t.tmal)
    t.check(
        dm["count"] >= 3 and dm["drawCalls"] > 0,
        "action-log-multihud-live",
        f"count={dm['count']} draws={dm['drawCalls']}",
    )
    t.snap("action-log-multihud")

    t.set_u8(S_ACTION_LOG, 0)
    t.set_u8(S_INPUT_VIEWER, 0)
    t.set_u8(S_DI_DISPLAY, 0)
    t.set_u8(S_DI_VECTOR, 0)
    t.set_u8(S_PSA_INSPECTOR, 0)
    for r in range(6):
        t.set_u8(S_INFO_HMN_ROWS + r, 0)
    TC.step(e, 2)
    e.h.call("resume")
    nav.finish_training(e)


# ---- group tables and unified CLI entrypoint ---------------------------------

BREAK_TARGETS_SCENARIOS = [
    "break-targets",
    "wavedash-zone-shield",
    "lcancel-shield",
    "ledgedash-standby",
    "fod-5x-leak",
]

RUSH_LOG_DISPATCH = {
    "combo-break-fd": sc_combo_break_fd,
    "combo-break-bf": sc_combo_break_bf,
    "action-log-p1-cpu": sc_action_log_p1_cpu,
    "action-log-multihud": sc_action_log_multihud,
}

RUSH_LOG_SCENARIOS = list(RUSH_LOG_DISPATCH.keys())

GROUPS = {
    "break-targets": list(BREAK_TARGETS_SCENARIOS),
    "rush-log": list(RUSH_LOG_SCENARIOS),
    "all": list(BREAK_TARGETS_SCENARIOS) + list(RUSH_LOG_SCENARIOS),
}

GROUP_LABELS = {
    "break-targets": "test-break-targets",
    "rush-log": "test-rush-log",
    "all": "test-challenge-drills",
}


def _run_break_targets_group(emu, selected, aspects, evidence_dir, keep_going):
    t = BreakTargetsRunner(emu, evidence_dir=evidence_dir, keep_going=keep_going)
    why = ""
    try:
        if "break-targets" in selected:
            for asp in aspects:
                run_break_targets(t, asp)
        if "wavedash-zone-shield" in selected:
            for asp in aspects:
                run_wavedash_zone_and_shield(t, asp)
        if "lcancel-shield" in selected:
            run_lcancel_shield(t)
        if "ledgedash-standby" in selected:
            run_ledgedash_standby(t)
        if "fod-5x-leak" in selected:
            run_fod_5x_leak(t)
    except (Timeout, nav.NavError, HarnessError, ChallengeDrillsError, TC.TestError,
            DO.DisplayError, LT.LabError, SD.SkillDrillsUiError, struct.error, KeyError,
            TypeError, IndexError, ValueError) as exc:
        why = f"break-targets: {type(exc).__name__}: {exc}"
        t.failures.append(str(exc))
    finally:
        try:
            emu.h.call("resume")
            emu.advance(2)
        except (OSError, HarnessError, ValueError, Timeout):
            pass
    return t, why


def _run_rush_log_group(emu, selected, aspect, keep_going):
    t = RushLogRunner(emu, aspect=aspect, keep_going=keep_going)
    why = ""
    try:
        for name in selected:
            t.step_name = name
            RUSH_LOG_DISPATCH[name](t)
    except (Timeout, nav.NavError, HarnessError, ChallengeDrillsError, TC.TestError,
            DO.DisplayError, LT.LabError, struct.error, KeyError, TypeError,
            IndexError, ValueError) as exc:
        why = f"{t.step_name}: {type(exc).__name__}: {exc}"
    finally:
        try:
            emu.h.call("resume")
            emu.advance(2)
        except (OSError, HarnessError, ValueError, Timeout):
            pass
    return t, why


def cmd_test_challenge_drills(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-challenge-drills")
    ap.add_argument("rel", nargs="?", default=None)
    ap.add_argument("--group", choices=list(GROUPS.keys()), default="all")
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--aspect", choices=("16:9", "4:3", "both"), default=None)
    ap.add_argument("--evidence-dir", default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--keep-going", action="store_true")
    opts = ap.parse_args(rest)

    pool = list(GROUPS[opts.group])
    if opts.only:
        unknown = [n for n in opts.only if n not in pool]
        if unknown:
            E.die(f"no scenario named {unknown}; choose from {', '.join(pool)}")
    selected = [n for n in pool if not opts.only or n in opts.only]

    if opts.list:
        for name in selected:
            print(name)
        return 0
    if not opts.rel:
        E.die(f"emu.py {GROUP_LABELS[opts.group]} requires REL unless --list is given")

    label = GROUP_LABELS[opts.group]
    backend = E.env("VIDEO_BACKEND", required=False) or "D3D"
    bt_aspects = ["16:9", "4:3"] if opts.aspect in (None, "both") else [opts.aspect]
    rl_aspects = ["16:9", "4:3"] if opts.aspect == "both" else [opts.aspect]

    gfx_ini = os.path.join(E.env("DOLPHIN_USER"), "Config", "GFX.ini")
    old_gfx = open(gfx_ini, "r", encoding="utf-8").read() if os.path.exists(gfx_ini) else None
    if opts.aspect == "4:3":
        E.update_ini(gfx_ini, {"Settings": {"AspectRatio": "2"}})

    t0 = time.monotonic()
    why, log_path = "", ""
    notes, results, failures, shots = [], [], [], []
    want_bt = [n for n in selected if n in BREAK_TARGETS_SCENARIOS]
    want_rl = [n for n in selected if n in RUSH_LOG_DISPATCH]

    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            if want_bt and (not why or opts.keep_going):
                bt, bt_why = _run_break_targets_group(emu, want_bt, bt_aspects, opts.evidence_dir, opts.keep_going)
                results.extend(bt.results)
                failures.extend(bt.failures)
                shots.extend(bt.shots)
                if bt_why and not why:
                    why = bt_why

            if want_rl and (not why or opts.keep_going):
                for asp in rl_aspects:
                    rl, rl_why = _run_rush_log_group(emu, want_rl, asp, opts.keep_going)
                    results.extend(rl.results)
                    failures.extend(rl.failures)
                    shots.extend(rl.shots)
                    if rl_why and not why:
                        why = rl_why
                        if not opts.keep_going:
                            break
    except (OSError, HarnessError, Timeout, nav.NavError, ValueError) as exc:
        why = why or f"boot: {type(exc).__name__}: {exc}"
    finally:
        if opts.aspect == "4:3" and old_gfx is not None:
            with open(gfx_ini, "w", encoding="utf-8") as f:
                f.write(old_gfx)

    print()
    if notes:
        print(f"--- {label} notes ---")
        for line in notes:
            print(" ", line)
    for name, detail in results:
        print(f"ok  {name}: {detail}")
    for line in failures:
        print(f"FAIL {line}")
    for path, w, h in shots:
        print(f"screenshot: {path} ({w}x{h})")
    bad = TC.problems(E.read_log(log_path)) if log_path else []
    for line in bad:
        print(f"problem: {line}")
    if not why and failures:
        why = f"{len(failures)} check(s) failed"
    if not why and bad:
        why = "problem lines in the log"
    print(f"time: {time.monotonic() - t0:.1f}s")
    if why:
        return TC.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(cmd_test_challenge_drills(sys.argv[1:]))
