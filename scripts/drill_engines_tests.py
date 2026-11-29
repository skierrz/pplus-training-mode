"""Emulator test suite for Skill Drill detection engines (run through emu.py):

  test-drill-engines REL [--group core|hover-ps|pplus-tech|all]
                         [--only NAME ...] [--list] [--keep-going]

Aliases:
  test-stage4a-core        (--group core)       Ledgedash, Wavedash/Waveland, L-Cancel ("TM4C")
  test-stage4a-hover-ps    (--group hover-ps)   Peach FC, Mewtwo HC, Lucas DJC, Powershield ("TM4P")
  test-stage4a-pplus-tech  (--group pplus-tech) RAR, DACUS/Gatling, B-Reverse, Footstool/AGT, Floorhug ("TM4T")

Headless Null backend by default (set VIDEO_BACKEND=D3D for captures).
"""
import re
import struct
import sys

sys.dont_write_bytecode = True

import charge_tests as CT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import nav  # noqa: E402
import plugin_input as PI  # noqa: E402
import test_common as TC  # noqa: E402

RIGHT, LEFT, UP, DOWN, NEUTRAL = TC.RIGHT, TC.LEFT, TC.UP, TC.DOWN, TC.NEUTRAL


class DrillEnginesError(TC.TestError):
    pass


# Backward-compatible error aliases.
Stage4aCoreError = DrillEnginesError
HoverPsError = DrillEnginesError
TechTestError = DrillEnginesError


# ==============================================================================
# Group 1: core (Ledgedash, Wavedash & Platform Waveland, L-Cancel - "TM4C")
# ==============================================================================

TM4C_MAGIC = 0x544D3443
TM4C_VERSION = 1
TM4C_HEADER_SIZE = 24
TM4C_SLOT_SIZE = 284
TM4C_MAX_SLOTS = 8
TM4C_RE = re.compile(r"drill4c: debug block at ([0-9a-f]{8})")

LEDGE_OUT_LEDGEDASH = 1
LEDGE_OUT_NO_INVULN = 2
LEDGE_OUT_TOURNEY_WINNER = 3
LEDGE_FAIL_NO_INVULN = 1 << 0
LEDGE_CELL_JUMP = 2

WD_KIND_WAVEDASH = 1
WD_KIND_WAVELAND = 2
WD_OUT_SUCCESS = 1

LC_OUT_SUCCESS_MANUAL = 1
LC_OUT_MISS_LATE = 5
LC_CTX_WHIFF = 0
LC_CTX_HIT = 1


def read_tm4c(emu, addr):
    raw = emu.read(addr, TM4C_HEADER_SIZE + TM4C_MAX_SLOTS * TM4C_SLOT_SIZE)
    magic, version, frame, slot_size, ss_resets, alc, buf3f, max_slots, _ = struct.unpack_from(
        ">IIIIIBBBB", raw, 0
    )
    slots = []
    for i in range(TM4C_MAX_SLOTS):
        base = TM4C_HEADER_SIZE + i * TM4C_SLOT_SIZE
        s = {}
        s["used"], s["playerNo"], s["partner"], s["cpu"], s["frame"] = struct.unpack_from(">BbBBI", raw, base)
        (
            s["ledgeSeq"],
            s["ledgeOutcome"], s["ledgeFailFlags"], s["ledgeGrabCount"], s["ledgeFromTether"],
            s["ledgeUsedFly"], s["ledgeTourneySlow"], s["ledgeJumpXluStripped"], s["ledgeCellCount"],
            s["ledgeGalint"], s["ledgeDropFrame"], s["ledgeCliffWaitFrames"], s["ledgeNeutralLatchFrames"],
            s["ledgeFallFrames"], s["ledgeJumpFrames"], s["ledgeAirdodgeAirFrames"], s["ledgeLandingLagFrames"],
            s["ledgeAirdodgeAngle"],
            s["ledgeActivePhase"], s["ledgeActiveGrabs"], s["ledgeActiveNoInvuln"], s["ledgeActiveFromTether"],
            s["ledgeAttempts"], s["ledgeSuccesses"], s["ledgeTourneyWinners"], s["ledgeSds"],
            s["ledgeNoInvulnGrabs"], s["ledgeBestGalint"], s["ledgeStreak"], s["ledgeBestStreak"],
            s["ledgeHasBestGalint"],
        ) = struct.unpack_from(">IBBBBBBBBhhhhhhhhfBBBBHHHHHhHHB", raw, base + 8)
        s["ledgeCells"] = list(raw[base + 64: base + 64 + min(s["ledgeCellCount"], 128)])
        (
            s["wdSeq"],
            s["wdKind"], s["wdOutcome"], s["wdShortHop"], s["wdOnPlatform"],
            s["wdJumpsquatToDodge"], s["wdJumpHoldFrames"], s["wdAirdodgeAirFrames"], _,
            s["wdAngleDeg"], s["wdSlideDistance"], s["wdExpectedSpeed"],
            s["wdAttempts"], s["wdSuccesses"], s["wdPerfect"], s["wdStreak"], s["wdBestStreak"],
            s["wlAttempts"], s["wlSuccesses"], s["wlPerfect"], s["wlStreak"], s["wlBestStreak"],
        ) = struct.unpack_from(">IBBBBhhhhfffHHHHHHHHHH", raw, base + 192)
        (
            s["lcSeq"],
            s["lcOutcome"], s["lcContext"], s["lcInputKind"], s["lcAutoLCancelActive"], s["lcBuffer3fActive"], _,
            s["lcPressFrame"], s["lcEarlyFrames"], s["lcLateFrames"],
            s["lcTotal"], s["lcSuccesses"], s["lcAutoSuccesses"], s["lcAutoCanceled"],
            s["lcWhiffHits"], s["lcWhiffTotal"], s["lcHitHits"], s["lcHitTotal"],
            s["lcShieldHits"], s["lcShieldTotal"], s["lcLateMisses"], s["lcEarlyMisses"],
            s["lcStreak"], s["lcBestStreak"],
        ) = struct.unpack_from(">IBBBBBBhhhHHHHHHHHHHHHHH", raw, base + 240)
        slots.append(s)
    return {
        "magic": magic,
        "version": version,
        "frame": frame,
        "slotSize": slot_size,
        "savestateResets": ss_resets,
        "autoLCancelActive": alc,
        "inputBuffer3fActive": buf3f,
        "maxSlots": max_slots,
        "slots": slots,
    }


def _tm4c_p1_slot(blk):
    for s in blk["slots"]:
        if s["used"] and s["playerNo"] == 0 and s["partner"] == 0:
            return s
    raise DrillEnginesError("P1 main slot not found in TM4C debug block")


def _start_core(emu, p1_name, cpu_name="fox", stage="final_destination"):
    settings, p1, cpu = TC.start_match(
        emu, p1_name, cpu_name, stage=stage, mark=f"stage4a-core: {p1_name} vs {cpu_name} on {stage}", wait_frames=20
    )
    dbg = TC.find_debug_block(emu, TM4C_RE, "TM4C")
    return settings, p1, cpu, dbg


def sc_ledge_core(emu, notes):
    fails = []
    _settings, p1, _cpu, dbg = _start_core(emu, "mario", "fox", stage="final_destination")
    emu.h.call("pause")
    TC.step(emu, 2)

    blk0 = read_tm4c(emu, dbg)
    notes.append(
        f"TM4C header: magic={blk0['magic']:#x} ver={blk0['version']} slotSize={blk0['slotSize']} "
        f"maxSlots={blk0['maxSlots']} alc={blk0['autoLCancelActive']} buf3f={blk0['inputBuffer3fActive']}"
    )
    if blk0["magic"] != TM4C_MAGIC or blk0["version"] != TM4C_VERSION or blk0["slotSize"] != TM4C_SLOT_SIZE:
        return [f"invalid TM4C header: {blk0}"]

    p1_ptr = p1["fighter"]
    posture_p1 = TC.read_fighter_full(emu, p1_ptr)["posture"]

    def perform_ledgedash(from_stage):
        TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=from_stage)
        emu.neutral(0)
        # Returned right after Cliff_Wait frame 1: step 1 neutral frame for
        # RA-Bit[19] latch on frame 2, then press Down on frame 3 (dropFrame == 1).
        TC.step(emu, 1)
        emu.hold(0, stick=DOWN)
        for _ in range(8):
            TC.step(emu, 1)
            if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_FALL:
                break
        emu.hold(0, ["X"], stick=LEFT)
        TC.step(emu, 2)
        emu.hold(0, stick=LEFT)
        for _ in range(18):
            TC.step(emu, 1)
            if TC.read_fighter_full(emu, p1_ptr)["y"] > 1.0:
                break
        emu.hold(0, ["R"], stick=(38, 60))
        TC.step(emu, 3)
        emu.neutral(0)
        for _ in range(45):
            TC.step(emu, 1)
            cur = TC.read_fighter_full(emu, p1_ptr)
            if not cur["air"] and cur["status"] == TC.ST_WAIT:
                break
        TC.step(emu, 2)

    # 1a. Intentional ledgedash on grab #1 (GALINT > 0, dropFrame, cells).
    perform_ledgedash(from_stage=True)
    s1 = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"ledge #1 intentional: seq={s1['ledgeSeq']} out={s1['ledgeOutcome']} galint={s1['ledgeGalint']} "
        f"dropF={s1['ledgeDropFrame']} wait={s1['ledgeCliffWaitFrames']} latch={s1['ledgeNeutralLatchFrames']} "
        f"fall={s1['ledgeFallFrames']} jump={s1['ledgeJumpFrames']} adAir={s1['ledgeAirdodgeAirFrames']} "
        f"land={s1['ledgeLandingLagFrames']} cells={s1['ledgeCellCount']} grabs={s1['ledgeGrabCount']}"
    )
    if s1["ledgeOutcome"] != LEDGE_OUT_LEDGEDASH:
        fails.append(f"ledge #1: expected outcome={LEDGE_OUT_LEDGEDASH}, got {s1['ledgeOutcome']}")
    if s1["ledgeGalint"] <= 0:
        fails.append(f"ledge #1: expected positive GALINT, got {s1['ledgeGalint']}")
    if s1["ledgeDropFrame"] < 1:
        fails.append(f"ledge #1: invalid dropFrame {s1['ledgeDropFrame']}")
    if s1["ledgeCellCount"] < 5 or s1["ledgeGrabCount"] != 1:
        fails.append(f"ledge #1: cells={s1['ledgeCellCount']} grabs={s1['ledgeGrabCount']}")

    # 1b. Tourney Winner (Cliff_Wait -> press X -> 0x79 -> 0x7A -> land on FD).
    prev_seq = s1["ledgeSeq"]
    TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=True)
    emu.neutral(0)
    TC.step(emu, 2)
    emu.hold(0, ["X"])
    saw_tw_st = False
    for _ in range(12):
        TC.step(emu, 1)
        st = TC.read_fighter_full(emu, p1_ptr)["status"]
        if st in (TC.ST_CLIFF_JUMP1, TC.ST_CLIFF_JUMP2):
            saw_tw_st = True
            break
    emu.neutral(0)
    for _ in range(75):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if not cur["air"] and cur["status"] == TC.ST_WAIT:
            break
    TC.step(emu, 2)
    s2 = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"tourney winner: saw_0x79_7A={saw_tw_st} seq={s2['ledgeSeq']} out={s2['ledgeOutcome']} "
        f"slow={s2['ledgeTourneySlow']} twCount={s2['ledgeTourneyWinners']}"
    )
    if not saw_tw_st or s2["ledgeSeq"] <= prev_seq or s2["ledgeOutcome"] != LEDGE_OUT_TOURNEY_WINNER:
        fails.append(f"tourney winner failed: saw={saw_tw_st} seq={s2['ledgeSeq']} out={s2['ledgeOutcome']}")
    if s2["ledgeTourneyWinners"] < 1:
        fails.append(f"tourney winner counter did not increment: {s2['ledgeTourneyWinners']}")

    # 1c. 5-Ledge-Grab limit (6 consecutive grabs without landing -> NoInvulnLimit).
    for idx in range(1, 7):
        TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=(idx == 1))
        emu.neutral(0)
        TC.step(emu, 2)
        if idx < 6:
            emu.hold(0, stick=DOWN)
            for _ in range(10):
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
            emu.hold(0, stick=LEFT)
            TC.step(emu, 1)

    s6_hang = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"grab #6 mid-hang: activePhase={s6_hang['ledgeActivePhase']} activeGrabs={s6_hang['ledgeActiveGrabs']} "
        f"activeNoInvuln={s6_hang['ledgeActiveNoInvuln']} noInvulnGrabs={s6_hang['ledgeNoInvulnGrabs']}"
    )
    if s6_hang["ledgeActiveGrabs"] != 6 or s6_hang["ledgeActiveNoInvuln"] != 1 or s6_hang["ledgeNoInvulnGrabs"] < 1:
        fails.append(f"grab #6 mid-hang mismatch: {s6_hang}")

    # Complete ledgedash from grab #6.
    emu.hold(0, stick=DOWN)
    for _ in range(8):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_FALL:
            break
    emu.hold(0, ["X"], stick=LEFT)
    TC.step(emu, 2)
    emu.hold(0, stick=LEFT)
    for _ in range(18):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["y"] > 1.0:
            break
    emu.hold(0, ["R"], stick=(38, 60))
    TC.step(emu, 3)
    emu.neutral(0)
    for _ in range(45):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if not cur["air"] and cur["status"] == TC.ST_WAIT:
            break
    TC.step(emu, 2)
    s6_done = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"grab #6 ledgedash: out={s6_done['ledgeOutcome']} failFlags={s6_done['ledgeFailFlags']:#x} "
        f"galint={s6_done['ledgeGalint']} grabs={s6_done['ledgeGrabCount']}"
    )
    if s6_done["ledgeOutcome"] != LEDGE_OUT_NO_INVULN:
        fails.append(f"grab #6 ledgedash: expected NoInvulnLimit ({LEDGE_OUT_NO_INVULN}), got {s6_done['ledgeOutcome']}")
    if (s6_done["ledgeFailFlags"] & LEDGE_FAIL_NO_INVULN) == 0 or s6_done["ledgeGalint"] != 0:
        fails.append(f"grab #6 flags/galint mismatch: flags={s6_done['ledgeFailFlags']:#x} galint={s6_done['ledgeGalint']}")

    emu.h.call("resume")
    return fails


def sc_ledge_fly(emu, notes):
    fails = []
    _settings, p1, _cpu, dbg = _start_core(emu, "kirby", "fox", stage="final_destination")
    emu.h.call("pause")
    TC.step(emu, 2)

    p1_ptr = p1["fighter"]
    posture_p1 = TC.read_fighter_full(emu, p1_ptr)["posture"]

    TC.grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=True)
    emu.neutral(0)
    TC.step(emu, 2)
    emu.hold(0, stick=DOWN)
    for _ in range(8):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_FALL:
            break
    emu.hold(0, ["X"], stick=LEFT)
    saw_fly = False
    for _ in range(4):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_FLY:
            saw_fly = True
    emu.hold(0, stick=LEFT)
    for _ in range(22):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if cur["status"] == TC.ST_FLY:
            saw_fly = True
        if cur["y"] > 1.0:
            break
    emu.hold(0, ["R"], stick=(38, 60))
    TC.step(emu, 3)
    emu.neutral(0)
    for _ in range(50):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if not cur["air"] and cur["status"] == TC.ST_WAIT:
            break
    TC.step(emu, 2)
    sk = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"kirby Fly(0x0D) ledgedash: saw_fly={saw_fly} out={sk['ledgeOutcome']} usedFly={sk['ledgeUsedFly']} "
        f"galint={sk['ledgeGalint']} jumpF={sk['ledgeJumpFrames']} cells={sk['ledgeCells'][:10]}"
    )
    if not saw_fly or sk["ledgeOutcome"] != LEDGE_OUT_LEDGEDASH or sk["ledgeUsedFly"] != 1:
        fails.append(f"kirby Fly ledgedash failed: saw_fly={saw_fly} out={sk['ledgeOutcome']} usedFly={sk['ledgeUsedFly']}")
    if LEDGE_CELL_JUMP not in sk["ledgeCells"]:
        fails.append(f"kirby Fly cell kLedgeCellJump (2) missing from cells={sk['ledgeCells']}")

    emu.h.call("resume")
    return fails


def sc_wavedash_waveland(emu, notes):
    fails = []

    # 3a. Frame-1 grounded wavedash on FD (Fox: 3f jumpsquat -> Jump f1, Guard+down-right f4).
    _settings, p1, _cpu, dbg = _start_core(emu, "fox", "mario", stage="final_destination")
    emu.h.call("pause")
    TC.step(emu, 2)
    inp = PI.PluginInput(emu)

    wd_frames = {
        1: (PI.B_JUMP, 0.0, 0.0),
        4: (PI.B_GUARD, 0.96, -0.28),
        5: (PI.B_GUARD, 0.96, -0.28),
    }
    inp.run({0: PI.frames_to_steps(wd_frames, 8)}, extra=20)
    swd = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"FD frame-1 wavedash: seq={swd['wdSeq']} kind={swd['wdKind']} out={swd['wdOutcome']} "
        f"jsToDodge={swd['wdJumpsquatToDodge']} onPlat={swd['wdOnPlatform']} "
        f"angle={swd['wdAngleDeg']:.2f} slide={swd['wdSlideDistance']:.2f} "
        f"wdStats=({swd['wdAttempts']},{swd['wdSuccesses']},{swd['wdPerfect']}) wlAttempts={swd['wlAttempts']}"
    )
    if swd["wdKind"] != WD_KIND_WAVEDASH or swd["wdOutcome"] != WD_OUT_SUCCESS:
        fails.append(f"FD wavedash kind/outcome mismatch: kind={swd['wdKind']} out={swd['wdOutcome']}")
    if swd["wdJumpsquatToDodge"] != 1 or swd["wdPerfect"] < 1:
        fails.append(f"FD wavedash not frame-1: jsToDodge={swd['wdJumpsquatToDodge']} perfect={swd['wdPerfect']}")
    if swd["wdOnPlatform"] != 0 or swd["wdSlideDistance"] < 3.0 or swd["wlAttempts"] != 0:
        fails.append(
            f"FD wavedash platform/slide mismatch: onPlat={swd['wdOnPlatform']} "
            f"slide={swd['wdSlideDistance']:.2f} wlAttempts={swd['wlAttempts']}"
        )
    emu.h.call("resume")

    # 3b. Platform waveland on Battlefield.
    _settings, p1, _cpu, dbg = _start_core(emu, "fox", "mario", stage="battlefield")
    emu.h.call("pause")
    TC.step(emu, 2)
    p1_ptr = p1["fighter"]
    posture_p1 = TC.read_fighter_full(emu, p1_ptr)["posture"]

    TC.put_fighter(emu, posture_p1, -48.0, 0.0)
    TC.step(emu, 2)
    emu.hold(0, ["X"])
    TC.step(emu, 6)
    emu.neutral(0)
    cleared_top = False
    reached = False
    prev_y = -100.0
    for _ in range(40):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if cur["y"] > 30.0:
            cleared_top = True
        if cleared_top and cur["y"] < prev_y and cur["y"] <= 29.5:
            reached = True
            break
        prev_y = cur["y"]
    emu.hold(0, ["R"], stick=(224, 92))
    TC.step(emu, 2)
    emu.neutral(0)
    landed_plat = False
    wl_trace = []
    for i in range(45):
        TC.step(emu, 1)
        cur = TC.read_fighter_full(emu, p1_ptr)
        if i < 20:
            wl_trace.append((hex(cur["status"]), round(cur["x"], 1), round(cur["y"], 1)))
        if not cur["air"] and cur["status"] == TC.ST_WAIT and cur["y"] > 20.0:
            landed_plat = True
            break
    TC.step(emu, 2)
    swl = _tm4c_p1_slot(read_tm4c(emu, dbg))
    cur_end = TC.read_fighter_full(emu, p1_ptr)
    notes.append(
        f"BF platform waveland: reached={reached} landed_plat={landed_plat} end=({cur_end['x']:.1f},{cur_end['y']:.1f}) "
        f"seq={swl['wdSeq']} kind={swl['wdKind']} out={swl['wdOutcome']} onPlat={swl['wdOnPlatform']} "
        f"adAirF={swl['wdAirdodgeAirFrames']} slide={swl['wdSlideDistance']:.2f} "
        f"wlStats=({swl['wlAttempts']},{swl['wlSuccesses']},{swl['wlPerfect']}) trace={wl_trace[:10]}"
    )
    if not reached or not landed_plat:
        fails.append(f"BF platform waveland did not land on platform: reached={reached} end={cur_end}")
    if swl["wdKind"] != WD_KIND_WAVELAND or swl["wdOutcome"] != WD_OUT_SUCCESS or swl["wdOnPlatform"] != 1:
        fails.append(
            f"BF waveland mismatch: kind={swl['wdKind']} out={swl['wdOutcome']} onPlat={swl['wdOnPlatform']}"
        )
    if swl["wdSlideDistance"] < 2.0 or swl["wlSuccesses"] < 1:
        fails.append(f"BF waveland slide/stats mismatch: slide={swl['wdSlideDistance']:.2f} succ={swl['wlSuccesses']}")

    emu.h.call("resume")
    return fails


def sc_lcancel_core(emu, notes):
    fails = []
    _settings, p1, cpu, dbg = _start_core(emu, "mario", "fox", stage="final_destination")
    emu.h.call("pause")
    TC.step(emu, 2)

    p1_ptr = p1["fighter"]
    cpu_ptr = cpu["fighter"]
    posture_p1 = TC.read_fighter_full(emu, p1_ptr)["posture"]
    posture_cpu = TC.read_fighter_full(emu, cpu_ptr)["posture"]

    # 4a. ALC rule flag live read check.
    g_global = emu.ptr(0x805A00E0)
    mode_melee = emu.ptr(g_global + 0x08) if g_global else None
    if mode_melee is None:
        return ["could not resolve g_GameGlobal->m_modeMelee for ALC check"]
    orig_flags = emu.read(mode_melee + 0xE5, 1)[0]
    TC.write_u8(emu, mode_melee + 0xE5, orig_flags | 0x01)
    TC.step(emu, 2)
    blk_alc_on = read_tm4c(emu, dbg)
    TC.write_u8(emu, mode_melee + 0xE5, orig_flags & ~0x01)
    TC.step(emu, 2)
    blk_alc_off = read_tm4c(emu, dbg)
    notes.append(
        f"ALC flag read check: orig={orig_flags:#x} when_set={blk_alc_on['autoLCancelActive']} "
        f"when_clear={blk_alc_off['autoLCancelActive']}"
    )
    if blk_alc_on["autoLCancelActive"] != 1 or blk_alc_off["autoLCancelActive"] != 0:
        fails.append(
            f"ALC flag read mismatch: on={blk_alc_on['autoLCancelActive']} off={blk_alc_off['autoLCancelActive']}"
        )

    def do_shorthop_nair(press_mode):
        emu.hold(0, ["X"])
        TC.step(emu, 2)
        emu.neutral(0)
        for _ in range(8):
            TC.step(emu, 1)
            if TC.read_fighter_full(emu, p1_ptr)["air"]:
                break
        if press_mode == "hit":
            prev_y = -100.0
            for _ in range(20):
                TC.step(emu, 1)
                cur = TC.read_fighter_full(emu, p1_ptr)
                if cur["y"] < prev_y and cur["y"] < 14.0:
                    break
                prev_y = cur["y"]
        emu.hold(0, ["A"])
        TC.step(emu, 2)
        emu.neutral(0)

        pressed = False
        land_frame = None
        prev_y = -100.0
        for i in range(60):
            cur = TC.read_fighter_full(emu, p1_ptr)
            falling = cur["y"] < prev_y
            prev_y = cur["y"]
            if press_mode == "whiff" and not pressed and cur["air"] and falling and cur["y"] < 4.5:
                emu.hold(0, ["R"])
                TC.step(emu, 2)
                emu.neutral(0)
                pressed = True
                continue
            if press_mode == "hit" and not pressed and cur["air"] and falling and cur["y"] < 5.0 and i >= 2:
                emu.hold(0, ["R"])
                TC.step(emu, 2)
                emu.neutral(0)
                pressed = True
                continue
            if cur["status"] == TC.ST_LANDING_ATTACK_AIR and land_frame is None:
                land_frame = i
                if press_mode == "late":
                    TC.step(emu, 2)
                    emu.hold(0, ["R"])
                    TC.step(emu, 2)
                    emu.neutral(0)
                    TC.step(emu, 4)
                    return
            if land_frame is not None and i - land_frame >= 6:
                break
            TC.step(emu, 1)
        emu.neutral(0)
        for _ in range(30):
            TC.step(emu, 1)
            cur = TC.read_fighter_full(emu, p1_ptr)
            if not cur["air"] and cur["status"] == TC.ST_WAIT:
                break

    # 4b. Manual L-Cancel on Whiff.
    TC.put_fighter(emu, posture_p1, -40.0, 0.0)
    TC.put_fighter(emu, posture_cpu, 40.0, 0.0)
    TC.step(emu, 4)
    do_shorthop_nair("whiff")
    sl_whiff = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"L-cancel whiff: seq={sl_whiff['lcSeq']} out={sl_whiff['lcOutcome']} ctx={sl_whiff['lcContext']} "
        f"pf={sl_whiff['lcPressFrame']} whiff=({sl_whiff['lcWhiffHits']}/{sl_whiff['lcWhiffTotal']})"
    )
    if sl_whiff["lcOutcome"] != LC_OUT_SUCCESS_MANUAL or sl_whiff["lcContext"] != LC_CTX_WHIFF:
        fails.append(f"L-cancel whiff mismatch: out={sl_whiff['lcOutcome']} ctx={sl_whiff['lcContext']}")
    if not (1 <= sl_whiff["lcPressFrame"] <= 7):
        fails.append(f"L-cancel whiff pressFrame out of range: {sl_whiff['lcPressFrame']}")

    # 4c. Manual L-Cancel on Hit.
    TC.put_fighter(emu, posture_p1, 0.0, 0.0)
    TC.put_fighter(emu, posture_cpu, 4.0, 0.0)
    TC.step(emu, 4)
    prev_seq = sl_whiff["lcSeq"]
    do_shorthop_nair("hit")
    sl_hit = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"L-cancel hit: seq={sl_hit['lcSeq']} out={sl_hit['lcOutcome']} ctx={sl_hit['lcContext']} "
        f"pf={sl_hit['lcPressFrame']} hit=({sl_hit['lcHitHits']}/{sl_hit['lcHitTotal']})"
    )
    if sl_hit["lcSeq"] <= prev_seq or sl_hit["lcOutcome"] != LC_OUT_SUCCESS_MANUAL or sl_hit["lcContext"] != LC_CTX_HIT:
        fails.append(f"L-cancel hit mismatch: seq={sl_hit['lcSeq']} out={sl_hit['lcOutcome']} ctx={sl_hit['lcContext']}")
    if sl_hit["lcHitHits"] < 1 or sl_hit["lcHitTotal"] < 1:
        fails.append(f"L-cancel hit stats mismatch: {sl_hit['lcHitHits']}/{sl_hit['lcHitTotal']}")

    # 4d. Real Late Miss (+2..+4f after entering 0x18).
    TC.put_fighter(emu, posture_p1, -40.0, 0.0)
    TC.put_fighter(emu, posture_cpu, 40.0, 0.0)
    TC.step(emu, 4)
    prev_seq = sl_hit["lcSeq"]
    do_shorthop_nair("late")
    sl_late = _tm4c_p1_slot(read_tm4c(emu, dbg))
    notes.append(
        f"L-cancel late miss: seq={sl_late['lcSeq']} out={sl_late['lcOutcome']} lateF={sl_late['lcLateFrames']} "
        f"lateMisses={sl_late['lcLateMisses']} total={sl_late['lcTotal']}"
    )
    if sl_late["lcSeq"] <= prev_seq or sl_late["lcOutcome"] != LC_OUT_MISS_LATE:
        fails.append(f"L-cancel late miss mismatch: seq={sl_late['lcSeq']} out={sl_late['lcOutcome']}")
    if not (1 <= sl_late["lcLateFrames"] <= 5) or sl_late["lcLateMisses"] < 1:
        fails.append(f"L-cancel lateFrames/count mismatch: lateF={sl_late['lcLateFrames']} count={sl_late['lcLateMisses']}")

    emu.h.call("resume")
    return fails


def sc_core_savestate_detach(emu, notes):
    fails = []
    _settings, _p1, _cpu, dbg = _start_core(emu, "mario", "fox", stage="final_destination")
    before = read_tm4c(emu, dbg)

    emu.hold(0, ["DRIGHT"])
    TC.wait_game_frames(emu, 20)
    emu.neutral(0)
    TC.wait_game_frames(emu, 20)

    emu.hold(0, ["X"])
    TC.wait_game_frames(emu, 3)
    emu.neutral(0)
    TC.wait_game_frames(emu, 6)

    emu.hold(0, ["DLEFT"])
    TC.wait_game_frames(emu, 20)
    emu.neutral(0)
    TC.wait_game_frames(emu, 20)

    after = read_tm4c(emu, dbg)
    notes.append(
        f"in-game savestate reset: before={before['savestateResets']} after={after['savestateResets']} "
        f"frame={after['frame']}"
    )
    if after["savestateResets"] <= before["savestateResets"]:
        fails.append(
            f"savestateResets did not increment after in-game D-pad load: "
            f"before={before['savestateResets']} after={after['savestateResets']}"
        )

    pos_exit = len(emu.log_text())
    nav.finish_training(emu)
    exit_log = emu.synced_log_text()[pos_exit:]
    detached = "extra: detaching" in exit_log
    notes.append(f"detach check: extra_detaching={detached}")
    if not detached:
        fails.append("extra module did not log 'extra: detaching' on match exit")

    return fails


# ==============================================================================
# Group 2: hover-ps (Peach FC, Mewtwo HC, Lucas DJC, Powershield - "TM4P")
# ==============================================================================

TM4P_MAGIC = 0x544D3450
TM4P_LOG_RE = re.compile(r"hover_ps: debug block at ([0-9a-f]{8})")
TM4P_SLOT_FMT = ">BBbBhhIIIIBBBBhhhhhBBiffIIIIBBBBhhifffIIIIIIIIIIIBBBBBBhhhi"
TM4P_SLOT_SIZE = struct.calcsize(TM4P_SLOT_FMT)
assert TM4P_SLOT_SIZE == 152, f"unexpected TM4P slot size {TM4P_SLOT_SIZE}"

TM4P_SLOT_FIELDS = (
    "used", "partner", "playerNo", "ftKind", "curStatus", "curMotion",
    "fcAttempts", "fcSuccesses", "fcStreak", "fcBestStreak",
    "lastFcOutcome", "lastFcIsHover", "inFloat", "floatAerialActive",
    "lastFcDuration", "lastFcAerialFrame", "lastFcActFrame", "bestActFrame",
    "lastFcMotion", "lastFcLandingLCancel", "padFc", "lastFcFrame",
    "lastFcEntryY", "lastFcMinY",
    "djcAttempts", "djcInstant", "djcStreak", "djcBestStreak",
    "lastDjcGrade", "lastDjcLandOutcome", "lastDjcLandedClean", "lastDjcHadBit33",
    "lastDjcFrame", "lastDjcMotion", "lastDjcEventFrame",
    "lastDjcVyBefore", "lastDjcVyAfter", "lastDjcHeight",
    "psAttempts", "psPhysicalHits", "psReflectHits", "psRePsHits",
    "psLightToHardHits", "psEarlyMisses", "psLateMisses", "psBufferedMisses",
    "psDropCancels", "psStreak", "psBestStreak",
    "lastPsOutcome", "lastPsRePs", "lastPsLightToHard",
    "lastPsDropUsed", "lastPsDropChainedRePs", "guardArmed",
    "lastPsWindowFrame", "lastPsOffsetFrames", "lastPsDropActFrame",
    "lastPsEventFrame",
)
assert len(TM4P_SLOT_FIELDS) == 59

FC_NONE, FC_SUCCESS, FC_MISS_FULL_LAG = 0, 1, 2
DJC_NONE, DJC_INSTANT, DJC_LOW_RISING, DJC_LATE = 0, 1, 2, 3
PS_NONE, PS_PHYSICAL, PS_REFLECT, PS_MISS_BUFFERED, PS_MISS_EARLY, PS_MISS_LATE = 0, 1, 2, 3, 4, 5


class HoverPsDebugBlock:
    """Reads extra::HoverPsDebugBlock ("TM4P") directly from game RAM."""

    def __init__(self, emu):
        self.emu = emu
        self.addr = None

    def find(self):
        self.addr = TC.find_debug_block(self.emu, TM4P_LOG_RE, "TM4P", magic=TM4P_MAGIC)
        hdr = self.header()
        if hdr["version"] != 1:
            raise DrillEnginesError(f"bad TM4P header at {self.addr:#x}: {hdr}")
        return hdr

    def header(self):
        raw = self.emu.read(self.addr, 16)
        magic, version, frame, reset_count = struct.unpack(">IIII", raw)
        return {"magic": magic, "version": version, "frame": frame, "resetCount": reset_count}

    def slot(self, index):
        raw = self.emu.read(self.addr + 16 + index * TM4P_SLOT_SIZE, TM4P_SLOT_SIZE)
        return dict(zip(TM4P_SLOT_FIELDS, struct.unpack(TM4P_SLOT_FMT, raw)))

    def by_player(self, player_no=0):
        for i in range(8):
            s = self.slot(i)
            if s["used"] and not s["partner"] and s["playerNo"] == player_no:
                return s
        raise DrillEnginesError(f"no active TM4P slot for player {player_no}")


def _start_hover_ps(emu, p1_name, cpu_name="fox"):
    settings, p1, cpu = TC.start_match(
        emu, p1_name, cpu_name,
        mark=f"stage4a-hover-ps: {p1_name} vs {cpu_name}",
        clear_fm=True,
        wait_frames=24,
    )
    dbg = HoverPsDebugBlock(emu)
    dbg.find()
    return settings, p1, cpu, dbg


def _wait_p1_wait(emu, p1_ptr, limit=120):
    emu.neutral(0)
    for _ in range(limit):
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        if not s["air"] and s["status"] == TC.ST_WAIT:
            return s
        TC.step(emu, 1)
    return TC.read_fighter_full(emu, p1_ptr, include_ra=True)


def sc_peach_fc(emu, notes):
    fails = []
    _, p1, _, dbg = _start_hover_ps(emu, "peach", "fox")
    p1_ptr = p1["fighter"]

    emu.h.call("pause")
    TC.step(emu, 2)
    _wait_p1_wait(emu, p1_ptr)

    # Subtest A: Ground-level Float Cancel.
    emu.hold(0, ["X"], stick=DOWN)
    entered_float = False
    for _ in range(25):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_PEACH_FLOAT:
            entered_float = True
            break
    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 2)
    emu.hold(0, ["X", "A"], stick=NEUTRAL)
    TC.step(emu, 2)
    emu.neutral(0)

    fc_trace = []
    landed_fc = False
    for _ in range(45):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        fc_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2)))
        if s["status"] in (TC.ST_LANDING, TC.ST_LANDING_LIGHT):
            landed_fc = True
            emu.hold(0, stick=RIGHT)
            TC.step(emu, 10)
            emu.neutral(0)
            break
    _wait_p1_wait(emu, p1_ptr)
    slot_a = dbg.by_player(0)
    notes.append(
        f"peach FC success: entered={entered_float} landed={landed_fc} "
        f"attempts={slot_a['fcAttempts']} ok={slot_a['fcSuccesses']} outcome={slot_a['lastFcOutcome']} "
        f"isHover={slot_a['lastFcIsHover']} mot={slot_a['lastFcMotion']:#x} "
        f"dur={slot_a['lastFcDuration']} airF={slot_a['lastFcAerialFrame']} "
        f"actF={slot_a['lastFcActFrame']} bestAct={slot_a['bestActFrame']} "
        f"entryY={slot_a['lastFcEntryY']:.2f} minY={slot_a['lastFcMinY']:.2f}"
    )
    if not entered_float or not landed_fc:
        fails.append(f"peach did not complete FC landing: entered={entered_float} landed={landed_fc} trace={fc_trace[:15]}")
    if slot_a["fcSuccesses"] < 1 or slot_a["lastFcOutcome"] != FC_SUCCESS or slot_a["lastFcIsHover"] != 0:
        fails.append(f"peach FC TM4P mismatch: {slot_a}")
    if slot_a["lastFcActFrame"] < 1 or slot_a["bestActFrame"] < 1:
        fails.append(f"peach actOoFcFrame not recorded: actF={slot_a['lastFcActFrame']} best={slot_a['bestActFrame']}")

    # Subtest B: Dropped-float early miss -> Fall -> Attack_Air -> Landing_Attack_Air (0x18).
    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 14)
    emu.hold(0, ["X"], stick=DOWN)
    entered2 = False
    for _ in range(20):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_PEACH_FLOAT:
            entered2 = True
            break
    emu.neutral(0)
    fell = False
    for _ in range(20):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_FALL:
            fell = True
            break
    emu.hold(0, ["A"], stick=NEUTRAL)
    TC.step(emu, 2)
    emu.neutral(0)
    TC.step(emu, 4)
    emu.hold(0, stick=DOWN)
    miss_trace = []
    saw_18 = False
    for _ in range(45):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        miss_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2)))
        if s["status"] == TC.ST_LANDING_ATTACK_AIR:
            saw_18 = True
            break
        if not s["air"] and s["status"] == TC.ST_WAIT:
            break
    emu.neutral(0)
    TC.step(emu, 4)
    _wait_p1_wait(emu, p1_ptr)
    slot_b = dbg.by_player(0)
    notes.append(
        f"peach FC miss: entered2={entered2} fell={fell} saw18={saw_18} "
        f"attempts={slot_b['fcAttempts']} ok={slot_b['fcSuccesses']} streak={slot_b['fcStreak']} "
        f"outcome={slot_b['lastFcOutcome']} mot={slot_b['lastFcMotion']:#x}"
    )
    if not saw_18:
        fails.append(f"peach dropped-float aerial did not land in 0x18: trace={miss_trace[:20]}")
    if slot_b["fcAttempts"] != slot_a["fcAttempts"] + 1 or slot_b["lastFcOutcome"] != FC_MISS_FULL_LAG:
        fails.append(f"peach FC miss TM4P mismatch: before={slot_a['fcAttempts']} after={slot_b}")
    if slot_b["fcStreak"] != 0:
        fails.append(f"peach FC streak did not reset on miss: {slot_b['fcStreak']}")

    emu.h.call("resume")
    return fails


def sc_mewtwo_hc(emu, notes):
    fails = []
    _, p1, _, dbg = _start_hover_ps(emu, "mewtwo", "fox")
    p1_ptr = p1["fighter"]

    emu.h.call("pause")
    TC.step(emu, 2)
    _wait_p1_wait(emu, p1_ptr)

    # Subtest A: Mewtwo Hover Cancel.
    emu.hold(0, ["X"], stick=DOWN)
    entered_hover = False
    for _ in range(25):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_MEWTWO_HOVER:
            entered_hover = True
            break
    emu.hold(0, ["X"], stick=DOWN)
    TC.step(emu, 3)
    emu.hold(0, ["X", "A"], stick=DOWN)
    TC.step(emu, 2)
    emu.neutral(0)

    hc_trace = []
    landed_hc = False
    for _ in range(50):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        hc_trace.append((hex(s["status"]), hex(s["mkind"]), s["laBit97"], round(s["y"], 2)))
        if s["status"] in (TC.ST_LANDING, TC.ST_LANDING_LIGHT):
            landed_hc = True
            emu.hold(0, stick=RIGHT)
            TC.step(emu, 10)
            emu.neutral(0)
            break
    _wait_p1_wait(emu, p1_ptr)
    slot_a = dbg.by_player(0)
    notes.append(
        f"mewtwo HC success: entered={entered_hover} landed={landed_hc} "
        f"attempts={slot_a['fcAttempts']} ok={slot_a['fcSuccesses']} outcome={slot_a['lastFcOutcome']} "
        f"isHover={slot_a['lastFcIsHover']} mot={slot_a['lastFcMotion']:#x} "
        f"dur={slot_a['lastFcDuration']} airF={slot_a['lastFcAerialFrame']} "
        f"actF={slot_a['lastFcActFrame']} entryY={slot_a['lastFcEntryY']:.2f}"
    )
    if not entered_hover or not landed_hc:
        fails.append(f"mewtwo did not complete HC landing: entered={entered_hover} landed={landed_hc} trace={hc_trace[:18]}")
    if slot_a["fcSuccesses"] < 1 or slot_a["lastFcOutcome"] != FC_SUCCESS or slot_a["lastFcIsHover"] != 1:
        fails.append(f"mewtwo HC TM4P mismatch: {slot_a}")
    if slot_a["lastFcActFrame"] < 1:
        fails.append(f"mewtwo actOoHcFrame not recorded: {slot_a['lastFcActFrame']}")

    # Subtest B: Dropped-hover early miss -> 0x18.
    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 10)
    emu.hold(0, ["X"], stick=DOWN)
    entered2 = False
    for _ in range(25):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_MEWTWO_HOVER:
            entered2 = True
            break
    emu.neutral(0)
    exited = False
    for _ in range(20):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] != TC.ST_MEWTWO_HOVER:
            exited = True
            break
    for _ in range(10):
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_FALL:
            break
        TC.step(emu, 1)
    emu.hold(0, ["A"], stick=RIGHT)
    TC.step(emu, 2)
    emu.hold(0, stick=DOWN)
    saw_18 = False
    miss_trace = []
    for _ in range(55):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        miss_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2)))
        if s["status"] == TC.ST_LANDING_ATTACK_AIR:
            saw_18 = True
            break
        if not s["air"] and s["status"] == TC.ST_WAIT:
            break
    emu.neutral(0)
    TC.step(emu, 4)
    _wait_p1_wait(emu, p1_ptr)
    slot_b = dbg.by_player(0)
    notes.append(
        f"mewtwo HC miss: entered2={entered2} exited={exited} saw18={saw_18} "
        f"attempts={slot_b['fcAttempts']} ok={slot_b['fcSuccesses']} outcome={slot_b['lastFcOutcome']}"
    )
    if not saw_18:
        fails.append(f"mewtwo dropped-hover aerial did not land in 0x18: trace={miss_trace[:20]}")
    if slot_b["fcAttempts"] != slot_a["fcAttempts"] + 1 or slot_b["lastFcOutcome"] != FC_MISS_FULL_LAG:
        fails.append(f"mewtwo HC miss TM4P mismatch: {slot_b}")

    emu.h.call("resume")
    return fails


def sc_lucas_djc(emu, notes):
    fails = []
    _, p1, _, dbg = _start_hover_ps(emu, "lucas", "fox")
    p1_ptr = p1["fighter"]

    emu.h.call("pause")
    TC.step(emu, 2)
    _wait_p1_wait(emu, p1_ptr)

    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 2)
    emu.neutral(0)
    for _ in range(15):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr, include_ra=True)["status"] == TC.ST_JUMP:
            break
    TC.step(emu, 4)

    djc_trace = []
    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 1)
    s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
    djc_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2), round(s["vy"], 3)))
    emu.hold(0, ["A"], stick=RIGHT)
    saw_dj = s["status"] == TC.ST_JUMP_AERIAL
    for _ in range(2):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        djc_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2), round(s["vy"], 3)))
        if s["status"] == TC.ST_JUMP_AERIAL:
            saw_dj = True
    emu.neutral(0)
    for _ in range(45):
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        if s["status"] == TC.ST_JUMP_AERIAL:
            saw_dj = True
        if len(djc_trace) < 16:
            djc_trace.append((hex(s["status"]), hex(s["mkind"]), round(s["y"], 2), round(s["vy"], 3)))
        if not s["air"] and s["status"] in (TC.ST_WAIT, TC.ST_LANDING, TC.ST_LANDING_ATTACK_AIR):
            TC.step(emu, 2)
            break

    slot = dbg.by_player(0)
    notes.append(
        f"lucas DJC: saw_dj={saw_dj} attempts={slot['djcAttempts']} instant={slot['djcInstant']} "
        f"grade={slot['lastDjcGrade']} frame={slot['lastDjcFrame']} bit33={slot['lastDjcHadBit33']} "
        f"mot={slot['lastDjcMotion']:#x} vy={slot['lastDjcVyBefore']:.3f}->{slot['lastDjcVyAfter']:.3f} "
        f"h={slot['lastDjcHeight']:.2f} landOut={slot['lastDjcLandOutcome']} clean={slot['lastDjcLandedClean']} "
        f"trace={djc_trace[:10]}"
    )
    if not saw_dj:
        fails.append(f"lucas never entered Jump_Aerial 0x0C: trace={djc_trace}")
    if slot["djcAttempts"] < 1 or slot["djcInstant"] < 1 or slot["lastDjcGrade"] != DJC_INSTANT:
        fails.append(f"lucas instant DJC not detected: {slot}")
    if slot["lastDjcFrame"] not in (1, 2):
        fails.append(f"lucas instant DJC frame expected 1 or 2, got {slot['lastDjcFrame']}")
    if slot["lastDjcMotion"] < 0x62 or slot["lastDjcMotion"] > 0x66:
        fails.append(f"lucas DJC aerial motion unexpected: {slot['lastDjcMotion']:#x}")

    emu.h.call("resume")
    return fails


def sc_ps_physical_drop(emu, notes):
    fails = []
    _, p1, cpu, dbg = _start_hover_ps(emu, "mario", "fox")
    p1_ptr = p1["fighter"]
    cpu_ptr = cpu["fighter"]

    emu.h.call("pause")
    TC.step(emu, 2)
    _wait_p1_wait(emu, p1_ptr)

    p1_s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
    cpu_s = TC.read_fighter_full(emu, cpu_ptr, include_ra=True)
    TC.put_fighter(emu, p1_s["posture"], -5.0, 1.0)
    TC.put_fighter(emu, cpu_s["posture"], 6.0, 1.0)
    TC.step(emu, 8)
    inp = PI.PluginInput(emu)
    if TC.read_fighter_full(emu, cpu_ptr, include_ra=True)["lr"] > 0:
        inp.run({1: PI.frames_to_steps({1: (0, -1.0, 0.0)}, 4)}, extra=8)
    _wait_p1_wait(emu, p1_ptr)

    sav = TC.state_path("ps-phys", prefix="s4a-hps")
    emu.h.call("save_state", path=sav)

    fox_jab = PI.frames_to_steps({10: (PI.B_ATTACK, 0.0, 0.0), 11: (PI.B_ATTACK, 0.0, 0.0)}, 16)

    hit_step = None

    def probe_hit(i):
        nonlocal hit_step
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        if hit_step is None and TC.ST_DAMAGE_FIRST <= s["status"] <= TC.ST_DAMAGE_LAST:
            hit_step = i

    inp.run({1: fox_jab}, read=probe_hit, extra=12)
    notes.append(f"ps-physical baseline: fox jab unshielded hit_step={hit_step}")
    if hit_step is None or hit_step < 6:
        emu.h.call("resume")
        return [f"Fox Jab did not hit Mario cleanly (hit_step={hit_step})"]

    # Subtest A: Physical PS on Frame 1-2 + PS-Drop cancel into Jab.
    emu.h.call("load_state", path=sav)
    emu.h.call("pause")
    emu.neutral(0)

    ps_hit_seen = False
    drop_fired = False
    phys_trace = []

    blk = inp.blocks[0]
    blk.play(1, fox_jab)
    for step_i in range(1, 36):
        s_pre = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        if not ps_hit_seen:
            if step_i == hit_step - 1:
                emu.hold(0, ["L"])
        else:
            if not drop_fired and s_pre["status"] == TC.ST_GUARD_OFF:
                emu.hold(0, ["A"])
                drop_fired = True
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        phys_trace.append((step_i, hex(s["status"]), s["laBit96"], s["ra1"], s["ra3"]))
        if s["status"] == TC.ST_GUARD_DAMAGE and s["laBit96"] == 1 and not ps_hit_seen:
            ps_hit_seen = True
            emu.neutral(0)
    blk.stop()
    emu.neutral(0)
    TC.step(emu, 3)

    slot_a = dbg.by_player(0)
    notes.append(
        f"ps-physical + drop: ps_seen={ps_hit_seen} drop_fired={drop_fired} "
        f"out={slot_a['lastPsOutcome']} winF={slot_a['lastPsWindowFrame']} "
        f"phys={slot_a['psPhysicalHits']} dropUsed={slot_a['lastPsDropUsed']} "
        f"dropActF={slot_a['lastPsDropActFrame']} dropCancels={slot_a['psDropCancels']} "
        f"trace={phys_trace[max(0, hit_step - 3):hit_step + 14]}"
    )
    if slot_a["lastPsOutcome"] != PS_PHYSICAL or slot_a["psPhysicalHits"] < 1:
        fails.append(f"physical PS not detected: {slot_a}")
    if slot_a["lastPsWindowFrame"] not in (1, 2):
        fails.append(f"physical PS windowFrame expected 1..2, got {slot_a['lastPsWindowFrame']}")
    if slot_a["lastPsDropUsed"] != 1 or slot_a["psDropCancels"] < 1 or not (1 <= slot_a["lastPsDropActFrame"] <= 10):
        fails.append(f"PS-Drop cancel not detected: used={slot_a['lastPsDropUsed']} actF={slot_a['lastPsDropActFrame']}")

    # Subtest B: Early Miss (-Kf).
    emu.h.call("load_state", path=sav)
    emu.h.call("pause")
    emu.neutral(0)
    blk.play(1, fox_jab)
    for step_i in range(1, hit_step + 8):
        if step_i == hit_step - 4:
            emu.hold(0, ["L"])
        TC.step(emu, 1)
    blk.stop()
    emu.neutral(0)
    TC.step(emu, 2)
    slot_b = dbg.by_player(0)
    notes.append(
        f"ps-early miss: out={slot_b['lastPsOutcome']} winF={slot_b['lastPsWindowFrame']} "
        f"off={slot_b['lastPsOffsetFrames']} early={slot_b['psEarlyMisses']}"
    )
    if slot_b["lastPsOutcome"] != PS_MISS_EARLY or slot_b["lastPsOffsetFrames"] >= 0 or slot_b["psEarlyMisses"] < 1:
        fails.append(f"early PS miss not detected: {slot_b}")

    # Subtest C: Late Miss (+Kf).
    emu.h.call("load_state", path=sav)
    emu.h.call("pause")
    emu.neutral(0)
    blk.play(1, fox_jab)
    for step_i in range(1, hit_step + 8):
        if step_i == hit_step + 1:
            emu.hold(0, ["L"])
        TC.step(emu, 1)
    blk.stop()
    emu.neutral(0)
    TC.step(emu, 2)
    slot_c = dbg.by_player(0)
    notes.append(
        f"ps-late miss: out={slot_c['lastPsOutcome']} off={slot_c['lastPsOffsetFrames']} "
        f"late={slot_c['psLateMisses']}"
    )
    if slot_c["lastPsOutcome"] != PS_MISS_LATE or slot_c["lastPsOffsetFrames"] <= 0 or slot_c["psLateMisses"] < 1:
        fails.append(f"late PS miss not detected: {slot_c}")

    emu.h.call("resume")
    return fails


def sc_ps_reflect_lth(emu, notes):
    fails = []
    _, p1, cpu, dbg = _start_hover_ps(emu, "mario", "fox")
    p1_ptr = p1["fighter"]
    cpu_ptr = cpu["fighter"]

    emu.h.call("pause")
    TC.step(emu, 2)
    _wait_p1_wait(emu, p1_ptr)

    p1_s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
    cpu_s = TC.read_fighter_full(emu, cpu_ptr, include_ra=True)
    TC.put_fighter(emu, p1_s["posture"], -20.0, 1.0)
    TC.put_fighter(emu, cpu_s["posture"], 17.5, 1.0)
    TC.step(emu, 8)
    inp = PI.PluginInput(emu)
    if TC.read_fighter_full(emu, cpu_ptr, include_ra=True)["lr"] > 0:
        inp.run({1: PI.frames_to_steps({1: (0, -1.0, 0.0)}, 4)}, extra=8)
    _wait_p1_wait(emu, p1_ptr)

    sav = TC.state_path("ps-laser", prefix="s4a-hps")
    emu.h.call("save_state", path=sav)

    fox_laser = PI.frames_to_steps({1: (PI.B_SPECIAL, 0.0, 0.0), 2: (PI.B_SPECIAL, 0.0, 0.0)}, 6)

    p1_view = CT.FighterView(emu, 0)
    dmg0 = p1_view.damage()
    laser_step = None

    def probe_laser(i):
        nonlocal laser_step
        if laser_step is None and p1_view.damage() > dmg0 + 0.1:
            laser_step = i

    inp.run({1: fox_laser}, read=probe_laser, extra=26)
    notes.append(f"ps-reflect baseline: fox laser hit_step={laser_step}")
    if laser_step is None or laser_step < 5:
        emu.h.call("resume")
        return [f"Fox laser did not hit Mario cleanly (laser_step={laser_step})"]

    blk = inp.blocks[0]

    # Subtest A: Fresh Frame 1-2 Projectile Reflect PS.
    emu.h.call("load_state", path=sav)
    emu.h.call("pause")
    emu.neutral(0)
    blk.play(1, fox_laser)
    for step_i in range(1, laser_step + 5):
        if step_i == laser_step - 1:
            emu.hold(0, ["L"])
        TC.step(emu, 1)
    blk.stop()
    emu.neutral(0)
    TC.step(emu, 2)
    slot_a = dbg.by_player(0)
    notes.append(
        f"ps-reflect fresh: out={slot_a['lastPsOutcome']} winF={slot_a['lastPsWindowFrame']} "
        f"lth={slot_a['lastPsLightToHard']} refl={slot_a['psReflectHits']}"
    )
    if slot_a["lastPsOutcome"] != PS_REFLECT or slot_a["psReflectHits"] < 1:
        fails.append(f"fresh reflect PS not detected: {slot_a}")
    if slot_a["lastPsWindowFrame"] not in (1, 2) or slot_a["lastPsLightToHard"] != 0:
        fails.append(f"fresh reflect PS window/lth unexpected: winF={slot_a['lastPsWindowFrame']} lth={slot_a['lastPsLightToHard']}")

    # Subtest B: Frame-2 Light-to-Hard press reflecting Fox Laser on Frame 3.
    emu.h.call("load_state", path=sav)
    emu.h.call("pause")
    emu.neutral(0)
    blk.play(1, fox_laser)
    lth_trace = []
    for step_i in range(1, laser_step + 5):
        if step_i == laser_step - 4:
            emu.hold(0, buttons=(), l=102)
        elif step_i == laser_step - 3:
            emu.hold(0, buttons=["L"], l=255)
        TC.step(emu, 1)
        s = TC.read_fighter_full(emu, p1_ptr, include_ra=True)
        if step_i >= laser_step - 4:
            lth_trace.append((step_i, hex(s["status"]), s["ra1"], s["raBit10"]))
    blk.stop()
    emu.neutral(0)
    TC.step(emu, 2)
    slot_b = dbg.by_player(0)
    notes.append(
        f"ps-reflect light-to-hard: out={slot_b['lastPsOutcome']} winF={slot_b['lastPsWindowFrame']} "
        f"lth={slot_b['lastPsLightToHard']} lthHits={slot_b['psLightToHardHits']} "
        f"refl={slot_b['psReflectHits']} trace={lth_trace}"
    )
    if slot_b["lastPsOutcome"] != PS_REFLECT or slot_b["lastPsWindowFrame"] != 3:
        fails.append(f"light-to-hard Frame-3 reflect not detected: out={slot_b['lastPsOutcome']} winF={slot_b['lastPsWindowFrame']}")
    if slot_b["lastPsLightToHard"] != 1 or slot_b["psLightToHardHits"] < 1:
        fails.append(f"light-to-hard flag/stat not set: lth={slot_b['lastPsLightToHard']} hits={slot_b['psLightToHardHits']}")

    # Subtest C: Lab savestate load transient reset.
    _wait_p1_wait(emu, p1_ptr)
    emu.h.call("resume")
    emu.neutral(0)
    TC.wait_game_frames(emu, 4)
    hdr_before = dbg.header()
    refl_before = dbg.by_player(0)["psReflectHits"]
    TC.dpad_save(emu)
    emu.h.call("pause")
    emu.hold(0, ["L"])
    armed_before = 0
    for _ in range(10):
        TC.step(emu, 1)
        armed_before = dbg.by_player(0)["guardArmed"]
        if armed_before == 1:
            break
    emu.neutral(0)
    emu.h.call("resume")
    TC.dpad_load(emu)
    hdr_after = dbg.header()
    slot_after = dbg.by_player(0)
    notes.append(
        f"savestate reset: resetCount={hdr_before['resetCount']}->{hdr_after['resetCount']} "
        f"guardArmed={armed_before}->{slot_after['guardArmed']} "
        f"reflPreserved={refl_before}->{slot_after['psReflectHits']}"
    )
    if armed_before != 1:
        fails.append(f"expected guardArmed==1 before lab savestate load, got {armed_before}")
    if hdr_after["resetCount"] <= hdr_before["resetCount"]:
        fails.append(f"lab savestate load did not increment TM4P resetCount: {hdr_before} -> {hdr_after}")
    if slot_after["guardArmed"] != 0:
        fails.append(f"lab savestate load did not clear transient guardArmed: {slot_after['guardArmed']}")
    if slot_after["psReflectHits"] != refl_before:
        fails.append(f"savestate transient reset unexpectedly altered psReflectHits: {refl_before} -> {slot_after['psReflectHits']}")

    return fails


# ==============================================================================
# Group 3: pplus-tech (RAR, DACUS, B-Reverse, Footstool/AGT, Floorhug - "TM4T")
# ==============================================================================

TM4T_MAGIC = 0x544D3454
TM4T_LOG_RE = re.compile(r"pplus_tech: debug block at ([0-9a-f]{8})")
TM4T_HDR_FMT = ">4I"
TM4T_SLOT_FMT = ">IIBBBBffIIIBBBBffIIIIBBBBfffIIIIBBBBhhBBBBffIIIIBBBBhhhBBfff"
TM4T_SLOT_SIZE = struct.calcsize(TM4T_SLOT_FMT)
assert TM4T_SLOT_SIZE == 152, f"TM4T slot size mismatch: {TM4T_SLOT_SIZE}"

RAR_SUCCESS_BAIR = 1
DACUS_SUCCESS = 1
DACUS_SUCCESS_GATLING = 2
BREV_TURNAROUND = 1
BREV_BREVERSE = 2
BREV_WAVEBOUNCE = 3
FS_GROUNDED = 1
FS_AIRBORNE = 2
FH_CC_FLOORHUG_CANCEL = 1
FH_STANDING_FLOORHUG_CANCEL = 2
FH_BROKEN_TUMBLE = 5


def find_tm4t(emu):
    return TC.find_debug_block(emu, TM4T_LOG_RE, "TM4T", magic=TM4T_MAGIC)


def read_tm4t(emu, addr, slot=0):
    hdr = struct.unpack(TM4T_HDR_FMT, emu.read(addr, 16))
    raw = emu.read(addr + 16 + slot * TM4T_SLOT_SIZE, TM4T_SLOT_SIZE)
    v = struct.unpack(TM4T_SLOT_FMT, raw)
    return {
        "magic": hdr[0], "version": hdr[1], "frame": hdr[2], "resetCount": hdr[3],
        # RAR
        "rarAttempts": v[0], "rarBairCount": v[1], "rarOutcome": v[2],
        "rarTurnRunFrames": v[3], "rarBairDelay": v[4],
        "rarBackwardMomentum": v[5], "rarMomentumRetained": v[6], "rarTakeoffVx": v[7],
        # DACUS
        "dacusAttempts": v[8], "dacusSuccessCount": v[9], "dacusGatlingCount": v[10],
        "dacusOutcome": v[11], "dacusRawDashFrame": v[12], "dacusNonHitlagFrame": v[13],
        "dacusGatling": v[14], "dacusVxCarry": v[15], "dacusSlideDistance": v[16],
        # B-Reverse
        "brevAttempts": v[17], "brevBReverseCount": v[18], "brevWavebounceCount": v[19],
        "brevTurnaroundCount": v[20], "brevOutcome": v[21], "brevEarlyFlick": v[22],
        "brevLateFlick": v[23], "brevAirborne": v[24], "brevVxBefore": v[25],
        "brevVxAfter": v[26], "brevMomentumRatio": v[27],
        # Footstool & AGT
        "footstoolCount": v[28], "footstoolLockCount": v[29], "agtCount": v[30],
        "agtGroundedCount": v[31], "footstoolOutcome": v[32], "footstoolShortHop": v[33],
        "footstoolVictimTeched": v[34], "footstoolLockHit": v[35], "footstoolTauntLockout": v[36],
        "agtCurrentChain": v[37], "agtIsAerial": v[38], "agtThrowFrame": v[39],
        "agtLastChainCount": v[40], "agtChainResetCount": v[41],
        "agtVxCarry": v[42], "agtVyCarry": v[43], "footstoolFailLockoutCount": v[44],
        # Floorhug
        "fhHitCount": v[45], "fhCancelCount": v[46], "fhTruePunishCount": v[47],
        "fhOutcome": v[48], "fhWasCrouching": v[49], "fhAsdiDown": v[50],
        "fhAsdiFromCStick": v[51], "fhHitstunAtLanding": v[52], "fhHitstunSaved": v[53],
        "fhPunishActFrame": v[54], "fhTrueCounterPunish": v[55],
        "fhEffectiveAsdiX": v[57], "fhEffectiveAsdiY": v[58], "fhLandingFrame": v[59],
    }


def _start_pplus_tech(emu, p1_name, cpu_name="fox"):
    settings, p1, cpu = TC.start_match(
        emu, p1_name, cpu_name, mark=f"stage4a-pplus-tech: {p1_name} vs {cpu_name}", wait_frames=28
    )
    tm4t = find_tm4t(emu)
    return settings, p1["fighter"], cpu["fighter"], tm4t


def sc_rar(emu, notes):
    fails = []
    _, p1_ptr, _, tm4t = _start_pplus_tech(emu, "fox", "fox")
    TC.walk_p1_to(emu, p1_ptr, -55.0, face_dir=1.0)
    emu.h.call("pause")
    TC.step(emu, 2)

    emu.hold(0, stick=RIGHT)
    entered_run = False
    for _ in range(24):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == 0x04:
            entered_run = True
            TC.step(emu, 4)
            break

    emu.hold(0, stick=LEFT)
    entered_turn_run = False
    for _ in range(8):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == 0x08:
            entered_turn_run = True
            break

    emu.hold(0, ["X"], stick=RIGHT)
    entered_jump = False
    for _ in range(10):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_JUMP:
            entered_jump = True
            break

    emu.hold(0, ["A"], stick=RIGHT)
    TC.step(emu, 3)
    emu.neutral(0)
    TC.step(emu, 10)

    d = read_tm4t(emu, tm4t, 0)
    notes.append(
        f"rar: run={entered_run} turnRun={entered_turn_run} jump={entered_jump} "
        f"outcome={d['rarOutcome']} turnF={d['rarTurnRunFrames']} bairDelay={d['rarBairDelay']} "
        f"backMom={d['rarBackwardMomentum']} momRet={d['rarMomentumRetained']:.3f} "
        f"takeoffVx={d['rarTakeoffVx']:.3f} attempts={d['rarAttempts']} bairs={d['rarBairCount']}"
    )
    if d["rarOutcome"] != RAR_SUCCESS_BAIR:
        fails.append(f"expected rarOutcome={RAR_SUCCESS_BAIR} (kRarSuccessBair), got {d['rarOutcome']}")
    if d["rarTurnRunFrames"] < 1:
        fails.append(f"expected rarTurnRunFrames >= 1, got {d['rarTurnRunFrames']}")
    if d["rarBackwardMomentum"] != 1 or d["rarMomentumRetained"] <= 0.5:
        fails.append(f"expected backwardMomentum==1 & momRet>0.5, got {d['rarBackwardMomentum']}/{d['rarMomentumRetained']:.3f}")
    if d["rarBairDelay"] < 1:
        fails.append(f"expected rarBairDelay >= 1, got {d['rarBairDelay']}")

    emu.h.call("resume")
    return fails


def sc_dacus_gatling(emu, notes):
    fails = []

    # Part A: Snake Whiff DACUS.
    _, p1_ptr, _, tm4t = _start_pplus_tech(emu, "snake", "fox")
    TC.walk_p1_to(emu, p1_ptr, -45.0, face_dir=1.0)
    emu.h.call("pause")
    TC.step(emu, 2)

    emu.hold(0, stick=RIGHT)
    TC.step(emu, 5)
    emu.hold(0, stick=RIGHT, cstick=DOWN)
    entered_da = False
    for _ in range(6):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == 0x26:
            entered_da = True
            break
    emu.hold(0, ["Z"], stick=UP, cstick=NEUTRAL)
    TC.step(emu, 2)
    emu.neutral(0)
    TC.step(emu, 18)

    ds = read_tm4t(emu, tm4t, 0)
    notes.append(
        f"dacus snake whiff: enteredDA={entered_da} outcome={ds['dacusOutcome']} "
        f"rawF={ds['dacusRawDashFrame']} nhF={ds['dacusNonHitlagFrame']} gatling={ds['dacusGatling']} "
        f"vxCarry={ds['dacusVxCarry']:.3f} slide={ds['dacusSlideDistance']:.2f}"
    )
    if ds["dacusOutcome"] != DACUS_SUCCESS:
        fails.append(f"snake whiff expected outcome={DACUS_SUCCESS}, got {ds['dacusOutcome']}")
    if ds["dacusGatling"] != 0:
        fails.append(f"snake whiff expected gatling=0, got {ds['dacusGatling']}")
    if ds["dacusNonHitlagFrame"] not in (2, 3):
        fails.append(f"snake whiff expected nonHitlagFrame in {{2,3}}, got {ds['dacusNonHitlagFrame']}")
    if ds["dacusSlideDistance"] <= 0.5:
        fails.append(f"snake whiff expected slideDistance > 0.5, got {ds['dacusSlideDistance']:.3f}")
    emu.h.call("resume")

    # Part B: Sonic Gatling DACUS hitting Fox CPU through hitlag.
    _, p1_ptr, cpu_ptr, tm4t = _start_pplus_tech(emu, "sonic", "fox")
    cpu_x = TC.read_fighter_full(emu, cpu_ptr)["x"]
    TC.walk_p1_to(emu, p1_ptr, cpu_x - 10.0, face_dir=1.0)
    sonic_sav = TC.state_path("sonic-gatling", prefix="stage4a-pt")
    emu.h.call("pause")
    emu.h.call("save_state", path=sonic_sav)

    got_gatling = None
    for dash_f in (2, 3, 4, 1):
        emu.h.call("load_state", path=sonic_sav)
        emu.h.call("pause")
        TC.step(emu, 1)
        emu.hold(0, stick=RIGHT)
        TC.step(emu, dash_f)
        emu.hold(0, stick=RIGHT, cstick=DOWN)
        saw_hl = False
        for _ in range(12):
            TC.step(emu, 1)
            sf = TC.read_fighter_full(emu, p1_ptr)
            if sf["status"] == 0x26 and sf["hitlag"] > 0:
                saw_hl = True
                if sf["hitlag"] <= 2:
                    emu.hold(0, ["Z"], stick=UP, cstick=NEUTRAL)
                    TC.step(emu, 3)
                    emu.neutral(0)
                    TC.step(emu, 12)
                    break
            elif saw_hl:
                break
        dg = read_tm4t(emu, tm4t, 0)
        if dg["dacusOutcome"] == DACUS_SUCCESS_GATLING and dg["dacusGatling"] == 1 and dg["dacusRawDashFrame"] > 3:
            got_gatling = (dash_f, dg)
            break

    if got_gatling is None:
        dg_last = read_tm4t(emu, tm4t, 0)
        notes.append(f"dacus sonic gatling FAILED: last={dg_last}")
        fails.append(f"sonic gatling did not trigger (last outcome={dg_last['dacusOutcome']}, rawF={dg_last['dacusRawDashFrame']})")
    else:
        dash_f, dg = got_gatling
        notes.append(
            f"dacus sonic gatling (dash_f={dash_f}): outcome={dg['dacusOutcome']} gatling={dg['dacusGatling']} "
            f"rawF={dg['dacusRawDashFrame']} nhF={dg['dacusNonHitlagFrame']} "
            f"vxCarry={dg['dacusVxCarry']:.3f} slide={dg['dacusSlideDistance']:.2f}"
        )
        if dg["dacusNonHitlagFrame"] not in (2, 3):
            fails.append(f"sonic gatling expected nonHitlagFrame in {{2,3}}, got {dg['dacusNonHitlagFrame']}")

    emu.h.call("resume")
    return fails


def sc_breverse_wavebounce(emu, notes):
    fails = []
    _, p1_ptr, _, tm4t = _start_pplus_tech(emu, "fox", "fox")
    TC.walk_p1_to(emu, p1_ptr, -45.0, face_dir=1.0)
    emu.h.call("pause")
    TC.step(emu, 2)

    emu.hold(0, stick=RIGHT)
    TC.step(emu, 4)
    emu.hold(0, ["X"], stick=RIGHT)
    TC.step(emu, 7)
    emu.hold(0, stick=RIGHT)
    TC.step(emu, 5)
    emu.neutral(0)
    air_sav = TC.state_path("fox-brev-air", prefix="stage4a-pt")
    emu.h.call("save_state", path=air_sav)

    def run_variant(mode):
        emu.h.call("load_state", path=air_sav)
        emu.h.call("pause")
        TC.step(emu, 1)
        if mode == "breverse":
            emu.hold(0, ["B"], stick=NEUTRAL)
        else:
            emu.hold(0, ["B"], stick=(84, 128))
        entered = False
        for _ in range(6):
            TC.step(emu, 1)
            sf = TC.read_fighter_full(emu, p1_ptr)
            if sf["status"] == 0x112 and sf["la55"] == 4:
                entered = True
                break
        if not entered:
            return None, "never entered 0x112 with LA-Basic[55]==4"
        emu.neutral(0)
        TC.step(emu, 2)
        if mode == "breverse":
            emu.hold(0, stick=LEFT)
        elif mode == "wavebounce":
            emu.hold(0, stick=RIGHT)
        else:
            emu.neutral(0)
        TC.step(emu, 2)
        emu.neutral(0)
        TC.step(emu, 3)
        return read_tm4t(emu, tm4t, 0), None

    for mode, want_out, want_neg_vx in (
        ("turnaround", BREV_TURNAROUND, False),
        ("breverse", BREV_BREVERSE, True),
        ("wavebounce", BREV_WAVEBOUNCE, True),
    ):
        d, err = run_variant(mode)
        if err is not None:
            fails.append(f"{mode}: {err}")
            continue
        notes.append(
            f"brev {mode}: outcome={d['brevOutcome']} vxBefore={d['brevVxBefore']:+.3f} "
            f"vxAfter={d['brevVxAfter']:+.3f} ratio={d['brevMomentumRatio']:.4f} air={d['brevAirborne']}"
        )
        if d["brevOutcome"] != want_out:
            fails.append(f"{mode}: expected outcome={want_out}, got {d['brevOutcome']}")
        if want_neg_vx:
            if not (d["brevVxBefore"] > 0.3 and d["brevVxAfter"] < -0.3):
                fails.append(f"{mode}: expected +vx -> -vx reversal, got {d['brevVxBefore']:+.3f} -> {d['brevVxAfter']:+.3f}")
            if not (0.85 <= d["brevMomentumRatio"] <= 1.05):
                fails.append(f"{mode}: expected -1.0x ratio (~0.85..1.05, no 0.8x decay), got {d['brevMomentumRatio']:.4f}")
        else:
            if not (d["brevVxBefore"] > 0.3 and d["brevVxAfter"] > 0.3):
                fails.append(f"{mode}: expected preserved +vx, got {d['brevVxBefore']:+.3f} -> {d['brevVxAfter']:+.3f}")

    emu.h.call("resume")
    return fails


def sc_footstool_agt(emu, notes):
    fails = []

    # Part A: Live Mario Footstool on grounded Fox.
    _, p1_ptr, cpu_ptr, tm4t = _start_pplus_tech(emu, "mario", "fox")
    cpu_x = TC.read_fighter_full(emu, cpu_ptr)["x"]
    TC.walk_p1_to(emu, p1_ptr, cpu_x - 8.0, face_dir=1.0)
    emu.h.call("pause")
    TC.step(emu, 2)

    emu.hold(0, ["X"], stick=(196, 128))
    TC.step(emu, 8)
    for _ in range(18):
        p = TC.read_fighter_full(emu, p1_ptr)
        c = TC.read_fighter_full(emu, cpu_ptr)
        dx = c["x"] - p["x"]
        sx = 128 + max(-80, min(80, int(dx * 16)))
        emu.hold(0, stick=(sx, 128))
        TC.step(emu, 1)
        if p["vy"] <= 0.0:
            break
    emu.neutral(0)
    fs_sav = TC.state_path("mario-footstool-apex", prefix="stage4a-pt")
    emu.h.call("save_state", path=fs_sav)

    triggered = False
    fs_trace = []
    for y_thresh in (12.0, 10.0, 14.0, 8.0, 16.0):
        emu.h.call("load_state", path=fs_sav)
        emu.h.call("pause")
        TC.step(emu, 1)
        pressed = False
        fs_trace = []
        for _ in range(28):
            p = TC.read_fighter_full(emu, p1_ptr)
            c = TC.read_fighter_full(emu, cpu_ptr)
            dx = c["x"] - p["x"]
            dy = p["y"] - c["y"]
            sx = 128 + max(-80, min(80, int(dx * 16)))
            if not pressed and p["air"] and dy <= y_thresh and abs(dx) < 8.0:
                emu.hold(0, ["DUP"], stick=(sx, 128))
                pressed = True
            else:
                emu.hold(0, stick=(sx, 128))
            TC.step(emu, 1)
            fs_trace.append((round(dx, 1), round(dy, 1), hex(p["status"]), hex(c["status"]), p["la82"]))
            if read_tm4t(emu, tm4t, 0)["footstoolCount"] >= 1:
                triggered = True
                emu.neutral(0)
                TC.step(emu, 4)
                break
        if triggered:
            break
    emu.neutral(0)

    df = read_tm4t(emu, tm4t, 0)
    notes.append(
        f"footstool mario->fox: triggered={triggered} count={df['footstoolCount']} "
        f"outcome={df['footstoolOutcome']} shortHop={df['footstoolShortHop']} "
        f"tauntLockout={df['footstoolTauntLockout']} trace={fs_trace[:8]}"
    )
    if df["footstoolCount"] < 1 or df["footstoolOutcome"] not in (FS_GROUNDED, FS_AIRBORNE):
        fails.append(f"footstool failed: count={df['footstoolCount']} outcome={df['footstoolOutcome']}")
    if df["footstoolTauntLockout"] < 20:
        fails.append(f"footstool expected LA-Basic[82] >= 20, got {df['footstoolTauntLockout']}")
    emu.h.call("resume")

    # Part B: Live Peach Turnip AGT + LA-Basic[81] landing reset.
    _, p1_ptr, _, tm4t = _start_pplus_tech(emu, "peach", "fox")
    TC.walk_p1_to(emu, p1_ptr, -20.0, face_dir=1.0)
    emu.h.call("pause")
    TC.step(emu, 2)

    emu.hold(0, ["B"], stick=DOWN)
    TC.step(emu, 3)
    emu.neutral(0)
    for _ in range(70):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_WAIT:
            break

    emu.hold(0, ["X"], stick=NEUTRAL)
    TC.step(emu, 11)
    emu.hold(0, ["R"], stick=(210, 210))
    entered_esc = False
    for _ in range(6):
        TC.step(emu, 1)
        if TC.read_fighter_full(emu, p1_ptr)["status"] == TC.ST_ESCAPE_AIR:
            entered_esc = True
            break
    emu.hold(0, ["A"], stick=UP)
    TC.step(emu, 2)
    emu.neutral(0)
    TC.step(emu, 2)
    d_air = read_tm4t(emu, tm4t, 0)

    landed = False
    for _ in range(95):
        TC.step(emu, 1)
        sf = TC.read_fighter_full(emu, p1_ptr)
        if not sf["air"] and sf["status"] in (TC.ST_LANDING, TC.ST_WAIT):
            landed = True
            TC.step(emu, 3)
            break
    d_land = read_tm4t(emu, tm4t, 0)
    notes.append(
        f"agt peach: esc={entered_esc} air(cnt={d_air['agtCount']}, isAir={d_air['agtIsAerial']}, "
        f"throwF={d_air['agtThrowFrame']}, chain={d_air['agtLastChainCount']}, curChain={d_air['agtCurrentChain']}, "
        f"v=({d_air['agtVxCarry']:+.2f},{d_air['agtVyCarry']:+.2f})) "
        f"land(landed={landed}, curChain={d_land['agtCurrentChain']}, resets={d_land['agtChainResetCount']})"
    )
    if d_air["agtCount"] < 1 or d_air["agtIsAerial"] != 1:
        fails.append(f"peach AGT not detected: cnt={d_air['agtCount']} isAir={d_air['agtIsAerial']}")
    if d_air["agtLastChainCount"] != 1 or d_air["agtCurrentChain"] != 1:
        fails.append(f"peach AGT expected LA-Basic[81]==1 mid-air, got last={d_air['agtLastChainCount']} cur={d_air['agtCurrentChain']}")
    if not landed or d_land["agtCurrentChain"] != 0 or d_land["agtChainResetCount"] < 1:
        fails.append(f"peach AGT landing reset failed: landed={landed} cur={d_land['agtCurrentChain']} resets={d_land['agtChainResetCount']}")

    emu.h.call("resume")
    return fails


def sc_floorhug_cc(emu, notes):
    fails = []
    settings, p1_ptr, cpu_ptr, tm4t = _start_pplus_tech(emu, "mario", "fox")
    cpu_x = TC.read_fighter_full(emu, cpu_ptr)["x"]
    TC.walk_p1_to(emu, p1_ptr, cpu_x - 10.5, face_dir=1.0)
    fh_sav = TC.state_path("mario-floorhug", prefix="stage4a-pt")
    emu.h.call("pause")
    emu.h.call("save_state", path=fh_sav)
    inp = PI.PluginInput(emu)

    def run_fox_hit(mario_pct, mario_crouch, mario_cstick_down, fox_move):
        emu.h.call("load_state", path=fh_sav)
        emu.h.call("pause")
        TC.write_u16(emu, settings + TC.SET_PLAYER_PERCENT, int(mario_pct))
        TC.write_u8(emu, settings + TC.SET_LOCK_PLAYER, 1)
        TC.step(emu, 2)
        TC.write_u8(emu, settings + TC.SET_LOCK_PLAYER, 0)
        if mario_crouch:
            emu.hold(0, stick=DOWN, cstick=NEUTRAL)
            TC.step(emu, 10)
        else:
            emu.neutral(0)
            TC.step(emu, 4)

        if fox_move == "utilt":
            fox_steps = PI.frames_to_steps({2: (PI.B_ATTACK, 0.0, 0.55)}, 3)
        elif fox_move == "dtilt":
            fox_steps = PI.frames_to_steps({2: (PI.B_ATTACK, 0.0, -0.55)}, 3)
        else:
            fox_steps = PI.frames_to_steps({2: (PI.B_ATTACK | PI.B_SMASH, 0.0, 1.0), 3: (PI.B_ATTACK | PI.B_SMASH, 0.0, 1.0)}, 4)

        seen_statuses = []

        def track(_i=None):
            sf = TC.read_fighter_full(emu, p1_ptr)
            st = sf["status"]
            if not seen_statuses or seen_statuses[-1] != st:
                seen_statuses.append(st)
            if mario_cstick_down and sf["hitlag"] > 0:
                emu.hold(0, stick=(DOWN if mario_crouch else NEUTRAL), cstick=DOWN)

        try:
            inp.run({1: fox_steps}, read=track, extra=28)
        finally:
            inp.stop()
            emu.neutral(0)
        return read_tm4t(emu, tm4t, 0), seen_statuses

    # 1. Standing Floorhug Cancel.
    d_st, sts_st = run_fox_hit(0, False, True, "utilt")
    notes.append(
        f"floorhug standing: outcome={d_st['fhOutcome']} crouch={d_st['fhWasCrouching']} "
        f"asdiDown={d_st['fhAsdiDown']} fromC={d_st['fhAsdiFromCStick']} "
        f"hsLand={d_st['fhHitstunAtLanding']} saved={d_st['fhHitstunSaved']} "
        f"lf={d_st['fhLandingFrame']:.1f} sts={[hex(s) for s in sts_st[:8]]}"
    )
    if d_st["fhOutcome"] != FH_STANDING_FLOORHUG_CANCEL:
        fails.append(f"standing floorhug expected outcome={FH_STANDING_FLOORHUG_CANCEL}, got {d_st['fhOutcome']} (sts={[hex(s) for s in sts_st]})")
    if d_st["fhWasCrouching"] != 0 or d_st["fhAsdiDown"] != 1 or d_st["fhAsdiFromCStick"] != 1:
        fails.append(f"standing floorhug flags mismatch: crouch={d_st['fhWasCrouching']} asdi={d_st['fhAsdiDown']} fromC={d_st['fhAsdiFromCStick']}")
    if d_st["fhHitstunSaved"] <= 0:
        fails.append(f"standing floorhug expected hitstunSaved > 0, got {d_st['fhHitstunSaved']}")

    # 2. Crouch-Cancel Floorhug Cancel.
    d_cc, sts_cc = run_fox_hit(20, True, True, "dtilt")
    notes.append(
        f"floorhug cc: outcome={d_cc['fhOutcome']} crouch={d_cc['fhWasCrouching']} "
        f"asdiDown={d_cc['fhAsdiDown']} fromC={d_cc['fhAsdiFromCStick']} "
        f"hsLand={d_cc['fhHitstunAtLanding']} saved={d_cc['fhHitstunSaved']} "
        f"sts={[hex(s) for s in sts_cc[:8]]}"
    )
    if d_cc["fhOutcome"] != FH_CC_FLOORHUG_CANCEL:
        fails.append(f"cc floorhug expected outcome={FH_CC_FLOORHUG_CANCEL}, got {d_cc['fhOutcome']} (sts={[hex(s) for s in sts_cc]})")
    if d_cc["fhWasCrouching"] != 1 or d_cc["fhAsdiDown"] != 1 or d_cc["fhHitstunSaved"] <= 0:
        fails.append(f"cc floorhug metrics mismatch: crouch={d_cc['fhWasCrouching']} asdi={d_cc['fhAsdiDown']} saved={d_cc['fhHitstunSaved']}")

    # 3. Broken Tumble.
    d_tb, sts_tb = run_fox_hit(120, True, False, "usmash")
    notes.append(
        f"floorhug broken tumble: outcome={d_tb['fhOutcome']} crouch={d_tb['fhWasCrouching']} "
        f"sts={[hex(s) for s in sts_tb[:8]]}"
    )
    if d_tb["fhOutcome"] != FH_BROKEN_TUMBLE:
        fails.append(f"broken tumble expected outcome={FH_BROKEN_TUMBLE}, got {d_tb['fhOutcome']} (sts={[hex(s) for s in sts_tb]})")

    emu.h.call("resume")
    return fails


def sc_pplus_tech_savestate_reset(emu, notes):
    fails = []
    _, p1_ptr, _, tm4t = _start_pplus_tech(emu, "fox", "fox")
    TC.walk_p1_to(emu, p1_ptr, -40.0, face_dir=1.0)

    emu.press(0, ["DRIGHT"], frames=25, after=15)
    d_saved = read_tm4t(emu, tm4t, 0)

    emu.h.call("pause")
    emu.hold(0, ["X"], stick=RIGHT)
    TC.step(emu, 6)
    emu.hold(0, ["B"], stick=NEUTRAL)
    TC.step(emu, 3)
    emu.neutral(0)
    TC.step(emu, 14)
    d_dirty = read_tm4t(emu, tm4t, 0)
    emu.h.call("resume")

    emu.press(0, ["DLEFT"], frames=15, after=20)
    d_after = read_tm4t(emu, tm4t, 0)
    notes.append(
        f"savestate-reset: saved(rst={d_saved['resetCount']}, brev={d_saved['brevAttempts']}) "
        f"dirty(rst={d_dirty['resetCount']}, brev={d_dirty['brevAttempts']}) "
        f"afterLoad(rst={d_after['resetCount']}, brev={d_after['brevAttempts']}, out={d_after['brevOutcome']})"
    )
    if d_dirty["brevAttempts"] < 1:
        fails.append(f"expected brevAttempts >= 1 before load, got {d_dirty['brevAttempts']}")
    if d_after["resetCount"] <= d_dirty["resetCount"]:
        fails.append(f"expected resetCount to increment on savestate load: {d_dirty['resetCount']} -> {d_after['resetCount']}")
    if d_after["brevAttempts"] != 0 or d_after["brevOutcome"] != 0:
        fails.append(f"expected transient counters reset to 0 after savestate load: attempts={d_after['brevAttempts']} out={d_after['brevOutcome']}")

    return fails


# ==============================================================================
# Suite registry & entry point
# ==============================================================================

CORE_SCENARIOS = [
    ("ledge-core", sc_ledge_core),
    ("ledge-fly", sc_ledge_fly),
    ("wavedash-waveland", sc_wavedash_waveland),
    ("lcancel-core", sc_lcancel_core),
    ("savestate-detach", sc_core_savestate_detach),
]

HOVER_PS_SCENARIOS = [
    ("peach-fc", sc_peach_fc),
    ("mewtwo-hc", sc_mewtwo_hc),
    ("lucas-djc", sc_lucas_djc),
    ("ps-physical-drop", sc_ps_physical_drop),
    ("ps-reflect-lth", sc_ps_reflect_lth),
]

PPLUS_TECH_SCENARIOS = [
    ("rar", sc_rar),
    ("dacus-gatling", sc_dacus_gatling),
    ("breverse-wavebounce", sc_breverse_wavebounce),
    ("footstool-agt", sc_footstool_agt),
    ("floorhug-cc", sc_floorhug_cc),
    ("savestate-reset", sc_pplus_tech_savestate_reset),
]

GROUPS = {
    "core": CORE_SCENARIOS,
    "hover-ps": HOVER_PS_SCENARIOS,
    "pplus-tech": PPLUS_TECH_SCENARIOS,
    "all": CORE_SCENARIOS + HOVER_PS_SCENARIOS + PPLUS_TECH_SCENARIOS,
}

GROUP_LABELS = {
    "core": "test-stage4a-core",
    "hover-ps": "test-stage4a-hover-ps",
    "pplus-tech": "test-stage4a-pplus-tech",
    "all": "test-drill-engines",
}


def cmd_test_drill_engines(rest):
    return TC.run_scenario_suite(
        rest,
        prog="emu.py test-drill-engines",
        label="test-drill-engines",
        scenarios=GROUPS["all"],
        groups=GROUPS,
        default_group="all",
        group_labels=GROUP_LABELS,
        backend=E.headless_backend(),
        exc_types=(CT.ChargeError, LT.LabError, PI.InputError, DrillEnginesError),
        finish_advance=30,
    )
