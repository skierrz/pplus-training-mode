"""Emulator tests of per-fighter mechanics overrides and Olimar Lab Kit
(src/extra/fighter_mechanics.cpp, run through emu.py).

  test-fighter-mechanics REL [--only NAME ...] [--list] [--keep-going]

One boot on Final Destination, switching fighters via nav.start_quick_match.
Verifies live P+ 3.2.1 behavior and work-variable state across all supported
fighters plus Peach Float, G&W Oil Panic, King Dedede's .pac weight table
detach restoration, and the full 7-part Olimar Lab Kit (olimar-lab).
"""
import re
import struct
import sys

sys.dont_write_bytecode = True

import charge_tests as CT  # noqa: E402
import lab_tests as LT  # noqa: E402
import nav  # noqa: E402
import test_common as TC  # noqa: E402

CHARS = TC.CHARS

# main::Settings offsets for CharacterRngSettings (292) & FighterMechanicsSettings (432).
S_GNW_HAMMER = 294
S_FM = TC.SET_FM
S_PEACH_FLOAT = S_FM + 0
S_GNW_BUCKET = S_FM + 1
S_SAMUS_CHARGE = S_FM + 2
S_SAMUS_BEAM = S_FM + 3
S_SAMUS_AIR_BOMBS = S_FM + 4
S_MEWTWO_BALL = S_FM + 5
S_MEWTWO_HOVER = S_FM + 6
S_LUCARIO_AURA = S_FM + 7
S_LUCARIO_SPHERE = S_FM + 8
S_WARIO_WAFT = S_FM + 9
S_DK_PUNCH = S_FM + 10
S_IVYSAUR_SOLAR = S_FM + 11
S_ROB_BOOSTS = S_FM + 12
S_ROB_GYRO = S_FM + 13
S_ROB_BEAM = S_FM + 14
S_LUCAS_OFFENSE = S_FM + 15
S_SQUIRTLE_GUN = S_FM + 16
S_SHEIK_NEEDLES = S_FM + 17
S_DEDEDE_WADDLE = S_FM + 18
S_SNAKE_TRANQ = S_FM + 19
S_SNAKE_CYPHER = S_FM + 20
S_GANON_FLOAT = S_FM + 21
S_NANA_THROW = S_FM + 22
S_OLIMAR_PIKMIN = S_FM + 23
S_OLIMAR_MATURITY = S_FM + 24

# Olimar Lab Kit offsets (aliases preserved for torture_tests.py).
S_OLI_PIKMIN = S_OLIMAR_PIKMIN          # 455 (u8)
S_OLI_MATURITY = S_OLIMAR_MATURITY      # 456 (u8)
S_OLI_PULL_WHISTLE = S_FM + 25          # 457 (u8: bits 0..4 pull pool, bits 5..7 whistle color)
S_OLI_CMAT_MODE = S_FM + 26             # 458 (u16: 5x 2-bit per-color mat + 2-bit dpad mode)
S_OLI_START = S_FM + 28                 # 460 (u16: 4x 3-bit start slots)
S_OLI_PRESETS = S_FM + 30               # 462 (u16: 4x 4-bit dpad presets)
S_WOLF_FLASH = 404                      # StageOptionsSettings::wolfFlashGuide (0 Off, 1 Side-B, 2 Always)
S_KIRBY_COPY_HAT = 408                  # StageOptionsSettings::kirbyCopyHat (0 Default, 1 Opponent)
WF_LOG_RE = re.compile(r"wolf_flash: debug block at ([0-9a-f]{8})")
WF_MAGIC = 0x544D5746                   # "TMWF"

RIGHT, LEFT, UP, DOWN, NEUTRAL = TC.RIGHT, TC.LEFT, TC.UP, TC.DOWN, TC.NEUTRAL

DEDEDE_FOUND_RE = re.compile(
    r"fighter mech: Dedede Waddle weights at ([0-9a-f]{8}) "
    r"\(35\.0/10\.0/4\.0/0\.0, const ([\d.]+)/([\d.]+)/([\d.]+)\): ok"
)
DEDEDE_DETACH_RE = re.compile(
    r"fighter mech: detach Dedede Waddle weights ([0-9a-f]{8}) \(put back 35\.0/10\.0/4\.0/0\.0,"
)
OLIMAR_FOUND_RE = re.compile(
    r"fighter mech: Olimar Pikmin weights at ([0-9a-f]{8}) "
    r"\(gid=0 spd=1\.0 1\.0/1\.0/1\.0/1\.0/1\.0\): ok"
)
OLIMAR_DETACH_RE = re.compile(
    r"fighter mech: detach Olimar Pikmin weights ([0-9a-f]{8}) \(put back 1\.0/1\.0/1\.0/1\.0/1\.0,"
)

MOVE_LEAD_RE = re.compile(r"olimar: moved lead color (\d+) to front \(List0 size (\d+)\)")
SS_SAVED_RE = re.compile(r"savestate: saved")
SS_LOADED_RE = re.compile(r"savestate: loaded")

P_OLIMAR = 21


def set_u8(emu, settings_addr, offset, value, wait=3):
    TC.write_u8(emu, settings_addr + offset, value)
    TC.wait_game_frames(emu, wait)


def set_u16(emu, settings_addr, offset, value, wait=2):
    TC.write_u16(emu, settings_addr + offset, value)
    TC.wait_game_frames(emu, wait)


def clear_fm(emu, settings_addr):
    emu.h.call("write_mem", addr=settings_addr + S_FM, hex="00" * 32)
    TC.write_u8(emu, settings_addr + S_GNW_HAMMER, 0)
    TC.wait_game_frames(emu, 2)


def reset_olimar_settings(emu, settings):
    set_u8(emu, settings, S_OLI_PIKMIN, 0, wait=2)
    set_u8(emu, settings, S_OLI_MATURITY, 0, wait=2)
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 0, wait=2)
    set_u16(emu, settings, S_OLI_START, 0, wait=2)
    set_u16(emu, settings, S_OLI_PRESETS, 0, wait=2)


def common_effect_id(emu, fv):
    """Read active common effect ID from soEffectModuleImpl + 0x74 (-1 if none)."""
    eff = TC.u32(fv._mods(), 0x88)
    if not emu.is_ram(eff):
        return -1
    return TC.s32(emu.read(eff + 0x74, 4), 0)


def read_list0_colors(emu, fv):
    """Walk ftPikmin + 0x1FD08 (soArrayList<wnPikminPikmin*, 10>) in logical order."""
    f = fv._entry()["fighter"]
    if not emu.is_ram(f):
        return []
    mgr = f + 0x1FD08
    vptr = emu.u32(mgr)
    if vptr != 0x80B19960:
        return []
    packed = emu.u32(mgr + 0x04)
    top = (packed >> 22) & 0x1F
    size = (packed >> 12) & 0x1F
    if top == 0x1F or size == 0 or size > 10:
        return []
    units = emu.read(mgr + 0x08, 10 * 12)
    out = []
    idx = top
    seen = set()
    while 0 <= idx < 10 and idx not in seen and len(out) < size:
        seen.add(idx)
        base = idx * 12
        pik = struct.unpack_from(">I", units, base + 4)[0]
        nxt = struct.unpack_from(">b", units, base + 9)[0]
        if emu.is_ram(pik):
            color = TC.s32(emu.read(pik + 0x24FC, 4), 0)
            out.append(color)
        idx = nxt
    return out


def pikmin_color_and_maturity(emu, fv):
    """Return [(color, la8_maturity, la9_timer, vis0), ...] for all active Pikmin articles."""
    mgr = TC.u32(fv._mods(), 0x84)
    if not emu.is_ram(mgr):
        return []
    arr = emu.ptr(mgr + 0x2C)
    if not arr:
        return []
    vt = emu.ptr(arr)
    sz_fn = emu.ptr(vt + 0x14) if vt else 0
    cap_fn = emu.ptr(vt + 0x3C) if vt else 0
    if not sz_fn or not cap_fn:
        return []
    _w0, w1, w2 = struct.unpack(">3I", emu.read(sz_fn, 12))
    word = emu.u32(arr + 0x08)
    if (w1 >> 26) != 21 or (w2 >> 26) != 31:
        return []
    sh, mb, me, sr = (w1 >> 11) & 31, (w1 >> 6) & 31, (w1 >> 1) & 31, (w2 >> 11) & 31
    rot = ((word << sh) | (word >> ((32 - sh) & 31))) & 0xFFFFFFFF
    mask = ((1 << (32 - mb)) - 1) ^ ((1 << (31 - me)) - 1)
    count = (rot & mask) >> sr
    width = 32 - sr
    top = (word >> (32 - width)) & ((1 << width) - 1)
    cap = emu.u32(cap_fn) & 0xFFFF
    if count <= 0 or cap <= 0 or count > 16:
        return []
    out = []
    for i in range(count):
        slot_idx = (top + i) % cap
        art = emu.ptr(arr + 0x0C + 4 * slot_idx)
        if not art:
            continue
        avt = emu.ptr(art)
        if not avt:
            continue
        top_off = TC.s32(emu.read(avt + 4, 4), 0)
        if top_off > 0 or top_off < -0x200:
            continue
        obj = (art + top_off) & 0xFFFFFFFF
        acc = emu.ptr(obj + 0x60)
        enum_ptr = emu.ptr(acc + 0xD8) if acc else 0
        if not enum_ptr:
            continue
        mods = emu.read(enum_ptr, 0xCC)
        wm = TC.u32(mods, 0x64)
        vis = TC.u32(mods, 0x58)
        if not emu.is_ram(wm) or not emu.is_ram(vis):
            continue
        la = emu.ptr(wm + 0x20)
        la_ints = emu.ptr(la + 0x0C) if la else 0
        if not la_ints:
            continue
        color = TC.s32(emu.read(la_ints + 5 * 4, 4), 0)
        la8 = TC.s32(emu.read(la_ints + 8 * 4, 4), 0)
        la9 = TC.s32(emu.read(la_ints + 9 * 4, 4), 0)
        set_data = emu.ptr(vis + 0x24)
        vis0 = struct.unpack(">b", emu.read(set_data, 1))[0] if set_data else -1
        out.append((color, la8, la9, vis0))
    return out


def pikmin_states(emu, fv):
    """Return [(la8_maturity, la9_timer, vis_group0), ...] for all active Pikmin articles."""
    return [(la8, la9, vis0) for _color, la8, la9, vis0 in pikmin_color_and_maturity(emu, fv)]


def state_path(name):
    return TC.state_path(name, prefix="fm")


def _tap_btn(emu, buttons, frames=3, wait=6):
    emu.hold(0, buttons=list(buttons))
    TC.wait_game_frames(emu, frames)
    emu.neutral(0)
    TC.wait_game_frames(emu, wait)


def prepare(emu, char_name, cpu_name="fox"):
    settings, _p1, _cpu = TC.start_match(
        emu,
        char_name,
        cpu_name,
        mark=f"fighter mechanics: {char_name} vs {cpu_name}",
        clear_fm=True,
        wait_frames=30,
    )
    TC.write_u8(emu, settings + S_GNW_HAMMER, 0)
    TC.wait_game_frames(emu, 2)
    p1 = CT.FighterView(emu, 0)
    cpu = CT.FighterView(emu, 1)
    CT.wait_idle(emu, p1, 120)
    return settings, p1, cpu


def fire_two_tap(emu, p1, cpu, hold_statuses=(0x117, 0x118), direct_start_shoot=False, first_stick=NEUTRAL):
    before = cpu.damage()
    if direct_start_shoot:
        emu.hold(0, buttons=["B"], stick=first_stick)
        CT.wait_cond(emu, "SpecialNStart 0x112", lambda: p1.status() == 0x112, timeout=30, step=1)
        emu.neutral(0)
        CT.wait_game_frames(emu, 2)
        emu.hold(0, buttons=["B"])
        CT.wait_game_frames(emu, 3)
        emu.neutral(0)
    else:
        emu.hold(0, buttons=["B"], stick=first_stick)
        CT.wait_game_frames(emu, 3)
        emu.neutral(0)
        CT.wait_game_frames(emu, 2)
        CT.wait_cond(emu, "charge hold", lambda: p1.status() in hold_statuses, timeout=45, step=1)
        emu.hold(0, buttons=["B"])
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
    t0 = nav.game_frame(emu)
    while nav.game_frame(emu) - t0 < 70:
        if cpu.damage() > before + 0.01:
            CT.wait_game_frames(emu, 10)
            break
        emu.advance(2)
    CT.wait_idle(emu, p1, 120)
    return round(cpu.damage() - before, 2)


# ---- scenarios --------------------------------------------------------------


def sc_peach(emu, notes):
    settings, p1, _ = prepare(emu, "peach")
    fails = []
    set_u8(emu, settings, S_PEACH_FLOAT, 1)

    # Full-hop, then enter float (hold X + Down), hold past normal cap? Check
    # LA-Bit[62] stays 0 and RA-Basic[2] stays refilled near 150, then release
    # and re-enter float a SECOND time in the same airtime without landing!
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 14)
    emu.hold(0, buttons=["X"], stick=DOWN)
    CT.wait_cond(emu, "Peach first float (0x11E)", lambda: p1.status() == 0x11E, timeout=40, step=1)
    CT.wait_game_frames(emu, 30)
    st1, used1, rem1 = p1.status(), p1.la_bit(62), p1.ra_int(2)
    # Release jump briefly to fall out of float, then re-enter float midair!
    emu.neutral(0)
    CT.wait_cond(emu, "Peach exit float", lambda: p1.status() != 0x11E, timeout=30, step=1)
    CT.wait_game_frames(emu, 4)
    emu.hold(0, buttons=["X"], stick=DOWN)
    CT.wait_cond(emu, "Peach second midair float (0x11E)", lambda: p1.status() == 0x11E, timeout=40, step=1)
    st2, used2, rem2 = p1.status(), p1.la_bit(62), p1.ra_int(2)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 120)

    if st1 != 0x11E or used1 != 0 or rem1 < 145:
        fails.append(f"first float: status={st1:#x} used={used1} rem={rem1}")
    if st2 != 0x11E or used2 != 0 or rem2 < 145:
        fails.append(f"second midair float: status={st2:#x} used={used2} rem={rem2}")
    notes.append(f"peach float: 1st(st={st1:#x}, used={used1}, rem={rem1}) 2nd(st={st2:#x}, used={used2}, rem={rem2})")
    return fails


def sc_gnw(emu, notes):
    settings, p1, cpu = prepare(emu, "game_and_watch")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=10.0)

    readings = []
    commons = []
    for val in (1, 2, 3, 4):
        set_u8(emu, settings, S_GNW_BUCKET, val)
        readings.append((round(p1.la_float(19), 1), round(p1.la_float(20), 1), p1.la_bit(61)))
        commons.append(common_effect_id(emu, p1))
    if readings != [(0.0, 0.0, 0), (1.0, 12.0, 0), (2.0, 24.0, 0), (3.0, 36.0, 1)]:
        fails.append(f"bucket readings: {readings}")
    if commons != [-1, -1, -1, 26]:
        fails.append(f"bucket common glow: {commons}")

    # Spill full bucket on CPU via Down-B and verify real damage + auto-refill.
    dmg = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=DOWN, hold_f=4, wait_f=70)
    after_cnt = round(p1.la_float(19), 1)
    if dmg < 15.0 or after_cnt != 3.0:
        fails.append(f"bucket spill: dmg={dmg} after_cnt={after_cnt}")

    # Savestate preservation: Default preserves saved full bucket after spill;
    # locked Bucket=2 and Judge=9 re-apply immediately on quick savestate load.
    set_u8(emu, settings, S_GNW_BUCKET, 0)
    CT.dpad_save(emu)
    CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=DOWN, hold_f=4, wait_f=60)
    ss_spent = round(p1.la_float(19), 1)
    CT.dpad_load(emu)
    ss_def = round(p1.la_float(19), 1)
    set_u8(emu, settings, S_GNW_BUCKET, 3)   # 2
    set_u8(emu, settings, S_GNW_HAMMER, 9)   # Judge 9 -> LA-Basic[67] == 8
    CT.dpad_load(emu)
    ss_lock = (round(p1.la_float(19), 1), p1.la_int(67))
    if ss_spent != 0.0 or ss_def != 3.0 or ss_lock != (2.0, 8):
        fails.append(f"gnw savestate: spent={ss_spent} def_load={ss_def} lock_load={ss_lock}")
    notes.append(
        f"gnw bucket: readings={readings} spill_dmg={dmg} refill={after_cnt} "
        f"ss(def={ss_def}, lock={ss_lock})"
    )
    return fails


def sc_samus(emu, notes):
    settings, p1, cpu = prepare(emu, "samus")
    fails = []

    # 1. Beam Mode: Plasma (1) -> LA-Basic[99]=0 vs Ice (2) -> LA-Basic[99]=1.
    # Run first at 0% and save state so both Up-Smashes hit Fox identically.
    CT.place_cpu(emu, p1, cpu, close_dist=7.0)
    beam_sav = state_path("samus-beam")
    emu.h.call("save_state", path=beam_sav)
    set_u8(emu, settings, S_SAMUS_BEAM, 1)
    beam_p = p1.la_int(99)
    dmg_p = CT.fire_and_measure_damage(emu, p1, cpu, buttons=(), c=UP, hold_f=3, wait_f=60)
    emu.h.call("load_state", path=beam_sav)
    CT.wait_game_frames(emu, 2)
    set_u8(emu, settings, S_SAMUS_BEAM, 2)
    beam_i = p1.la_int(99)
    dmg_i = CT.fire_and_measure_damage(emu, p1, cpu, buttons=(), c=UP, hold_f=3, wait_f=60)
    if (beam_p, beam_i) != (0, 1) or dmg_p <= 0.0 or dmg_i <= 0.0 or abs(dmg_p - dmg_i) < 0.5:
        fails.append(f"beam: vars={(beam_p, beam_i)} usmash_dmg={(dmg_p, dmg_i)}")

    # 2. Charge Shot: Empty (1) -> 0, Half (2) -> 4, Full (3) -> 7.
    emu.h.call("load_state", path=beam_sav)
    CT.wait_game_frames(emu, 2)
    set_u8(emu, settings, S_SAMUS_BEAM, 0)
    CT.place_cpu(emu, p1, cpu, close_dist=16.0)
    set_u8(emu, settings, S_SAMUS_CHARGE, 1)
    lvl_e, cm_e = p1.la_int(65), common_effect_id(emu, p1)
    dmg_e = fire_two_tap(emu, p1, cpu, hold_statuses=(0x118,))
    set_u8(emu, settings, S_SAMUS_CHARGE, 2)
    lvl_h, cm_h = p1.la_int(65), common_effect_id(emu, p1)
    dmg_h = fire_two_tap(emu, p1, cpu, hold_statuses=(0x118,))
    set_u8(emu, settings, S_SAMUS_CHARGE, 3)
    lvl_f, cm_f = p1.la_int(65), common_effect_id(emu, p1)
    dmg_f = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=4, wait_f=70)
    if (lvl_e, lvl_h, lvl_f) != (0, 4, 7) or (cm_e, cm_h, cm_f) != (-1, -1, 26) or not (dmg_e < dmg_h < dmg_f):
        fails.append(f"charge: lvls={(lvl_e, lvl_h, lvl_f)} common={(cm_e, cm_h, cm_f)} dmgs={(dmg_e, dmg_h, dmg_f)}")

    # 3. Air Bombs: Unlimited keeps LA-Basic[67] == 0 across 3 midair Down-B drops.
    set_u8(emu, settings, S_SAMUS_AIR_BOMBS, 1)
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 16)
    emu.neutral(0)
    bomb_counts = []
    for _ in range(3):
        emu.hold(0, buttons=["B"], stick=DOWN)
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
        CT.wait_game_frames(emu, 18)
        bomb_counts.append(p1.la_int(67))
    CT.wait_idle(emu, p1, 120)
    if any(c != 0 for c in bomb_counts):
        fails.append(f"air bombs: LA-Basic[67]={bomb_counts}")

    # 4. Savestate preservation: Default preserves saved Full charge after firing;
    # locked Half re-applies on quick savestate load.
    set_u8(emu, settings, S_SAMUS_AIR_BOMBS, 0)
    set_u8(emu, settings, S_SAMUS_CHARGE, 3)  # Full (7)
    set_u8(emu, settings, S_SAMUS_CHARGE, 0)  # Default (leave 7 intact)
    CT.dpad_save(emu)
    CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=4, wait_f=50)
    ss_spent = p1.la_int(65)
    CT.dpad_load(emu)
    ss_def = p1.la_int(65)
    set_u8(emu, settings, S_SAMUS_CHARGE, 2)  # Half (4)
    CT.dpad_load(emu)
    ss_lock = p1.la_int(65)
    if ss_spent != 0 or ss_def != 7 or ss_lock != 4:
        fails.append(f"samus savestate: spent={ss_spent} def={ss_def} lock={ss_lock}")

    notes.append(
        f"samus: charge lvls={(lvl_e, lvl_h, lvl_f)} dmgs={(dmg_e, dmg_h, dmg_f)}; "
        f"beam vars={(beam_p, beam_i)} usmash={(dmg_p, dmg_i)}; air_bombs={bomb_counts}; "
        f"ss(def={ss_def}, lock={ss_lock})"
    )
    return fails


def sc_mewtwo(emu, notes):
    settings, p1, cpu = prepare(emu, "mewtwo")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=16.0)

    # 1. Shadow Ball: Empty (-1), Half (3), Full (6).
    set_u8(emu, settings, S_MEWTWO_BALL, 1)
    lvl_e, cm_e = (p1.la_int(64), p1.la_int(65), p1.la_int(66)), common_effect_id(emu, p1)
    dmg_e = fire_two_tap(emu, p1, cpu)
    set_u8(emu, settings, S_MEWTWO_BALL, 2)
    lvl_h, cm_h = (p1.la_int(64), p1.la_int(65), p1.la_int(66)), common_effect_id(emu, p1)
    dmg_h = fire_two_tap(emu, p1, cpu)
    set_u8(emu, settings, S_MEWTWO_BALL, 3)
    lvl_f, cm_f = (p1.la_int(64), p1.la_int(65), p1.la_int(66)), common_effect_id(emu, p1)
    dmg_f = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=4, wait_f=70)
    if (lvl_e[1], lvl_h[1], lvl_f[1]) != (-1, 3, 6) or (cm_e, cm_h, cm_f) != (-1, -1, 26) or not (dmg_e < dmg_h < dmg_f):
        fails.append(f"shadow ball: lvls={(lvl_e, lvl_h, lvl_f)} common={(cm_e, cm_h, cm_f)} dmgs={(dmg_e, dmg_h, dmg_f)}")

    # 2. Hover: full-hop for height, enter 0x120 (X + Down), return stick to
    # neutral and hold past 80 frames (normal cap is 60f), release Jump out of
    # hover (0x11E / Fall), then re-enter 0x120 a SECOND time midair without
    # landing (proving LA-Bit[115] HasUsedHover is cleared).
    set_u8(emu, settings, S_MEWTWO_HOVER, 1)
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 14)
    emu.neutral(0)
    CT.wait_game_frames(emu, 2)
    emu.hold(0, buttons=["X"], stick=DOWN)
    CT.wait_cond(emu, "Mewtwo 1st hover 0x120", lambda: p1.status() == 0x120, timeout=25, step=1)
    emu.hold(0, buttons=["X"], stick=NEUTRAL)
    CT.wait_game_frames(emu, 80)
    st_hold, flag_hold, rem_hold, used_hold = p1.status(), p1.la_bit(97), p1.ra_int(2), p1.la_bit(115)
    emu.neutral(0)
    CT.wait_cond(emu, "Mewtwo exit 1st hover", lambda: p1.status() != 0x120, timeout=30, step=1)
    st_exit = p1.status()
    CT.wait_game_frames(emu, 4)
    # Re-enter hover midair without touching ground!
    emu.hold(0, buttons=["X"], stick=DOWN)
    CT.wait_cond(emu, "Mewtwo 2nd midair hover 0x120", lambda: p1.status() == 0x120, timeout=30, step=1)
    emu.hold(0, buttons=["X"], stick=NEUTRAL)
    CT.wait_game_frames(emu, 15)
    st2, flag2, rem2, used2 = p1.status(), p1.la_bit(97), p1.ra_int(2), p1.la_bit(115)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 140)
    if st_hold != 0x120 or flag_hold != 1 or rem_hold < 55 or used_hold != 0:
        fails.append(f"hover 1st@80f: st={st_hold:#x} flag={flag_hold} rem={rem_hold} used={used_hold}")
    if st_exit not in (0x11E, 0x0E, 0x16):
        fails.append(f"hover exit: st={st_exit:#x}")
    if st2 != 0x120 or flag2 != 1 or rem2 < 55 or used2 != 0:
        fails.append(f"hover 2nd midair: st={st2:#x} flag={flag2} rem={rem2} used={used2}")

    # 3. Savestate preservation: Default preserves saved Full Shadow Ball; locked Half enforces 3.
    set_u8(emu, settings, S_MEWTWO_HOVER, 0)
    set_u8(emu, settings, S_MEWTWO_BALL, 3)
    set_u8(emu, settings, S_MEWTWO_BALL, 0)
    CT.dpad_save(emu)
    CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=4, wait_f=50)
    ss_spent = p1.la_int(65)
    CT.dpad_load(emu)
    ss_def = p1.la_int(65)
    set_u8(emu, settings, S_MEWTWO_BALL, 2)
    CT.dpad_load(emu)
    ss_lock = p1.la_int(65)
    if ss_spent != -1 or ss_def != 6 or ss_lock != 3:
        fails.append(f"mewtwo savestate: spent={ss_spent} def={ss_def} lock={ss_lock}")

    notes.append(
        f"mewtwo: ball lvls={(lvl_e, lvl_h, lvl_f)} dmgs={(dmg_e, dmg_h, dmg_f)}; "
        f"hover 1st@80f(st={st_hold:#x}, bit97={flag_hold}, rem={rem_hold}, bit115={used_hold}, exit={st_exit:#x}) "
        f"2nd(st={st2:#x}, bit97={flag2}, rem={rem2}, bit115={used2}); ss(def={ss_def}, lock={ss_lock})"
    )
    return fails


def sc_lucario(emu, notes):
    settings, p1, cpu = prepare(emu, "lucario")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=16.0)

    # 1. Aura Charges: 0 / 1 / 2 -> LA-Float[27] 0 / 60 / 120.
    auras = []
    for val in (1, 2, 3):
        set_u8(emu, settings, S_LUCARIO_AURA, val)
        auras.append(round(p1.la_float(27), 1))
    if auras != [0.0, 60.0, 120.0]:
        fails.append(f"aura: {auras}")

    # 2. Aura Sphere: Empty (-1) vs Full (4).
    set_u8(emu, settings, S_LUCARIO_SPHERE, 1)
    lvl_e, cm_e = (p1.la_int(64), p1.la_int(65), p1.la_int(66)), common_effect_id(emu, p1)
    dmg_e = fire_two_tap(emu, p1, cpu, direct_start_shoot=True)
    set_u8(emu, settings, S_LUCARIO_SPHERE, 2)
    lvl_f, cm_f = (p1.la_int(64), p1.la_int(65), p1.la_int(66)), common_effect_id(emu, p1)
    dmg_f = fire_two_tap(emu, p1, cpu, direct_start_shoot=True)
    if lvl_e != (0, -1, -1) or lvl_f != (16, 4, 4) or (cm_e, cm_f) != (-1, 26) or not (dmg_f > dmg_e + 5.0):
        fails.append(f"sphere: lvls={(lvl_e, lvl_f)} common={(cm_e, cm_f)} dmgs={(dmg_e, dmg_f)}")

    # 3. Savestate preservation: Default restores saved Aura=120 + Full Sphere; locked overrides re-apply.
    set_u8(emu, settings, S_LUCARIO_AURA, 3)    # 120.0
    set_u8(emu, settings, S_LUCARIO_SPHERE, 2)  # Full (4)
    set_u8(emu, settings, S_LUCARIO_AURA, 0)
    set_u8(emu, settings, S_LUCARIO_SPHERE, 0)
    CT.dpad_save(emu)
    fire_two_tap(emu, p1, cpu, direct_start_shoot=True)
    CT.dpad_load(emu)
    ss_def = (round(p1.la_float(27), 1), p1.la_int(65))
    set_u8(emu, settings, S_LUCARIO_AURA, 2)    # 60.0
    set_u8(emu, settings, S_LUCARIO_SPHERE, 1)  # Empty (-1)
    CT.dpad_load(emu)
    ss_lock = (round(p1.la_float(27), 1), p1.la_int(65))
    if ss_def != (120.0, 4) or ss_lock != (60.0, -1):
        fails.append(f"lucario savestate: def={ss_def} lock={ss_lock}")

    notes.append(f"lucario: aura={auras}; sphere lvls={(lvl_e, lvl_f)} dmgs={(dmg_e, dmg_f)}; ss(def={ss_def}, lock={ss_lock})")
    return fails


def sc_wario(emu, notes):
    settings, p1, cpu = prepare(emu, "wario")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=10.0)

    readings = []
    commons = []
    dmgs = []
    for val in (1, 2, 3):
        set_u8(emu, settings, S_WARIO_WAFT, val)
        readings.append((p1.la_int(65), p1.la_int(66), p1.la_bit(63)))
        commons.append(common_effect_id(emu, p1))
        CT.place_cpu(emu, p1, cpu, close_dist=10.0)
        dmgs.append(CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=DOWN, hold_f=3, wait_f=70))
    # ft_wario ticks LA-Basic[65] by +1 on the frame after apply before Python reads.
    ok_vars = (
        0 <= readings[0][0] <= 2 and readings[0][1:] == (0, 0)
        and 1800 <= readings[1][0] <= 1802 and readings[1][1:] == (2, 0)
        and readings[2] == (3600, 3, 1)
    )
    if not ok_vars:
        fails.append(f"waft vars: {readings}")
    if commons != [-1, -1, 39]:
        fails.append(f"waft common glow: {commons}")
    if not (dmgs[0] < dmgs[1] < dmgs[2]):
        fails.append(f"waft dmgs: {dmgs}")

    # Savestate preservation: Default preserves saved Half waft after spending; Full re-applies on load.
    set_u8(emu, settings, S_WARIO_WAFT, 2)  # Half (stage 2)
    set_u8(emu, settings, S_WARIO_WAFT, 0)  # Default
    CT.dpad_save(emu)
    CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=DOWN, hold_f=3, wait_f=60)
    ss_spent = p1.la_int(66)
    CT.dpad_load(emu)
    ss_def = p1.la_int(66)
    set_u8(emu, settings, S_WARIO_WAFT, 3)  # Full (stage 3)
    CT.dpad_load(emu)
    ss_lock = (p1.la_int(66), p1.la_bit(63))
    if ss_spent != 0 or ss_def != 2 or ss_lock != (3, 1):
        fails.append(f"wario savestate: spent={ss_spent} def={ss_def} lock={ss_lock}")
    notes.append(f"wario waft: vars={readings} dmgs={dmgs} ss(def={ss_def}, lock={ss_lock})")
    return fails


def sc_dk(emu, notes):
    settings, p1, cpu = prepare(emu, "donkey_kong")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=12.0)

    set_u8(emu, settings, S_DK_PUNCH, 1)
    lvl_e, cm_e = p1.la_int(64), common_effect_id(emu, p1)
    # Tap B to start windup, then tap B to throw uncharged punch.
    dmg_e = fire_two_tap(emu, p1, cpu, hold_statuses=(0x112, 0x117))
    CT.place_cpu(emu, p1, cpu, close_dist=12.0)
    set_u8(emu, settings, S_DK_PUNCH, 2)
    lvl_f, cm_f = p1.la_int(64), common_effect_id(emu, p1)
    dmg_f = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=3, wait_f=60)
    set_u8(emu, settings, S_DK_PUNCH, 1)
    cm_clear = common_effect_id(emu, p1)
    if (lvl_e, lvl_f) != (0, 10) or (cm_e, cm_f, cm_clear) != (-1, 26, -1) or not (dmg_f > dmg_e + 5.0):
        fails.append(f"dk punch: lvls={(lvl_e, lvl_f)} common={(cm_e, cm_f, cm_clear)} dmgs={(dmg_e, dmg_f)}")
    notes.append(f"donkey_kong: lvls={(lvl_e, lvl_f)} dmgs={(dmg_e, dmg_f)}")
    return fails


def sc_ivysaur(emu, notes):
    settings, p1, cpu = prepare(emu, "ivysaur")
    fails = []
    vals = []
    for v in (1, 2, 3):
        set_u8(emu, settings, S_IVYSAUR_SOLAR, v)
        vals.append(round(p1.la_float(27), 1))
    CT.place_cpu(emu, p1, cpu, close_dist=8.0)
    dmg = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=4, wait_f=80)
    if vals != [0.0, 13.0, 26.0] or dmg < 10.0:
        fails.append(f"solarbeam: vals={vals} dmg={dmg}")
    notes.append(f"ivysaur: vals={vals} full_dmg={dmg}")
    return fails


def sc_rob(emu, notes):
    settings, p1, cpu = prepare(emu, "rob")
    fails = []

    # 1. Gyro Charge: Empty (0.0) vs Full (90.0 = FitRobot IC-Float[4047]).
    # Save state BEFORE spawning any Gyro so both shots (and Robo Beam after)
    # start with a clean stage and no lingering Gyro item.
    CT.place_cpu(emu, p1, cpu, close_dist=20.0)
    gyro_sav = state_path("rob-gyro")
    emu.h.call("save_state", path=gyro_sav)
    set_u8(emu, settings, S_ROB_GYRO, 1)
    g_e, cm_e = round(p1.la_float(20), 1), common_effect_id(emu, p1)
    # Empty Gyro enters SpecialLwHold (0x11b); a second B tap fires it uncharged.
    dmg_e = fire_two_tap(emu, p1, cpu, hold_statuses=(0x11B,), first_stick=DOWN)

    emu.h.call("load_state", path=gyro_sav)
    CT.wait_game_frames(emu, 2)
    set_u8(emu, settings, S_ROB_GYRO, 2)
    g_f, cm_f = round(p1.la_float(20), 1), common_effect_id(emu, p1)
    # Full Gyro (>= 90.0) transitions directly from 0x115 to SpecialLwShoot (0x11d) on one Down-B tap.
    dmg_f = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=DOWN, hold_f=3, wait_f=70)
    if not (0.0 <= g_e <= 2.0 and 89.0 <= g_f <= 91.0) or (cm_e, cm_f) != (-1, 26) or not (dmg_f > dmg_e + 0.5):
        fails.append(f"rob gyro: vars={(g_e, g_f)} common={(cm_e, cm_f)} dmgs={(dmg_e, dmg_f)}")

    # 2. Robo Beam: Uncharged (0.0) / Normal (300.0) / Super (900.0).
    # Reload clean state before each shot so CPU never gets knocked off FD ledge.
    beam_vars = []
    beam_dmgs = []
    for v in (1, 2, 3):
        emu.h.call("load_state", path=gyro_sav)
        CT.wait_game_frames(emu, 2)
        set_u8(emu, settings, S_ROB_GYRO, 0)
        set_u8(emu, settings, S_ROB_BEAM, v)
        CT.wait_game_frames(emu, 4)
        beam_vars.append((round(p1.la_float(19), 1), p1.la_int(70)))
        beam_dmgs.append(CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=3, wait_f=55))
    ok_beam = (
        0.0 <= beam_vars[0][0] <= 2.0
        and 300.0 <= beam_vars[1][0] <= 302.0
        and 899.0 <= beam_vars[2][0] <= 901.0
    )
    if not ok_beam or not (beam_dmgs[0] < beam_dmgs[1] < beam_dmgs[2]):
        fails.append(f"rob beam: vars={beam_vars} dmgs={beam_dmgs}")

    # 3. Air Boosts: Unlimited keeps LA-Basic[75]=3 and LA-Bit[111]=0 across 4 air boosts.
    set_u8(emu, settings, S_ROB_BOOSTS, 1)
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 10)
    emu.neutral(0)
    boosts = []
    for _ in range(4):
        emu.hold(0, buttons=["B"], stick=UP)
        CT.wait_game_frames(emu, 5)
        emu.neutral(0)
        CT.wait_game_frames(emu, 14)
        boosts.append((p1.la_int(75), p1.la_bit(111)))
    CT.wait_idle(emu, p1, 140)
    if any(b != (3, 0) for b in boosts):
        fails.append(f"rob boosts: {boosts}")

    # 4. Savestate preservation: Default preserves saved Super Beam & Full Gyro after firing;
    # locked AirBoosts + Normal Beam re-apply on quick savestate load.
    set_u8(emu, settings, S_ROB_BOOSTS, 0)
    set_u8(emu, settings, S_ROB_GYRO, 2)
    set_u8(emu, settings, S_ROB_BEAM, 3)
    set_u8(emu, settings, S_ROB_GYRO, 0)
    set_u8(emu, settings, S_ROB_BEAM, 0)
    CT.dpad_save(emu)
    CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=3, wait_f=45)
    ss_spent = round(p1.la_float(19), 1)
    CT.dpad_load(emu)
    ss_def = (round(p1.la_float(19), 1), round(p1.la_float(20), 1))
    set_u8(emu, settings, S_ROB_BOOSTS, 1)
    set_u8(emu, settings, S_ROB_BEAM, 2)
    CT.dpad_load(emu)
    ss_lock = (p1.la_int(75), round(p1.la_float(19), 1))
    if ss_spent > 100.0 or ss_def[0] < 890.0 or ss_def[1] < 88.0 or ss_lock[0] != 3 or not (298.0 <= ss_lock[1] <= 305.0):
        fails.append(f"rob savestate: spent={ss_spent} def={ss_def} lock={ss_lock}")

    notes.append(
        f"rob: boosts={boosts}; gyro={(g_e, g_f)}/{(dmg_e, dmg_f)}; beam vars={beam_vars} dmgs={beam_dmgs}; "
        f"ss(def={ss_def}, lock={ss_lock})"
    )
    return fails


def sc_lucas(emu, notes):
    settings, p1, cpu = prepare(emu, "lucas")
    fails = []
    # Match start has LA-Basic[53] == 0: verify Lucas Offense Up = Charged bumps
    # LA-Basic[53] from 0 -> 1 so Wait1 does not clear RA-Bit[107]/LA-Float[61],
    # and verify Off (16.0) vs Charged (20.0) F-Smash right from match start.
    CT.place_cpu(emu, p1, cpu, close_dist=10.0)
    CT.dpad_save(emu)

    set_u8(emu, settings, S_LUCAS_OFFENSE, 1)
    off_state = (p1.ra_bit(107), round(p1.la_float(61), 1))
    toward = RIGHT if cpu.posture()["x"] >= p1.posture()["x"] else LEFT
    dmg_off = CT.fire_and_measure_damage(emu, p1, cpu, buttons=(), c=toward, hold_f=3, wait_f=60)

    CT.dpad_load(emu)
    serial_before = p1.la_int(53)
    set_u8(emu, settings, S_LUCAS_OFFENSE, 2)
    serial_after = p1.la_int(53)
    on_state = (p1.ra_bit(107), round(p1.la_float(61), 1))
    toward = RIGHT if cpu.posture()["x"] >= p1.posture()["x"] else LEFT
    dmg_on = CT.fire_and_measure_damage(emu, p1, cpu, buttons=(), c=toward, hold_f=3, wait_f=60)

    if off_state != (0, 0.0) or serial_after < 1 or on_state != (1, 120.0) or not (dmg_on > dmg_off + 1.0):
        fails.append(
            f"lucas offense: serial={serial_before}->{serial_after} "
            f"off={off_state}({dmg_off}) on={on_state}({dmg_on})"
        )

    # Savestate preservation under Default + Off re-apply: save while Charged,
    # switch to Default, spend Offense Up by whiffing F-Smash away from CPU
    # (Subr@0x28544 refunds RA-Bit[107] on hit, whereas a whiff consumes it to 0),
    # then quick-load -> Default preserves (1, 120.0) and Off re-applies (0, 0.0).
    CT.dpad_load(emu)
    set_u8(emu, settings, S_LUCAS_OFFENSE, 2)
    set_u8(emu, settings, S_LUCAS_OFFENSE, 0)
    CT.dpad_save(emu)
    away = LEFT if cpu.posture()["x"] >= p1.posture()["x"] else RIGHT
    CT.run_pad_script(emu, [CT._pad_step(cstick=away, hold=4)])
    CT.wait_cond(emu, "Lucas AttackS4 whiff", lambda: p1.status() in (0x2A, 0x2B, 0x2C), timeout=30, step=1)
    CT.wait_idle(emu, p1, 120)
    ss_spent = p1.ra_bit(107)
    CT.dpad_load(emu)
    ss_def = (p1.ra_bit(107), round(p1.la_float(61), 1))
    set_u8(emu, settings, S_LUCAS_OFFENSE, 1)  # Off
    CT.dpad_load(emu)
    ss_off = (p1.ra_bit(107), round(p1.la_float(61), 1))
    if ss_spent != 0 or ss_def != (1, 120.0) or ss_off != (0, 0.0):
        fails.append(f"lucas savestate: spent={ss_spent} def={ss_def} off={ss_off}")

    notes.append(
        f"lucas: serial={serial_before}->{serial_after} "
        f"off={off_state} fsmash={dmg_off}; charged={on_state} fsmash={dmg_on}; ss(def={ss_def}, off={ss_off})"
    )
    return fails


def sc_squirtle(emu, notes):
    settings, p1, cpu = prepare(emu, "squirtle")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=16.0)

    set_u8(emu, settings, S_SQUIRTLE_GUN, 1)
    v_e, cm_e = p1.la_int(64), common_effect_id(emu, p1)
    set_u8(emu, settings, S_SQUIRTLE_GUN, 2)
    v_f, cm_f = p1.la_int(64), common_effect_id(emu, p1)
    x0 = cpu.posture()["x"]
    emu.hold(0, buttons=["B"])
    CT.wait_game_frames(emu, 4)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 120)
    dx = round(abs(cpu.posture()["x"] - x0), 2)
    if (v_e, v_f) != (0, 60) or (cm_e, cm_f) != (-1, 26) or dx < 10.0:
        fails.append(f"squirtle: vars={(v_e, v_f)} common={(cm_e, cm_f)} push_dx={dx}")
    notes.append(f"squirtle: vars={(v_e, v_f)} push_dx={dx}")
    return fails


def sc_sheik(emu, notes):
    settings, p1, cpu = prepare(emu, "sheik")
    fails = []
    CT.place_cpu(emu, p1, cpu, close_dist=16.0)

    set_u8(emu, settings, S_SHEIK_NEEDLES, 1)
    s0, cm0 = (p1.la_int(64), p1.la_bit(61)), common_effect_id(emu, p1)
    set_u8(emu, settings, S_SHEIK_NEEDLES, 2)
    s6, cm6 = (p1.la_int(64), p1.la_bit(61)), common_effect_id(emu, p1)
    dmg = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), hold_f=3, wait_f=60)
    if s0 != (0, 0) or s6 != (6, 1) or (cm0, cm6) != (-1, 26) or dmg < 10.0:
        fails.append(f"sheik: s0={s0} s6={s6} common={(cm0, cm6)} dmg={dmg}")
    notes.append(f"sheik: s0={s0} s6={s6} 6-needle_dmg={dmg}")
    return fails


def sc_dedede(emu, notes):
    pos = len(emu.log_text())
    settings, p1, cpu = prepare(emu, "king_dedede")
    fails = []

    # Check plugin found & validated FitDedede.pac Waddle weights.
    set_u8(emu, settings, S_DEDEDE_WADDLE, 3)  # Gordo
    found = DEDEDE_FOUND_RE.findall(emu.log_text()[pos:])
    if not found:
        fails.append("Dedede weights table not validated in log")
        notes.append("dedede: weights table NOT found")
        return fails
    w_addr = int(found[-1][0], 16)

    def read_weights():
        return [round(v, 1) for v in struct.unpack(">4f", emu.read(w_addr, 16))]

    w_gordo = read_weights()
    cd_gordo = p1.la_int(65)
    # Throw Side-B Gordo toward CPU and verify real Gordo damage (>= 15).
    CT.place_cpu(emu, p1, cpu, close_dist=20.0)
    toward = RIGHT if cpu.posture()["x"] >= p1.posture()["x"] else LEFT
    dmg_gordo = CT.fire_and_measure_damage(emu, p1, cpu, buttons=("B",), stick=toward, hold_f=4, wait_f=70)
    cd_after = p1.la_int(65)

    set_u8(emu, settings, S_DEDEDE_WADDLE, 2)  # Waddle Doo
    w_doo = read_weights()
    set_u8(emu, settings, S_DEDEDE_WADDLE, 1)  # Waddle Dee
    w_dee = read_weights()
    set_u8(emu, settings, S_DEDEDE_WADDLE, 3)  # Leave patched on Gordo before savestate + exit!
    CT.dpad_save(emu)
    CT.dpad_load(emu)
    w_ss = read_weights()
    cd_ss = p1.la_int(65)

    # Exit match and verify detach restores original bytes (35, 10, 4, 0) in log.
    nav.finish_training(emu)
    detached = DEDEDE_DETACH_RE.findall(emu.log_text()[pos:])
    if w_gordo != [0.0, 0.0, 100.0, 0.0] or w_doo != [0.0, 100.0, 0.0, 0.0] or w_dee != [100.0, 0.0, 0.0, 0.0]:
        fails.append(f"weights: dee={w_dee} doo={w_doo} gordo={w_gordo}")
    if w_ss != [0.0, 0.0, 100.0, 0.0] or cd_ss != 0:
        fails.append(f"dedede savestate: weights={w_ss} cd={cd_ss}")
    if cd_gordo != 0 or cd_after != 0 or dmg_gordo < 12.0:
        fails.append(f"gordo throw: cd=({cd_gordo},{cd_after}) dmg={dmg_gordo}")
    if not detached:
        fails.append("detach did not log restoring Dedede weights")
    notes.append(
        f"dedede: addr={w_addr:#x} dee={w_dee} doo={w_doo} gordo={w_gordo} "
        f"gordo_dmg={dmg_gordo} cd={cd_after} ss_ok={w_ss == [0.0, 0.0, 100.0, 0.0]} detach_restored={bool(detached)}"
    )
    return fails


def sc_snake(emu, notes):
    settings, p1, _ = prepare(emu, "snake")
    fails = []

    # 1. Tranq Ammo: Unlimited keeps LA-Basic[93] == 0 across 4 Neutral-B shots.
    set_u8(emu, settings, S_SNAKE_TRANQ, 1)
    tranq = []
    for _ in range(4):
        emu.hold(0, buttons=["B"])
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 100)
        tranq.append(p1.la_int(93))
    if any(t != 0 for t in tranq):
        fails.append(f"snake tranq: {tranq}")

    # 2. Cypher: Unlimited keeps LA-Float[52] == 0.0 and LA-Bit[61] == 0 across 2 air Cyphers.
    set_u8(emu, settings, S_SNAKE_CYPHER, 1)
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 12)
    emu.neutral(0)
    cypher = []
    for _ in range(2):
        emu.hold(0, buttons=["B"], stick=UP)
        CT.wait_game_frames(emu, 14)
        emu.neutral(0)
        CT.wait_game_frames(emu, 4)
        # Cancel Cypher with A (aerial) or shield/fall.
        emu.hold(0, buttons=["A"])
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
        CT.wait_game_frames(emu, 18)
        cypher.append((round(p1.la_float(52), 1), p1.la_bit(61)))
    CT.wait_idle(emu, p1, 160)
    if any(c != (0.0, 0) for c in cypher):
        fails.append(f"snake cypher: {cypher}")

    notes.append(f"snake: tranq={tranq}; cypher={cypher}")
    return fails


def sc_ganondorf(emu, notes):
    settings, p1, _ = prepare(emu, "ganondorf")
    fails = []
    set_u8(emu, settings, S_GANON_FLOAT, 1)

    # Full-hop, enter Dead Man's Float (Neutral-B in air -> status 0x112),
    # hold for 55 frames (past normal timer cap with LA-Basic[98] pinned at 0),
    # cancel float with double-jump (X), then re-enter Dead Man's Float a SECOND
    # time midair without landing!
    emu.hold(0, buttons=["X"])
    CT.wait_game_frames(emu, 14)
    emu.neutral(0)
    CT.wait_game_frames(emu, 2)
    emu.hold(0, buttons=["B"])
    CT.wait_cond(emu, "Ganon 1st float (0x112)", lambda: p1.status() == 0x112, timeout=40, step=1)
    emu.neutral(0)
    CT.wait_game_frames(emu, 55)
    st1, cnt1 = p1.status(), p1.la_int(98)
    # Double-jump cancels Dead Man's Float out of 0x112 into JumpAerial; then
    # press B midair to re-enter Dead Man's Float without ever touching ground.
    emu.hold(0, buttons=["X"])
    CT.wait_cond(emu, "Ganon exit float via double-jump", lambda: p1.status() != 0x112, timeout=30, step=1)
    emu.neutral(0)
    CT.wait_game_frames(emu, 6)
    emu.hold(0, buttons=["B"])
    CT.wait_cond(emu, "Ganon 2nd midair float (0x112)", lambda: p1.status() == 0x112, timeout=40, step=1)
    st2, cnt2 = p1.status(), p1.la_int(98)
    # Exit float with Nair (A) so Ganon lands cleanly back to Wait.
    emu.hold(0, buttons=["A"])
    CT.wait_game_frames(emu, 4)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 140)

    if st1 != 0x112 or cnt1 > 1 or st2 != 0x112 or cnt2 > 1:
        fails.append(f"ganon float: 1st=({st1:#x},{cnt1}) 2nd=({st2:#x},{cnt2})")
    notes.append(f"ganondorf float: 1st@55f(st={st1:#x}, la98={cnt1}) 2nd(st={st2:#x}, la98={cnt2})")
    return fails


def sc_olimar(emu, notes):
    pos = len(emu.log_text())
    settings, p1, cpu = prepare(emu, "olimar")
    fails = []

    # Validate FitPikmin.pac pullOutParam row-0 discovery.
    set_u8(emu, settings, S_OLIMAR_PIKMIN, 5)  # Purple
    found = OLIMAR_FOUND_RE.findall(emu.log_text()[pos:])
    if not found:
        fails.append("Olimar Pikmin weights table not validated in log")
        notes.append("olimar: weights table NOT found")
        return fails
    w_addr = int(found[-1], 16)

    def read_weights():
        return [round(v, 1) for v in struct.unpack(">5f", emu.read(w_addr, 20))]

    # Save quick lab savestate while Olimar has 3 Pikmin (1 free pluck slot), then
    # reload and pluck all 5 colors (Red=0, Yellow=1, Blue=2, White=3, Purple=4).
    set_u8(emu, settings, S_OLIMAR_PIKMIN, 0)
    w_def = read_weights()
    CT.dpad_save(emu)

    plucked = []
    for choice in (1, 2, 3, 4, 5):
        CT.dpad_load(emu)
        set_u8(emu, settings, S_OLIMAR_PIKMIN, choice)
        emu.hold(0, buttons=["B"])
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 80)
        plucked.append(p1.la_int(64))

    # Consecutive identical plucks: Olimar starts with 3 Pikmin (P+ cap is 4).
    # Walk to the left ledge, throw 1 Pikmin offstage so it dies (leaving 2 Pikmin
    # and 2 open pluck slots), then pluck Purple twice in a row. This verifies
    # 0x80a6b9a0's f30==0 fallback to LA-Basic[64] keeps consecutive plucks locked.
    CT.dpad_load(emu)
    set_u8(emu, settings, S_OLIMAR_PIKMIN, 5)  # Purple (4)
    w_purple = read_weights()
    emu.hold(0, stick=LEFT)
    CT.wait_cond(emu, "Olimar near left ledge", lambda: p1.posture()["x"] < -70.0, timeout=120, step=2)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 60)
    art0 = p1.active_articles()
    emu.hold(0, buttons=["B"], stick=LEFT)
    CT.wait_game_frames(emu, 4)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 60)
    CT.wait_cond(emu, "thrown Pikmin dies offstage", lambda: p1.active_articles() < art0, timeout=240, step=2)
    consec = []
    for _ in range(2):
        emu.hold(0, buttons=["B"])
        CT.wait_game_frames(emu, 4)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 80)
        consec.append((p1.la_int(64), p1.la_int(65)))

    # Olimar Maturity Lock (Default / Leaf / Bud / Flower): verify existing Pikmin
    # lock both LA-Basic[8] & visual group 0, hold growth timer LA-Basic[9] at 0..1
    # (ft_pikmin ticks +1 after plugin apply on Leaf/Bud frames) across time,
    # newly plucked Pikmin immediately lock, gameplay damage scales Leaf < Bud < Flower,
    # and Default resumes normal aging.
    CT.dpad_load(emu)
    set_u8(emu, settings, S_OLIMAR_PIKMIN, 0)
    mat_reads = {}
    for m_val, m_stage in ((1, 0), (2, 1), (3, 2)):
        set_u8(emu, settings, S_OLIMAR_MATURITY, m_val)
        CT.wait_game_frames(emu, 10)
        st = pikmin_states(emu, p1)
        mat_reads[m_stage] = st
        if len(st) < 3 or any(la8 != m_stage or not (0 <= la9 <= 1) or vis0 != m_stage for la8, la9, vis0 in st):
            fails.append(f"olimar maturity stage {m_stage}: {st}")
    # Verify staying locked across 30 frames + newly plucked 4th Pikmin inherits Flower (2).
    CT.wait_game_frames(emu, 30)
    st_hold = pikmin_states(emu, p1)
    emu.hold(0, buttons=["B"])
    CT.wait_game_frames(emu, 4)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 80)
    st_pluck = pikmin_states(emu, p1)
    if len(st_hold) < 3 or any(la8 != 2 or not (0 <= la9 <= 1) or vis0 != 2 for la8, la9, vis0 in st_hold):
        fails.append(f"olimar maturity hold@30f: {st_hold}")
    if len(st_pluck) < 4 or any(la8 != 2 or not (0 <= la9 <= 1) or vis0 != 2 for la8, la9, vis0 in st_pluck):
        fails.append(f"olimar maturity newly plucked: {st_pluck}")
    # Gameplay scaling: F-Smash damage increases strictly from Leaf -> Bud -> Flower.
    CT.dpad_load(emu)
    CT.place_cpu(emu, p1, cpu, close_dist=11.0)
    CT.dpad_save(emu)
    mat_dmgs = []
    for m_val in (1, 2, 3):
        CT.dpad_load(emu)
        set_u8(emu, settings, S_OLIMAR_PIKMIN, 1)  # Red
        set_u8(emu, settings, S_OLIMAR_MATURITY, m_val)
        CT.wait_game_frames(emu, 6)
        toward = RIGHT if cpu.posture()["x"] >= p1.posture()["x"] else LEFT
        mat_dmgs.append(CT.fire_and_measure_damage(emu, p1, cpu, buttons=(), c=toward, hold_f=3, wait_f=60))
    if not (mat_dmgs[0] < mat_dmgs[1] < mat_dmgs[2]):
        fails.append(f"olimar maturity fsmash scaling: leaf/bud/flower={mat_dmgs}")
    # Default resumes normal aging (LA-Basic[9] increments past 10 on Leaf Pikmin).
    CT.dpad_load(emu)
    set_u8(emu, settings, S_OLIMAR_MATURITY, 1)  # reset to Leaf with timer 0
    set_u8(emu, settings, S_OLIMAR_MATURITY, 0)  # back to Default
    CT.wait_game_frames(emu, 30)
    st_age = pikmin_states(emu, p1)
    if len(st_age) < 3 or not all(t >= 10 for _, t, _ in st_age):
        fails.append(f"olimar maturity default aging did not resume: {st_age}")

    # Re-apply Purple before exit so detach restoration is verified.
    set_u8(emu, settings, S_OLIMAR_PIKMIN, 5)
    # Leave patched on Purple and exit Training: detach must restore 1.0/1.0/1.0/1.0/1.0.
    nav.finish_training(emu)
    detached = OLIMAR_DETACH_RE.findall(emu.log_text()[pos:])

    if w_def != [1.0, 1.0, 1.0, 1.0, 1.0] or w_purple != [0.0, 0.0, 0.0, 0.0, 1.0]:
        fails.append(f"olimar weights: def={w_def} purple={w_purple}")
    if plucked != [0, 1, 2, 3, 4]:
        fails.append(f"olimar 5-color pluck: got LA-Basic[64]={plucked}, want [0,1,2,3,4]")
    if consec[-1] != (4, 4):
        fails.append(f"olimar consecutive purple plucks: {consec} (want last (4, 4))")
    if not detached:
        fails.append("detach did not log restoring Olimar Pikmin weights")
    notes.append(
        f"olimar: addr={w_addr:#x} def={w_def} plucked={plucked} consec={consec} "
        f"maturity_pluck4={st_pluck} fsmash_lbf={mat_dmgs} age_timers={[t for _, t, _ in st_age]} "
        f"detach_restored={bool(detached)}"
    )
    return fails


def sc_olimar_lab(emu, notes):
    """End-to-end 7-part verification of the Olimar Lab Kit (Stage & Cast > Olimar)."""
    fails = []
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    if nav.scene(emu)[0] != "scSelctCharacter":
        nav.boot_to_training_css(emu)

    # 1a. Stage & Cast -> Olimar > hidden for Mario vs Fox.
    emu.mark("olimar-lab: 1a mario vs fox menu check")
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["mario"], cpu=CHARS["fox"], seed_rng=True)
    emu.neutral(0)
    TC.wait_game_frames(emu, 35)
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast")
    olimar_hidden = False
    try:
        lab.menu_nav_to("Stage & Cast > Olimar")
    except LT.LabError:
        olimar_hidden = True
    st = lab.read_menu_state()
    mario_page = st["stack"][st["depth"]]
    lab.close_menu()
    if not olimar_hidden or mario_page == P_OLIMAR:
        fails.append(f"mario vs fox reached Olimar on Stage & Cast (hidden={olimar_hidden}, page={mario_page})")
    notes.append(f"olimar-lab 1a mario_vs_fox_stage_cast_page={mario_page} olimar_hidden={olimar_hidden}")
    nav.finish_training(emu)

    # 1b. Stage & Cast -> Olimar > visible & opens P_OLIMAR for Olimar.
    pos_oli = len(emu.log_text())
    emu.mark("olimar-lab: 1b olimar menu check")
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["olimar"], cpu=CHARS["fox"], seed_rng=True)
    emu.neutral(0)
    settings = TC.find_settings(emu)
    emu.h.call("write_mem", addr=settings + TC.SET_CPU_PERCENT, hex="000000")
    TC.write_u8(emu, settings + TC.SET_CPU_OPTIONS, 0)
    TC.write_u8(emu, settings + TC.SET_FRAME_ADVANCE, 0)
    reset_olimar_settings(emu, settings)
    TC.wait_game_frames(emu, 30)
    p1 = CT.FighterView(emu, 0)
    CT.wait_idle(emu, p1, 120)

    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast > Olimar")
    lab.tap(["A"])
    st = lab.read_menu_state()
    oli_page = st["stack"][st["depth"]]
    lab.close_menu()
    if oli_page != P_OLIMAR:
        fails.append(f"olimar menu did not open P_OLIMAR ({P_OLIMAR}): got {oli_page}")
    notes.append(f"olimar-lab 1b olimar_submenu_page={oli_page}")

    found = OLIMAR_FOUND_RE.findall(emu.log_text()[pos_oli:]) or OLIMAR_FOUND_RE.findall(emu.log_text())
    if not found:
        fails.append("Olimar Pikmin weights table not validated in log")
        w_addr = 0
    else:
        w_addr = int(found[-1], 16)

    def read_weights():
        return [round(v, 1) for v in struct.unpack(">5f", emu.read(w_addr, 20))] if w_addr else []

    # 2. Pull Pool Filter (Purple + White only = 0x18, plus all-0 clamp).
    emu.mark("olimar-lab: 2 pull pool filter")
    set_u16(emu, settings, S_OLI_PRESETS, 14, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 2 << 10, wait=2)
    _tap_btn(emu, ["DUP"], frames=3, wait=10)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 0, wait=2)
    TC.dpad_save(emu)

    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x18, wait=2)
    w_pw = read_weights()
    pw_plucks = []
    for _ in range(3):
        _tap_btn(emu, ["B"], frames=4, wait=4)
        CT.wait_idle(emu, p1, 80)
        pw_plucks.append(p1.la_int(64))
    TC.dpad_load(emu)
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x18, wait=2)
    for _ in range(3):
        _tap_btn(emu, ["B"], frames=4, wait=4)
        CT.wait_idle(emu, p1, 80)
        pw_plucks.append(p1.la_int(64))
    if w_pw != [0.0, 0.0, 0.0, 1.0, 1.0] or any(c not in (3, 4) for c in pw_plucks):
        fails.append(f"pull pool P+W: weights={w_pw} plucks={pw_plucks}")

    TC.dpad_load(emu)
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x00, wait=2)
    w_zero_clamped = read_weights()
    cnt_before = len(read_list0_colors(emu, p1))
    _tap_btn(emu, ["B"], frames=4, wait=4)
    CT.wait_idle(emu, p1, 80)
    cnt_after = len(read_list0_colors(emu, p1))
    if w_zero_clamped != [1.0, 1.0, 1.0, 1.0, 1.0] or cnt_after != cnt_before + 1:
        fails.append(f"all-0 pull pool clamp: weights={w_zero_clamped} cnt={cnt_before}->{cnt_after}")
    notes.append(f"olimar-lab 2 pull_pool: pw_w={w_pw} pw_plucks={pw_plucks} zero_clamp={w_zero_clamped} cnt={cnt_before}->{cnt_after}")

    # 3. Per-Color Maturity Locks (Red=Flower, Blue=Leaf, Purple=Bud, Yellow=Default).
    emu.mark("olimar-lab: 3 per-color maturity")
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F, wait=2)
    set_u16(emu, settings, S_OLI_PRESETS, 11, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 2 << 10, wait=2)
    _tap_btn(emu, ["DUP"], frames=3, wait=10)
    cmat = (3 << 0) | (0 << 2) | (1 << 4) | (0 << 6) | (2 << 8)
    set_u16(emu, settings, S_OLI_CMAT_MODE, cmat, wait=2)
    TC.wait_game_frames(emu, 35)
    mat_map = {c: (la8, la9, vis0) for c, la8, la9, vis0 in pikmin_color_and_maturity(emu, p1)}
    ok_mat = (
        0 in mat_map and mat_map[0][0] == 2 and mat_map[0][2] == 2 and 0 <= mat_map[0][1] <= 1
        and 2 in mat_map and mat_map[2][0] == 0 and mat_map[2][2] == 0 and 0 <= mat_map[2][1] <= 1
        and 4 in mat_map and mat_map[4][0] == 1 and mat_map[4][2] == 1 and 0 <= mat_map[4][1] <= 1
        and 1 in mat_map and mat_map[1][1] >= 15
    )
    if not ok_mat:
        fails.append(f"per-color maturity: {mat_map}")
    notes.append(f"olimar-lab 3 per_color_maturity={mat_map}")
    set_u16(emu, settings, S_OLI_CMAT_MODE, 0, wait=2)

    # 4. Starting Lineup (4-slot P+Y+W+R and 2-slot P+Y) on fresh matches.
    emu.mark("olimar-lab: 4 starting lineup")
    start_pywr = 5 | (2 << 3) | (4 << 6) | (1 << 9)
    set_u16(emu, settings, S_OLI_START, start_pywr, wait=2)
    nav.finish_training(emu)
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["olimar"], cpu=CHARS["fox"], seed_rng=True)
    emu.neutral(0)
    TC.wait_game_frames(emu, 40)
    p1 = CT.FighterView(emu, 0)
    CT.wait_idle(emu, p1, 120)
    start_list = read_list0_colors(emu, p1)
    if start_list != [4, 1, 3, 0]:
        fails.append(f"starting lineup 4-slot: got {start_list}, want [4, 1, 3, 0]")
    start_py2 = 5 | (2 << 3) | (6 << 6) | (6 << 9)
    set_u16(emu, settings, S_OLI_START, start_py2, wait=2)
    nav.finish_training(emu)
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["olimar"], cpu=CHARS["fox"], seed_rng=True)
    emu.neutral(0)
    TC.wait_game_frames(emu, 40)
    p1 = CT.FighterView(emu, 0)
    CT.wait_idle(emu, p1, 120)
    start_list_2 = read_list0_colors(emu, p1)
    if start_list_2 != [4, 1]:
        fails.append(f"starting lineup 2-slot: got {start_list_2}, want [4, 1]")
    notes.append(f"olimar-lab 4 start_lineup_pywr={start_list} start_lineup_py2={start_list_2}")
    set_u16(emu, settings, S_OLI_START, 0, wait=2)

    # 5. Live B + D-Pad Pluck (frame-0 safe, zero savestate/taunt collisions).
    emu.mark("olimar-lab: 5 live B+D-Pad pluck")
    set_u16(emu, settings, S_OLI_PRESETS, 14, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 2 << 10, wait=2)
    _tap_btn(emu, ["DUP"], frames=3, wait=10)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 0, wait=2)
    TC.dpad_save(emu)

    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 1 << 10, wait=2)
    pos_ss = len(emu.log_text())
    pluck_results = []
    for btns, hold_f in ((["B", "DUP"], 5), (["B", "DLEFT"], 5), (["B", "DRIGHT"], 15)):
        emu.hold(0, buttons=btns)
        TC.wait_game_frames(emu, hold_f)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 80)
        pluck_results.append(p1.la_int(64))

    ss_log_1 = emu.log_text()[pos_ss:]
    if SS_SAVED_RE.search(ss_log_1) or SS_LOADED_RE.search(ss_log_1):
        fails.append("B+D-Pad Pluck triggered savestate save/load!")
    set_u16(emu, settings, S_OLI_CMAT_MODE, 0, wait=2)
    TC.dpad_load(emu)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 1 << 10, wait=2)
    pos_ss2 = len(emu.log_text())
    for btns, hold_f in ((["B", "DDOWN"], 5), (["B"], 5)):
        emu.hold(0, buttons=btns)
        TC.wait_game_frames(emu, hold_f)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 80)
        pluck_results.append(p1.la_int(64))
    ss_log_2 = emu.log_text()[pos_ss2:]
    if SS_SAVED_RE.search(ss_log_2) or SS_LOADED_RE.search(ss_log_2):
        fails.append("B+D-Pad Pluck (Down/bare) triggered savestate!")
    if pluck_results != [1, 2, 3, 4, 0]:
        fails.append(f"B+D-Pad Pluck colors: got {pluck_results}, want [1, 2, 3, 4, 0]")
    notes.append(f"olimar-lab 5 b_dpad_pluck={pluck_results} zero_ss_collision=True")

    # 6. Down-B Whistle Lead for White (4) and Yellow (2) (+ Magus antenna sync).
    emu.mark("olimar-lab: 6 whistle lead")
    set_u16(emu, settings, S_OLI_PRESETS, 10, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 2 << 10, wait=2)
    _tap_btn(emu, ["DUP"], frames=3, wait=10)
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F | (4 << 5), wait=2)
    emu.hold(0, buttons=["B"], stick=DOWN)
    TC.wait_game_frames(emu, 6)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 80)
    TC.wait_game_frames(emu, 6)
    lead_after_white = read_list0_colors(emu, p1)
    ant_after_white = p1.la_int(93)
    if not lead_after_white or lead_after_white[0] != 3 or ant_after_white != 3:
        fails.append(f"Down-B Whistle Lead (White): list0={lead_after_white} ant={ant_after_white}")

    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F | (2 << 5), wait=2)
    emu.hold(0, buttons=["B"], stick=DOWN)
    TC.wait_game_frames(emu, 6)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 80)
    TC.wait_game_frames(emu, 6)
    lead_after_whistle = read_list0_colors(emu, p1)
    ant_after_whistle = p1.la_int(93)
    if not lead_after_whistle or lead_after_whistle[0] != 1 or ant_after_whistle != 1:
        fails.append(f"Down-B Whistle Lead (Yellow): list0={lead_after_whistle} ant={ant_after_whistle}")
    notes.append(f"olimar-lab 6 whistle_white={lead_after_white}(ant={ant_after_white}) whistle_yellow={lead_after_whistle}(ant={ant_after_whistle})")

    # 7. Instant D-Pad Lineup Presets + SpecialHi gate & pending latch + 12 rapid swaps.
    emu.mark("olimar-lab: 7 dpad presets, state gate, rapid swaps")
    presets_word = 6 | (13 << 4) | (10 << 8) | (14 << 12)
    set_u16(emu, settings, S_OLI_PRESETS, presets_word, wait=2)
    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x1F, wait=2)
    set_u16(emu, settings, S_OLI_CMAT_MODE, 2 << 10, wait=2)
    pos_pr = len(emu.log_text())

    _tap_btn(emu, ["DUP"], frames=3, wait=8)
    p_up = read_list0_colors(emu, p1)
    _tap_btn(emu, ["DDOWN"], frames=3, wait=8)
    p_dn = read_list0_colors(emu, p1)
    _tap_btn(emu, ["DLEFT"], frames=3, wait=8)
    p_lt = read_list0_colors(emu, p1)
    _tap_btn(emu, ["DRIGHT"], frames=15, wait=8)
    p_rt = read_list0_colors(emu, p1)

    pr_log = emu.log_text()[pos_pr:]
    if SS_SAVED_RE.search(pr_log) or SS_LOADED_RE.search(pr_log):
        fails.append("Lineup Presets triggered savestate save/load!")
    if p_up != [1, 1, 4, 4] or p_dn != [4, 3] or p_lt != [4, 1, 3, 0] or p_rt != [4]:
        fails.append(f"dpad presets: up={p_up} dn={p_dn} lt={p_lt} rt={p_rt}")

    emu.hold(0, buttons=["X"])
    TC.wait_game_frames(emu, 6)
    emu.neutral(0)
    TC.wait_game_frames(emu, 6)
    emu.hold(0, buttons=["B"], stick=UP)
    upb_statuses = []
    for _ in range(12):
        TC.wait_game_frames(emu, 1)
        upb_statuses.append(p1.status())
    emu.hold(0, buttons=["DUP"])
    TC.wait_game_frames(emu, 3)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 180)

    _tap_btn(emu, ["DRIGHT"], frames=3, wait=8)
    emu.hold(0, buttons=["A"])
    TC.wait_game_frames(emu, 3)
    emu.hold(0, buttons=["DUP"])
    TC.wait_game_frames(emu, 3)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 60)
    latch_list = read_list0_colors(emu, p1)
    if latch_list != [1, 1, 4, 4]:
        fails.append(f"pending latch after jab: got {latch_list}, want [1, 1, 4, 4]")

    rapid_seq = [
        ("DUP", [1, 1, 4, 4]),
        ("DDOWN", [4, 3]),
        ("DLEFT", [4, 1, 3, 0]),
        ("DRIGHT", [4]),
    ] * 3
    rapid_ok = True
    for btn, want in rapid_seq:
        _tap_btn(emu, [btn], frames=2, wait=5)
        got = read_list0_colors(emu, p1)
        art_n = p1.active_articles()
        if got != want or art_n != len(want):
            fails.append(f"rapid swap {btn}: list0={got} art={art_n} want={want}")
            rapid_ok = False
            break
    notes.append(
        f"olimar-lab 7 presets=(up={p_up},dn={p_dn},lt={p_lt},rt={p_rt}) upb_sts={[hex(x) for x in upb_statuses]} "
        f"latch={latch_list} rapid12_ok={rapid_ok}"
    )

    set_u8(emu, settings, S_OLI_PULL_WHISTLE, 0x18, wait=2)
    pos_exit = len(emu.log_text())
    nav.finish_training(emu)
    exit_log = emu.log_text()[pos_exit:]
    detached = bool(OLIMAR_DETACH_RE.search(exit_log))
    baseline_ok = "back to baseline: yes" in exit_log
    if not detached:
        fails.append("detach did not log restoring Olimar weights")
    if not baseline_ok:
        fails.append("exit did not report back to baseline: yes")
    notes.append(f"olimar-lab exit: detach_restored={detached} back_to_baseline={baseline_ok}")
    return fails


def sc_wolf_flash(emu, notes):
    """Live P+ 3.2.1 Wolf Flash (SpecialS) 3D guide test + exact displacement verification."""
    fails = []
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    if nav.scene(emu)[0] != "scSelctCharacter":
        nav.boot_to_training_css(emu)

    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["wolf"], cpu=CHARS["fox"], seed_rng=True)
    emu.neutral(0)
    settings = TC.find_settings(emu)
    emu.h.call("write_mem", addr=settings + TC.SET_CPU_PERCENT, hex="000000")
    TC.write_u8(emu, settings + TC.SET_CPU_OPTIONS, 0)
    TC.write_u8(emu, settings + TC.SET_FRAME_ADVANCE, 0)
    TC.wait_game_frames(emu, 35)

    found = WF_LOG_RE.findall(emu.log_text())
    if not found:
        fails.append("wolf_flash: no debug block line in log")
        return fails
    wf_addr = int(found[-1], 16)

    def read_wf():
        raw = emu.read(wf_addr, 0x34)
        v = struct.unpack(">3I4B3I6f", raw)
        return {
            "magic": v[0], "version": v[1], "frame": v[2],
            "mode": v[3], "activeWolves": v[4], "lastAngle": v[5], "lastPhase": v[6],
            "drawCalls": v[7], "flashesCompleted": v[8], "sweetHits": v[9],
            "startX": v[10], "startY": v[11], "endX": v[12], "endY": v[13],
            "dx": v[14], "dy": v[15],
        }

    p1 = CT.FighterView(emu, 0)
    CT.wait_idle(emu, p1, 120)
    # 1. Mode 2 (Always): captures live 3-angle pre-aim preview before Side-B.
    set_u8(emu, settings, S_WOLF_FLASH, 2, wait=4)
    emu.screenshot("wolf-flash-always")
    wf0 = read_wf()
    if wf0["magic"] != WF_MAGIC or wf0["activeWolves"] < 1 or wf0["drawCalls"] < 1:
        fails.append(f"Always mode did not draw: {wf0}")

    TC.dpad_save(emu)

    # 2. Measure all 3 discrete P+ 3.2.1 Side-B angles (Neutral, Up, Down).
    meas = {}
    for label, stick_dir, want_angle, shot_tag in (
        ("neutral", NEUTRAL, 1, "wolf-flash-neutral"),
        ("up", UP, 0, "wolf-flash-up"),
        ("down", DOWN, 2, None),
    ):
        TC.dpad_load(emu)
        set_u8(emu, settings, S_WOLF_FLASH, 1, wait=2)
        # Start Side-B facing right, then hold desired stick Y through startup -> dash.
        emu.press(0, buttons=["B"], stick=RIGHT, frames=3)
        emu.press(0, buttons=[], stick=stick_dir, frames=12)
        if shot_tag:
            emu.screenshot(shot_tag + "-startup")
        emu.press(0, buttons=[], stick=stick_dir, frames=14)
        if shot_tag == "wolf-flash-neutral":
            emu.screenshot("wolf-flash-ghost")
        emu.neutral(0)
        TC.wait_game_frames(emu, 10)
        w = read_wf()
        meas[label] = (w["lastAngle"], round(w["dx"], 2), round(w["dy"], 2), w["flashesCompleted"], w["drawCalls"])
        if w["lastAngle"] != want_angle or w["flashesCompleted"] < 1:
            fails.append(f"wolf flash {label}: got angle={w['lastAngle']} want={want_angle} flashes={w['flashesCompleted']} dx={w['dx']:.2f} dy={w['dy']:.2f}")

    # Verify ordering: Up < Neutral < Down in |dx| and Up > Neutral > Down in dy.
    if not (abs(meas["up"][1]) < abs(meas["neutral"][1]) < abs(meas["down"][1])):
        fails.append(f"wolf flash dx ordering wrong: {meas}")
    if not (meas["up"][2] > meas["neutral"][2] > meas["down"][2]):
        fails.append(f"wolf flash dy ordering wrong: {meas}")

    set_u8(emu, settings, S_WOLF_FLASH, 0, wait=2)
    notes.append(f"wolf-flash: always_draws={wf0['drawCalls']} meas={meas}")
    return fails


def read_olimar_pikmin_state(emu, fv):
    """Return [{ptr, list, color, x, y, lr, status, air}, ...] across PikminManager lists 0..2."""
    f = fv._entry()["fighter"]
    if not emu.is_ram(f):
        return []
    mgr = f + 0x1FD08
    if emu.u32(mgr) != 0x80B19960:
        return []
    out = []
    seen_ptrs = set()
    for list_idx, off in ((0, 0x00), (1, 0x80), (2, 0x100)):
        packed = emu.u32(mgr + off + 0x04)
        top = (packed >> 22) & 0x1F
        size = (packed >> 12) & 0x1F
        if top == 0x1F or size == 0 or size > 10:
            continue
        units = emu.read(mgr + off + 0x08, 10 * 12)
        idx = top
        seen_idx = set()
        while 0 <= idx < 10 and idx not in seen_idx and len(seen_idx) < size:
            seen_idx.add(idx)
            base = idx * 12
            pik = struct.unpack_from(">I", units, base + 4)[0]
            nxt = struct.unpack_from(">b", units, base + 9)[0]
            if emu.is_ram(pik) and pik not in seen_ptrs:
                seen_ptrs.add(pik)
                acc = emu.ptr(pik + 0x60)
                enum_ptr = emu.ptr(acc + 0xD8) if acc else 0
                if enum_ptr:
                    mods = emu.read(enum_ptr, 0x78)
                    posture = TC.u32(mods, 0x0C)
                    sit = TC.u32(mods, 0x14)
                    st_mod = TC.u32(mods, 0x70)
                    if emu.is_ram(posture) and emu.is_ram(sit) and emu.is_ram(st_mod):
                        px, py = struct.unpack(">2f", emu.read(posture + 0x0C, 8))
                        plr = struct.unpack(">f", emu.read(posture + 0x40, 4))[0]
                        out.append({
                            "ptr": pik, "list": list_idx,
                            "color": TC.s32(emu.read(pik + 0x24FC, 4), 0),
                            "x": px, "y": py, "lr": plr,
                            "air": emu.u32(sit + 0x2C) == 2,
                            "status": TC.s32(emu.read(st_mod + 0x34, 4), 0),
                        })
            idx = nxt
    return out


def sc_olimar_warp(emu, notes):
    """Verify Training Lab Place CPU (real D-Pad Down) and Move CPU drag warp CPU Olimar's Pikmin cleanly."""
    fails = []
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    if nav.scene(emu)[0] != "scSelctCharacter":
        nav.boot_to_training_css(emu)

    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["fox"], cpu=CHARS["olimar"], seed_rng=True)
    emu.neutral(0)
    settings = TC.find_settings(emu)
    emu.h.call("write_mem", addr=settings + TC.SET_CPU_PERCENT, hex="000000")
    TC.write_u8(emu, settings + TC.SET_CPU_OPTIONS, 0)
    TC.write_u8(emu, settings + TC.SET_FRAME_ADVANCE, 0)
    TC.wait_game_frames(emu, 30)

    p1 = CT.FighterView(emu, 0)
    cpu = CT.FighterView(emu, 1)
    CT.wait_idle(emu, p1, 120)
    piks0 = read_olimar_pikmin_state(emu, cpu)
    base_count = len(piks0)
    if base_count < 3:
        fails.append(f"CPU Olimar started with only {base_count} Pikmin")
        return fails

    def move_p1_to(target_x, max_frames=90):
        for _ in range(max_frames):
            x = p1.posture()["x"]
            if abs(x - target_x) < 6.0:
                break
            emu.hold(0, stick=RIGHT if target_x > x else LEFT)
            TC.wait_game_frames(emu, 1)
        emu.neutral(0)
        CT.wait_idle(emu, p1, 60)

    # 1. Place CPU via real D-Pad Down on the far right, then check immediate + 45f follow stability.
    move_p1_to(48.0)
    emu.press(0, buttons=["DDOWN"], frames=3)
    emu.neutral(0)
    TC.wait_game_frames(emu, 3)
    cx_r0 = cpu.posture()["x"]
    piks_r0 = read_olimar_pikmin_state(emu, cpu)
    TC.wait_game_frames(emu, 45)
    cx_r45 = cpu.posture()["x"]
    piks_r45 = read_olimar_pikmin_state(emu, cpu)
    r_ok = (cx_r0 > 20.0 and len(piks_r0) == base_count and len(piks_r45) == base_count
            and all(abs(p["x"] - cx_r0) < 35.0 and p["x"] > 0.0 and p["y"] >= -5.0 for p in piks_r0)
            and all(abs(p["x"] - cx_r45) < 35.0 and p["x"] > 0.0 and p["y"] >= -5.0 for p in piks_r45))
    if not r_ok:
        fails.append(
            f"Place CPU right: cpu={cx_r0:.1f}->{cx_r45:.1f} "
            f"p0={[round(p['x'], 1) for p in piks_r0]} p45={[round(p['x'], 1) for p in piks_r45]}"
        )

    # 2. Place CPU via real D-Pad Down on the far left (cross-stage teleport).
    move_p1_to(-48.0)
    emu.press(0, buttons=["DDOWN"], frames=3)
    emu.neutral(0)
    TC.wait_game_frames(emu, 3)
    cx_l0 = cpu.posture()["x"]
    piks_l0 = read_olimar_pikmin_state(emu, cpu)
    TC.wait_game_frames(emu, 45)
    cx_l45 = cpu.posture()["x"]
    piks_l45 = read_olimar_pikmin_state(emu, cpu)
    l_ok = (cx_l0 < -20.0 and len(piks_l0) == base_count and len(piks_l45) == base_count
            and all(abs(p["x"] - cx_l0) < 35.0 and p["x"] < 0.0 and p["y"] >= -5.0 for p in piks_l0)
            and all(abs(p["x"] - cx_l45) < 35.0 and p["x"] < 0.0 and p["y"] >= -5.0 for p in piks_l45))
    if not l_ok:
        fails.append(
            f"Place CPU left: cpu={cx_l0:.1f}->{cx_l45:.1f} "
            f"p0={[round(p['x'], 1) for p in piks_l0]} p45={[round(p['x'], 1) for p in piks_l45]}"
        )

    # 3. Move CPU drag across center (exercises main::extraWarpOlimarPikmin -> backendHook op 26).
    TC.write_u8(emu, settings + TC.SET_CPU_OPTIONS, 1)
    TC.wait_game_frames(emu, 2)
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    lab.menu_nav_to("CPU > Move CPU")
    lab.tap(["A"])
    lab.close_menu()
    TC.wait_game_frames(emu, 4)
    # Drag CPU Olimar across stage center to the right and slightly up, then release Move CPU.
    emu.hold(0, stick=(240, 175))
    TC.wait_game_frames(emu, 65)
    emu.neutral(0)
    cp_drag = cpu.posture()
    cx_drag, cy_drag = cp_drag["x"], cp_drag["y"]
    piks_drag = read_olimar_pikmin_state(emu, cpu)
    # Toggle Move CPU off via A on the same row.
    lab.open_menu()
    lab.menu_nav_to("CPU > Move CPU")
    lab.tap(["A"])
    lab.close_menu()
    TC.wait_game_frames(emu, 50)
    cx_land = cpu.posture()["x"]
    piks_land = read_olimar_pikmin_state(emu, cpu)
    TC.write_u8(emu, settings + TC.SET_CPU_OPTIONS, 0)
    TC.wait_game_frames(emu, 2)
    drag_ok = (cx_drag > 10.0 and len(piks_drag) == base_count and len(piks_land) == base_count
               and all(abs(p["x"] - cx_drag) < 15.0 and abs(p["y"] - cy_drag) < 15.0 for p in piks_drag)
               and all(abs(p["x"] - cx_land) < 35.0 and p["x"] > 0.0 and p["y"] >= -5.0 for p in piks_land))
    if not drag_ok:
        fails.append(
            f"Move CPU drag: drag=({cx_drag:.1f},{cy_drag:.1f}) pdrag={[(round(p['x'],1),round(p['y'],1)) for p in piks_drag]} "
            f"land={cx_land:.1f} pland={[round(p['x'], 1) for p in piks_land]}"
        )

    notes.append(
        f"olimar-warp: count={base_count} placeR={cx_r45:.1f}->{[round(p['x'], 1) for p in piks_r45]} "
        f"placeL={cx_l45:.1f}->{[round(p['x'], 1) for p in piks_l45]} "
        f"moveDrag=({cx_drag:.1f},{cy_drag:.1f})->land={cx_land:.1f}:{[round(p['x'], 1) for p in piks_land]}"
    )
    return fails


def sc_olimar_combo_lab(emu, notes):
    """Verify Olimar lineup + per-slot flower stages in Combo Lab (extra_scen)."""
    fails = []

    def try_nav_olimar(lab):
        try:
            lab.menu_nav_to("Setup > Olimar")
            return True
        except LT.LabError:
            return False

    def visible_row_names(lab, page_id):
        mdef = lab.read_menu_def()
        pg = lab.read_page(page_id, mdef)
        names = []
        for opt in pg["options"]:
            nm = opt["name"]
            if nm:
                names.append(nm)
        return names

    def read_list0_stages(fv):
        """Return [(color, la8, la9, vis0), ...] in exact List 0 logical order."""
        f = fv._entry()["fighter"]
        if not emu.is_ram(f):
            return []
        mgr = f + 0x1FD08
        if emu.u32(mgr) != 0x80B19960:
            return []
        packed = emu.u32(mgr + 0x04)
        top = (packed >> 22) & 0x1F
        size = (packed >> 12) & 0x1F
        if top == 0x1F or size == 0 or size > 10:
            return []
        units = emu.read(mgr + 0x08, 10 * 12)
        out = []
        idx = top
        seen = set()
        while 0 <= idx < 10 and idx not in seen and len(out) < size:
            seen.add(idx)
            base = idx * 12
            pik = struct.unpack_from(">I", units, base + 4)[0]
            nxt = struct.unpack_from(">b", units, base + 9)[0]
            if emu.is_ram(pik):
                acc = emu.ptr(pik + 0x60)
                enum_ptr = emu.ptr(acc + 0xD8) if acc else 0
                if enum_ptr:
                    mods = emu.read(enum_ptr, 0xCC)
                    wm = TC.u32(mods, 0x64)
                    vis = TC.u32(mods, 0x58)
                    la = emu.ptr(wm + 0x20) if emu.is_ram(wm) else 0
                    la_ints = emu.ptr(la + 0x0C) if la else 0
                    set_data = emu.ptr(vis + 0x24) if emu.is_ram(vis) else 0
                    if la_ints:
                        color = TC.s32(emu.read(la_ints + 5 * 4, 4), 0)
                        la8 = TC.s32(emu.read(la_ints + 8 * 4, 4), 0)
                        la9 = TC.s32(emu.read(la_ints + 9 * 4, 4), 0)
                        vis0 = struct.unpack(">b", emu.read(set_data, 1))[0] if set_data else -1
                        out.append((color, la8, la9, vis0))
            idx = nxt
        return out

    def check_stages(tag, p1):
        colors = read_list0_colors(emu, p1)
        mats = read_list0_stages(p1)
        if colors != [4, 4, 1]:
            fails.append(f"{tag}: list0 colors={colors}, want [4, 4, 1]")
        got_ordered = [(c, la8, vis0) for c, la8, _la9, vis0 in mats]
        want_ordered = [(4, 2, 2), (4, 0, 0), (1, 1, 1)]
        if got_ordered != want_ordered:
            fails.append(f"{tag}: ordered stages={mats}, want (color,la8,vis0)={want_ordered}")
        bad_timers = [(c, la8, la9) for c, la8, la9, _v in mats if la9 > 1]
        if bad_timers:
            fails.append(f"{tag}: grow timers not frozen={bad_timers}")
        notes.append(f"olimar-combo-lab {tag}: colors={colors} mats={mats}")

    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)

    # 1. Mario vs Fox in Combo Lab (extra_scen): Olimar > hidden on Tab 0.
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["mario"], cpu=CHARS["fox"],
                          seed_rng=True, pending_scenario=1)
    emu.neutral(0)
    TC.wait_game_frames(emu, 25)
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    mario_has_oli = try_nav_olimar(lab)
    lab.close_menu()
    if mario_has_oli:
        fails.append("Combo Lab Mario vs Fox exposed Olimar > on Tab 0")
    nav.finish_training(emu)

    # 2. Olimar vs Fox in Techchase (pending_scenario=2, extra_scen): Olimar > hidden.
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["olimar"], cpu=CHARS["fox"],
                          seed_rng=True, pending_scenario=2)
    emu.neutral(0)
    TC.wait_game_frames(emu, 25)
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    tc_has_oli = try_nav_olimar(lab)
    lab.close_menu()
    if tc_has_oli:
        fails.append("Techchase Olimar vs Fox exposed Olimar > on Tab 0")
    nav.finish_training(emu)

    # 3. Olimar vs Fox in Combo Lab (extra_scen): open Olimar > via real controller,
    # configure duplicate Purples with distinct stages (Flower vs Leaf), Yellow Bud,
    # and Empty Slot 4, then verify immediate apply, 35f hold, and Start -> Z Reset Rep.
    pos = len(emu.log_text())
    nav.start_quick_match(emu, stage="final_destination", p1=CHARS["olimar"], cpu=CHARS["fox"],
                          seed_rng=True, pending_scenario=1)
    emu.neutral(0)
    TC.wait_game_frames(emu, 30)
    p1 = CT.FighterView(emu, 0)
    CT.wait_idle(emu, p1, 120)

    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    if not try_nav_olimar(lab):
        fails.append("Combo Lab Olimar vs Fox did not expose Olimar > on Tab 0")
        lab.close_menu()
        return fails
    lab.tap(["A"])
    st = lab.read_menu_state()
    if st["stack"][st["depth"]] != P_OLIMAR:
        fails.append(f"Combo Lab Olimar > opened page {st['stack'][st['depth']]}, want {P_OLIMAR}")
        lab.close_menu()
        return fails

    # Walk down P_OLIMAR via real D-Pad and configure slots 1..4 using Right presses.
    def set_olimar_row_right(row_name, steps):
        mdef = lab.read_menu_def()
        pg = lab.read_page(P_OLIMAR, mdef)
        for _ in range(30):
            cur = lab.read_menu_state()["cursor"][P_OLIMAR]
            if 0 <= cur < len(pg["options"]) and pg["options"][cur]["name"] == row_name:
                for _ in range(steps):
                    lab.tap(["DRIGHT"])
                return True
            lab.tap(["DDOWN"])
        return False

    # Verify Shuffle on Reset is skipped (hidden in extra_scen) while walking from Slot 4 Stage.
    edits = [
        ("Start Slot 1", 5),  # Purple
        ("Slot 1 Stage", 3),  # Flower
        ("Start Slot 2", 5),  # Purple
        ("Slot 2 Stage", 1),  # Leaf
        ("Start Slot 3", 2),  # Yellow
        ("Slot 3 Stage", 2),  # Bud
        ("Start Slot 4", 6),  # Empty (hides Slot 4 Stage)
    ]
    for rname, steps in edits:
        if not set_olimar_row_right(rname, steps):
            fails.append(f"could not navigate to P_OLIMAR row {rname!r}")

    # One D-Down after Start Slot 4 = Empty should skip Slot 4 Stage AND Shuffle on Reset -> Whistle Lead.
    mdef = lab.read_menu_def()
    pg = lab.read_page(P_OLIMAR, mdef)
    lab.tap(["DDOWN"])
    next_cur = lab.read_menu_state()["cursor"][P_OLIMAR]
    next_name = pg["options"][next_cur]["name"] if 0 <= next_cur < len(pg["options"]) else "?"
    if next_name != "Whistle Lead":
        fails.append(f"expected D-Down past Empty Slot 4 to land on 'Whistle Lead', got {next_name!r}")
    notes.append(f"olimar-combo-lab menu: rows={len(visible_row_names(lab, P_OLIMAR))} after_empty4={next_name}")
    lab.close_menu()

    # Wait for immediate post-unpause apply and verify mixed duplicate-Purple stages.
    TC.wait_game_frames(emu, 20)
    check_stages("after_edit", p1)

    # Confirm Leaf/Bud grow timers stay frozen across 35 game frames.
    TC.wait_game_frames(emu, 35)
    check_stages("hold_35f", p1)

    # Rotate lead with Down-B Whistle, then press Start -> Z (Combo Lab Reset Rep) and verify restore.
    emu.hold(0, buttons=["B"], stick=DOWN)
    TC.wait_game_frames(emu, 6)
    emu.neutral(0)
    CT.wait_idle(emu, p1, 80)
    TC.wait_game_frames(emu, 6)
    after_whistle = read_list0_colors(emu, p1)
    if after_whistle == [4, 4, 1]:
        fails.append(f"Down-B Whistle did not rotate lead: {after_whistle}")
    lab.open_menu()
    lab.tap(["Z"])
    TC.wait_game_frames(emu, 25)
    check_stages("after_reset_rep", p1)

    # Verify D-Pad Mode = Lineup Presets works in Combo Lab (no savestate collision) and
    # preset 0 (Start Lineup) restores per-slot flower stages.
    settings = TC.find_settings(emu)
    cur_cmat = struct.unpack(">H", emu.read(settings + S_OLI_CMAT_MODE, 2))[0]
    set_u16(emu, settings, S_OLI_PRESETS, 0 | (14 << 8), wait=2)  # Up=Start Lineup, Left=1 Purple
    set_u16(emu, settings, S_OLI_CMAT_MODE, (cur_cmat & 0xF3FF) | (2 << 10), wait=2)
    pos_dp = len(emu.log_text())
    _tap_btn(emu, ["DLEFT"], frames=3, wait=10)
    dp_left = read_list0_colors(emu, p1)
    _tap_btn(emu, ["DUP"], frames=3, wait=10)
    dp_log = emu.log_text()[pos_dp:]
    if SS_SAVED_RE.search(dp_log) or SS_LOADED_RE.search(dp_log):
        fails.append("Combo Lab Lineup Presets triggered savestate save/load")
    if dp_left != [4]:
        fails.append(f"Combo Lab D-Left preset 14: got {dp_left}, want [4]")
    check_stages("after_dpad_preset0", p1)

    nav.finish_training(emu)
    exit_log = emu.log_text()[pos:]
    if not OLIMAR_DETACH_RE.search(exit_log):
        fails.append("Combo Lab exit did not log restoring Olimar weights")
    notes.append(f"olimar-combo-lab scoped: mario_hidden={not mario_has_oli} tc_hidden={not tc_has_oli}")
    return fails


def _kirby_copy_state(emu, fv):
    """Return (has_copy_bit, copy_kind, opp_slot, ability_mod_kind) for Kirby."""
    f_ptr = fv._entry()["fighter"]
    ab_kind = TC.s32(emu.read(f_ptr + 0x1C28C, 4), 0) if emu.is_ram(f_ptr) else -1
    return (fv.la_bit(66), fv.la_int(72), fv.la_int(73), ab_kind)


def _fire_neutral_b_probe(emu, shooter, target, frames=45):
    """Face target, tap B, and return (max_special_status_seen, damage_dealt)."""
    sx = shooter.posture()["x"]
    tx = target.posture()["x"]
    lr = shooter.posture()["lr"]
    if (tx > sx and lr < 0.0) or (tx < sx and lr > 0.0):
        emu.hold(0, stick=RIGHT if tx > sx else LEFT)
        TC.wait_game_frames(emu, 3)
        emu.neutral(0)
        CT.wait_idle(emu, shooter, 40)
    dmg0 = target.damage()
    emu.hold(0, buttons=["B"])
    seen_special = []
    for f in range(frames):
        TC.wait_game_frames(emu, 1)
        if f == 3:
            emu.neutral(0)
        st = shooter.status()
        if st >= 0x112:
            seen_special.append(st)
    emu.neutral(0)
    CT.wait_idle(emu, shooter, 90)
    return (seen_special, target.damage() - dmg0)


def sc_kirby_copy_hat(emu, notes):
    """End-to-end verification of Stage & Cast > Kirby Copy Hat (Default / Opponent):
    real controller Pause Menu toggle, deferral while paused, live Fox Laser Neutral-B,
    savestate reload preservation, clean Default drop back to vanilla Inhale,
    full-body model swap opponent (Falco 0x13), Kirby mirror no-op, and CPU Kirby."""
    fails = []
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    if nav.scene(emu)[0] != "scSelctCharacter":
        nav.boot_to_training_css(emu)

    # 1. Kirby (P1) vs Fox (CPU) on Final Destination.
    emu.mark("kirby-copy-hat: 1 kirby vs fox")
    settings, p1, cpu = prepare(emu, "kirby", "fox")
    init_setting = emu.read(settings + S_KIRBY_COPY_HAT, 1)[0]
    st_init = _kirby_copy_state(emu, p1)
    if init_setting != 0 or st_init != (0, -1, -1, -1):
        fails.append(f"initial default state: setting={init_setting} state={st_init}")

    # Save a hatless quick savestate while on Default.
    CT.dpad_save(emu)

    # Toggle Kirby Copy Hat -> Opponent via real controller Pause Menu.
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast > Kirby Copy Hat")
    lab.tap(["A"])
    paused_setting = emu.read(settings + S_KIRBY_COPY_HAT, 1)[0]
    st_paused = _kirby_copy_state(emu, p1)
    lab.close_menu()
    TC.wait_game_frames(emu, 8)
    st_fox = _kirby_copy_state(emu, p1)
    if paused_setting != 1:
        fails.append(f"pause menu toggle did not set kirbyCopyHat=1 (got {paused_setting})")
    if st_paused[0] != 0:
        fails.append(f"hat mutated while Pause Menu was still open: {st_paused}")
    if st_fox != (1, 6, 1, 6):
        fails.append(f"kirby vs fox Opponent hat mismatch: got {st_fox}, want (1, 6, 1, 6)")

    # Fire Neutral-B -> must shoot Fox Laser (copy special >= 0x133) and damage Fox.
    fox_statuses, fox_dmg = _fire_neutral_b_probe(emu, p1, cpu, frames=45)
    if not any(0x133 <= s <= 0x1BF for s in fox_statuses) or fox_dmg <= 0.0:
        fails.append(f"kirby fox laser failed: statuses={[hex(s) for s in fox_statuses[:8]]} dmg={fox_dmg:.1f}")

    # Load hatless savestate while Opponent is active -> Kirby must immediately re-apply Fox hat.
    CT.dpad_load(emu)
    TC.wait_game_frames(emu, 8)
    st_reload = _kirby_copy_state(emu, p1)
    if st_reload != (1, 6, 1, 6):
        fails.append(f"savestate load did not restore Fox hat: got {st_reload}")

    # Toggle back to Default via real controller Pause Menu -> hat drops cleanly, B becomes Inhale (0x112).
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast > Kirby Copy Hat")
    lab.tap(["A"])
    lab.close_menu()
    TC.wait_game_frames(emu, 8)
    def_setting = emu.read(settings + S_KIRBY_COPY_HAT, 1)[0]
    st_dropped = _kirby_copy_state(emu, p1)
    if def_setting != 0 or st_dropped != (0, -1, -1, -1):
        fails.append(f"switch back to Default failed: setting={def_setting} state={st_dropped}")
    inhale_statuses, inhale_dmg = _fire_neutral_b_probe(emu, p1, cpu, frames=25)
    if 0x112 not in inhale_statuses or any(0x133 <= s <= 0x1BF for s in inhale_statuses) or inhale_dmg > 0.0:
        fails.append(f"default Neutral-B was not vanilla Inhale: statuses={[hex(s) for s in inhale_statuses[:8]]} dmg={inhale_dmg:.1f}")
    nav.finish_training(emu)

    # 2. Full-body model swap opponent: Kirby vs Falco (0x13).
    emu.mark("kirby-copy-hat: 2 kirby vs falco full-body swap")
    settings, p1, cpu = prepare(emu, "kirby", "falco")
    set_u8(emu, settings, S_KIRBY_COPY_HAT, 1, wait=8)
    st_falco = _kirby_copy_state(emu, p1)
    falco_statuses, falco_dmg = _fire_neutral_b_probe(emu, p1, cpu, frames=50)
    set_u8(emu, settings, S_KIRBY_COPY_HAT, 0, wait=8)
    st_falco_drop = _kirby_copy_state(emu, p1)
    if st_falco != (1, 0x13, 1, 0x13):
        fails.append(f"kirby vs falco Opponent hat mismatch: got {st_falco}, want (1, 19, 1, 19)")
    if not any(0x133 <= s <= 0x1BF for s in falco_statuses) or falco_dmg <= 0.0:
        fails.append(f"kirby falco laser failed: statuses={[hex(s) for s in falco_statuses[:8]]} dmg={falco_dmg:.1f}")
    if st_falco_drop != (0, -1, -1, -1):
        fails.append(f"kirby falco drop failed: got {st_falco_drop}")
    nav.finish_training(emu)

    # 3. Kirby vs Kirby mirror -> clean no-op (both stay hatless).
    emu.mark("kirby-copy-hat: 3 kirby mirror no-op")
    settings, p1, cpu = prepare(emu, "kirby", "kirby")
    set_u8(emu, settings, S_KIRBY_COPY_HAT, 1, wait=12)
    st_m0 = _kirby_copy_state(emu, p1)
    st_m1 = _kirby_copy_state(emu, cpu)
    set_u8(emu, settings, S_KIRBY_COPY_HAT, 0, wait=4)
    if st_m0 != (0, -1, -1, -1) or st_m1 != (0, -1, -1, -1):
        fails.append(f"kirby mirror mutated hat: p1={st_m0} cpu={st_m1}")
    nav.finish_training(emu)

    # 4. CPU Kirby vs P1 Fox -> row visible via Pause Menu and CPU Kirby wears Fox hat (slot 0).
    emu.mark("kirby-copy-hat: 4 cpu kirby vs p1 fox")
    settings, p1, cpu = prepare(emu, "fox", "kirby")
    lab = LT.Lab(emu, [])
    lab.find_settings()
    lab.open_menu()
    lab.menu_nav_to("Stage & Cast > Kirby Copy Hat")
    lab.tap(["A"])
    lab.close_menu()
    TC.wait_game_frames(emu, 8)
    st_cpu_fox = _kirby_copy_state(emu, cpu)
    set_u8(emu, settings, S_KIRBY_COPY_HAT, 0, wait=8)
    st_cpu_drop = _kirby_copy_state(emu, cpu)
    if st_cpu_fox != (1, 6, 0, 6):
        fails.append(f"cpu kirby vs p1 fox hat mismatch: got {st_cpu_fox}, want (1, 6, 0, 6)")
    if st_cpu_drop != (0, -1, -1, -1):
        fails.append(f"cpu kirby drop failed: got {st_cpu_drop}")
    nav.finish_training(emu)

    notes.append(
        f"kirby-copy-hat: fox={st_fox} dmg={fox_dmg:.1f} reload={st_reload} drop={st_dropped} "
        f"falco={st_falco} falco_dmg={falco_dmg:.1f} mirror={st_m0}/{st_m1} cpu_kirby={st_cpu_fox}"
    )
    return fails


SCENARIOS = [
    ("peach", sc_peach),
    ("gnw", sc_gnw),
    ("samus", sc_samus),
    ("mewtwo", sc_mewtwo),
    ("lucario", sc_lucario),
    ("wario", sc_wario),
    ("donkey_kong", sc_dk),
    ("ivysaur", sc_ivysaur),
    ("rob", sc_rob),
    ("lucas", sc_lucas),
    ("squirtle", sc_squirtle),
    ("sheik", sc_sheik),
    ("dedede", sc_dedede),
    ("snake", sc_snake),
    ("ganondorf", sc_ganondorf),
    ("olimar", sc_olimar),
    ("olimar-lab", sc_olimar_lab),
    ("olimar-warp", sc_olimar_warp),
    ("olimar-combo-lab", sc_olimar_combo_lab),
    ("wolf-flash", sc_wolf_flash),
    ("kirby-copy-hat", sc_kirby_copy_hat),
]


def cmd_test_fighter_mechanics(rest):
    return TC.run_scenario_suite(
        rest,
        prog="emu.py test-fighter-mechanics",
        label="test-fighter-mechanics",
        scenarios=SCENARIOS,
        exc_types=(CT.ChargeError, LT.LabError),
        notes_header="fighter mechanics measurements",
    )


if __name__ == "__main__":
    sys.exit(cmd_test_fighter_mechanics(sys.argv[1:]))
