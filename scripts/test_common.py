"""Shared helpers and declarative runner for Dolphin emulator test suites.

Zero circular imports: depends only on the Python standard library plus
emu, nav, and harness.
"""
import argparse
import os
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import emu as E  # noqa: E402
import nav  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402


class TestError(RuntimeError):
    """Generic failure raised by shared emulator test helpers."""


# ---- common stick, character, status, and settings constants -----------------

RIGHT = (228, 128)
LEFT = (28, 128)
UP = (128, 228)
DOWN = (128, 28)
DOWN_RIGHT = (205, 68)
DOWN_LEFT = (51, 68)
NEUTRAL = (128, 128)

# (gmCharacterKind, CSS icon id) from lib/BrawlHeaders gm/gm_lib.h and nav.CSS_ID.
CHARS = {
    "mario": (0x00, 0x00),
    "donkey_kong": (0x01, 0x01),
    "samus": (0x03, 0x03),
    "kirby": (0x06, 0x06),
    "fox": (0x07, 0x07),
    "luigi": (0x09, 0x09),
    "peach": (0x0D, 0x0D),
    "sheik": (0x0F, 0x0F),
    "ice_climbers": (0x10, 0x10),
    "game_and_watch": (0x14, 0x12),
    "falco": (0x15, 0x13),
    "ganondorf": (0x16, 0x14),
    "wario": (0x17, 0x15),
    "meta_knight": (0x18, 0x16),
    "olimar": (0x1A, 0x18),
    "lucas": (0x1B, 0x19),
    "squirtle": (0x20, 0x2B),
    "ivysaur": (0x22, 0x2C),
    "king_dedede": (0x23, 0x1F),
    "lucario": (0x24, 0x20),
    "rob": (0x26, 0x22),
    "jigglypuff": (0x27, 0x23),
    "wolf": (0x29, 0x25),
    "snake": (0x2A, 0x26),
    "sonic": (0x2B, 0x27),
    "mewtwo": (0x33, 0x2E),
    "knuckles": (0x35, 0x30),
}

# Verified Brawl / P+ 3.2.1 Fighter::Status::Kind values (ft/fighter.h).
ST_WAIT = 0x00
ST_JUMP = 0x0B
ST_JUMP_AERIAL = 0x0C
ST_FLY = 0x0D
ST_FALL = 0x0E
ST_LANDING = 0x16
ST_LANDING_LIGHT = 0x17
ST_LANDING_ATTACK_AIR = 0x18
ST_LANDING_FALL_SPECIAL = 0x19
ST_GUARD_ON = 0x1A
ST_GUARD = 0x1B
ST_GUARD_OFF = 0x1C
ST_GUARD_DAMAGE = 0x1D
ST_ESCAPE_AIR = 0x21
ST_ATTACK_HI4_START = 0x30
ST_ATTACK_AIR = 0x33
ST_CATCH = 0x34
ST_CATCH_PULL = 0x35
ST_CATCH_WAIT = 0x39
ST_CATCH_ATTACK = 0x3A
ST_THROW = 0x3C
ST_DAMAGE_FIRST = 0x43
ST_DAMAGE_AIR = 0x44
ST_DAMAGE_FLY = 0x45
ST_DAMAGE_FLY_ROLL = 0x46
ST_DAMAGE_LAST = 0x46
ST_SHIELD_BREAK_FLY = 0x56
ST_WALL_JUMP = 0x67
ST_ATTACH_WALL = 0x68
ST_ATTACH_WALL_WAIT = 0x69
ST_CLIFF_CATCH_MOVE = 0x73
ST_CLIFF_CATCH = 0x74
ST_CLIFF_WAIT = 0x75
ST_CLIFF_ATTACK = 0x76
ST_CLIFF_CLIMB = 0x77
ST_CLIFF_ESCAPE = 0x78
ST_CLIFF_JUMP1 = 0x79
ST_CLIFF_JUMP2 = 0x7A
ST_CLIFF_JUMP3 = 0x7B
ST_DEAD = 0xBD
ST_REBIRTH = 0xBE
ST_BURY = 0xC7
ST_BURY_WAIT = 0xC8
ST_BURY_JUMP = 0xC9
ST_STANDBY = 0x10B
ST_PEACH_FLOAT = 0x11E
ST_MEWTWO_HOVER = 0x120

# Brawl fighter entry manager & main::Settings offsets (src/main/settings.h).
ENTRY_MANAGER = 0x80624780
ENTRY_SIZE = 0x244
SET_PLAYER_PERCENT = 8
SET_LOCK_PLAYER = 10
SET_FRAME_ADVANCE = 11
SET_HMN_INFO_ROWS = 58
SET_CPU_PERCENT = 120
SET_LOCK_CPU = 122
SET_CPU_OPTIONS = 123
SET_FM = 432

# Break the Targets / Combo-Break Rush RAM debug block ("TMBR").
TMBR_MAGIC = 0x544D4252
TMBR_SIZE = 0x5C
TMBR_CMD_OFF = 0x09
RUSH_BLOCK_RE = re.compile(r"combo_break_rush: debug block at ([0-9a-f]{8})")

SETTINGS_RE = re.compile(r"main: attached in scMelee \S+ \S+; settings v\d+ at ([0-9a-f]{8})")
SAVED_RE = re.compile(r"savestate: saved frame (\d+): [^\r\n]+")
LOADED_RE = re.compile(r"savestate: loaded frame (\d+) \(load (\d+)\): [^\r\n]+")


# ---- log tag, problems, and failure reporting --------------------------------

_NAME = None

# Lines that mean something went wrong, whatever the test.
PROBLEMS = [
    r"\[{name}\] modules?( \w+)?: (not loaded|refused|still loaded|heap has|temp heap|scene hooks)",
    r"\[{name}\] hook [\w ]+: (stub check: unrecognised|.*not installing|removed again)",
    r"Can't Alloc|has allocated block|OSPanic|Invalid read|Invalid write|back to baseline: NO",
    r"DSI exception|ISI exception|Machine Check|Data TLB|Program exception",
]


def tag():
    global _NAME
    if _NAME is None:
        ours = E.expected_lines()[0]
        _NAME = re.escape(ours[1:ours.index("]")])
    return _NAME


def rx(text):
    return re.compile(text.format(name=tag()))


def problems(log):
    found = []
    for pattern in PROBLEMS:
        found += [m.group(0) for m in rx(pattern).finditer(log)]
    return found


def report(log_path, why, label):
    print(f"{label}: FAIL ({why})")
    log = E.read_log(log_path) if log_path else ""
    print(f"--- last 40 lines of {log_path} ---")
    for line in log.splitlines()[-40:]:
        print(line)
    return 1


# ---- binary, memory, pad, and log helpers ------------------------------------

def u32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def s32(b, o):
    return struct.unpack_from(">i", b, o)[0]


def f32(b, o):
    return struct.unpack_from(">f", b, o)[0]


def write_u8(emu, addr, val):
    emu.h.call("write_mem", addr=addr, hex=f"{int(val) & 0xFF:02x}")


def write_u16(emu, addr, val):
    emu.h.call("write_mem", addr=addr, hex=f"{int(val) & 0xFFFF:04x}")


def step(emu, n=1):
    emu.h.call("frame_advance", n=n)


def send_pad(emu, buttons=(), stick=NEUTRAL, cstick=NEUTRAL, l_analog=0, r_analog=0, port=0):
    emu.hold(port, buttons=buttons, stick=stick, cstick=cstick, l=l_analog, r=r_analog)


def clear_pad(emu, port=0):
    emu.neutral(port)


def log_since(emu, pos):
    return emu.log_text()[pos:]


def state_path(name, prefix="tm"):
    fname = f"{prefix}-{name}.sav" if prefix else f"{name}.sav"
    p = os.path.join(os.path.dirname(os.path.abspath(E.env("SD_IMAGE"))), "states", fname)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    return p


# ---- frame waits and D-pad quick savestate helpers ---------------------------

def wait_until_frame(emu, target, timeout_s=30.0):
    """Wait until nav.game_frame(emu) reaches `target`."""
    t0 = time.monotonic()
    while True:
        cur = nav.game_frame(emu)
        if cur >= target:
            return cur
        if time.monotonic() - t0 > timeout_s:
            raise Timeout(f"game frame did not reach {target} (at {cur})")
        gap = target - cur
        emu.advance(min(gap - 1, 4) if gap > 2 else 1)


def wait_game_frames(emu, n):
    wait_until_frame(emu, nav.game_frame(emu) + n)


def wait_cond(emu, what, fn, timeout=240, step=2):
    t0 = nav.game_frame(emu)
    p0 = emu.polls()
    poll_limit = max(timeout * 2, timeout + 120)
    while True:
        v = fn()
        if v:
            return v
        cur = nav.game_frame(emu)
        # Bound by both game frames and input polls: savestate loads move
        # nav.game_frame backwards and paused menus freeze it.
        if (cur >= t0 and cur - t0 >= timeout) or (emu.polls() - p0 >= poll_limit):
            raise Timeout(f"timed out waiting for {what} after {timeout} frames")
        emu.advance(step)


def dpad_save(emu, extra=(), stick=NEUTRAL, release_all=True):
    """Hold D-pad right (plus any `extra` buttons/stick) until the plugin logs
    the save. With release_all=True, returns to neutral and waits past
    savestate.cpp's 24-frame D-pad lockout anchored to the saved frame."""
    pos = len(emu.synced_log_text() if release_all else emu.log_text())
    btns = list(extra) + ["DRIGHT"]
    emu.hold(0, buttons=btns, stick=stick)
    m = wait_cond(emu, "D-pad right save", lambda: SAVED_RE.search(emu.log_text(), pos), timeout=90, step=1)
    saved_frame = int(m.group(1))
    if release_all:
        emu.neutral(0)
        wait_game_frames(emu, 4)
        wait_until_frame(emu, saved_frame + 30)
    else:
        if extra or stick != NEUTRAL:
            emu.hold(0, buttons=list(extra), stick=stick)
        else:
            emu.neutral(0)
    return saved_frame, m.group(0)


def dpad_load(emu, extra=(), stick=NEUTRAL, release_all=True):
    """Press D-pad left (plus any `extra` buttons/stick) until the plugin logs
    the load."""
    pos = len(emu.synced_log_text() if release_all else emu.log_text())
    btns = list(extra) + ["DLEFT"]
    emu.hold(0, buttons=btns, stick=stick)
    m = wait_cond(emu, "D-pad left load", lambda: LOADED_RE.search(emu.log_text(), pos), timeout=90, step=1)
    if release_all:
        emu.neutral(0)
        wait_game_frames(emu, 4)
    else:
        if extra or stick != NEUTRAL:
            emu.hold(0, buttons=list(extra), stick=stick)
        else:
            emu.neutral(0)
    return int(m.group(1)), m.group(0)


# ---- fighter, settings, debug block, and match helpers -----------------------

def find_settings(emu):
    m = None
    for m in SETTINGS_RE.finditer(emu.synced_log_text()):
        pass
    if m is None:
        raise TestError("no attach line with the settings address")
    return int(m.group(1), 16)


def find_fighters(emu):
    arr = emu.ptr(ENTRY_MANAGER)
    if arr is None:
        return []
    out = []
    for i in range(min(emu.u32(ENTRY_MANAGER + 4), 9)):
        raw = emu.read(arr + i * ENTRY_SIZE, 0x60)
        entry_id, active = s32(raw, 4), raw[0xA]
        if entry_id < 0 or active > 3:
            continue
        fighter = u32(raw, 0x34 + 8 * active)
        owner = u32(raw, 0x28)
        if not (emu.is_ram(fighter) and emu.is_ram(owner)):
            continue
        out.append({"entry": entry_id, "player": s32(raw, 0x58), "fighter": fighter, "owner": owner})
    return out


def fighter_by_player(emu, player):
    return next((f for f in find_fighters(emu) if f["player"] == player), None)


def find_debug_block(emu, pattern, label="debug", since_pos=None, synced=True, magic=None):
    pat = re.compile(pattern) if isinstance(pattern, str) else pattern
    text = emu.synced_log_text() if synced else emu.log_text()
    hits = pat.findall(text[since_pos:]) if since_pos is not None else pat.findall(text)
    if not hits and since_pos is not None:
        hits = pat.findall(text)
    if not hits:
        raise TestError(f"{label} debug block address not found in log")
    addr = int(hits[-1], 16)
    if magic is not None:
        got = emu.u32(addr)
        if got != magic:
            raise TestError(f"bad {label} magic at {addr:#x}: got {got:#x}, expected {magic:#x}")
    return addr


def read_tmbr(emu, addr):
    raw = emu.read(addr, TMBR_SIZE)
    hdr = struct.unpack_from(">IIBBBBBBBBIIHHHHII", raw, 0)
    tx = struct.unpack_from(">4f", raw, 0x28)
    ty = struct.unpack_from(">4f", raw, 0x38)
    tr = struct.unpack_from(">4f", raw, 0x48)
    tex_loaded, cpu_hidden, sfx_ok, vfx_ok = struct.unpack_from(">BBBB", raw, 0x58)
    return {
        "magic": hdr[0],
        "version": hdr[1],
        "mode": hdr[2],
        "cmdMode": hdr[3],
        "active": hdr[4],
        "finished": hdr[5],
        "multiplier": hdr[6],
        "activeTargets": hdr[7],
        "stagePlatforms": hdr[8],
        "shapeOk": hdr[9],
        "score": hdr[10],
        "bestScore": hdr[11],
        "streak": hdr[12],
        "breaks": hdr[13],
        "chainFrames": hdr[14],
        "timerFrames": hdr[15],
        "draw3dCalls": hdr[16],
        "draw2dCalls": hdr[17],
        "targetX": tx,
        "targetY": ty,
        "targetR": tr,
        "texLoaded": tex_loaded,
        "cpuHidden": cpu_hidden,
        "lastSfxOk": sfx_ok,
        "lastVfxOk": vfx_ok,
    }


def read_fighter_full(emu, fighter_ptr, include_ra=False):
    """Read fighter posture, status, motionKind, air, hitlag, XLU, and LA/RA vars."""
    acc = emu.ptr(fighter_ptr + 0x60)
    mods = emu.read(emu.ptr(acc + 0xD8), 0xD0)
    motion = u32(mods, 0x08)
    posture = u32(mods, 0x0C)
    situation = u32(mods, 0x14)
    hit = u32(mods, 0x20)
    stop = u32(mods, 0x44)
    work = u32(mods, 0x64)
    status_mod = u32(mods, 0x70)

    p = emu.read(posture, 0x44)
    x, y = f32(p, 0x0C), f32(p, 0x10)
    px, py = f32(p, 0x18), f32(p, 0x1C)
    raw_lr = f32(p, 0x40)
    lr = raw_lr if raw_lr != 0.0 else 1.0
    st = emu.u32(status_mod + 0x34)
    mkind = s32(emu.read(motion + 0x58, 4), 0)
    air = emu.u32(situation + 0x2C) == 2
    hitlag = s32(emu.read(stop + 0x10, 4), 0)

    arr = emu.u32(hit + 0x58)
    xlu = s32(emu.read(arr + 0x0C + 0x24, 4), 0) if emu.is_ram(arr) else 0

    la = emu.ptr(work + 0x20)
    la_ints_ptr = emu.u32(la + 0x0C)
    la_raw = emu.read(la_ints_ptr, 92 * 4)
    out = {
        "x": x, "y": y, "vx": x - px, "vy": y - py, "lr": lr,
        "status": st, "mkind": mkind, "air": air, "hitlag": hitlag, "xlu": xlu,
        "la2": s32(la_raw, 2 * 4),
        "la3": s32(la_raw, 3 * 4),
        "la4": s32(la_raw, 4 * 4),
        "la11": s32(la_raw, 11 * 4),
        "la12": s32(la_raw, 12 * 4),
        "la55": s32(la_raw, 55 * 4),
        "la79": s32(la_raw, 79 * 4),
        "la81": s32(la_raw, 81 * 4),
        "la82": s32(la_raw, 82 * 4),
        "la90": s32(la_raw, 90 * 4),
        "posture": posture,
    }
    if include_ra:
        ra = emu.ptr(work + 0x24)
        ra_ints_ptr = emu.u32(ra + 0x0C) if ra else 0
        ra_int_cnt = emu.u32(ra + 0x10) if ra else 0
        ra_flags_ptr = emu.u32(ra + 0x1C) if ra else 0
        ra_flag_cnt = emu.u32(ra + 0x20) if ra else 0
        la_flags_ptr = emu.u32(la + 0x1C) if la else 0
        la_flag_cnt = emu.u32(la + 0x20) if la else 0
        out["ra1"] = s32(emu.read(ra_ints_ptr + 4, 4), 0) if ra_ints_ptr and ra_int_cnt > 1 else 0
        out["ra3"] = s32(emu.read(ra_ints_ptr + 12, 4), 0) if ra_ints_ptr and ra_int_cnt > 3 else 0
        out["raBit10"] = (emu.u32(ra_flags_ptr) >> 10) & 1 if ra_flags_ptr and ra_flag_cnt > 0 else 0
        out["laBit96"] = emu.u32(la_flags_ptr + 12) & 1 if la_flags_ptr and la_flag_cnt > 3 else 0
        out["laBit97"] = (emu.u32(la_flags_ptr + 12) >> 1) & 1 if la_flags_ptr and la_flag_cnt > 3 else 0
    return out


def put_fighter(emu, posture, x, y):
    raw = struct.pack(">ff", float(x), float(y)).hex()
    emu.h.call("write_mem", addr=posture + 0x0C, hex=raw)
    emu.h.call("write_mem", addr=posture + 0x18, hex=raw)


def start_match(
    emu,
    p1_name,
    cpu_name="fox",
    stage="final_destination",
    *,
    mark=None,
    clear_fm=False,
    clear_info_rows=False,
    wait_frames=24,
):
    """Enter a quick Training match cleanly and return (settings, p1_ref, cpu_ref)."""
    emu.neutral(0)
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
    if nav.scene(emu)[0] != "scSelctCharacter":
        nav.boot_to_training_css(emu)
    p1_spec = CHARS[p1_name] if isinstance(p1_name, str) else p1_name
    cpu_spec = CHARS[cpu_name] if isinstance(cpu_name, str) else cpu_name
    emu.mark(mark or f"match: {p1_name} vs {cpu_name} on {stage}")
    nav.start_quick_match(emu, stage=stage, p1=p1_spec, cpu=cpu_spec, seed_rng=True)
    emu.neutral(0)
    settings = find_settings(emu)
    emu.h.call("write_mem", addr=settings + SET_CPU_PERCENT, hex="000000")
    write_u8(emu, settings + SET_CPU_OPTIONS, 0)
    write_u8(emu, settings + SET_FRAME_ADVANCE, 0)
    if clear_fm:
        emu.h.call("write_mem", addr=settings + SET_FM, hex="00" * 32)
    if clear_info_rows:
        emu.h.call("write_mem", addr=settings + SET_HMN_INFO_ROWS, hex="00" * 8)
    wait_game_frames(emu, wait_frames)
    p1 = fighter_by_player(emu, 0)
    cpu = fighter_by_player(emu, 1)
    if p1 is None or cpu is None:
        raise TestError("fighters not found after match start")
    return settings, p1, cpu


def grab_fd_right_ledge(emu, p1_ptr, posture_p1, start_from_stage=False, max_frames=95):
    """Guide P1 onto Final Destination's right ledge and return on Cliff_Wait (0x75)."""
    if start_from_stage:
        emu.hold(0, stick=LEFT)
        step(emu, 3)
        emu.hold(0, ["X"], stick=LEFT)
        step(emu, 3)
        emu.neutral(0)
        step(emu, 16)
        for wx, wy in ((100.0, 15.0), (100.0, -10.0), (92.0, -12.0)):
            put_fighter(emu, posture_p1, wx, wy)
            step(emu, 1)
    for _ in range(max_frames):
        s = read_fighter_full(emu, p1_ptr)
        if s["status"] == ST_CLIFF_WAIT:
            return s
        if s["status"] == ST_CLIFF_CATCH:
            emu.neutral(0)
        elif s["y"] < -28.0:
            emu.hold(0, ["B"], stick=(70, 228))
        else:
            emu.hold(0, stick=LEFT)
        step(emu, 1)
    raise TestError(f"fighter never grabbed FD right ledge (last={read_fighter_full(emu, p1_ptr)})")


def walk_p1_to(emu, p1_ptr, target_x, face_dir=1.0, max_frames=360, drop_platform=True):
    """Walk P1 to `target_x` (dropping from platforms if needed) and face `face_dir`."""
    emu.h.call("pause")
    try:
        sf = read_fighter_full(emu, p1_ptr)
        if drop_platform and sf["y"] > 5.0 and not sf["air"]:
            emu.hold(0, stick=DOWN)
            step(emu, 8)
            emu.neutral(0)
            for _ in range(45):
                sf = read_fighter_full(emu, p1_ptr)
                if not sf["air"] and sf["y"] < 3.0 and sf["status"] == ST_WAIT:
                    break
                step(emu, 1)
        for _ in range(max_frames // 2):
            sf = read_fighter_full(emu, p1_ptr)
            dx = target_x - sf["x"]
            if abs(dx) <= 16.0 and not sf["air"]:
                break
            emu.hold(0, stick=(223 if dx > 0 else 33, 128))
            step(emu, 1)
        emu.neutral(0)
        for _ in range(30):
            sf = read_fighter_full(emu, p1_ptr)
            if not sf["air"] and sf["status"] == ST_WAIT and abs(sf["vx"]) < 0.05:
                break
            step(emu, 1)
        for _ in range(max_frames // 2):
            sf = read_fighter_full(emu, p1_ptr)
            dx = target_x - sf["x"]
            if abs(dx) <= 1.2 and not sf["air"] and sf["status"] in (0x00, 0x01, 0x02, 0x05):
                break
            emu.hold(0, stick=(172 if dx > 0 else 84, 128))
            step(emu, 1)
        emu.neutral(0)
        for _ in range(25):
            sf = read_fighter_full(emu, p1_ptr)
            if not sf["air"] and sf["status"] == ST_WAIT and abs(sf["vx"]) < 0.05:
                break
            step(emu, 1)
        if face_dir is not None:
            sf = read_fighter_full(emu, p1_ptr)
            if sf["lr"] * face_dir < 0:
                emu.hold(0, stick=(168 if face_dir > 0 else 88, 128))
                step(emu, 2)
                emu.neutral(0)
                step(emu, 14)
        return read_fighter_full(emu, p1_ptr)
    finally:
        emu.h.call("resume")


# ---- declarative scenario suite runner ---------------------------------------

def run_scenario_suite(
    rest,
    *,
    prog,
    label,
    scenarios,
    backend=None,
    extra_args=None,
    exc_types=(),
    groups=None,
    default_group="all",
    group_labels=None,
    finish_advance=0,
    notes_header=None,
    shots_arg=False,
):
    """Standard argparse + E.harness_run + per-scenario runner for suites whose
    scenarios have signature `fn(emu, notes) -> list[str]` (or when `shots_arg`
    is True, `fn(emu, notes, shots, has_d3d) -> list[str]`).

    `scenarios`: ordered list of (name, fn) pairs (used when `groups` is None).
    `groups`: optional dict mapping group_name -> ordered list of (name, fn).
    """
    ap = argparse.ArgumentParser(prog=prog)
    ap.add_argument("rel", nargs="?", default=None)
    if groups is not None:
        ap.add_argument("--group", choices=list(groups.keys()), default=default_group)
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--keep-going", action="store_true")
    opts = ap.parse_args(rest)

    active_group = opts.group if groups is not None else None
    pool = list(groups[active_group]) if groups is not None else list(scenarios)
    pool_map = dict(pool)
    pool_names = [n for n, _ in pool]

    if opts.only:
        unknown = [n for n in opts.only if n not in pool_map]
        if unknown:
            E.die(f"no scenario named {unknown}; choose from {', '.join(pool_names)}")
    selected = [(n, fn) for n, fn in pool if not opts.only or n in opts.only]

    if opts.list:
        for name, _ in selected:
            print(name)
        return 0
    if not opts.rel:
        E.die(f"{prog} requires REL unless --list is given")

    run_label = (group_labels or {}).get(active_group, label) if active_group else label
    if callable(backend):
        vid_backend = backend(active_group)
    elif backend is not None:
        vid_backend = backend
    else:
        vid_backend = E.headless_backend()
    has_d3d = vid_backend.lower() != "null"
    run_extra = list(E.DETERMINISTIC_ARGS if extra_args is None else extra_args)
    catch_exc = (Timeout, nav.NavError, HarnessError, TestError, ValueError) + tuple(exc_types)

    t0 = time.monotonic()
    why, log_path = "", ""
    notes, shots_list, failed = [], [], []

    try:
        with E.harness_run(vid_backend, run_extra, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            for name, fn in selected:
                s0 = time.monotonic()
                try:
                    if shots_arg:
                        fails = fn(emu, notes, shots_list, has_d3d)
                    else:
                        fails = fn(emu, notes)
                except catch_exc as exc:
                    fails = [f"{type(exc).__name__}: {exc}"]
                finally:
                    try:
                        emu.neutral(0)
                        emu.h.call("resume")
                    except (OSError, HarnessError, Timeout):
                        pass
                dt = time.monotonic() - s0
                if fails:
                    failed.append((name, fails))
                    print(f"FAIL {name} ({dt:.1f}s): {'; '.join(fails)}")
                    if not opts.keep_going:
                        why = f"{name}: {fails[0]}"
                        break
                else:
                    print(f"ok   {name} ({dt:.1f}s)")
            if nav.scene(emu)[0] == "scMelee":
                try:
                    nav.finish_training(emu)
                    if finish_advance > 0:
                        emu.advance(finish_advance)
                except (Timeout, nav.NavError, HarnessError) as exc:
                    failed.append(("finish_training", [f"{type(exc).__name__}: {exc}"]))
    except (OSError, HarnessError, Timeout, nav.NavError) as exc:
        why = f"boot: {type(exc).__name__}: {exc}"

    hdr = notes_header or f"{run_label} measurements"
    print(f"\n--- {hdr} ---")
    for line in notes:
        print(" ", line)
    if shots_list:
        print("screenshots:", [s[0] if isinstance(s, tuple) else s for s in shots_list])
    bad = problems(E.read_log(log_path)) if log_path else []
    for line in bad:
        print(f"problem: {line}")
    if not why and failed:
        print("failed --only:", " ".join(n for n, _ in failed))
        why = f"{len(failed)} scenario(s) failed: {', '.join(n for n, _ in failed)}"
    if not why and bad:
        why = "problem lines in the log"
    print(f"time: {time.monotonic() - t0:.1f}s")
    if why:
        return report(log_path, why, run_label)
    print(f"{run_label}: PASS")
    return 0
