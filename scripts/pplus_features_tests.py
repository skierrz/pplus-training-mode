"""Unified Dolphin test suite for Project+ features (run through emu.py):

  test-pplus-features REL [--group stage3d|stage3f|stage5d|all]
                          [--only NAME ...] [--list] [--keep-going]

Aliases in emu.py / Makefile:
  test-stage3d   --group stage3d  (3 scenarios, D3D backend)
  test-stage3f   --group stage3f  (5 scenarios, headless Null backend)
  test-stage5d   --group stage5d  (3 scenarios, headless Null backend)

Groups:
  stage3d (D3D):
    start-on-input  SF6-style Start On First Input standalone & co-playback
    cc-hitstun      Crouch-Cancel counter timing on jab, dtilt, fireball
    heatmap         Hitbox heatmap, live reach bounds, idle & savestate reset

  stage3f (Null):
    ledge-options   On-Ledge Neutral/Roll/Attack/Jump/Drop + counterDelay
    clatter-escape  Donkey Kong Bury Clatter Escape Max vs None
    adaptive-cpu    Live TMAC habit detection, bias triggers, savestate reset
    multi-reversal  Multi-Slot Reversals + per-slot delay on Shield & Ledge
    tech-tracker    Live 44-fighter TMTT tracking (Fox JC Shine), OSD & reset

  stage5d (Null):
    ledge-5-grab    P+ 5-ledge-grab limit OSD/HUD + Damage_Fly (0x45) check
    wall-info       Can Walljump & Wall Cling Info Display across 5 fighters
    nana-throw      P+ Nana Throw (Default + F/B/U/D + Sopo menu gating)
"""
import argparse
import re
import struct
import sys
import time
import traceback

sys.dont_write_bytecode = True

import charge_tests as CHG  # noqa: E402
import cpu_tests as CPU  # noqa: E402
import display_options_tests as DO  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import nav  # noqa: E402
import plugin_input as PI  # noqa: E402
import record_tests as R  # noqa: E402
import test_common as TC  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402


class PplusFeaturesError(TC.TestError):
    pass


Stage3DError = PplusFeaturesError
Stage5dError = PplusFeaturesError
TestError = TC.TestError


# ==============================================================================
# Stage 3D: Start On Input, CC Hitstun, Hitbox Heatmap (D3D backend)
# ==============================================================================

S_HEATMAP = 47
S_HEATMAP_BOUNDS = 48
S_HEATMAP_OPACITY = 49
S_HEATMAP_COLOR_FRAMES = 50
S_REC_START_ON_INPUT = R.SET_REC + 27  # offset 211

FLAG_REC_ARMED = 0x1000
HEATMAP_MAGIC = 0x544D484D  # "TMHM"
BOUNDS_STRIDE = 52  # 12 floats + u8 valid + u8 pad[3]

HEATMAP_BLOCK_RE = re.compile(r"heatmap: debug block at ([0-9a-f]{8})")
SS_BLOCK_RE = re.compile(r"savestate: test block at ([0-9a-f]{8})")
SS_SAVED_RE = re.compile(r"savestate: saved frame (\d+)")
SS_LOADED_RE = re.compile(r"savestate: loaded frame (\d+)")


def read_rec_block(emu, addr):
    raw = emu.read(addr, 0x60)
    magic, req, res, _, steps, t0, t1, flags, restores = struct.unpack_from(">9I", raw, 0)
    starts = [[struct.unpack_from(">H", raw, 0x2C + (s * 6 + i) * 2)[0] for i in range(6)] for s in range(2)]
    ends = [[struct.unpack_from(">H", raw, 0x44 + (s * 6 + i) * 2)[0] for i in range(6)] for s in range(2)]
    return {"magic": magic, "req": req, "res": res, "steps": steps, "t": t0, "flags": flags,
            "restores": restores, "start": starts, "end": ends}


def read_heatmap_block(emu, addr):
    raw = emu.read(addr, 0x20 + 4 * BOUNDS_STRIDE)
    magic, shape_ok, bubble_ok, ring_count, total_sampled, draw_calls, bounds_drawn, resets = \
        struct.unpack_from(">8I", raw, 0)
    bounds = []
    for p in range(4):
        off = 0x20 + p * BOUNDS_STRIDE
        vals = struct.unpack_from(">12fB", raw, off)
        bounds.append({
            "xmin": vals[0], "xmax": vals[1], "ymin": vals[2], "ymax": vals[3],
            "width": vals[4], "height": vals[5],
            "worldXMin": vals[6], "worldXMax": vals[7], "worldYMin": vals[8], "worldYMax": vals[9],
            "originX": vals[10], "originY": vals[11], "valid": vals[12],
        })
    return {"magic": magic, "shapeOk": shape_ok, "bubbleOk": bubble_ok, "ringCount": ring_count,
            "totalSampled": total_sampled, "drawCalls": draw_calls, "boundsDrawn": bounds_drawn,
            "resets": resets, "bounds": bounds}


def _read_fighter_detail(game, en):
    st = game.fighter(en)
    ai_main, _ = game.inputs(en)
    p = game.pad(ai_main) if ai_main else {"buttons": 0, "x": 0.0, "y": 0.0}
    st["buttons"] = p["buttons"]
    st["sx"] = p["x"]
    st["sy"] = p["y"]
    return st


def _walk_close(emu, game, gap=9.0, max_frames=300):
    """Run then walk P1 Mario next to Fox CPU using real port 1 stick input."""
    m = game.entry(0)
    c = game.entry(1)
    for _ in range(max_frames):
        ms = game.fighter(m)
        cs = game.fighter(c)
        dx = cs["x"] - ms["x"]
        if abs(dx) <= max(gap + 14.0, 22.0):
            break
        stick_x = 240 if dx > 0 else 16
        TC.send_pad(emu, stick=(stick_x, 128))
        TC.step(emu, 1)
    TC.clear_pad(emu)
    TC.step(emu, 14)
    for _ in range(max_frames):
        ms = game.fighter(m)
        cs = game.fighter(c)
        dx = cs["x"] - ms["x"]
        if abs(dx) <= gap:
            break
        stick_x = 185 if dx > 0 else 71
        TC.send_pad(emu, stick=(stick_x, 128))
        TC.step(emu, 1)
    TC.clear_pad(emu)
    TC.step(emu, 14)


class Stage3DRunner:
    def __init__(self, emu, keep_going=False):
        self.e = emu
        self.keep_going = keep_going
        self.results = []
        self.failures = []
        self.shots = []
        self.step_name = "boot"
        self.base_state = TC.state_path("base", prefix="stage3d")
        self.lab = LT.Lab(emu, [])
        self.g = CPU.Game(emu)
        self.rec = R.Rec(emu)
        self.hm_addr = None
        self.ss_addr = None

    def check(self, ok, name, detail):
        if ok:
            self.results.append((name, detail))
        else:
            self.failures.append(f"{name}: {detail}")
            if not self.keep_going:
                raise Stage3DError(f"{name}: {detail}")

    def set_u8(self, offset, val):
        TC.write_u8(self.e, self.lab.settings + offset, val)

    def set_u16(self, offset, val):
        TC.write_u16(self.e, self.lab.settings + offset, val)

    def wait_rec_req(self, req_name, max_steps=40):
        before = read_rec_block(self.e, self.rec.addr)["res"]
        self.rec.request(req_name)
        for _ in range(max_steps):
            TC.step(self.e, 1)
            b = read_rec_block(self.e, self.rec.addr)
            if b["res"] != before and (b["flags"] & R.FLAG_SAVE_PENDING) == 0:
                return b
        raise Stage3DError(f"recording request {req_name!r} timed out")

    def wait_restore(self, prev_restores, max_steps=60):
        for _ in range(max_steps):
            TC.step(self.e, 1)
            b = read_rec_block(self.e, self.rec.addr)
            if b["restores"] > prev_restores:
                return b
        raise Stage3DError("recording restore timed out")

    def load_base(self):
        TC.clear_pad(self.e)
        self.e.h.call("load_state", path=self.base_state)
        self.e.h.call("pause")
        self.g.mods.clear()
        TC.step(self.e, 2)


def make_stage3d_base(t):
    e = t.e
    if nav.scene(e)[0] == "scMelee":
        e.h.call("resume")
        nav.finish_training(e)
    if nav.scene(e)[0] != "scSelctCharacter":
        nav.boot_to_training_css(e)
    nav.start_training_match(e, "mario", "fox", seed_rng=True)
    nav.pause_at_game_frame(e, DO.BASE_FRAME)
    t.lab.find_settings()
    t.rec.find()
    hm = HEATMAP_BLOCK_RE.findall(e.log_text())
    if not hm:
        raise Stage3DError("no heatmap debug block line in log")
    t.hm_addr = int(hm[-1], 16)
    ss = SS_BLOCK_RE.findall(e.log_text())
    t.ss_addr = int(ss[-1], 16) if ss else None
    for off, val in DO.CPU_STILL.items():
        t.set_u8(off, val)
    t.set_u16(CPU.SET_CPU_PERCENT, 0)
    t.set_u8(CPU.SET_CPU_LOCK, 1)
    TC.step(e, 10)
    e.h.call("save_state", path=t.base_state)
    t.results.append(("base-state", f"settings {t.lab.settings:#x}, rec {t.rec.addr:#x}, hm {t.hm_addr:#x}"))


def sc_start_on_input(t):
    e = t.e
    t.load_base()
    # Recording storage allocates lazily in FighterTechqniq on Save Positions.
    b = t.wait_rec_req("save")
    t.check((b["flags"] & R.FLAG_SAVED) != 0 and (b["flags"] & R.FLAG_STORAGE) != 0,
            "soi-save-positions", f"flags={b['flags']:#x}")

    t.set_u8(S_REC_START_ON_INPUT, 1)
    t.rec.set(hmnMode=R.HMN_MODE["Record"], hmnSlot=1, cpuMode=R.CPU_MODE["Off"], cpuSlot=1)
    b = t.wait_rec_req("hmn-mode")
    t.check((b["flags"] & FLAG_REC_ARMED) != 0 and b["t"] == 0,
            "soi-standalone-armed", f"flags={b['flags']:#x} t={b['t']}")

    TC.clear_pad(e)
    TC.step(e, 15)
    b = read_rec_block(e, t.rec.addr)
    t.check((b["flags"] & FLAG_REC_ARMED) != 0 and b["t"] == 0 and b["end"][0][0] == 0,
            "soi-holds-zero-while-neutral", f"flags={b['flags']:#x} t={b['t']} end={b['end'][0][0]}")

    m_en = t.g.entry(0)
    rec_trace = []
    actions = [((), TC.RIGHT)] * 10 + [((), TC.NEUTRAL)] * 5 + [(["A"], TC.NEUTRAL)] * 2 + [((), TC.NEUTRAL)] * 15
    for btns, stk in actions:
        TC.send_pad(e, buttons=btns, stick=stk)
        TC.step(e, 1)
        b = read_rec_block(e, t.rec.addr)
        if b["t"] > 0:
            st = t.g.fighter(m_en)
            rec_trace.append((round(st["x"], 2), st["status"]))
    TC.clear_pad(e)
    b = read_rec_block(e, t.rec.addr)
    t.check((b["flags"] & FLAG_REC_ARMED) == 0 and b["start"][0][0] == 0 and b["end"][0][0] >= 30,
            "soi-standalone-triggered",
            f"flags={b['flags']:#x} t={b['t']} start={b['start'][0][0]} end={b['end'][0][0]}")
    rec_len = b["end"][0][0]

    prev_res = b["restores"]
    t.set_u8(S_REC_START_ON_INPUT, 0)
    t.rec.set(hmnMode=R.HMN_MODE["Playback"], hmnSlot=1)
    t.rec.request("hmn-mode")
    b_res = t.wait_restore(prev_res)
    play_trace = []
    # wait_restore() returns on the frame the restore ran; if step t=1 already
    # executed on that frame, capture it before advancing so play_trace aligns
    # 1:1 with rec_trace[t=1..rec_len].
    if b_res["t"] > 0:
        st = t.g.fighter(m_en)
        play_trace.append((round(st["x"], 2), st["status"]))
    while len(play_trace) < rec_len:
        TC.step(e, 1)
        b_play = read_rec_block(e, t.rec.addr)
        if b_play["t"] > 0:
            st = t.g.fighter(m_en)
            play_trace.append((round(st["x"], 2), st["status"]))
    exact = (len(play_trace) == len(rec_trace) and play_trace == rec_trace)
    moved = play_trace[-1][0] > play_trace[0][0] + 5.0
    attacked = any(s in (CPU.STATUS["Attack"], CPU.STATUS["Attack_Dash"]) for _, s in play_trace)
    t.check(exact and moved and attacked, "soi-standalone-playback-exact",
            f"exact={exact} x {play_trace[0][0]:.2f}->{play_trace[-1][0]:.2f}, atk={attacked}, frames={rec_len}")

    t.set_u8(S_REC_START_ON_INPUT, 0)
    t.rec.set(hmnMode=R.HMN_MODE["Off"], cpuMode=R.CPU_MODE["Record"], cpuSlot=1)
    t.wait_rec_req("hmn-mode")
    t.wait_rec_req("cpu-mode")
    prev_res = read_rec_block(e, t.rec.addr)["restores"]
    t.rec.request("restore")
    t.wait_restore(prev_res)
    TC.send_pad(e, stick=TC.LEFT)
    TC.step(e, 10)
    TC.clear_pad(e)
    TC.step(e, 15)
    b = read_rec_block(e, t.rec.addr)
    t.check(b["end"][1][0] >= 24, "soi-coplay-cpu-slot-ready", f"cpu slot 1 end={b['end'][1][0]}")

    t.set_u8(S_REC_START_ON_INPUT, 1)
    t.rec.set(hmnMode=R.HMN_MODE["Record"], hmnSlot=2, cpuMode=R.CPU_MODE["Playback"], cpuSlot=1)
    prev_res = read_rec_block(e, t.rec.addr)["restores"]
    t.rec.request("hmn-mode")
    TC.step(e, 2)
    t.rec.request("cpu-mode")
    t.wait_restore(prev_res)
    b = read_rec_block(e, t.rec.addr)
    t.check((b["flags"] & FLAG_REC_ARMED) != 0, "soi-coplay-armed", f"flags={b['flags']:#x} t={b['t']}")

    TC.clear_pad(e)
    TC.step(e, 10)
    b = read_rec_block(e, t.rec.addr)
    t_pre_input = b["t"]
    t.check((b["flags"] & FLAG_REC_ARMED) != 0 and t_pre_input >= 9 and b["end"][0][1] == 0,
            "soi-coplay-advances-clock",
            f"flags={b['flags']:#x} t={t_pre_input} hmnSlot2 end={b['end'][0][1]}")

    TC.send_pad(e, buttons=["A"])
    TC.step(e, 2)
    TC.clear_pad(e)
    TC.step(e, 5)
    b = read_rec_block(e, t.rec.addr)
    t.check((b["flags"] & FLAG_REC_ARMED) == 0 and t_pre_input <= b["start"][0][1] <= t_pre_input + 2
            and b["end"][0][1] > b["start"][0][1],
            "soi-coplay-records-at-start",
            f"flags={b['flags']:#x} pre={t_pre_input} start={b['start'][0][1]} end={b['end'][0][1]}")

    t.wait_rec_req("delete")
    t.set_u8(S_REC_START_ON_INPUT, 0)


def _run_cc_probe(t, move_name, buttons, stick, counter_name, counter_id, expected_statuses,
                  gap=7.0, tdi=None, asdi=None, behavior=None, cpu_pct=0):
    e = t.e
    t.load_base()
    if tdi is None:
        tdi = CPU.TDI["Outwards"]
    if asdi is None:
        asdi = CPU.ASDI["Down"]
    if behavior is None:
        behavior = CPU.BEHAVIOR["Crouch"]
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["control"], CPU.LAB)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["behavior"], behavior)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["tdi"], tdi)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["asdi"], asdi)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["sdiAmount"], 0)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["counterGround"], counter_id)
    t.set_u8(CPU.SET_CPU + CPU.CPU_FIELDS["counterDelay"], 0)
    t.set_u16(CPU.SET_CPU_PERCENT, cpu_pct)
    t.set_u8(CPU.SET_CPU_LOCK, 1)

    _walk_close(e, t.g, gap=gap)
    m_en = t.g.entry(0)
    c_en = t.g.entry(1)
    if behavior == CPU.BEHAVIOR["Crouch"]:
        for _ in range(30):
            if t.g.fighter(c_en)["status"] == CPU.STATUS["Squat_Wait"]:
                break
            TC.step(e, 1)
    pre_st = t.g.fighter(c_en)["status"]
    ms0 = t.g.fighter(m_en)
    cs0 = t.g.fighter(c_en)
    t.check(pre_st == CPU.STATUS["Squat_Wait"] or behavior != CPU.BEHAVIOR["Crouch"],
            f"cc-{move_name}-{counter_name}-crouching",
            f"status={CPU.sname(pre_st)} ({pre_st:#x}) dx={cs0['x'] - ms0['x']:.2f}")

    trace = []
    for fidx in range(40):
        if fidx < 2:
            TC.send_pad(e, buttons=buttons, stick=stick)
        else:
            TC.clear_pad(e)
        TC.step(e, 1)
        st = _read_fighter_detail(t.g, c_en)
        mst = t.g.fighter(m_en)
        trace.append((fidx, st["status"], st["hitlag"], st["hitstun"], st["buttons"], round(st["sy"], 2), mst["status"]))

    print(f"  [cc trace {move_name}/{counter_name}]")
    for row in trace[:28]:
        fidx, st, hl, hs, btns, sy, mst = row
        print(f"    f{fidx:02d}: p1={CPU.sname(mst):12s} cpu={CPU.sname(st):14s}({st:#04x}) hl={hl:2d} hs={hs:2d} btns={btns:#06x} sy={sy:+.2f}")

    hit_idx = next((i for i, r in enumerate(trace) if r[1] in CPU.HIT), None)
    land_idx = None
    hs0_idx = None
    counter_idx = None
    if hit_idx is not None:
        land_idx = next((i for i in range(hit_idx, len(trace)) if trace[i][1] == CPU.STATUS["Landing"]), None)
        hs0_idx = next((i for i in range(hit_idx + 1, len(trace)) if trace[i][2] == 0 and trace[i][3] == 0), None)
        counter_idx = next((i for i in range(hit_idx + 1, len(trace)) if trace[i][1] in expected_statuses), None)
    return hit_idx, land_idx, hs0_idx, counter_idx, trace


def sc_cc_hitstun(t):
    hit1, land1, _, ctr1, tr1 = _run_cc_probe(
        t, "jab", ["A"], CPU.JAB, "shield", CPU.GROUND["Shield"],
        {CPU.STATUS["Guard_On"], CPU.STATUS["Guard"]}, gap=7.0, tdi=CPU.TDI["None"], asdi=CPU.ASDI["Down"])
    t.check(hit1 is not None and land1 is not None and ctr1 == land1 + 4 and tr1[ctr1][3] > 0,
            "cc-jab-asdi-shield-frame1",
            f"hit=f{hit1} land=f{land1} counter=f{ctr1} hs_at_ctr={tr1[ctr1][3] if ctr1 is not None else None}")

    hit2, land2, _, ctr2, tr2 = _run_cc_probe(
        t, "dtilt", ["A"], CPU.DTILT, "jab", CPU.GROUND["Jab"],
        {CPU.STATUS["Attack"]}, gap=7.0, tdi=CPU.TDI["None"], asdi=CPU.ASDI["Down"])
    t.check(hit2 is not None and land2 is not None and ctr2 == land2 + 4 and tr2[ctr2][3] > 0,
            "cc-dtilt-asdi-jab-frame1",
            f"hit=f{hit2} land=f{land2} counter=f{ctr2} hs_at_ctr={tr2[ctr2][3] if ctr2 is not None else None}")

    hit3, _, hs0_3, ctr3, tr3 = _run_cc_probe(
        t, "fireball", ["B"], TC.NEUTRAL, "shield", CPU.GROUND["Shield"],
        {CPU.STATUS["Guard_On"], CPU.STATUS["Guard"]}, gap=14.0, tdi=CPU.TDI["None"], asdi=CPU.ASDI["Down"])
    t.check(hit3 is not None and tr3[hit3][1] == CPU.STATUS["Damage"]
            and hs0_3 is not None and ctr3 == hs0_3,
            "cc-fireball-grounded-shield-frame1",
            f"hit=f{hit3} st={CPU.sname(tr3[hit3][1]) if hit3 is not None else None} hs0=f{hs0_3} counter=f{ctr3}")


def sc_heatmap(t):
    e = t.e
    t.load_base()

    hm = read_heatmap_block(e, t.hm_addr)
    t.check(hm["magic"] == HEATMAP_MAGIC and hm["shapeOk"] == 1 and hm["bubbleOk"] == 1,
            "heatmap-prologues-ok",
            f"magic={hm['magic']:#x} shapeOk={hm['shapeOk']} bubbleOk={hm['bubbleOk']}")

    t.set_u8(S_HEATMAP, 1)
    t.set_u8(S_HEATMAP_BOUNDS, 1)
    t.set_u8(S_HEATMAP_OPACITY, 60)
    t.set_u8(S_HEATMAP_COLOR_FRAMES, 5)
    TC.step(e, 2)

    TC.send_pad(e, buttons=["X"])
    TC.step(e, 2)
    TC.clear_pad(e)
    TC.step(e, 6)
    TC.send_pad(e, buttons=["A"])
    TC.step(e, 2)
    TC.clear_pad(e)
    peak_ring = 0
    peak_draws = 0
    peak_bounds_drawn = 0
    shot_taken = False
    for _fidx in range(25):
        TC.step(e, 1)
        hm = read_heatmap_block(e, t.hm_addr)
        peak_ring = max(peak_ring, hm["ringCount"])
        peak_draws = max(peak_draws, hm["drawCalls"])
        peak_bounds_drawn = max(peak_bounds_drawn, hm["boundsDrawn"])
        if not shot_taken and hm["ringCount"] >= 4 and hm["drawCalls"] > 0 and hm["boundsDrawn"] > 0:
            shot_taken = True
            t.set_u8(DO.S_FRAME_ADVANCE, 1)
            TC.step(e, 1)
            e.h.call("resume")
            e.advance(2)
            t.shots.append(e.screenshot("stage3d-heatmap"))
            e.h.call("pause")
            t.set_u8(DO.S_FRAME_ADVANCE, 0)
            TC.step(e, 1)

    hm = read_heatmap_block(e, t.hm_addr)
    b0 = hm["bounds"][0]
    t.check(peak_ring > 0 and hm["totalSampled"] > 0, "heatmap-sampled-capsules",
            f"peakRing={peak_ring} totalSampled={hm['totalSampled']}")
    t.check(peak_draws > 0 and peak_bounds_drawn > 0, "heatmap-rendered-bubbles-and-bounds",
            f"peakDraws={peak_draws} peakBoundsDrawn={peak_bounds_drawn}")
    t.check(b0["valid"] == 1 and b0["width"] > 1.0 and b0["height"] > 1.0
            and b0["xmax"] > b0["xmin"] and b0["ymax"] > b0["ymin"],
            "heatmap-bounds-valid",
            f"valid={b0['valid']} w={b0['width']:.2f} h={b0['height']:.2f} "
            f"x=[{b0['xmin']:.2f},{b0['xmax']:.2f}] y=[{b0['ymin']:.2f},{b0['ymax']:.2f}]")

    TC.clear_pad(e)
    TC.step(e, 68)
    hm_idle = read_heatmap_block(e, t.hm_addr)
    t.check(hm_idle["ringCount"] == 0, "heatmap-idle-ring-resets",
            f"ringCount={hm_idle['ringCount']} after idle")

    if t.ss_addr is not None:
        pos = len(e.log_text())
        TC.write_u8(e, t.ss_addr + 5, 1)
        for _ in range(30):
            TC.step(e, 1)
            if SS_SAVED_RE.search(e.log_text()[pos:]):
                break
        TC.send_pad(e, buttons=["A"], stick=CPU.FSMASH)
        TC.step(e, 2)
        TC.clear_pad(e)
        TC.step(e, 14)
        hm_pre = read_heatmap_block(e, t.hm_addr)
        resets_before = hm_pre["resets"]
        t.check(hm_pre["ringCount"] > 0 and hm_pre["bounds"][0]["valid"] == 1,
                "heatmap-fsmash-populated",
                f"ringCount={hm_pre['ringCount']} valid={hm_pre['bounds'][0]['valid']}")
        pos = len(e.log_text())
        TC.write_u8(e, t.ss_addr + 5, 2)
        loaded = False
        for _ in range(30):
            TC.step(e, 1)
            if SS_LOADED_RE.search(e.log_text()[pos:]):
                loaded = True
                break
        hm_post = read_heatmap_block(e, t.hm_addr)
        t.check(loaded and hm_post["ringCount"] == 0 and hm_post["bounds"][0]["valid"] == 0
                and hm_post["resets"] > resets_before,
                "heatmap-savestate-load-resets",
                f"loaded={loaded} ringCount={hm_post['ringCount']} valid={hm_post['bounds'][0]['valid']} "
                f"resets={resets_before}->{hm_post['resets']}")

    t.set_u8(S_HEATMAP, 0)
    t.set_u8(S_HEATMAP_BOUNDS, 0)


# ==============================================================================
# Stage 3F: Ledge Options, Clatter Escape, Adaptive CPU, Multi-Reversal, Tech Tracker
# ==============================================================================

LEDGE_DEFAULT = 0
LEDGE_NEUTRAL = 1
LEDGE_ROLL = 2
LEDGE_ATTACK = 3
LEDGE_JUMP = 4
LEDGE_DROP = 5
LEDGE_RANDOM = 6

ADAPTIVE_OFF = 0
ADAPTIVE_TRACK = 1
ADAPTIVE_ACTIVE = 2

ADAPTIVE_MAGIC = 0x544D4143  # "TMAC"
ADAPTIVE_LOG = re.compile(r"adaptive: debug block at ([0-9a-f]{8})")
ADAPTIVE_FMT = ">IIIIIIffffII"
ADAPTIVE_SIZE = struct.calcsize(ADAPTIVE_FMT)

TECH_TRACKER_MAGIC = 0x544D5454  # "TMTT"
TECH_TRACKER_LOG = re.compile(r"tech_tracker: debug block at ([0-9a-f]{8})")
TECH_TRACKER_HDR_FMT = ">IIII"
TECH_TRACKER_SLOT_FMT = ">IIIiBBBB"
TECH_TRACKER_HDR_SIZE = struct.calcsize(TECH_TRACKER_HDR_FMT)
TECH_TRACKER_SLOT_SIZE = struct.calcsize(TECH_TRACKER_SLOT_FMT)
TECH_TRACKER_SLOTS = 4
TECH_TRACKER_SIZE = TECH_TRACKER_HDR_SIZE + TECH_TRACKER_SLOTS * TECH_TRACKER_SLOT_SIZE

REV_TAIL_OFFSET = 46
REV_ON_HIT, REV_ON_SHIELD, REV_ON_GETUP, REV_ON_LEDGE = 0, 1, 2, 3
SHIELD_GRAB = 1
SHIELD_UP_SMASH = 12


class AdaptiveBlock:
    """Reads extra::AdaptiveDebugBlock directly from game RAM."""

    def __init__(self, emu):
        self.emu = emu
        self.addr = None

    def find(self):
        found = ADAPTIVE_LOG.findall(self.emu.log_text())
        if not found:
            raise TestError("no adaptive debug block line in the log")
        self.addr = int(found[-1], 16)
        if self.emu.u32(self.addr) != ADAPTIVE_MAGIC:
            raise TestError(f"bad adaptive debug magic at {self.addr:#x}")

    def read(self):
        raw = self.emu.read(self.addr, ADAPTIVE_SIZE)
        vals = struct.unpack(ADAPTIVE_FMT, raw)
        return {
            "magic": vals[0],
            "mode": vals[1],
            "samples": vals[2],
            "p1CurrentMov": vals[3],
            "p1RpsCount": vals[4],
            "p1DominantRps": vals[5],
            "p1Confidence": vals[6],
            "p1AttackProb": vals[7],
            "p1ShieldProb": vals[8],
            "p1GrabProb": vals[9],
            "biasAction": vals[10],
            "biasTriggers": vals[11],
        }


class TechTrackerBlock:
    """Reads extra::TechTrackerBlock ("TMTT") directly from game RAM."""

    def __init__(self, emu):
        self.emu = emu
        self.addr = None

    def find(self):
        found = TECH_TRACKER_LOG.findall(self.emu.log_text())
        if not found:
            raise TestError("no tech_tracker debug block line in the log")
        self.addr = int(found[-1], 16)
        if self.emu.u32(self.addr) != TECH_TRACKER_MAGIC:
            raise TestError(f"bad tech_tracker debug magic at {self.addr:#x}")

    def read(self):
        raw = self.emu.read(self.addr, TECH_TRACKER_SIZE)
        magic, version, frame, reset_count = struct.unpack_from(TECH_TRACKER_HDR_FMT, raw, 0)
        slots = []
        off = TECH_TRACKER_HDR_SIZE
        for _ in range(TECH_TRACKER_SLOTS):
            att, suc, last_id, last_f, ft_k, tech_k, act, osd = struct.unpack_from(TECH_TRACKER_SLOT_FMT, raw, off)
            slots.append({
                "attempts": att,
                "successes": suc,
                "lastTechId": last_id,
                "lastFrame": last_f,
                "ftKind": ft_k,
                "techKind": tech_k,
                "active": act,
                "osdPosted": osd,
            })
            off += TECH_TRACKER_SLOT_SIZE
        return {
            "magic": magic,
            "version": version,
            "frame": frame,
            "resetCount": reset_count,
            "slots": slots,
        }


def _write_reversal_tech_opts(r, multi=0, actions=(0, 0, 0, 0), delays=(0, 0, 0, 0),
                              weights=(50, 50, 50, 50), tech_osd=0):
    payload = bytes([multi]) + bytes(actions) + bytes(delays) + bytes(weights) + bytes([tech_osd])
    r.emu.h.call("write_mem", addr=r.opt.base + CPU.SET_CPU + REV_TAIL_OFFSET, hex=payload.hex())


def _wait_fighter_grounded(r, player, max_frames=240):
    en = r.g.entry(player)
    for _ in range(max_frames):
        f = r.g.fighter(en)
        if not f["air"] and f["status"] not in CPU.GONE and abs(f["x"]) < 80.0:
            return f
        r.emu.advance(1)
    return r.g.fighter(en)


def _cpu_grab_fd_right_ledge(r):
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], ledgeOption=LEDGE_DEFAULT))
    r.emu.advance(8)
    _wait_fighter_grounded(r, CPU.CPU)
    cpu_en = r.g.entry(CPU.CPU)
    r.drv.play(CPU.CPU, [(0, 0.6, 0.0, 300)])
    hopped = False
    grabbed = False
    for _ in range(360):
        r.emu.advance(1)
        f = r.g.fighter(cpu_en)
        if not hopped and not f["air"] and f["x"] >= 76.0:
            r.drv.play(CPU.CPU, [(0, -0.5, 0.0, 6), (CPU.JUMP, 1.0, 0.0, 4),
                                 (0, 1.0, 0.0, 10), (0, -1.0, 0.0, 90)])
            hopped = True
        if f["status"] in (TC.ST_CLIFF_CATCH, TC.ST_CLIFF_WAIT):
            grabbed = True
            break
    r.drv.stop()
    return grabbed, r.g.fighter(cpu_en)


def scenario_ledge_options(r):
    res = CPU.Result("ledge-options")
    grabbed, f0 = _cpu_grab_fd_right_ledge(r)
    res.check(f"Fox grabbed right ledge (st={f0['status']:#x}, x={f0['x']:.1f}, lr={f0['lr']:.1f})", grabbed)
    if not grabbed:
        return res

    r.states.save(r.emu, "stage3f-cliff")
    cases = [
        ("Neutral", LEDGE_NEUTRAL, {TC.ST_CLIFF_CLIMB}, CPU.RECOVERY["Game"], 0),
        ("Roll", LEDGE_ROLL, {TC.ST_CLIFF_ESCAPE}, CPU.RECOVERY["Game"], 0),
        ("Attack", LEDGE_ATTACK, {TC.ST_CLIFF_ATTACK}, CPU.RECOVERY["Game"], 0),
        ("Jump", LEDGE_JUMP, {TC.ST_CLIFF_JUMP1, TC.ST_CLIFF_JUMP2, TC.ST_CLIFF_JUMP3}, CPU.RECOVERY["Game"], 0),
        ("Drop", LEDGE_DROP, {TC.ST_FALL}, CPU.RECOVERY["Off"], 0),
        ("Neutral+delay10", LEDGE_NEUTRAL, {TC.ST_CLIFF_CLIMB}, CPU.RECOVERY["Game"], 10),
    ]

    for label, opt_val, expected_statuses, rec_mode, delay in cases:
        r.states.load(r.emu, "stage3f-cliff")
        r.g.mods.clear()
        r.opt.set(**CPU.on(recovery=rec_mode, ledgeOption=opt_val, counterDelay=delay))
        r.emu.h.call("resume")
        cpu_en = r.g.entry(CPU.CPU)
        seen = []
        cliff_wait_frames = 0
        matched_status = None
        for _ in range(90):
            r.emu.advance(1)
            st = r.g.fighter(cpu_en)["status"]
            if not seen or seen[-1] != st:
                seen.append(st)
            if st == TC.ST_CLIFF_WAIT:
                cliff_wait_frames += 1
            if st in expected_statuses:
                matched_status = st
                break
        ok = matched_status is not None
        if delay > 0:
            ok = ok and cliff_wait_frames >= delay
        exp_str = "/".join(f"{s:#x}" for s in sorted(expected_statuses))
        if delay > 0:
            exp_str += f" after>={delay}f"
        obs_str = (f"{matched_status:#x} (wait={cliff_wait_frames}f)"
                   if matched_status is not None
                   else f"none (seen={[hex(s) for s in seen[:8]]})")
        res.row(f"ledge {label}", exp_str, obs_str, ok)
    return res


def scenario_clatter_escape(r):
    res = CPU.Result("clatter-escape")
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], clatterEscape=CPU.MASH["None"]))
    r.opt.cpu_percent(80, True)
    r.emu.advance(10)
    _wait_fighter_grounded(r, CPU.CPU)

    p1_en = r.g.entry(CPU.P1)
    cpu_en = r.g.entry(CPU.CPU)
    for _ in range(180):
        p1 = r.g.fighter(p1_en)
        cpu = r.g.fighter(cpu_en)
        dx = cpu["x"] - p1["x"]
        if abs(dx) < 14.0:
            break
        r.emu.hold(0, stick=(220 if dx > 0 else 36, 128))
        r.emu.advance(1)
    r.emu.neutral(0)
    r.emu.advance(4)
    r.states.save(r.emu, "stage3f-dk-near")

    def measure_bury(mash_mode):
        r.states.load(r.emu, "stage3f-dk-near")
        r.g.mods.clear()
        r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], clatterEscape=mash_mode))
        r.opt.cpu_percent(80, True)
        r.emu.h.call("resume")
        p1_en_l = r.g.entry(CPU.P1)
        cpu_en_l = r.g.entry(CPU.CPU)
        p1 = r.g.fighter(p1_en_l)
        cpu = r.g.fighter(cpu_en_l)
        sx = 255 if cpu["x"] >= p1["x"] else 0
        r.emu.press(0, ["B"], stick=(sx, 128), frames=4, after=0)
        entered = False
        exited = False
        bury_frames = 0
        exit_st = None
        seen = []
        for _ in range(360):
            r.emu.advance(1)
            st = r.g.fighter(cpu_en_l)["status"]
            if not seen or seen[-1] != st:
                seen.append(st)
            if st in (TC.ST_BURY, TC.ST_BURY_WAIT):
                entered = True
                bury_frames += 1
            elif entered:
                exited = True
                exit_st = st
                break
        return entered, exited, bury_frames, exit_st, seen

    ent_none, ext_none, frames_none, exit_none, seen_none = measure_bury(CPU.MASH["None"])
    ent_max, ext_max, frames_max, exit_max, seen_max = measure_bury(CPU.MASH["Perfect"])

    res.row("None entered & exited Bury", "entered & exited",
            f"ent={ent_none} ext={ext_none} frames={frames_none} exit={exit_none:#x}" if exit_none is not None
            else f"ent={ent_none} ext={ext_none} seen={[hex(s) for s in seen_none[:10]]}",
            ent_none and ext_none)
    res.row("Max entered & exited Bury", "entered & exited",
            f"ent={ent_max} ext={ext_max} frames={frames_max} exit={exit_max:#x}" if exit_max is not None
            else f"ent={ent_max} ext={ext_max} seen={[hex(s) for s in seen_max[:10]]}",
            ent_max and ext_max)
    faster = ent_none and ext_none and ent_max and ext_max and (frames_max <= frames_none - 10)
    res.row("Max breaks out faster than None", "max <= none - 10",
            f"none={frames_none}f vs max={frames_max}f (saved {frames_none - frames_max}f)",
            faster)
    return res


def scenario_adaptive_cpu(r, ab):
    res = CPU.Result("adaptive-cpu")
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], adaptiveMode=ADAPTIVE_OFF))
    r.emu.advance(6)
    _wait_fighter_grounded(r, CPU.CPU)

    off_snap = ab.read()
    res.row("Off mode reports mode=0", "mode=0", f"mode={off_snap['mode']}", off_snap["mode"] == ADAPTIVE_OFF)

    p1_en = r.g.entry(CPU.P1)
    cpu_en = r.g.entry(CPU.CPU)
    for _ in range(180):
        p1 = r.g.fighter(p1_en)
        cpu = r.g.fighter(cpu_en)
        dx = cpu["x"] - p1["x"]
        if abs(dx) < 28.0:
            break
        r.emu.hold(0, stick=(220 if dx > 0 else 36, 128))
        r.emu.advance(1)
    r.emu.neutral(0)
    r.emu.advance(6)

    saves_before = len(SS_SAVED_RE.findall(r.emu.log_text()))
    r.emu.hold(0, buttons=["DRIGHT"])
    r.emu.advance(24)
    r.emu.neutral(0)
    r.emu.advance(6)
    saves_after = len(SS_SAVED_RE.findall(r.emu.log_text()))
    res.row("lab savestate saved via D-Right", f">{saves_before}", str(saves_after), saves_after > saves_before)

    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], adaptiveMode=ADAPTIVE_ACTIVE,
                       intangible=1, counterGround=0, counterShield=0))
    r.emu.advance(4)

    for _ in range(10):
        r.emu.press(0, ["A"], frames=3, after=0)
        r.emu.advance(24)

    snap = ab.read()
    res.row("TMAC mode=2 & samples>0", "mode=2 samples>0",
            f"mode={snap['mode']} samples={snap['samples']}",
            snap["mode"] == ADAPTIVE_ACTIVE and snap["samples"] > 0)
    res.row("P1 Attack habit detected", "dom=1 conf>=0.55 rps>=6",
            f"dom={snap['p1DominantRps']} conf={snap['p1Confidence']:.3f} rps={snap['p1RpsCount']}",
            snap["p1DominantRps"] == 1 and snap["p1Confidence"] >= 0.55 and snap["p1RpsCount"] >= 6)
    res.row("MovementTracker p1AttackProb > 0", ">0.0",
            f"atk={snap['p1AttackProb']:.3f} shd={snap['p1ShieldProb']:.3f} grab={snap['p1GrabProb']:.3f}",
            snap["p1AttackProb"] > 0.0)
    res.row("adaptive bias fired", "triggers>0 action!=0",
            f"triggers={snap['biasTriggers']} action={snap['biasAction']}",
            snap["biasTriggers"] > 0 and snap["biasAction"] != 0)

    loads_before = len(SS_LOADED_RE.findall(r.emu.log_text()))
    r.emu.press(0, ["DLEFT"], frames=6, after=0)
    r.emu.advance(4)
    loads_after = len(SS_LOADED_RE.findall(r.emu.log_text()))
    after_load = ab.read()
    res.row("lab savestate loaded via D-Left", f">{loads_before}", str(loads_after), loads_after > loads_before)
    res.row("TMAC reset on savestate load", "rps=0 dom=0 trig=0",
            f"rps={after_load['p1RpsCount']} dom={after_load['p1DominantRps']} "
            f"conf={after_load['p1Confidence']:.3f} trig={after_load['biasTriggers']}",
            after_load["p1RpsCount"] == 0 and after_load["p1DominantRps"] == 0
            and after_load["biasTriggers"] == 0)

    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], adaptiveMode=ADAPTIVE_OFF))
    return res


def scenario_multi_reversal(r):
    res = CPU.Result("multi-reversal")
    _write_reversal_tech_opts(r, multi=0)
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], behavior=CPU.BEHAVIOR["Stand"],
                       infiniteShields=CPU.SHIELDS["On"], counterShield=SHIELD_GRAB, counterDelay=0))
    r.emu.advance(15)
    _wait_fighter_grounded(r, CPU.CPU)
    _wait_fighter_grounded(r, CPU.P1)

    p1_en = r.g.entry(CPU.P1)
    cpu_en = r.g.entry(CPU.CPU)
    cpu = r.g.fighter(cpu_en)
    if abs(cpu["x"]) > 35.0:
        step_x = -0.7 if cpu["x"] > 0 else 0.7
        r.drv.play(CPU.CPU, [(0, step_x, 0.0, 240)])
        for _ in range(240):
            r.emu.advance(1)
            if abs(r.g.fighter(cpu_en)["x"]) < 25.0:
                break
        r.drv.stop()
        r.emu.advance(8)

    for _ in range(240):
        p1 = r.g.fighter(p1_en)
        cpu = r.g.fighter(cpu_en)
        target_x = cpu["x"] - 8.0
        dx = target_x - p1["x"]
        if abs(dx) < 1.5:
            break
        r.emu.hold(0, stick=(180 if dx > 0 else 76, 128))
        r.emu.advance(1)
    r.emu.neutral(0)
    r.emu.advance(10)
    p1 = r.g.fighter(p1_en)
    cpu = r.g.fighter(cpu_en)
    want_lr = 1.0 if cpu["x"] >= p1["x"] else -1.0
    if (p1["lr"] > 0) != (want_lr > 0):
        r.emu.hold(0, stick=(185 if want_lr > 0 else 71, 128))
        r.emu.advance(3)
        r.emu.neutral(0)
        r.emu.advance(8)
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], behavior=CPU.BEHAVIOR["Shield"],
                       infiniteShields=CPU.SHIELDS["On"], shieldHealth=100,
                       counterShield=SHIELD_GRAB, counterDelay=0))
    for _ in range(40):
        r.emu.advance(1)
        if r.g.fighter(cpu_en)["status"] == TC.ST_GUARD:
            break
    r.states.save(r.emu, "w3-shield-near")

    def run_shield_trial(multi_on):
        r.states.load(r.emu, "w3-shield-near")
        r.g.mods.clear()
        r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], behavior=CPU.BEHAVIOR["Shield"],
                           infiniteShields=CPU.SHIELDS["On"], shieldHealth=100,
                           counterShield=SHIELD_GRAB, counterDelay=0))
        _write_reversal_tech_opts(
            r,
            multi=1 if multi_on else 0,
            actions=(0, SHIELD_UP_SMASH, 0, 0),
            delays=(0, 8, 0, 0),
            weights=(50, 100, 50, 50),
            tech_osd=0,
        )
        r.emu.h.call("resume")
        p1_en_l = r.g.entry(CPU.P1)
        cpu_en_l = r.g.entry(CPU.CPU)
        for _ in range(20):
            if r.g.fighter(cpu_en_l)["status"] == TC.ST_GUARD:
                break
            r.emu.advance(1)
        p1_0 = r.g.fighter(p1_en_l)
        cpu_0 = r.g.fighter(cpu_en_l)
        r.emu.hold(0, buttons=["A"])
        r.emu.advance(3)
        r.emu.neutral(0)
        saw_stun = False
        post_guard = 0
        hit_status = None
        seen = []
        for _ in range(70):
            r.emu.advance(1)
            st = r.g.fighter(cpu_en_l)["status"]
            if not seen or seen[-1] != st:
                seen.append(st)
            if st == TC.ST_GUARD_DAMAGE:
                saw_stun = True
            elif saw_stun:
                if st == TC.ST_GUARD:
                    post_guard += 1
                elif st in (TC.ST_CATCH, TC.ST_ATTACK_HI4_START):
                    hit_status = st
                    break
        diag = f"p1=({p1_0['x']:.1f},lr={p1_0['lr']:.0f},st={p1_0['status']:#x}) cpu=({cpu_0['x']:.1f}) seen={[hex(s) for s in seen[:8]]}"
        return saw_stun, hit_status, post_guard, diag

    stun_off, st_off, wait_off, diag_off = run_shield_trial(False)
    res.row("shield multi=0 fires primary Grab", "0x34",
            f"{st_off:#x} (wait={wait_off}f)" if st_off is not None else f"none ({diag_off})",
            stun_off and st_off == TC.ST_CATCH)

    stun_on, st_on, wait_on, diag_on = run_shield_trial(True)
    res.row("shield multi=1 fires Slot2 UpSmash+8f", "0x30 after>=8f",
            f"{st_on:#x} (wait={wait_on}f)" if st_on is not None else f"none ({diag_on})",
            stun_on and st_on == TC.ST_ATTACK_HI4_START and wait_on >= 8)

    r.states.load(r.emu, "w3-shield-near")
    r.g.mods.clear()
    _write_reversal_tech_opts(r, multi=0)
    r.emu.h.call("resume")
    grabbed, f0 = _cpu_grab_fd_right_ledge(r)
    res.check(f"Fox grabbed right ledge (st={f0['status']:#x}, x={f0['x']:.1f})", grabbed)
    if not grabbed:
        return res
    r.states.save(r.emu, "w3-cliff")

    def run_ledge_trial(multi_on):
        r.states.load(r.emu, "w3-cliff")
        r.g.mods.clear()
        r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Game"], ledgeOption=LEDGE_NEUTRAL, counterDelay=0))
        _write_reversal_tech_opts(
            r,
            multi=1 if multi_on else 0,
            actions=(0, 0, 0, LEDGE_ROLL),
            delays=(0, 0, 0, 10),
            weights=(50, 50, 50, 100),
            tech_osd=0,
        )
        r.emu.h.call("resume")
        cpu_en_l = r.g.entry(CPU.CPU)
        wait_frames = 0
        got = None
        seen = []
        for _ in range(90):
            r.emu.advance(1)
            st = r.g.fighter(cpu_en_l)["status"]
            if not seen or seen[-1] != st:
                seen.append(st)
            if st == TC.ST_CLIFF_WAIT:
                wait_frames += 1
            if st in (TC.ST_CLIFF_CLIMB, TC.ST_CLIFF_ESCAPE):
                got = st
                break
        return got, wait_frames, seen

    l_off, lw_off, lseen_off = run_ledge_trial(False)
    res.row("ledge multi=0 fires primary Neutral", "0x77",
            f"{l_off:#x} (wait={lw_off}f)" if l_off is not None else f"none (seen={[hex(s) for s in lseen_off[:8]]})",
            l_off == TC.ST_CLIFF_CLIMB and lw_off < 8)

    l_on, lw_on, lseen_on = run_ledge_trial(True)
    res.row("ledge multi=1 fires Slot2 Roll+10f", "0x78 after>=10f",
            f"{l_on:#x} (wait={lw_on}f)" if l_on is not None else f"none (seen={[hex(s) for s in lseen_on[:8]]})",
            l_on == TC.ST_CLIFF_ESCAPE and lw_on >= 10)

    _write_reversal_tech_opts(r, multi=0)
    return res


def scenario_tech_tracker(r, tt):
    res = CPU.Result("tech-tracker")
    _write_reversal_tech_opts(r, multi=0, tech_osd=0)
    r.opt.set(**CPU.on(recovery=CPU.RECOVERY["Off"], behavior=CPU.BEHAVIOR["Stand"]))
    r.emu.advance(8)
    _wait_fighter_grounded(r, CPU.P1)

    snap0 = tt.read()
    s0 = snap0["slots"][0]
    s1 = snap0["slots"][1]
    res.row("TMTT header + P1 Fox / P2 Mario", "TMTT v1 ft=0x06/0x00",
            f"magic={snap0['magic']:#x} v={snap0['version']} p1=({s0['ftKind']:#x},t={s0['techKind']},a={s0['active']}) "
            f"p2=({s1['ftKind']:#x},t={s1['techKind']},a={s1['active']})",
            snap0["magic"] == TECH_TRACKER_MAGIC and snap0["version"] == 1
            and s0["active"] == 1 and s0["ftKind"] == 0x06 and s0["techKind"] == 1
            and s1["active"] == 1 and s1["ftKind"] == 0x00 and s1["techKind"] == 5)

    saves_before = len(SS_SAVED_RE.findall(r.emu.log_text()))
    r.emu.hold(0, buttons=["DRIGHT"])
    r.emu.advance(24)
    r.emu.neutral(0)
    r.emu.advance(6)
    saves_after = len(SS_SAVED_RE.findall(r.emu.log_text()))
    res.row("lab savestate saved via D-Right", f">{saves_before}", str(saves_after), saves_after > saves_before)

    def perform_jc_shine():
        _wait_fighter_grounded(r, CPU.P1)
        r.emu.advance(4)
        r.emu.press(0, ["B"], stick=(128, 0), frames=3, after=0)
        r.emu.advance(4)
        r.emu.press(0, ["X"], stick=TC.NEUTRAL, frames=3, after=0)
        r.emu.advance(36)
        _wait_fighter_grounded(r, CPU.P1)

    _write_reversal_tech_opts(r, multi=0, tech_osd=0)
    perform_jc_shine()
    snap1 = tt.read()
    p1_1 = snap1["slots"][0]
    res.row("Fox JC Shine tracked (OSD off)", "att>=1 suc>=1 osd=0",
            f"att={p1_1['attempts']} suc={p1_1['successes']} id={p1_1['lastTechId']} "
            f"f={p1_1['lastFrame']} osd={p1_1['osdPosted']}",
            p1_1["attempts"] >= 1 and p1_1["successes"] >= 1 and p1_1["lastTechId"] > 0
            and p1_1["lastFrame"] > 0 and p1_1["osdPosted"] == 0)

    _write_reversal_tech_opts(r, multi=0, tech_osd=1)
    perform_jc_shine()
    snap2 = tt.read()
    p1_2 = snap2["slots"][0]
    res.row("Fox JC Shine posts OSD (OSD on)", f"suc>{p1_1['successes']} osd>=1",
            f"att={p1_2['attempts']} suc={p1_2['successes']} osd={p1_2['osdPosted']}",
            p1_2["successes"] > p1_1["successes"] and p1_2["osdPosted"] >= 1)

    resets_before = snap2["resetCount"]
    loads_before = len(SS_LOADED_RE.findall(r.emu.log_text()))
    r.emu.press(0, ["DLEFT"], frames=6, after=0)
    r.emu.advance(4)
    loads_after = len(SS_LOADED_RE.findall(r.emu.log_text()))
    snap3 = tt.read()
    p1_3 = snap3["slots"][0]
    res.row("lab savestate loaded via D-Left", f">{loads_before}", str(loads_after), loads_after > loads_before)
    res.row("TMTT reset on savestate load", f"resets>{resets_before} suc=0 osd=0",
            f"resets={snap3['resetCount']} att={p1_3['attempts']} suc={p1_3['successes']} osd={p1_3['osdPosted']}",
            snap3["resetCount"] > resets_before and p1_3["attempts"] == 0
            and p1_3["successes"] == 0 and p1_3["osdPosted"] == 0)

    _write_reversal_tech_opts(r, multi=0, tech_osd=0)
    return res


# ==============================================================================
# Stage 5D: Ledge 5-Grab Limit, Wall Info Display, Nana Throw
# ==============================================================================

MOT_THROW_B = 0x72
MOT_THROW_F = 0x73
MOT_THROW_HI = 0x74
MOT_THROW_LW = 0x75

S_LEDGE_HUD = 12
S_LEDGE_GALINT = 14
S_LEDGE_PANEL = 15
S_OSD_LEDGEDASH = 100
S_NANA_THROW = 454

IV_STATE = 2
IV_WALLJUMPS = 23
IV_CAN_WALLJUMP = 24
IV_LINES = 26
IV_WALL_CLING = 36

OSD_RE = re.compile(r"osd: P(\d) id (\d+): ([^\r\n]*)")
LEDGE_RE = re.compile(
    r"ledgedash: P(\d) galint (-?\d+) ledge (\d+) angle (-?[\d.]+) airdodge (\d) cells ([0-9]+) "
    r"no intangibility (\d) grabs (\d+)"
)
INFO_RE = re.compile(r"info P(\d): ([^\r\n]*)")
TRACE_BYTE_RE = re.compile(r"tracker: trace byte at ([0-9a-f]{8})")

ID_GALINT = 20


def find_nana_fighter(emu, entry_id):
    arr = emu.ptr(TC.ENTRY_MANAGER)
    n = min(emu.u32(TC.ENTRY_MANAGER + 4), 9)
    for i in range(n):
        raw = emu.read(arr + i * TC.ENTRY_SIZE, 0x60)
        if TC.s32(raw, 4) == entry_id:
            ptr = TC.u32(raw, 0x3C)
            if emu.is_ram(ptr):
                return ptr
    return None


def _start_stage5d_match(emu, p1_name, cpu_name="fox"):
    settings, p1, cpu = TC.start_match(
        emu,
        p1_name,
        cpu_name,
        mark=f"stage5d: {p1_name} vs {cpu_name}",
        clear_fm=True,
        clear_info_rows=True,
        wait_frames=24,
    )
    return LT.Lab(emu, []), settings, p1, cpu


def sc_ledge_5_grab(emu, notes, shots, has_d3d):
    fails = []
    _lab, settings, p1, cpu = _start_stage5d_match(emu, "mario", "fox")
    TC.write_u8(emu, settings + S_OSD_LEDGEDASH, 1)
    TC.write_u8(emu, settings + S_LEDGE_HUD, 1)
    TC.write_u8(emu, settings + S_LEDGE_GALINT, 1)
    TC.write_u8(emu, settings + S_LEDGE_PANEL, 1)

    emu.h.call("pause")
    TC.step(emu, 2)

    p1_ptr = p1["fighter"]
    cpu_ptr = cpu["fighter"]
    posture_p1 = TC.read_fighter_full(emu, p1_ptr)["posture"]

    grabs = []
    pos_before_6 = len(emu.log_text())
    for idx in range(1, 7):
        if idx == 6:
            pos_before_6 = len(emu.log_text())
        s = TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=(idx == 1))
        emu.neutral(0)
        TC.step(emu, 1)
        s1 = TC.read_fighter_full(emu, p1_ptr)
        grabs.append((idx, s["la79"], s["xlu"], s1["xlu"]))
        notes.append(f"ledge grab #{idx}: LA79={s['la79']} xlu_f0={s['xlu']} xlu_f1={s1['xlu']}")
        if idx < 6:
            TC.step(emu, 3)
            emu.hold(0, stick=TC.DOWN)
            for _ in range(12):
                TC.step(emu, 1)
                if TC.read_fighter_full(emu, p1_ptr)["status"] != TC.ST_CLIFF_WAIT:
                    break
            emu.neutral(0)
            for k in range(45):
                cur = TC.read_fighter_full(emu, p1_ptr)
                if cur["la2"] == 0 and k >= 30:
                    break
                if cur["y"] < -35.0:
                    TC.put_fighter(emu, posture_p1, 95.0, -12.0)
                emu.hold(0, stick=(160, 128))
                TC.step(emu, 1)
            TC.put_fighter(emu, posture_p1, 92.0, -10.0)
            emu.hold(0, stick=TC.LEFT)
            TC.step(emu, 1)

    for idx, la79, xlu0, _ in grabs:
        if la79 != idx:
            fails.append(f"grab #{idx}: expected LA-Basic[79]={idx}, got {la79}")
        if idx <= 5 and xlu0 <= 0:
            fails.append(f"grab #{idx}: expected XLU > 0, got {xlu0}")
        if idx == 6 and xlu0 != 0:
            fails.append(f"grab #6: expected XLU == 0, got {xlu0}")

    log6 = emu.log_text()[pos_before_6:]
    osds6 = [(int(p), int(wid), txt) for p, wid, txt in OSD_RE.findall(log6)]
    notes.append(f"grab #6 immediate OSDs: {osds6}")
    if not any(p == 1 and wid == ID_GALINT and txt == "Ledgegrab Limit | Grab 6/5" for p, wid, txt in osds6):
        fails.append(f"grab #6 missing immediate Ledgegrab Limit OSD; got {osds6}")

    pos_ld = len(emu.log_text())
    TC.step(emu, 3)
    emu.hold(0, stick=TC.DOWN)
    for _ in range(10):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_FALL:
            break
    emu.hold(0, ["X"], stick=TC.LEFT)
    TC.step(emu, 3)
    emu.hold(0, stick=TC.LEFT)
    for _ in range(20):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["y"] > 1.0:
            break
    emu.hold(0, ["R"], stick=(40, 50))
    TC.step(emu, 3)
    emu.neutral(0)
    landed = False
    for _ in range(50):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if not cur["air"] and cur["status"] == TC.ST_WAIT:
            landed = True
            break
    TC.step(emu, 4)
    log_ld = emu.log_text()[pos_ld:]
    ld_matches = LEDGE_RE.findall(log_ld)
    osds_ld = [(int(p), int(wid), txt) for p, wid, txt in OSD_RE.findall(log_ld)]
    post_land = TC.read_fighter_full(emu, p1_ptr)
    notes.append(f"grab #6 ledgedash: landed={landed} post_LA79={post_land['la79']} log={ld_matches} osds={osds_ld}")

    if not landed:
        fails.append("grab #6 ledgedash did not land onstage")
    if not ld_matches or int(ld_matches[0][6]) != 1 or int(ld_matches[0][7]) != 6:
        fails.append(f"grab #6 ledgedash log mismatch: {ld_matches}")
    if not any(p == 1 and wid == ID_GALINT and txt == "GALINT | None (Grab 6/5)" for p, wid, txt in osds_ld):
        fails.append(f"grab #6 GALINT OSD mismatch: {osds_ld}")
    if post_land["la79"] != 0:
        fails.append(f"landing onstage did not reset LA-Basic[79]: got {post_land['la79']}")

    if has_d3d:
        emu.h.call("resume")
        shots.append(emu.screenshot("stage5d-ledge-limit-hud"))
        emu.h.call("pause")

    # Damage_Fly (0x45) offstage reset edge-case check.
    emu.h.call("resume")
    TC.write_u16(emu, settings + TC.SET_PLAYER_PERCENT, 120)
    TC.write_u8(emu, settings + TC.SET_LOCK_PLAYER, 1)
    TC.wait_game_frames(emu, 3)
    TC.write_u8(emu, settings + TC.SET_LOCK_PLAYER, 0)
    emu.h.call("pause")

    for g in range(2):
        TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=(g == 0))
        if g == 0:
            TC.step(emu, 3)
            emu.hold(0, stick=TC.DOWN)
            for _ in range(10):
                TC.step(emu, 1)
                if TC.read_fighter_full(emu, p1_ptr)["status"] != TC.ST_CLIFF_WAIT:
                    break
            emu.neutral(0)
            for k in range(40):
                cur = TC.read_fighter_full(emu, p1_ptr)
                if cur["la2"] == 0 and k >= 30:
                    break
                if cur["y"] < -35.0:
                    TC.put_fighter(emu, posture_p1, 95.0, -12.0)
                emu.hold(0, stick=(160, 128))
                TC.step(emu, 1)
            TC.put_fighter(emu, posture_p1, 92.0, -10.0)
            emu.hold(0, stick=TC.LEFT)
            TC.step(emu, 1)
    emu.neutral(0)
    for _ in range(40):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["xlu"] == 0:
            break
    posture_cpu = TC.read_fighter_full(emu, cpu_ptr)["posture"]
    inp = PI.PluginInput(emu)
    fox_jump = PI.frames_to_steps({1: (PI.B_JUMP | PI.B_FLICK, 0.0, 0.0)}, 6)
    inp.run({1: fox_jump}, extra=4)
    TC.put_fighter(emu, posture_cpu, 80.0, 3.0)
    for _ in range(30):
        TC.step(emu, 1)
        fs = TC.read_fighter_full(emu, cpu_ptr)
        if not fs["air"] and fs["status"] == TC.ST_WAIT:
            break
    pre_hit = TC.read_fighter_full(emu, p1_ptr)
    fox_steps = PI.frames_to_steps({
        1: (0, 1.0, 0.0),
        3: (PI.B_ATTACK | PI.B_SMASH, 0.0, -1.0),
        4: (PI.B_ATTACK | PI.B_SMASH, 0.0, -1.0),
    }, 8)
    trace_fly = []

    def read_p1(_i=None):
        s = TC.read_fighter_full(emu, p1_ptr)
        trace_fly.append((s["status"], s["air"], s["la79"], round(s["x"], 1), round(s["y"], 1)))
        return s

    inp.run({1: fox_steps}, read=read_p1, extra=35)
    fly_rows = [row for row in trace_fly if row[0] in (TC.ST_DAMAGE_FLY, TC.ST_DAMAGE_FLY_ROLL)]
    air_dmg_rows = [row for row in trace_fly if row[0] == TC.ST_DAMAGE_AIR]
    notes.append(
        f"Damage_Fly edge case: pre_hit=(st={pre_hit['status']:#x}, la79={pre_hit['la79']}, xlu={pre_hit['xlu']}) "
        f"saw_0x44={len(air_dmg_rows)} saw_0x45_0x46={len(fly_rows)} "
        f"sample_fly={[(hex(r[0]), r[1], r[2]) for r in fly_rows[:4]]}"
    )
    if not fly_rows:
        fails.append(f"Damage_Fly (0x45/0x46) never triggered off ledge; trace={[(hex(r[0]), r[2]) for r in trace_fly[:20]]}")
    else:
        for _ in range(60):
            cur = TC.read_fighter_full(emu, p1_ptr)
            if cur["x"] > 120.0 or cur["y"] < -60.0 or cur["y"] > 80.0:
                TC.put_fighter(emu, posture_p1, 102.0, -10.0)
            if cur["status"] not in (TC.ST_DAMAGE_FLY, TC.ST_DAMAGE_FLY_ROLL):
                break
            emu.hold(0, ["X"], stick=TC.LEFT)
            TC.step(emu, 1)
        emu.neutral(0)
        TC.put_fighter(emu, posture_p1, 92.0, -10.0)
        TC.step(emu, 1)
        next_grab = TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=False)
        notes.append(
            f"Damage_Fly next grab: la79_before={pre_hit['la79']} la79_during_fly={fly_rows[0][2]} "
            f"la79_on_next_grab={next_grab['la79']}"
        )

    emu.h.call("resume")
    return fails


def sc_wall_info(emu, notes, shots, has_d3d):
    fails = []

    def set_wall_rows(settings):
        rows = [IV_CAN_WALLJUMP, IV_WALL_CLING, IV_WALLJUMPS, IV_LINES, IV_STATE, 0, 0, 0]
        emu.h.call("write_mem", addr=settings + TC.SET_HMN_INFO_ROWS, hex="".join(f"{r:02x}" for r in rows))

    def collect_info(log_text, player=1):
        out = {}
        for p, line in INFO_RE.findall(log_text):
            if int(p) == player and ":" in line:
                k, v = line.split(":", 1)
                out[k.strip()] = v.strip()
        return out

    # 1. Mario: Can Walljump Yes -> CD Nf -> Yes; Wall Cling No.
    _lab, settings, p1, _ = _start_stage5d_match(emu, "mario")
    trace_addr = TC.find_debug_block(emu, TRACE_BYTE_RE, "tracker trace byte")
    set_wall_rows(settings)
    emu.h.call("pause")
    TC.write_u8(emu, trace_addr, 1)
    pos = len(emu.log_text())
    TC.step(emu, 3)
    mario_gnd = collect_info(emu.log_text()[pos:])
    notes.append(f"mario grounded info: {mario_gnd}")
    if mario_gnd.get("Can Walljump") != "Yes" or mario_gnd.get("Wall Cling") != "No":
        fails.append(f"mario grounded: got {mario_gnd}")

    p1_ptr = p1["fighter"]
    posture = TC.read_fighter_full(emu, p1_ptr)["posture"]
    emu.hold(0, ["X"])
    TC.step(emu, 3)
    emu.neutral(0)
    TC.step(emu, 9)
    for wx, wy in ((100.0, 15.0), (100.0, -10.0), (73.0, -36.0)):
        TC.put_fighter(emu, posture, wx, wy)
        TC.step(emu, 1)

    touched = False
    wj_frame = None
    la4_seq = []
    cd_lines = []
    pos_wj = len(emu.log_text())
    for i in range(110):
        s = TC.read_fighter_full(emu, p1_ptr)
        cur_log = emu.log_text()[pos_wj:]
        pos_wj += len(cur_log)
        for p, line in INFO_RE.findall(cur_log):
            if int(p) == 1:
                if line.startswith("Coll:") and "L:" in line and "L:-1" not in line:
                    touched = True
                if line.startswith("Can Walljump: CD "):
                    cd_lines.append(line)
        if s["status"] == TC.ST_WALL_JUMP and wj_frame is None:
            wj_frame = i
        if wj_frame is not None:
            la4_seq.append((i - wj_frame, s["la4"], s["la3"], s["air"]))
            if i - wj_frame >= 24:
                break
            emu.neutral(0)
        elif touched:
            emu.hold(0, stick=(255, 128))
        else:
            emu.hold(0, stick=TC.LEFT)
        TC.step(emu, 1)
    emu.neutral(0)
    notes.append(f"mario walljump: wj_frame={wj_frame} la4_seq={la4_seq[:8]} ... {la4_seq[-4:]}")
    notes.append(f"mario CD info lines ({len(cd_lines)}): {cd_lines[:5]} ... {cd_lines[-2:] if cd_lines else []}")
    if wj_frame is None:
        fails.append("mario never performed a walljump")
    else:
        nonzero = [v for _, v, _, _ in la4_seq if v > 0]
        if not nonzero or max(nonzero) < 15 or nonzero != sorted(nonzero, reverse=True):
            fails.append(f"mario LA-Basic[4] did not count down cleanly from ~20: {la4_seq}")
        if not cd_lines:
            fails.append("mario never showed 'Can Walljump: CD Nf' during cooldown")
        if la4_seq[-1][1] != 0:
            fails.append(f"mario LA-Basic[4] did not reach 0 after 24f: {la4_seq[-1]}")
    for wx, wy in ((100.0, -10.0), (100.0, 15.0), (0.0, 15.0)):
        TC.put_fighter(emu, posture, wx, wy)
        TC.step(emu, 1)
    TC.step(emu, 45)
    pos_after = len(emu.log_text())
    TC.step(emu, 3)
    mario_after = collect_info(emu.log_text()[pos_after:])
    if mario_after.get("Can Walljump") != "Yes":
        fails.append(f"mario after landing: got {mario_after}")
    TC.write_u8(emu, trace_addr, 0)
    emu.h.call("resume")

    # 2. Sheik: Can Walljump Yes, Wall Cling Yes -> cling -> Used -> Yes.
    _lab, settings, p1, _ = _start_stage5d_match(emu, "sheik")
    trace_addr = TC.find_debug_block(emu, TRACE_BYTE_RE, "tracker trace byte")
    set_wall_rows(settings)
    emu.h.call("pause")
    TC.write_u8(emu, trace_addr, 1)
    pos = len(emu.log_text())
    TC.step(emu, 3)
    sheik_gnd = collect_info(emu.log_text()[pos:])
    notes.append(f"sheik grounded info: {sheik_gnd}")
    if sheik_gnd.get("Can Walljump") != "Yes" or sheik_gnd.get("Wall Cling") != "Yes":
        fails.append(f"sheik grounded: got {sheik_gnd}")

    p1_ptr = p1["fighter"]
    posture = TC.read_fighter_full(emu, p1_ptr)["posture"]
    emu.hold(0, ["X"])
    TC.step(emu, 3)
    emu.neutral(0)
    TC.step(emu, 9)
    for wx, wy in ((100.0, 15.0), (100.0, -10.0), (73.0, -36.0)):
        TC.put_fighter(emu, posture, wx, wy)
        TC.step(emu, 1)

    clung = None
    detached = None
    used_seen = False
    sheik_cd_seen = False
    pos_sh = len(emu.log_text())
    for i in range(110):
        s = TC.read_fighter_full(emu, p1_ptr)
        cur_log = emu.log_text()[pos_sh:]
        pos_sh += len(cur_log)
        for p, line in INFO_RE.findall(cur_log):
            if int(p) == 1:
                if line == "Wall Cling: Used":
                    used_seen = True
                if line.startswith("Can Walljump: CD "):
                    sheik_cd_seen = True
        if s["status"] in (TC.ST_ATTACH_WALL, TC.ST_ATTACH_WALL_WAIT) and clung is None:
            clung = (i, s["status"], s["air"], s["la11"], s["la12"])
        if clung is None:
            emu.hold(0, stick=TC.LEFT)
        elif i < clung[0] + 8:
            emu.hold(0, stick=TC.LEFT)
        elif detached is None:
            emu.hold(0, ["X"], stick=TC.RIGHT)
            if s["status"] not in (TC.ST_ATTACH_WALL, TC.ST_ATTACH_WALL_WAIT):
                detached = (i, s["status"], s["air"], s["la4"], s["la11"], s["la12"])
        else:
            emu.neutral(0)
            if i >= detached[0] + 10:
                break
        TC.step(emu, 1)
    emu.neutral(0)
    notes.append(f"sheik cling: clung={clung} detached={detached} used_seen={used_seen} cd_seen={sheik_cd_seen}")
    if clung is None or detached is None:
        fails.append(f"sheik cling/detach failed: clung={clung} detached={detached}")
    if not used_seen:
        fails.append("sheik never showed 'Wall Cling: Used' while airborne after clinging")

    for wx, wy in ((100.0, -10.0), (100.0, 15.0), (0.0, 15.0)):
        TC.put_fighter(emu, posture, wx, wy)
        TC.step(emu, 1)
    TC.step(emu, 50)
    pos_sh_land = len(emu.log_text())
    TC.step(emu, 3)
    sheik_land = collect_info(emu.log_text()[pos_sh_land:])
    notes.append(f"sheik landed info: {sheik_land}")
    if sheik_land.get("Wall Cling") != "Yes":
        fails.append(f"sheik after landing: got {sheik_land}")
    TC.write_u8(emu, trace_addr, 0)
    emu.h.call("resume")

    # 3. Lucario (Yes / No), Mewtwo (No / No), Knuckles (Yes / Climb).
    checks = [
        ("lucario", "Yes", "No"),
        ("mewtwo", "No", "No"),
        ("knuckles", "Yes", "Climb"),
    ]
    for cname, want_wj, want_wc in checks:
        _lab, settings, p1, _ = _start_stage5d_match(emu, cname)
        trace_addr = TC.find_debug_block(emu, TRACE_BYTE_RE, "tracker trace byte")
        set_wall_rows(settings)
        emu.h.call("pause")
        TC.write_u8(emu, trace_addr, 1)
        pos = len(emu.log_text())
        TC.step(emu, 3)
        got = collect_info(emu.log_text()[pos:])
        notes.append(f"{cname} grounded info: {got}")
        if got.get("Can Walljump") != want_wj or got.get("Wall Cling") != want_wc:
            fails.append(f"{cname}: got {got}, expected WJ={want_wj} WC={want_wc}")
        if cname == "knuckles" and has_d3d:
            TC.write_u8(emu, trace_addr, 0)
            emu.h.call("resume")
            shots.append(emu.screenshot("stage5d-knuckles-wall-info"))
            continue
        TC.write_u8(emu, trace_addr, 0)
        emu.h.call("resume")

    return fails


def sc_nana_throw(emu, notes, shots, has_d3d):
    fails = []
    lab, settings, p1, cpu = _start_stage5d_match(emu, "ice_climbers", "fox")
    popo_ptr = p1["fighter"]
    nana_ptr = find_nana_fighter(emu, p1["entry"])
    cpu_ptr = cpu["fighter"]
    if nana_ptr is None:
        return ["Nana fighter pointer not found in Ice Climbers entry"]

    emu.h.call("pause")
    TC.step(emu, 2)
    popo_post = TC.read_fighter_full(emu, popo_ptr)["posture"]
    nana_post = TC.read_fighter_full(emu, nana_ptr)["posture"]
    cpu_post = TC.read_fighter_full(emu, cpu_ptr)["posture"]

    inp = PI.PluginInput(emu)
    fox_jump = PI.frames_to_steps({1: (PI.B_JUMP | PI.B_FLICK, 0.0, 0.0)}, 6)
    inp.run({1: fox_jump}, extra=4)
    TC.put_fighter(emu, cpu_post, 0.0, 4.0)
    TC.step(emu, 18)

    emu.hold(0, ["X"])
    TC.step(emu, 3)
    emu.neutral(0)
    for _ in range(45):
        TC.step(emu, 1)
        ps = TC.read_fighter_full(emu, popo_ptr)
        ns = TC.read_fighter_full(emu, nana_ptr)
        if ps["status"] == TC.ST_FALL and ns["status"] == TC.ST_FALL:
            break
    fs = TC.read_fighter_full(emu, cpu_ptr)
    TC.put_fighter(emu, popo_post, fs["x"] + 9.0, 1.0)
    TC.put_fighter(emu, nana_post, fs["x"] - 4.5, 1.0)
    found_window = False
    for _ in range(10):
        TC.step(emu, 1)
        ps = TC.read_fighter_full(emu, popo_ptr)
        ns = TC.read_fighter_full(emu, nana_ptr)
        fs = TC.read_fighter_full(emu, cpu_ptr)
        if not ps["air"] and not ns["air"]:
            TC.step(emu, 4)
            ps = TC.read_fighter_full(emu, popo_ptr)
            ns = TC.read_fighter_full(emu, nana_ptr)
            fs = TC.read_fighter_full(emu, cpu_ptr)
            found_window = (ps["x"] > fs["x"] + 4.0 and fs["x"] - 8.0 <= ns["x"] <= fs["x"] - 1.5)
            break
    ps = TC.read_fighter_full(emu, popo_ptr)
    ns = TC.read_fighter_full(emu, nana_ptr)
    fs = TC.read_fighter_full(emu, cpu_ptr)
    notes.append(f"ics grab setup (window={found_window}): popo=({ps['x']:.1f},{ps['lr']:+.0f},st={ps['status']:#x}) "
                 f"nana=({ns['x']:.1f},{ns['lr']:+.0f},st={ns['status']:#x}) fox=({fs['x']:.1f})")

    grab_sav = TC.state_path("nana-grab", prefix="stage5d")
    emu.h.call("save_state", path=grab_sav)

    mode_specs = [
        (0, "Default", MOT_THROW_HI),
        (1, "F-Throw", MOT_THROW_F),
        (2, "B-Throw", MOT_THROW_B),
        (3, "U-Throw", MOT_THROW_HI),
        (4, "D-Throw", MOT_THROW_LW),
    ]
    for mode, label, want_mot in mode_specs:
        emu.h.call("load_state", path=grab_sav)
        emu.h.call("pause")
        TC.write_u8(emu, settings + S_NANA_THROW, mode)
        TC.step(emu, 1)
        emu.hold(0, ["Z"])
        TC.step(emu, 3)
        emu.neutral(0)

        saw_catch_wait = False
        saw_pummel = False
        throw_mot = None
        nana_lr = None
        nana_sts = []
        popo_sts = []
        fox_before = TC.read_fighter_full(emu, cpu_ptr)
        for _i in range(95):
            TC.step(emu, 1)
            ns = TC.read_fighter_full(emu, nana_ptr)
            ps_cur = TC.read_fighter_full(emu, popo_ptr)
            if not nana_sts or nana_sts[-1] != ns["status"]:
                nana_sts.append(ns["status"])
            if not popo_sts or popo_sts[-1] != ps_cur["status"]:
                popo_sts.append(ps_cur["status"])
            if ns["status"] == TC.ST_CATCH_WAIT:
                saw_catch_wait = True
                nana_lr = ns["lr"]
            elif ns["status"] == TC.ST_CATCH_ATTACK:
                saw_pummel = True
            elif ns["status"] == TC.ST_THROW and throw_mot is None:
                throw_mot = ns["mkind"]
                break
        TC.step(emu, 15)
        fox_after = TC.read_fighter_full(emu, cpu_ptr)
        notes.append(
            f"nana throw {label} (mode={mode}): catchWait={saw_catch_wait} lr={nana_lr} "
            f"pummel={saw_pummel} throw_mot={hex(throw_mot) if throw_mot is not None else None} "
            f"want={hex(want_mot)} fox_dx={fox_after['x'] - fox_before['x']:+.1f} "
            f"fox_dy={fox_after['y'] - fox_before['y']:+.1f} "
            f"nana_sts={[hex(s) for s in nana_sts[:8]]} popo_sts={[hex(s) for s in popo_sts[:6]]}"
        )
        if not saw_catch_wait:
            fails.append(f"nana throw {label}: Nana never entered Catch_Wait (0x39)")
        elif throw_mot != want_mot:
            fails.append(f"nana throw {label}: got throw motion {hex(throw_mot) if throw_mot else None}, expected {hex(want_mot)}")
        if mode != 0 and saw_pummel:
            fails.append(f"nana throw {label}: stray pummel (Catch_Attack 0x3A) observed")

    # Menu gating in Stage & Cast: Nana Throw (raw row 32) visible with Popo+Nana, hidden for Sopo.
    emu.h.call("load_state", path=grab_sav)
    emu.h.call("resume")
    emu.advance(4)
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast")
    lab.tap(stick=TC.DOWN)
    lab.tap(stick=TC.DOWN)
    lab.close_menu()
    pos_re = lab.log_pos()
    lab.open_menu(keep=True)
    open_log = emu.synced_log_text()[pos_re:]
    m_ic = re.search(LT.MENU_OPENED, open_log)
    notes.append(f"menu with Popo+Nana: {m_ic.groupdict() if m_ic else open_log[-120:]}")
    if not m_ic or m_ic.group("title") != "Stage & Cast" or int(m_ic.group("row")) != 32:
        fails.append(f"Nana Throw row 32 not reached on Stage & Cast with Popo+Nana: {m_ic.groupdict() if m_ic else open_log}")
    lab.close_menu()

    emu.h.call("pause")
    emu.hold(0, ["X"])
    TC.step(emu, 3)
    emu.neutral(0)
    TC.step(emu, 12)
    TC.put_fighter(emu, nana_post, 120.0, -180.0)
    TC.step(emu, 30)
    nana_dead = TC.read_fighter_full(emu, nana_ptr)
    emu.h.call("resume")
    emu.advance(20)
    notes.append(f"Sopo state: nana status={nana_dead['status']:#x}")
    if nana_dead["status"] not in (TC.ST_DEAD, TC.ST_STANDBY):
        fails.append(f"Nana did not enter Dead/Standby for Sopo check (status={nana_dead['status']:#x})")
    else:
        lab.open_menu()
        lab.menu_nav_to("Stage & Cast")
        lab.tap(stick=TC.DOWN)
        lab.tap(stick=TC.DOWN)
        lab.close_menu()
        pos_sopo = lab.log_pos()
        lab.open_menu(keep=True)
        sopo_log = emu.synced_log_text()[pos_sopo:]
        m_sopo = re.search(LT.MENU_OPENED, sopo_log)
        notes.append(f"menu with Sopo (Nana dead): {m_sopo.groupdict() if m_sopo else sopo_log[-120:]}")
        if not m_sopo or m_sopo.group("title") != "Stage & Cast" or int(m_sopo.group("row")) != 1:
            fails.append(f"Nana Throw row was NOT hidden for Sopo: {m_sopo.groupdict() if m_sopo else sopo_log}")
        lab.close_menu()

    return fails


# ---- group tables and unified CLI entrypoint ---------------------------------

STAGE3D_DISPATCH = {
    "start-on-input": sc_start_on_input,
    "cc-hitstun": sc_cc_hitstun,
    "heatmap": sc_heatmap,
}

STAGE3F_SCENARIOS = [
    "ledge-options",
    "clatter-escape",
    "adaptive-cpu",
    "multi-reversal",
    "tech-tracker",
]

STAGE5D_SCENARIOS = [
    ("ledge-5-grab", sc_ledge_5_grab),
    ("wall-info", sc_wall_info),
    ("nana-throw", sc_nana_throw),
]

GROUPS = {
    "stage3d": list(STAGE3D_DISPATCH.keys()),
    "stage3f": list(STAGE3F_SCENARIOS),
    "stage5d": [n for n, _ in STAGE5D_SCENARIOS],
    "all": list(STAGE3D_DISPATCH.keys()) + list(STAGE3F_SCENARIOS) + [n for n, _ in STAGE5D_SCENARIOS],
}

GROUP_LABELS = {
    "stage3d": "test-stage3d",
    "stage3f": "test-stage3f",
    "stage5d": "test-stage5d",
    "all": "test-pplus-features",
}


def _backend_for_group(group):
    # CRITICAL: stage3d (and all) require D3D for heatmap screenshot verification;
    # stage3f and stage5d run headless Null by default.
    if group in ("stage3d", "all"):
        return E.env("VIDEO_BACKEND", required=False) or "D3D"
    return E.headless_backend()


def _run_stage3d(emu, selected, keep_going):
    t = Stage3DRunner(emu, keep_going=keep_going)
    why = ""
    try:
        t.step_name = "base"
        make_stage3d_base(t)
        for name in selected:
            t.step_name = name
            STAGE3D_DISPATCH[name](t)
    except (Timeout, nav.NavError, HarnessError, PplusFeaturesError, DO.DisplayError, LT.LabError,
            R.RecError, struct.error, KeyError, TypeError, IndexError, ValueError) as exc:
        why = f"{t.step_name}: {type(exc).__name__}: {exc}"
    finally:
        try:
            emu.h.call("resume")
            emu.advance(2)
        except (OSError, HarnessError, ValueError, Timeout):
            pass
    return t, why


def _run_stage3f(emu, selected):
    r = CPU.Runner(emu)
    ab = AdaptiveBlock(emu)
    tt = TechTrackerBlock(emu)
    current_pair = None
    results, times = [], []
    step_name = "boot"
    why = ""

    def run_one(name, fn):
        t1 = time.monotonic()
        try:
            res = fn()
        except (KeyError, IndexError, TypeError, ValueError, AttributeError,
                ZeroDivisionError, CPU.CpuError, TestError) as exc:
            res = CPU.Result(name)
            res.check(f"{name} stopped: {exc!r}", False)
            for line in traceback.format_exc().splitlines()[-6:]:
                res.note(line)
        res.key = name
        print(f"{res.name}: {'PASS' if res.ok else 'FAIL'}", flush=True)
        for line in res.lines:
            print("  " + line, flush=True)
        results.append(res)
        times.append((name, time.monotonic() - t1))

    def ensure_match(p1_name, cpu_name):
        nonlocal current_pair
        emu.h.call("resume")
        if current_pair != (p1_name, cpu_name):
            if nav.scene(emu)[0] == "scMelee":
                nav.finish_training(emu)
            if nav.scene(emu)[0] != "scSelctCharacter":
                nav.boot_to_training_css(emu)
            nav.start_quick_match(emu, "final_destination",
                                  p1=TC.CHARS[p1_name], cpu=TC.CHARS[cpu_name])
            emu.advance(45)
            current_pair = (p1_name, cpu_name)
        r.refresh()
        ab.find()
        tt.find()

    try:
        if nav.scene(emu)[0] == "scMelee":
            emu.h.call("resume")
            nav.finish_training(emu)
        if nav.scene(emu)[0] != "scSelctCharacter":
            nav.boot_to_training_css(emu)

        for name in selected:
            step_name = name
            if name == "ledge-options":
                ensure_match("mario", "fox")
                run_one(name, lambda: scenario_ledge_options(r))
            elif name == "clatter-escape":
                ensure_match("donkey_kong", "fox")
                run_one(name, lambda: scenario_clatter_escape(r))
            elif name == "adaptive-cpu":
                ensure_match("mario", "fox")
                run_one(name, lambda: scenario_adaptive_cpu(r, ab))
            elif name == "multi-reversal":
                ensure_match("mario", "fox")
                run_one(name, lambda: scenario_multi_reversal(r))
            elif name == "tech-tracker":
                ensure_match("fox", "mario")
                run_one(name, lambda: scenario_tech_tracker(r, tt))
    except (Timeout, nav.NavError, HarnessError, CPU.CpuError, LT.LabError, PI.InputError, TestError) as exc:
        why = f"{step_name}: {exc}"
    return results, times, why


def cmd_test_pplus_features(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-pplus-features")
    ap.add_argument("rel", nargs="?", default=None)
    ap.add_argument("--group", choices=list(GROUPS.keys()), default="all")
    ap.add_argument("--only", nargs="*", default=None)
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

    # Pure stage5d runs cleanly via TC.run_scenario_suite (headless Null).
    if opts.group == "stage5d":
        fwd = [opts.rel]
        if opts.only:
            fwd += ["--only"] + list(opts.only)
        if opts.keep_going:
            fwd.append("--keep-going")
        return TC.run_scenario_suite(
            fwd,
            prog="emu.py test-stage5d",
            label="test-stage5d",
            scenarios=STAGE5D_SCENARIOS,
            backend=E.headless_backend(),
            exc_types=(CHG.ChargeError, LT.LabError, PI.InputError, PplusFeaturesError),
            notes_header="stage5d measurements",
            shots_arg=True,
        )

    label = GROUP_LABELS[opts.group]
    backend = _backend_for_group(opts.group)
    has_d3d = backend.lower() != "null"
    want_3d = [n for n in selected if n in STAGE3D_DISPATCH]
    want_3f = [n for n in selected if n in STAGE3F_SCENARIOS]
    stage5d_map = dict(STAGE5D_SCENARIOS)
    want_5d = [n for n in selected if n in stage5d_map]

    t0 = time.monotonic()
    why, log_path = "", ""
    t3d = None
    f3_results, f3_times = [], []
    notes_5d, shots_all, failed_5d = [], [], []

    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            if want_3d:
                t3d, why_3d = _run_stage3d(emu, want_3d, opts.keep_going)
                shots_all.extend(t3d.shots)
                if why_3d and not why:
                    why = why_3d

            if want_3f and (not why or opts.keep_going):
                f3_results, f3_times, why_3f = _run_stage3f(emu, want_3f)
                if why_3f and not why:
                    why = why_3f

            if want_5d and (not why or opts.keep_going):
                for name in want_5d:
                    s0 = time.monotonic()
                    try:
                        sfails = stage5d_map[name](emu, notes_5d, shots_all, has_d3d)
                    except (Timeout, nav.NavError, HarnessError, CHG.ChargeError, LT.LabError,
                            PI.InputError, PplusFeaturesError, TC.TestError, ValueError) as exc:
                        sfails = [f"{type(exc).__name__}: {exc}"]
                    finally:
                        try:
                            emu.neutral(0)
                            emu.h.call("resume")
                        except (OSError, HarnessError, Timeout):
                            pass
                    dt = time.monotonic() - s0
                    if sfails:
                        failed_5d.append((name, sfails))
                        print(f"FAIL {name} ({dt:.1f}s): {'; '.join(sfails)}")
                        if not opts.keep_going:
                            why = why or f"{name}: {sfails[0]}"
                            break
                    else:
                        print(f"ok   {name} ({dt:.1f}s)")

            if nav.scene(emu)[0] == "scMelee":
                try:
                    emu.h.call("resume")
                    nav.finish_training(emu)
                    if want_3f:
                        emu.advance(40)
                except (Timeout, nav.NavError, HarnessError):
                    pass
    except (OSError, HarnessError, Timeout, nav.NavError, ValueError) as exc:
        why = why or f"boot: {type(exc).__name__}: {exc}"

    log = E.read_log(log_path) if log_path else ""
    if t3d:
        print()
        for name, detail in t3d.results:
            print(f"ok  {name}: {detail}")
        for line in t3d.failures:
            print(f"FAIL {line}")
        if not why and t3d.failures:
            why = f"{len(t3d.failures)} stage3d check(s) failed"
    if f3_results:
        print()
        print(f"{'scenario':<26} {'check':<42} {'expected':<24} observed")
        for res in f3_results:
            for name, what, exp, obs, ok in res.table:
                print(f"{'' if ok else '!'}{name:<25} {what[:42]:<42} {exp[:24]:<24} {obs}")
        if f3_times:
            print("seconds per scenario: " + ", ".join(f"{name} {dt:.0f}" for name, dt in f3_times))
        if not why:
            why = CPU.cpu_report(log)
        if not why and not all(res.ok for res in f3_results):
            print("failed --only: " + " ".join(res.key for res in f3_results if not res.ok))
            why = "a scenario failed: " + ", ".join(res.name for res in f3_results if not res.ok)
    if notes_5d:
        print("\n--- stage5d measurements ---")
        for line in notes_5d:
            print(" ", line)
    if failed_5d and not why:
        why = f"{len(failed_5d)} stage5d scenario(s) failed: {', '.join(n for n, _ in failed_5d)}"
    for path, w, h in shots_all:
        print(f"screenshot: {path} ({w}x{h})")
    bad = TC.problems(log) if log_path else []
    for line in bad:
        print(f"problem: {line}")
    if not why and bad:
        why = "problem lines in the log"
    print(f"time: {time.monotonic() - t0:.1f}s")
    if why:
        return TC.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(cmd_test_pplus_features(sys.argv[1:]))
