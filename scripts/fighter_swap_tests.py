"""Emulator tests for Mid-Session Fighter Swap in Lab
(src/extra/fighter_swap.cpp, run through emu.py).

  test-fighter-swap REL [--only NAME ...] [--list]

Scenarios:
  1. p1-swap-and-costume: real-controller General > Fighters (row 13) swap of
     P1 Mario -> Falco (costume 2) -> Peach -> Kirby -> Ice Climbers; checks
     gmSelCharData CSS icons, costume file mapping, lockPercents() re-apply,
     post-swap auto-save + manual D-pad savestate save & load, and tracker
     s_lost == 0.
  2. cpu-swap-mechanics-rng: CPU swap Fox -> Dedede -> Mewtwo -> Peach -> Fox
     with Dedede Waddle (Gordo), Mewtwo Hover, and Peach Turnip/F-Smash RNG
     active; verifies live application on swapped-in fighters, pre-swap
     .pac restoration before unload, and zero heap corruption on match exit.
  3. simultaneous-swap: simultaneous P1 + CPU swap (Marth c1 + Sheik c2) in a
     single menu visit; verifies both swap cleanly, CSS icons update, and
     post-swap savestate save & load pass.
  4. active-scenario-and-recording-cleanup: swap while a Scenario Preset is
     active (verifies clean deactivation & snapshot restore) and while
     Recording / CPU Control is active (verifies positions deleted and CPU
     m_controllerNo restored).
  5. stress-swaps: 12 consecutive swaps across heavy/item/sub-fighter
     characters (Kirby, Ice Climbers, Zelda, Sheik, Samus, Zero Suit Samus,
     Peach, Snake, Wario, Charizard, Roy, Mewtwo), checking heap stability,
     post-stress savestate save & load, and clean match exit.
  6. r-z-l-loads: real-controller P+ CSS shoulder-button holds into Training:
     - R-load (Link + hold R -> FitLinkAltR.pac, 1,061 KiB, colorFile 61),
     - Z-load (Ganondorf + hold Z -> FitGanonAltZ.pac + EtcAltZ, colorFile 62),
     - L-load (Bowser + hold L -> Giga Bowser 0x2C Special Fighter).
     Verifies Heaps::Network largest contiguous free >= 0x110000, PokemonResource
     / AssistFigureResource module blocks, D-pad savestate save & load on the
     alt-loaded fighter, Fighter Swap out (clearing gmSelCharData+0x43AD8 so
     AltCostume.asm never re-latches 61/62), post-swap savestate, and clean LIFO
     exit back to CSS.
"""
import argparse
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import charge_tests as CHG  # noqa: E402
import cpu_tests as CT  # noqa: E402
import emu as E  # noqa: E402
import fighter_mechanics_tests as FM  # noqa: E402
import fighter_set_tests as FS  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import record_tests as RT  # noqa: E402
import rng_tests as RNG  # noqa: E402
import scenario_presets_tests as SP  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

# Alphabetical roster matching src/extra/fighter_swap_core.h (45 entries).
ROSTER = [
    ("Bowser",           0x0C, 0x0C),
    ("Captain Falcon",   0x0A, 0x0A),
    ("Charizard",        0x1E, 0x2A),
    ("Dedede",           0x23, 0x1F),
    ("Diddy Kong",       0x1C, 0x1A),
    ("Donkey Kong",      0x01, 0x01),
    ("Falco",            0x15, 0x13),
    ("Fox",              0x07, 0x07),
    ("Ganondorf",        0x16, 0x14),
    ("Giga Bowser",      0x2C, 0x0C),
    ("Ice Climbers",     0x10, 0x10),
    ("Ike",              0x25, 0x21),
    ("Ivysaur",          0x22, 0x2C),
    ("Jigglypuff",       0x27, 0x23),
    ("Kirby",            0x06, 0x06),
    ("Knuckles",         0x35, 0x30),
    ("Link",             0x02, 0x02),
    ("Lucario",          0x24, 0x20),
    ("Lucas",            0x1B, 0x19),
    ("Luigi",            0x09, 0x09),
    ("Mario",            0x00, 0x00),
    ("Marth",            0x13, 0x11),
    ("Meta Knight",      0x18, 0x16),
    ("Mewtwo",           0x33, 0x2E),
    ("Mr. Game & Watch", 0x14, 0x12),
    ("Ness",             0x0B, 0x0B),
    ("Olimar",           0x1A, 0x18),
    ("Peach",            0x0D, 0x0D),
    ("Pikachu",          0x08, 0x08),
    ("Pit",              0x19, 0x17),
    ("R.O.B.",           0x26, 0x22),
    ("Roy",              0x32, 0x2D),
    ("Samus",            0x03, 0x03),
    ("Sheik",            0x0F, 0x0F),
    ("Snake",            0x2A, 0x26),
    ("Sonic",            0x2B, 0x27),
    ("Sopo",             0x11, 0x10),
    ("Squirtle",         0x20, 0x2B),
    ("Toon Link",        0x28, 0x24),
    ("Wario",            0x17, 0x15),
    ("Wario-Man",        0x2D, 0x15),
    ("Wolf",             0x29, 0x25),
    ("Yoshi",            0x05, 0x05),
    ("Zelda",            0x0E, 0x0E),
    ("Zero Suit Samus",  0x04, 0x04),
]
ROSTER_IDX = {name: i for i, (name, _, _) in enumerate(ROSTER)}
ROSTER_INFO = {name: (kind, icon) for name, kind, icon in ROSTER}

# FighterSwapDebugBlock (src/extra/fighter_swap.cpp, 0x20 bytes).
SWAP_MAGIC = 0x544D4653  # "TMFS"
SWAP_BLOCK_RE = re.compile(r"swap: debug block ([0-9a-f]{8})")
SWAP_FMT = ">5I4B2b6B"
SWAP_SIZE = 0x20

# General page row 13 is Fighters (src/main/ui/pages/general.cpp).
GENERAL_FIGHTERS_ROW = 13

# gmSelCharData offsets (src/menu/game/training.cpp & src/extra/fighter_swap.cpp).
SEL_ICONS = 0x08
SEL_PLAYERS = 0xB8
SEL_ALT_COSTUME = 0x43AD8
PLAYER_SIZE = 0x5C
MIN_NETWORK_FREE = 0x110000  # game::kCostumeReserve (FitSamus27.pac + Wii HOME Menu)

# Dedede common data (ftKind 0x20, FitDedede.pac data+0x80 -> weights at +0x18).
FT_COMMON_DATA = 0x80B87FD0
FT_DEDEDE = 0x20
DEDEDE_TABLE_OFF = 0x80
DEDEDE_WEIGHTS_OFF = 0x18

DEDEDE_FOUND_RE = FM.DEDEDE_FOUND_RE
DEDEDE_DETACH_RE = FM.DEDEDE_DETACH_RE
AUTO_SAVE_RE = re.compile(r"savestate: match-start state taken at frame (\d+)")
SWAP_COMPLETE_RE = re.compile(r"swap: complete after (\d+) frames")
SCEN_DEACT_RE = re.compile(r"scenarios: deactivated for fighter swap")
SCEN_RESTORE_RE = re.compile(r"scenarios: restored preset (\d+) after fighter swap")
PEACH_RESTORE_RE = re.compile(r"character rng: pre-swap restore item odds ([0-9a-f]{8})")


class SwapError(RuntimeError):
    pass


class SwapBlock:
    """Reads FighterSwapDebugBlock and drives FighterSwapMenuState in menuScratch()."""

    def __init__(self, emu):
        self.emu = emu
        self.addr = None
        self.scratch = None

    def find(self):
        found = SWAP_BLOCK_RE.findall(self.emu.log_text())
        if not found:
            raise SwapError("no swap debug block line in the log")
        self.addr = int(found[-1], 16)
        if self.emu.u32(self.addr) != SWAP_MAGIC:
            raise SwapError(f"bad swap debug magic at {self.addr:#x}")
        self.scratch = self.emu.u32(self.addr + 4)
        if not self.emu.is_ram(self.scratch):
            raise SwapError(f"bad swap scratch addr {self.scratch:#x}")

    def read(self):
        raw = self.emu.read(self.addr, SWAP_SIZE)
        v = struct.unpack(SWAP_FMT, raw)
        return {
            "magic": v[0],
            "scratchAddr": v[1],
            "swapCount": v[2],
            "completedCount": v[3],
            "refusalCount": v[4],
            "inProgress": v[5],
            "lastRefusal": v[6],
            "costumeHelperOk": v[7],
            "altCostumeOk": v[8],
            "p1Slot": v[9],
            "cpuSlot": v[10],
            "p1MaxCostume": v[11],
            "cpuMaxCostume": v[12],
            "lastP1Kind": v[13],
            "lastP1ColorFile": v[14],
            "lastCpuKind": v[15],
            "lastCpuColorFile": v[16],
        }

    def read_scratch(self):
        return tuple(self.emu.read(self.scratch, 4))

    def write_scratch(self, p1_idx, p1_cos, cpu_idx, cpu_cos):
        payload = bytes([p1_idx & 0xFF, p1_cos & 0xFF, cpu_idx & 0xFF, cpu_cos & 0xFF])
        self.emu.h.call("write_mem", addr=self.scratch, hex=payload.hex())


def sel_char_icon(emu, player):
    g = emu.u32(nav.GAME_GLOBAL)
    sel = emu.u32(g + 0x10)
    if not emu.is_ram(sel):
        return -1
    return (emu.u32(sel + SEL_ICONS + 4 * player) >> 8) & 0xFF


def sel_char_color_file(emu, player):
    g = emu.u32(nav.GAME_GLOBAL)
    sel = emu.u32(g + 0x10)
    if not emu.is_ram(sel):
        return -1
    return emu.u8(sel + 0xB8 + player * PLAYER_SIZE + 5)


def sel_char_alt_word(emu, player):
    g = emu.u32(nav.GAME_GLOBAL)
    sel = emu.u32(g + 0x10)
    if not emu.is_ram(sel):
        return -1
    return emu.u32(sel + SEL_ALT_COSTUME + player * PLAYER_SIZE)


def _network_largest_free(emu):
    import memdump
    _name_p, pool, _size, _ = struct.unpack(">IIII", emu.read(memdump.HEAP_INFOS + 16 * 6, 16))
    if not emu.is_ram(pool):
        return 0, 0
    h = emu.read(pool, 0x24)
    start, end = struct.unpack_from(">II", h, 4)
    sentinel = struct.unpack_from(">I", h, 0x20)[0]
    block = emu.u32(sentinel + 8)
    sizes = []
    for _ in range(512):
        if not start <= block < end:
            break
        sz = emu.u32(block + 4)
        if sz < 0x20:
            break
        sizes.append(sz - 0x20)
        nxt = emu.u32(block + 8)
        if nxt <= block:
            break
        block = nxt
    return (max(sizes) if sizes else 0), len(sizes)


def _start_training_with_css_hold(emu, p1, cpu, hold_btn, stage="final_destination"):
    """Select P1/CPU on Training CSS, then hold `hold_btn` ('R', 'Z', or 'L')
    across CSS -> Stage Select confirmation (where P+ AltCostume.asm / CSS.asm
    samples pads at 0x8068478C / 0x8068480C), pick stage, and enter match."""
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
        emu.advance(45)
    nav.choose_on_css(emu, p1, cpu, p1_costume=0)
    emu.hold(0, buttons=[hold_btn])
    emu.advance(6)
    start_poll = emu.polls()
    next_tap = start_poll
    while emu.polls() - start_poll < 600:
        if nav.scene(emu)[0] == "scSelStage":
            break
        if emu.polls() >= next_tap:
            emu.hold(0, buttons=[hold_btn, "START"])
            emu.advance(4)
            emu.hold(0, buttons=[hold_btn])
            next_tap = emu.polls() + 45
        else:
            emu.advance(2)
    else:
        emu.neutral(0)
        raise SwapError(f"CSS did not reach scSelStage while holding {hold_btn}")
    # Keep holding through the first few stage-select frames, then release before
    # stage pick (critical for Z so it does not toggle hazards on SSS).
    emu.advance(4)
    emu.neutral(0)
    emu.advance(6)
    nav.pick_stage(emu, stage)
    nav.seed_match_rng(emu)
    nav.wait_match_start(emu)
    emu.advance(45)
    sb = SwapBlock(emu)
    sb.find()
    return sb


def player_init(emu, player):
    g = emu.u32(nav.GAME_GLOBAL)
    mode = emu.u32(g + 8)
    raw = emu.read(mode + nav.MELEE_PLAYERS + player * PLAYER_SIZE, 8)
    return {
        "kind": raw[0],
        "state": raw[1],
        "colorFile": raw[5],
        "colorNo": raw[6],
        "controller": raw[7],
    }


def open_fighters_page(emu, fresh=True, from_stop_row=False):
    """Open Stage & Cast > Fighter Swap (row 0) through the real controller path."""
    emu.press(0, ["START"], frames=2, after=6)
    if from_stop_row:
        # When Recording/CPU Control is active, Start lands directly on the Stop escape row
        # inside Lab (railFocus=false); press B once to step back to Left Rail at Lab (0).
        emu.press(0, ["B"], frames=2, after=6)
    if fresh or from_stop_row:
        # Left Rail starts on Lab (0): Down x5 -> Stage & Cast (5), A -> pane, A -> Fighter Swap.
        for _ in range(5):
            emu.press(0, ["DDOWN"], frames=2, after=4)
        emu.press(0, ["A"], frames=2, after=6)  # Enter Stage & Cast pane, row 0 = Fighter Swap
        emu.press(0, ["A"], frames=2, after=6)  # Open Fighter Swap page, row 0
    else:
        emu.press(0, ["A"], frames=2, after=6)  # Resume parked Fighter Swap submenu from Left Rail


def wait_swap_done(emu, sb, prev_completed, max_frames=240):
    """Advance match until FighterSwapDebugBlock reports completion."""
    for _ in range(max_frames // 4):
        emu.advance(4)
        d = sb.read()
        if d["inProgress"] == 0 and d["completedCount"] > prev_completed:
            emu.advance(16)
            return d
    raise SwapError(f"swap did not settle within {max_frames} frames: {sb.read()}")


def apply_swap_via_menu(emu, sb, p1=None, p1_cos=None, cpu=None, cpu_cos=None, fresh=True,
                        step_via_stick=False, from_stop_row=False):
    """Open General > Fighters through the real controller path, select target
    fighter(s)/costume(s), and press A on Apply Swap (row 4)."""
    d_before = sb.read()
    open_fighters_page(emu, fresh=fresh, from_stop_row=from_stop_row)
    cur_p1, cur_p1c, cur_cpu, cur_cpuc = sb.read_scratch()
    want_p1 = ROSTER_IDX[p1] if p1 is not None else cur_p1
    want_p1c = p1_cos if p1_cos is not None else (0 if (p1 is not None and want_p1 != cur_p1) else cur_p1c)
    want_cpu = ROSTER_IDX[cpu] if cpu is not None else cur_cpu
    want_cpuc = cpu_cos if cpu_cos is not None else (0 if (cpu is not None and want_cpu != cur_cpu) else cur_cpuc)

    if step_via_stick:
        # Drive every single row through real stick presses (row 0 -> 1 -> 2 -> 3 -> 4).
        # Row 0: P1 Fighter
        diff = want_p1 - cur_p1
        for _ in range(abs(diff)):
            emu.press(0, [], stick=LT.RIGHT if diff > 0 else LT.LEFT, frames=2, after=2)
        emu.press(0, [], stick=LT.DOWN, frames=2, after=3)  # Row 1: P1 Costume
        cur_p1c = sb.read_scratch()[1]
        diff = want_p1c - cur_p1c
        for _ in range(abs(diff)):
            emu.press(0, [], stick=LT.RIGHT if diff > 0 else LT.LEFT, frames=2, after=2)
        emu.press(0, [], stick=LT.DOWN, frames=2, after=3)  # Row 2: CPU Fighter
        diff = want_cpu - cur_cpu
        for _ in range(abs(diff)):
            emu.press(0, [], stick=LT.RIGHT if diff > 0 else LT.LEFT, frames=2, after=2)
        emu.press(0, [], stick=LT.DOWN, frames=2, after=3)  # Row 3: CPU Costume
        cur_cpuc = sb.read_scratch()[3]
        diff = want_cpuc - cur_cpuc
        for _ in range(abs(diff)):
            emu.press(0, [], stick=LT.RIGHT if diff > 0 else LT.LEFT, frames=2, after=2)
        emu.press(0, [], stick=LT.DOWN, frames=2, after=3)  # Row 4: Apply Swap
    else:
        sb.write_scratch(want_p1, want_p1c, want_cpu, want_cpuc)
        # Cursor starts on row 0 on fresh open, or on row 4 when reopening the page.
        if fresh:
            for _ in range(4):
                emu.press(0, [], stick=LT.DOWN, frames=2, after=3)

    emu.press(0, ["A"], frames=2, after=6)  # Apply Swap (also closes lab menu)
    return wait_swap_done(emu, sb, d_before["completedCount"])


def start_clean_match(emu, p1_name="Mario", cpu_name="Fox", stage="final_destination", pending_scenario=0):
    if nav.scene(emu)[0] == "scMelee":
        nav.finish_training(emu)
        emu.advance(45)
    p1_k, p1_i = ROSTER_INFO[p1_name]
    cpu_k, cpu_i = ROSTER_INFO[cpu_name]
    nav.start_quick_match(emu, stage=stage, p1=(p1_k, p1_i), cpu=(cpu_k, cpu_i), seed_rng=True,
                          pending_scenario=pending_scenario)
    emu.neutral(0)
    emu.advance(45)
    sb = SwapBlock(emu)
    sb.find()
    lab = LT.Lab(emu, [])
    base = lab.find_settings()
    return sb, base


def verify_match_exit_clean(emu, match_pos, res, label):
    nav.finish_training(emu)
    emu.advance(75)
    chunk = emu.log_text()[match_pos:]
    gone = FS.GONE_OBSERVED.findall(chunk)
    tsums = FS.TRACKER_SUMMARY.findall(chunk)
    unloads = L.rx(L.EXTRA_UNLOADED).findall(chunk)
    res.row(f"{label}: zero gone-while-observed", "0", str(len(gone)), len(gone) == 0)
    if tsums:
        reg, rem, lost, moved = (int(x) for x in tsums[-1])
        res.row(f"{label}: tracker s_lost == 0", "lost=0 reg==rem",
                f"reg={reg} rem={rem} lost={lost} moved={moved}",
                lost == 0 and moved == 0 and reg == rem and reg > 0)
    else:
        res.row(f"{label}: tracker summary logged", "present", "missing", False)
    res.row(f"{label}: extra unloaded to baseline", "yes",
            str([u[-1] for u in unloads]), len(unloads) >= 1 and unloads[-1][-1] == "yes")


# ---- scenarios --------------------------------------------------------------


def sc_p1_swap_and_costume(emu):
    res = CT.Result("p1-swap-and-costume")
    match_pos = len(emu.log_text())
    sb, base = start_clean_match(emu, "Mario", "Fox")
    d0 = sb.read()
    res.row("costume & AltCostume guards ok", "cos=1 alt=1",
            f"cos={d0['costumeHelperOk']} alt={d0['altCostumeOk']}",
            d0["costumeHelperOk"] == 1 and d0["altCostumeOk"] == 1)

    # Lock P1 damage to 42% so we confirm lockPercents() re-applies after swap.
    SP.set_player_percent(emu, base, 42, lock=True)
    emu.advance(4)

    # 1. Mario -> Falco costume 2 via full real-stick navigation.
    pos = len(emu.log_text())
    apply_swap_via_menu(emu, sb, p1="Falco", p1_cos=2, fresh=True, step_via_stick=True)
    p1_info = player_init(emu, 0)
    p1_icon = sel_char_icon(emu, 0)
    p1_sel_file = sel_char_color_file(emu, 0)
    fighters = LT.Fighters(emu)
    f_falco = fighters.by_player(0)
    dmg = fighters.damage(f_falco) if f_falco is not None else -1.0
    auto_ok = AUTO_SAVE_RE.search(emu.log_text()[pos:]) is not None
    res.row("P1 Falco c2 + CSS icon 0x13 + selChar CSS slot sync",
            "kind=0x15 cos=2 file!=0 selSlot==2 icon=0x13",
            f"kind={p1_info['kind']:#x} cos={p1_info['colorNo']} file={p1_info['colorFile']} "
            f"selSlot={p1_sel_file} icon={p1_icon:#x}",
            p1_info["kind"] == 0x15 and p1_info["colorNo"] == 2 and p1_info["colorFile"] != 0
            and p1_sel_file == p1_info["colorNo"] and p1_icon == 0x13)
    res.row("lockPercents re-applied 42% & auto-save fired", "dmg=42 auto=True",
            f"dmg={dmg:.1f} auto={auto_ok}", abs(dmg - 42.0) < 0.5 and auto_ok)

    saved, serr = FS.dpad_save(emu)
    emu.advance(15)
    loaded, lerr = FS.dpad_load(emu)
    res.row("post-swap Falco savestate save & load", "saved & loaded",
            f"saved={saved}({serr}) loaded={loaded}({lerr})", saved is not None and loaded == saved)

    SP.set_player_percent(emu, base, 0, lock=False)

    # 2. Falco -> Peach -> Kirby -> Ice Climbers.
    game = CT.Game(emu)
    for target, expect_partner in (("Peach", False), ("Kirby", False), ("Ice Climbers", True)):
        exp_kind, exp_icon = ROSTER_INFO[target]
        apply_swap_via_menu(emu, sb, p1=target, p1_cos=0, fresh=False)
        pi = player_init(emu, 0)
        ic = sel_char_icon(emu, 0)
        en = game.entry(0)
        has_partner = en is not None and en["fighters"][1] != 0
        s_f, s_e = FS.dpad_save(emu)
        emu.advance(12)
        l_f, l_e = FS.dpad_load(emu)
        res.row(f"P1 -> {target} spawn, icon & savestate",
                f"kind={exp_kind:#x} icon={exp_icon:#x} partner={expect_partner} ss=ok",
                f"kind={pi['kind']:#x} icon={ic:#x} partner={has_partner} ss={s_f}->{l_f}({s_e}/{l_e})",
                pi["kind"] == exp_kind and ic == exp_icon and has_partner == expect_partner
                and s_f is not None and l_f == s_f)

    verify_match_exit_clean(emu, match_pos, res, "p1-swap")
    return res


def sc_cpu_swap_mechanics_rng(emu):
    res = CT.Result("cpu-swap-mechanics-rng")
    match_pos = len(emu.log_text())
    sb, base = start_clean_match(emu, "Mario", "Fox")

    # Enable Dedede Waddle = Gordo (3), Mewtwo Shadow Ball = Full (3) & Hover = On (1),
    # Peach Turnip = Stitch Face, Peach F-Smash = Frying Pan.
    FM.set_u8(emu, base, FM.S_DEDEDE_WADDLE, 3)
    FM.set_u8(emu, base, FM.S_MEWTWO_BALL, 3)
    FM.set_u8(emu, base, FM.S_MEWTWO_HOVER, 1)
    FS.write_u8(emu, base + RNG.S_TURNIP, RNG.TURNIP_VALUES.index("Stitch Face Turnip"))
    FS.write_u8(emu, base + RNG.S_SMASH, RNG.SMASH_VALUES.index("Frying Pan"))
    emu.advance(6)

    # 1. CPU Fox -> Dedede: verify FitDedede.pac weights discovered & patched to Gordo (0/0/1/0).
    pos_ddd = len(emu.log_text())
    apply_swap_via_menu(emu, sb, cpu="Dedede", cpu_cos=0, fresh=True)
    emu.advance(10)
    ddd_logs = DEDEDE_FOUND_RE.findall(emu.log_text()[pos_ddd:])
    ddd_data = emu.u32(FT_COMMON_DATA + 12 * FT_DEDEDE)
    ddd_weights = None
    if emu.is_ram(ddd_data):
        tbl = emu.u32(ddd_data + DEDEDE_TABLE_OFF)
        if emu.is_ram(tbl):
            ddd_weights = struct.unpack(">4f", emu.read(tbl + DEDEDE_WEIGHTS_OFF, 16))
    res.row("CPU Dedede Waddle weights found & patched", "Gordo (0,0,100,0)",
            f"found={len(ddd_logs)} weights={ddd_weights}",
            bool(ddd_logs) and ddd_weights == (0.0, 0.0, 100.0, 0.0))

    # 2. CPU Dedede -> Mewtwo: verify Dedede restored pre-swap and Mewtwo mechanics apply live.
    pos_m2 = len(emu.log_text())
    apply_swap_via_menu(emu, sb, cpu="Mewtwo", cpu_cos=0, fresh=False)
    emu.advance(10)
    ddd_detached = DEDEDE_DETACH_RE.findall(emu.log_text()[pos_m2:])
    ddd_after = emu.u32(FT_COMMON_DATA + 12 * FT_DEDEDE)
    cpu_m2 = player_init(emu, 1)
    m2_view = CHG.FighterView(emu, 1)
    m2_ball = m2_view.la_int(65)
    m2_hover_used = m2_view.la_bit(115)
    res.row("Dedede weights restored pre-swap & Mewtwo mechanics live", "detach=1 data=0 ball=6 hoverUsed=0",
            f"detach={len(ddd_detached)} data={ddd_after:#x} cpu={cpu_m2['kind']:#x} ball={m2_ball} hoverUsed={m2_hover_used}",
            len(ddd_detached) >= 1 and ddd_after == 0 and cpu_m2["kind"] == 0x33
            and m2_ball == 6 and m2_hover_used == 0)

    # 3. CPU Mewtwo -> Peach: verify Peach live odds discovered & set to Never (-1).
    pos_peach = len(emu.log_text())
    apply_swap_via_menu(emu, sb, cpu="Peach", cpu_cos=0, fresh=False)
    emu.advance(10)
    peach_logs = RNG.ODDS_LINE.findall(emu.log_text()[pos_peach:])
    peach_data = FS.peach_common_data(emu)
    odds_ptr = emu.u32(peach_data + FS.DATA_ODDS) if emu.is_ram(peach_data) else 0
    odds_val = struct.unpack(">i", emu.read(odds_ptr, 4))[0] if emu.is_ram(odds_ptr) else None
    res.row("CPU Peach live odds found & Stitch Face active", "ok & odds=-1",
            f"logs={len(peach_logs)} odds={odds_val}",
            bool(peach_logs) and peach_logs[-1][3] == "ok" and odds_val == RNG.ODDS_NEVER)

    # 4. CPU Peach -> Fox: verify Peach odds restored pre-swap before FitPeach.pac freed.
    pos_fox = len(emu.log_text())
    apply_swap_via_menu(emu, sb, cpu="Fox", cpu_cos=0, fresh=False)
    emu.advance(10)
    peach_restored = PEACH_RESTORE_RE.findall(emu.log_text()[pos_fox:])
    peach_after = FS.peach_common_data(emu)
    res.row("Peach odds restored pre-swap & unloaded", "restore=1 data=0",
            f"restore={len(peach_restored)} data={peach_after:#x}",
            len(peach_restored) >= 1 and peach_after == 0)

    # 5. Exit match and verify zero stale detach writes on Peach or Dedede.
    pos_exit = len(emu.log_text())
    verify_match_exit_clean(emu, match_pos, res, "cpu-mech")
    exit_chunk = emu.log_text()[pos_exit:]
    stale_peach = [d for d in FS.DETACH_ODDS.findall(exit_chunk) if d[3] == "00000000"]
    stale_ddd = DEDEDE_DETACH_RE.findall(exit_chunk)
    res.row("zero stale .pac writes at match detach", "peach=0 ddd=0",
            f"peach={len(stale_peach)} ddd={len(stale_ddd)}",
            len(stale_peach) == 0 and len(stale_ddd) == 0)
    return res


def sc_simultaneous_swap(emu):
    res = CT.Result("simultaneous-swap")
    match_pos = len(emu.log_text())
    sb, _ = start_clean_match(emu, "Mario", "Fox")

    apply_swap_via_menu(emu, sb, p1="Marth", p1_cos=1, cpu="Sheik", cpu_cos=2, fresh=True)
    p1 = player_init(emu, 0)
    cpu = player_init(emu, 1)
    i1, i2 = sel_char_icon(emu, 0), sel_char_icon(emu, 1)
    res.row("both P1 Marth c1 & CPU Sheik c2 swapped in one close",
            "P1=0x13/c1/i0x11 CPU=0x0F/c2/i0x0F",
            f"P1={p1['kind']:#x}/c{p1['colorNo']}/i{i1:#x} CPU={cpu['kind']:#x}/c{cpu['colorNo']}/i{i2:#x}",
            p1["kind"] == 0x13 and p1["colorNo"] == 1 and i1 == 0x11
            and cpu["kind"] == 0x0F and cpu["colorNo"] == 2 and i2 == 0x0F)

    s_f, s_e = FS.dpad_save(emu)
    emu.advance(12)
    l_f, l_e = FS.dpad_load(emu)
    res.row("post-simultaneous savestate save & load", "saved & loaded",
            f"saved={s_f}({s_e}) loaded={l_f}({l_e})", s_f is not None and l_f == s_f)

    verify_match_exit_clean(emu, match_pos, res, "simultaneous")
    return res


def sc_active_scenario_and_recording_cleanup(emu):
    res = CT.Result("active-scenario-and-recording-cleanup")
    match_pos = len(emu.log_text())
    sb, base = start_clean_match(emu, "Mario", "Fox", pending_scenario=0xFF)
    scen = SP.ScenarioBlock(emu)
    scen.find()

    # Record baseline cpu.options before activating Shield Pressure scenario.
    orig_cpu_opts = SP.read_cpu_opts(emu, base)
    scen.set_menu(SP.SCEN_SHIELD_PRESSURE, auto_reset=1, side=SP.SIDE_RIGHT)
    emu.advance(8)
    sd_before = scen.read()
    res.row("Scenario Shield Pressure active before swap", "preset=4 snap=1",
            f"preset={sd_before['activePreset']} snap={sd_before['snapshotActive']}",
            sd_before["activePreset"] == SP.SCEN_SHIELD_PRESSURE and sd_before["snapshotActive"] == 1)

    # Swap P1 Mario -> Captain Falcon while scenario is active: scenario must be
    # preserved and cleanly reset for the new fighter, and turning it Off later
    # must still restore the original pre-scenario CPU options byte-for-byte.
    pos_sc = len(emu.log_text())
    apply_swap_via_menu(emu, sb, p1="Captain Falcon", p1_cos=0, fresh=True)
    emu.advance(8)
    sd_after = scen.read()
    chunk_sc = emu.log_text()[pos_sc:]
    deact_logged = SCEN_DEACT_RE.search(chunk_sc) is not None
    restore_m = SCEN_RESTORE_RE.search(chunk_sc)
    res.row("Scenario preserved & reset across fighter swap", "preset=4 snap=1 resets+ log=True",
            f"preset={sd_after['activePreset']} snap={sd_after['snapshotActive']} "
            f"resets={sd_before['resetCount']}->{sd_after['resetCount']} "
            f"deact={deact_logged} restore={restore_m.group(1) if restore_m else None}",
            sd_after["activePreset"] == SP.SCEN_SHIELD_PRESSURE and sd_after["snapshotActive"] == 1
            and sd_after["resetCount"] > sd_before["resetCount"]
            and deact_logged and restore_m is not None and int(restore_m.group(1)) == SP.SCEN_SHIELD_PRESSURE)

    scen.set_menu(SP.SCEN_OFF, auto_reset=1, side=SP.SIDE_RIGHT)
    emu.advance(6)
    sd_off = scen.read()
    restored_opts = SP.read_cpu_opts(emu, base)
    res.row("Scenario Off after swap restores original settings", "preset=0 snap=0 exact=True",
            f"preset={sd_off['activePreset']} snap={sd_off['snapshotActive']} exact={restored_opts == orig_cpu_opts}",
            sd_off["activePreset"] == SP.SCEN_OFF and sd_off["snapshotActive"] == 0
            and restored_opts == orig_cpu_opts)

    # Now save Recording positions and enter CPU Control mode (which assigns P1's pad to CPU).
    orig_cpu_ctrl = player_init(emu, 1)["controller"]
    p1_ctrl = player_init(emu, 0)["controller"]
    rec = RT.Rec(emu)
    rec.find()
    rec.cpu_control(True)
    rec.request("save")
    emu.advance(12)
    rec.set(cpuMode=RT.CPU_MODE["Control"])
    rec.request("cpu-mode")
    emu.advance(12)
    st_during = rec.status()
    cpu_ctrl_during = player_init(emu, 1)["controller"]
    saved_during = bool(st_during["flags"] & RT.FLAG_SAVED)
    swapped_during = bool(st_during["flags"] & RT.FLAG_SWAPPED)
    res.row("Recording CPU Control active before swap", f"saved=True swapped=True ctrl={p1_ctrl}",
            f"saved={saved_during} swapped={swapped_during} ctrl={cpu_ctrl_during} (orig={orig_cpu_ctrl})",
            saved_during and swapped_during and cpu_ctrl_during == p1_ctrl)

    # Swap CPU Fox -> Luigi while Recording CPU Control is active.
    apply_swap_via_menu(emu, sb, cpu="Luigi", cpu_cos=0, fresh=True, from_stop_row=True)
    st_after = rec.status()
    cpu_after = player_init(emu, 1)
    saved_after = bool(st_after["flags"] & RT.FLAG_SAVED)
    swapped_after = bool(st_after["flags"] & RT.FLAG_SWAPPED)
    res.row("Recording cleared & CPU controllerNo restored", f"saved=False swapped=False ctrl={orig_cpu_ctrl} kind=0x09",
            f"saved={saved_after} swapped={swapped_after} ctrl={cpu_after['controller']} kind={cpu_after['kind']:#x}",
            (not saved_after) and (not swapped_after)
            and cpu_after["controller"] == orig_cpu_ctrl and cpu_after["kind"] == 0x09)

    s_f, s_e = FS.dpad_save(emu)
    emu.advance(12)
    l_f, l_e = FS.dpad_load(emu)
    res.row("post-cleanup savestate save & load", "saved & loaded",
            f"saved={s_f}({s_e}) loaded={l_f}({l_e})", s_f is not None and l_f == s_f)

    verify_match_exit_clean(emu, match_pos, res, "cleanup")
    return res


def sc_stress_swaps(emu):
    res = CT.Result("stress-swaps")
    match_pos = len(emu.log_text())
    sb, _ = start_clean_match(emu, "Mario", "Fox")
    heaps_before = L.heap_table(emu)

    # 12 consecutive swaps across heavy / item / sub-fighter / clone characters.
    steps = [
        {"p1": "Kirby"},
        {"cpu": "Ice Climbers"},
        {"p1": "Zelda"},
        {"cpu": "Sheik"},
        {"p1": "Samus"},
        {"cpu": "Zero Suit Samus"},
        {"p1": "Peach", "p1_cos": 1},
        {"cpu": "Snake", "cpu_cos": 1},
        {"p1": "Wario", "p1_cos": 0},
        {"cpu": "Charizard"},
        {"p1": "Roy", "cpu": "Mewtwo"},
        {"p1": "Kirby", "cpu": "Ice Climbers"},
    ]
    all_ok = True
    for i, st in enumerate(steps):
        f0 = nav.game_frame(emu)
        apply_swap_via_menu(emu, sb, p1=st.get("p1"), p1_cos=st.get("p1_cos"),
                            cpu=st.get("cpu"), cpu_cos=st.get("cpu_cos"), fresh=(i == 0))
        emu.advance(20)
        f1 = nav.game_frame(emu)
        table = L.heap_table(emu)
        poke = table.get("PokemonResource")
        of4 = table.get("OverlayFighter4")
        p1_now, cpu_now = player_init(emu, 0), player_init(emu, 1)
        ok_p1 = ("p1" not in st) or (p1_now["kind"] == ROSTER_INFO[st["p1"]][0])
        ok_cpu = ("cpu" not in st) or (cpu_now["kind"] == ROSTER_INFO[st["cpu"]][0])
        ok_step = (f1 > f0 + 10) and (poke is not None and poke[2] == 2) and (of4 is not None and of4[2] == 0) and ok_p1 and ok_cpu
        if not ok_step:
            all_ok = False
            res.note(f"step {i + 1} {st} failed: frames {f0}->{f1} pokemon={poke} of4={of4} p1={p1_now} cpu={cpu_now}")
    res.row("12 consecutive heavy/sub-fighter swaps ran cleanly", "12/12 ok",
            "12/12 ok" if all_ok else "FAILED", all_ok)

    heaps_after = L.heap_table(emu)
    poke_after = heaps_after.get("PokemonResource")
    of4_after = heaps_after.get("OverlayFighter4")
    # Confirm PokemonResource holds extra + extra_lab (2 blocks) and OverlayFighter4 stays empty after 12 swaps.
    res.row("PokemonResource holds extra + extra_lab and OverlayFighter4 empty", "pokemon=2, of4=0",
            f"pokemon={poke_after} of4={of4_after}",
            poke_after is not None and poke_after[2] == 2 and of4_after is not None and of4_after[2] == 0)

    for hname in ("OverlayFighter1", "OverlayFighter2", "Fighter1Resoruce", "Fighter2Resoruce",
                  "Fighter1Instance", "Fighter2Instance", "IteamResource", "Effect"):
        hb = heaps_before.get(hname)
        ha = heaps_after.get(hname)
        if hb and ha:
            res.note(f"heap {hname}: blocks {hb[2]}->{ha[2]} used {hb[3]:#x}->{ha[3]:#x}")

    # Verify savestate fits & restores even on final Kirby vs Ice Climbers state!
    s_f, s_e = FS.dpad_save(emu)
    emu.advance(15)
    l_f, l_e = FS.dpad_load(emu)
    res.row("post-stress Kirby vs Ice Climbers savestate", "saved & loaded",
            f"saved={s_f}({s_e}) loaded={l_f}({l_e})", s_f is not None and l_f == s_f)

    verify_match_exit_clean(emu, match_pos, res, "stress")
    css_heaps = FS.fighter_heaps_snapshot(emu)
    leaked = {k: v for k, v in css_heaps.items()
              if not re.fullmatch(r"Fighter[1-4]Resoruce", k) and v[2] != 0}
    res.row("fighter instance/res2/overlay heaps empty on CSS", "0 leaked",
            f"{leaked}", len(leaked) == 0)
    return res


def sc_r_z_l_loads(emu):
    """Real-controller P+ CSS R-load (AltR), Z-load (AltZ), and L-load (Special
    Fighter) verification: entry load, Heaps::Network reserve, D-pad savestate,
    Fighter Swap out (clearing AltCostume.asm latch), post-swap savestate, and
    clean LIFO unload."""
    res = CT.Result("r-z-l-loads")

    cases = [
        # (tag, css_p1, hold_btn, want_kind, want_color_file, want_alt_word, swap_to)
        ("R-load Link (FitLinkAltR)", "link", "R", 0x02, 61, 2, "Mario"),
        ("Z-load Ganondorf (FitGanonAltZ)", "ganondorf", "Z", 0x16, 62, 1, "Peach"),
        ("L-load Bowser -> Giga Bowser", "bowser", "L", 0x2C, None, 0, "Sopo"),
    ]

    for tag, css_p1, hold_btn, want_kind, want_cf, want_alt, swap_to in cases:
        match_pos = len(emu.log_text())
        sb = _start_training_with_css_hold(emu, css_p1, "fox", hold_btn)
        p1 = player_init(emu, 0)
        alt_before = sel_char_alt_word(emu, 0)
        net_largest, net_blocks = _network_largest_free(emu)
        tbl = L.heap_table(emu)
        poke = tbl.get("PokemonResource")
        assist = tbl.get("AssistFigureResource")

        cf_ok = (want_cf is None) or (p1["colorFile"] == want_cf)
        alt_ok = (alt_before == want_alt)
        res.row(f"{tag}: CSS hold loaded expected fighter/costume",
                f"kind={want_kind:#x} cf={want_cf} altWord={want_alt}",
                f"kind={p1['kind']:#x} cf={p1['colorFile']} altWord={alt_before}",
                p1["kind"] == want_kind and cf_ok and alt_ok)
        res.row(f"{tag}: Heaps::Network reserve + extra/extra2 MEM2 heaps",
                f"net>={MIN_NETWORK_FREE:#x} (1 blk), poke=2, assist>=1",
                f"net={net_largest:#x} ({net_blocks} blk), poke={poke[2] if poke else None}, assist={assist[2] if assist else None}",
                net_largest >= MIN_NETWORK_FREE and net_blocks == 1
                and poke is not None and poke[2] == 2 and assist is not None and assist[2] >= 1)

        # D-pad savestate save & load on the R/Z/L-loaded fighter.
        sf1, se1 = FS.dpad_save(emu)
        emu.advance(15)
        lf1, le1 = FS.dpad_load(emu)
        res.row(f"{tag}: D-pad savestate save & load", "saved & loaded",
                f"saved={sf1}({se1}) loaded={lf1}({le1})", sf1 is not None and lf1 == sf1)

        # Fighter Swap out of the R/Z/L-loaded fighter and verify AltCostume.asm
        # word clears so m_colorFileNo never gets overwritten back to 61/62.
        d = apply_swap_via_menu(emu, sb, p1=swap_to, p1_cos=0, fresh=True)
        emu.advance(12)
        p1_after = player_init(emu, 0)
        alt_after = sel_char_alt_word(emu, 0)
        want_swap_kind = ROSTER_INFO[swap_to][0]
        res.row(f"{tag}: Fighter Swap -> {swap_to} clears AltCostume latch",
                f"kind={want_swap_kind:#x} cf!=61/62 altWord=0",
                f"kind={p1_after['kind']:#x} cf={p1_after['colorFile']} altWord={alt_after} comp={d['completedCount']}",
                p1_after["kind"] == want_swap_kind and p1_after["colorFile"] not in (61, 62) and alt_after == 0)

        # For Giga Bowser L-load, also chain Special -> standard fighter swap (Sopo -> Mario).
        if swap_to == "Sopo":
            d2 = apply_swap_via_menu(emu, sb, p1="Mario", p1_cos=0, fresh=False)
            p1_m = player_init(emu, 0)
            res.row(f"{tag}: chained swap Sopo -> Mario", "kind=0x0",
                    f"kind={p1_m['kind']:#x} comp={d2['completedCount']}", p1_m["kind"] == 0x00)

        # Post-swap D-pad savestate save & load.
        sf2, se2 = FS.dpad_save(emu)
        emu.advance(15)
        lf2, le2 = FS.dpad_load(emu)
        res.row(f"{tag}: post-swap D-pad savestate", "saved & loaded",
                f"saved={sf2}({se2}) loaded={lf2}({le2})", sf2 is not None and lf2 == sf2)

        verify_match_exit_clean(emu, match_pos, res, tag)
        css_heaps = FS.fighter_heaps_snapshot(emu)
        leaked = {k: v for k, v in css_heaps.items()
                  if not re.fullmatch(r"Fighter[1-4]Resoruce", k) and v[2] != 0}
        res.row(f"{tag}: zero leaked fighter heaps on CSS", "0 leaked", f"{leaked}", len(leaked) == 0)

    return res


def read_css_area(emu, area_idx):
    """Read live muSelCharPlayerArea fields on Training CSS."""
    mgr = emu.ptr(nav.SCENE_MANAGER)
    if mgr is None:
        return None
    scene = emu.ptr(mgr + 0x04)
    if scene is None:
        return None
    task = emu.ptr(scene + nav.CSS_TASK)
    if task is None:
        return None
    area = emu.ptr(task + nav.CSS_AREAS + 4 * area_idx)
    if area is None:
        return None
    return {
        "icon": emu.u32(area + nav.AREA_CHARACTER),
        "colorNo": emu.u32(area + nav.AREA_COSTUME),
        "nameId": struct.unpack(">i", emu.read(area + 0x1C8, 4))[0],
    }


def read_ft_pose(emu, ft_ptr):
    """Read (x, y, lr, air, status) directly from a live Fighter*."""
    acc = emu.ptr(ft_ptr + 0x60)
    mods = emu.read(emu.ptr(acc + 0xD8), 0x78)
    posture = struct.unpack_from(">I", mods, 0x0C)[0]
    situation = struct.unpack_from(">I", mods, 0x14)[0]
    status_mod = struct.unpack_from(">I", mods, 0x70)[0]
    return {
        "x": emu.f32(posture + 0x0C),
        "y": emu.f32(posture + 0x10),
        "lr": emu.f32(posture + 0x40),
        "air": emu.u32(situation + 0x2C) == 2,
        "status": emu.u32(status_mod + 0x34),
    }


def sc_css_portrait_card_safety(emu):
    """CSS Blank Portrait Card regression: mid-match Fighter Swap with non-zero
    costumes -> return to CSS -> L+R mode switch -> assert valid gmSelCharData
    +0x05/+0x06 and live muSelCharPlayerArea portrait fields (zero blank card)."""
    res = CT.Result("css-portrait-card-safety")
    match_pos = len(emu.log_text())
    sb, _base = start_clean_match(emu, "Mario", "Fox")

    # Mid-match swap P1 -> Falco c2 and CPU -> Fox c4 (both non-zero costumes).
    apply_swap_via_menu(emu, sb, p1="Falco", p1_cos=2, cpu="Fox", cpu_cos=4, fresh=True)
    p1_m = player_init(emu, 0)
    cpu_m = player_init(emu, 1)
    p1_sel5 = sel_char_color_file(emu, 0)
    cpu_sel5 = sel_char_color_file(emu, 1)
    res.row("in-match swap wrote CSS slot indices to gmSelCharData +0x05",
            "p1Slot=2 cpuSlot=4",
            f"p1(cos={p1_m['colorNo']},file={p1_m['colorFile']},sel5={p1_sel5}) "
            f"cpu(cos={cpu_m['colorNo']},file={cpu_m['colorFile']},sel5={cpu_sel5})",
            p1_m["kind"] == 0x15 and p1_m["colorNo"] == 2 and p1_sel5 == 2
            and cpu_m["kind"] == 0x07 and cpu_m["colorNo"] == 4 and cpu_sel5 == 4)

    # Return to CSS and dismiss Boot Launcher onto Training Lab.
    verify_match_exit_clean(emu, match_pos, res, "css-portrait-exit")
    emu.wait_for("CSS scene after swap exit", lambda: nav.scene(emu)[0] == "scSelctCharacter", 240, every=2)
    emu.advance(15)
    if nav.drill_list_state(emu) == "open":
        emu.press(0, ["A"], frames=3, after=20)
        emu.wait_for("boot launcher close on CSS", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
    emu.advance(15)

    a0 = read_css_area(emu, 0)
    a1 = read_css_area(emu, 1)
    sel5_p1 = sel_char_color_file(emu, 0)
    sel5_cpu = sel_char_color_file(emu, 1)
    res.row("CSS return portrait cards valid (no out-of-range costume)",
            "a0=(icon=0x13,col=2) a1=(icon=0x07,col=4)",
            f"a0={a0} a1={a1} sel5=({sel5_p1},{sel5_cpu})",
            a0 is not None and a1 is not None
            and a0["icon"] == 0x13 and a0["colorNo"] == 2 and -1 <= a0["nameId"] <= 0x78
            and a1["icon"] == 0x07 and a1["colorNo"] == 4 and -1 <= a1["nameId"] <= 0x78
            and sel5_p1 == 2 and sel5_cpu == 4)

    # Trigger L+R mode switch on CSS to row 7 (Wavedash, 1P Solo),
    # which forces select::reopen() and a full scSelCharacter rebuild.
    attach_before = len(re.findall(r"\] menu: attached", emu.synced_log_text()))
    emu.press(0, ["L", "R"], frames=4, after=15)
    emu.wait_for("L+R launcher reopen", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
    emu.advance(8)
    for _ in range(7):
        emu.press(0, [], stick=LT.DOWN, frames=2, after=5)
    emu.press(0, ["A"], frames=3, after=30)
    emu.wait_for("CSS reopen for Wavedash Solo",
                 lambda: len(re.findall(r"\] menu: attached", emu.synced_log_text())) > attach_before
                 and nav.scene(emu)[0] == "scSelctCharacter" and nav.drill_list_state(emu) == "closed",
                 300, every=3)
    emu.advance(20)
    a0_mode = read_css_area(emu, 0)
    sel5_mode_p1 = sel_char_color_file(emu, 0)
    res.row("L+R mode switch (select::reopen) keeps P1 CSS portrait card intact",
            "a0 icon=0x13 colorNo=2 nameId<=0x78 sel5=2",
            f"a0={a0_mode} sel5={sel5_mode_p1}",
            a0_mode is not None and a0_mode["icon"] == 0x13 and a0_mode["colorNo"] == 2
            and -1 <= a0_mode["nameId"] <= 0x78 and sel5_mode_p1 == 2)

    # Switch back to Training Lab (row 0, 2-area) via L+R and verify both portrait cards stay valid.
    attach_mid = len(re.findall(r"\] menu: attached", emu.synced_log_text()))
    emu.press(0, ["L", "R"], frames=4, after=15)
    emu.wait_for("L+R launcher reopen 2", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
    emu.advance(8)
    for _ in range(7):
        emu.press(0, [], stick=LT.UP, frames=2, after=5)
    emu.press(0, ["A"], frames=3, after=30)
    emu.wait_for("CSS reopen back to Training Lab",
                 lambda: len(re.findall(r"\] menu: attached", emu.synced_log_text())) > attach_mid
                 and nav.scene(emu)[0] == "scSelctCharacter" and nav.drill_list_state(emu) == "closed",
                 300, every=3)
    emu.advance(20)
    a0_back = read_css_area(emu, 0)
    a1_back = read_css_area(emu, 1)
    sel5_back = (sel_char_color_file(emu, 0), sel_char_color_file(emu, 1))
    res.row("L+R return to Training Lab preserves P1 & CPU portrait cards",
            "a0=(0x13,2) a1=(0x07,4) sel5=(2,4)",
            f"a0={a0_back} a1={a1_back} sel5={sel5_back}",
            a0_back is not None and a1_back is not None
            and a0_back["icon"] == 0x13 and a0_back["colorNo"] == 2 and -1 <= a0_back["nameId"] <= 0x78
            and a1_back["icon"] == 0x07 and a1_back["colorNo"] == 4 and -1 <= a1_back["nameId"] <= 0x78
            and sel5_back == (2, 4))
    return res


def sc_ice_climbers_place_cpu_nana(emu):
    """Live Ice Climbers D-Pad Down = Place CPU Nana-safety regression:
    verifies diagonal D-Down+D-Right rejection, clean D-Down warping Popo ~13u
    in front of P1 facing P1 and Nana ~6u behind Popo grounded on the same
    surface, and Nana staying calmly beside Popo for 35 frames after warp."""
    res = CT.Result("ice-climbers-place-cpu-nana")
    match_pos = len(emu.log_text())
    sb, base = start_clean_match(emu, "Mario", "Fox")

    # Confirm D-Pad Down defaults to Place CPU (0).
    dpad_down_val = emu.u8(base + 31)
    res.row("D-Pad Down defaults to Place CPU (0)", "0", str(dpad_down_val), dpad_down_val == 0)

    # Swap CPU to Ice Climbers (Popo + Nana).
    apply_swap_via_menu(emu, sb, cpu="Ice Climbers", cpu_cos=0, fresh=True)
    game = CT.Game(emu)
    en_p1 = game.entry(0)
    en_ic = game.entry(1)
    p1_ptr = en_p1["fighters"][0]
    popo_ptr = en_ic["fighters"][0]
    nana_ptr = en_ic["fighters"][1]
    res.row("CPU swapped to Ice Climbers with live Popo + Nana", "both non-zero",
            f"popo={popo_ptr:#x} nana={nana_ptr:#x}",
            emu.is_ram(popo_ptr) and emu.is_ram(nana_ptr))

    # Walk P1 safely onto the center-left/right stage floor (~80u from Popo, never off-ledge).
    popo_init = read_ft_pose(emu, popo_ptr)
    target_x = -20.0 if popo_init["x"] >= 0.0 else 20.0
    for _ in range(90):
        p1_cur = read_ft_pose(emu, p1_ptr)
        if abs(p1_cur["x"] - target_x) <= 5.0 and not p1_cur["air"]:
            break
        stick_move = (205, 128) if p1_cur["x"] < target_x else (50, 128)
        emu.hold(0, stick=stick_move)
        emu.advance(2)
    emu.neutral(0)
    emu.advance(18)

    p1_pre = read_ft_pose(emu, p1_ptr)
    popo_pre = read_ft_pose(emu, popo_ptr)
    nana_pre = read_ft_pose(emu, nana_ptr)
    res.note(f"pre-warp: P1=({p1_pre['x']:.1f},{p1_pre['y']:.1f},lr={p1_pre['lr']:+.0f}) "
             f"Popo=({popo_pre['x']:.1f},{popo_pre['y']:.1f}) Nana=({nana_pre['x']:.1f},{nana_pre['y']:.1f})")

    # Diagonal press (D-Down + D-Right) must NOT trigger Place CPU.
    emu.hold(0, buttons=["DDOWN", "DRIGHT"])
    emu.advance(3)
    emu.neutral(0)
    emu.advance(6)
    popo_diag = read_ft_pose(emu, popo_ptr)
    diag_moved = abs(popo_diag["x"] - popo_pre["x"])
    res.row("diagonal D-Down+D-Right rejected (no Place CPU)", "delta < 4u",
            f"popo x {popo_pre['x']:.1f} -> {popo_diag['x']:.1f} (delta={diag_moved:.2f})",
            diag_moved < 4.0)

    # Clean D-Pad Down tap warps Popo ~13u in front of P1 (facing P1) and Nana behind Popo grounded.
    emu.hold(0, buttons=["DDOWN"])
    warp_frame = None
    popo_w = nana_w = p1_w = None
    f_trace = []
    for fi in range(6):
        emu.advance(1)
        if fi == 1:
            emu.neutral(0)
        pp_i = read_ft_pose(emu, popo_ptr)
        nn_i = read_ft_pose(emu, nana_ptr)
        f_trace.append((fi + 1, round(pp_i["x"], 2), hex(pp_i["status"]), round(nn_i["x"], 2), hex(nn_i["status"])))
        if warp_frame is None and abs(pp_i["x"] - popo_pre["x"]) > 15.0:
            warp_frame = fi + 1
        elif warp_frame is not None and popo_w is None:
            popo_w = pp_i
            nana_w = nn_i
            p1_w = read_ft_pose(emu, p1_ptr)
    res.note(f"warp f1..6 (f, popoX, popoSt, nanaX, nanaSt): {f_trace}")
    if popo_w is None:
        popo_w = read_ft_pose(emu, popo_ptr)
        nana_w = read_ft_pose(emu, nana_ptr)
        p1_w = read_ft_pose(emu, p1_ptr)
    dx_popo = popo_w["x"] - p1_w["x"]
    dx_nana_popo = nana_w["x"] - popo_w["x"]
    popo_faces_p1 = (dx_popo * popo_w["lr"]) < 0.0
    nana_behind_popo = (dx_nana_popo * dx_popo) > 0.0
    res.row("clean D-Down warps Popo ~13u ahead facing P1 & Nana behind grounded",
            "6<=|dx_p|<=18, facesP1, 3<=|dx_n|<=12, behind, grounded",
            f"f={warp_frame} P1.x={p1_w['x']:.1f} Popo=({popo_w['x']:.1f},{popo_w['y']:.1f},lr={popo_w['lr']:+.0f},air={popo_w['air']}) "
            f"Nana=({nana_w['x']:.1f},{nana_w['y']:.1f},st={nana_w['status']:#x},air={nana_w['air']}) "
            f"dxP={dx_popo:+.1f} dxNP={dx_nana_popo:+.1f}",
            warp_frame is not None and 6.0 <= abs(dx_popo) <= 18.0 and popo_faces_p1 and not popo_w["air"]
            and 3.0 <= abs(dx_nana_popo) <= 12.0 and nana_behind_popo and not nana_w["air"]
            and abs(nana_w["x"] - nana_pre["x"]) > 35.0)

    # Advance 35 frames and verify Nana stays grounded in Wait (0x0), never sprints back
    # toward Popo's old pre-warp x, and converges calmly right beside Popo.
    min_dist_to_old = 999.0
    nana_calm = True
    seps = []
    samples = []
    for step_i in range(7):
        emu.advance(5)
        pp = read_ft_pose(emu, popo_ptr)
        nn = read_ft_pose(emu, nana_ptr)
        sep = abs(nn["x"] - pp["x"])
        d_old = abs(nn["x"] - popo_pre["x"])
        min_dist_to_old = min(min_dist_to_old, d_old)
        if nn["status"] != 0 or nn["air"]:
            nana_calm = False
        seps.append(sep)
        samples.append((5 * (step_i + 1), round(pp["x"], 1), round(nn["x"], 1), round(sep, 1), hex(nn["status"])))
    converging = all(seps[i + 1] <= seps[i] + 0.1 for i in range(len(seps) - 1))
    res.note(f"post-warp 35f trace (f, popoX, nanaX, sep, nanaSt): {samples}")
    res.row("Nana stays calmly grounded in Wait & converges beside Popo for 35f",
            "calmWait, converging, final_sep<=6u, min_dist_to_old>35u",
            f"calm={nana_calm} converging={converging} final_sep={seps[-1]:.2f} min_dist_to_old={min_dist_to_old:.2f}",
            nana_calm and converging and seps[-1] <= 6.0 and min_dist_to_old > 35.0)

    verify_match_exit_clean(emu, match_pos, res, "ic-place-cpu")
    return res


ALL_SCENARIOS = [
    ("p1-swap-and-costume", sc_p1_swap_and_costume),
    ("cpu-swap-mechanics-rng", sc_cpu_swap_mechanics_rng),
    ("simultaneous-swap", sc_simultaneous_swap),
    ("active-scenario-and-recording-cleanup", sc_active_scenario_and_recording_cleanup),
    ("stress-swaps", sc_stress_swaps),
    ("r-z-l-loads", sc_r_z_l_loads),
    ("css-portrait-card-safety", sc_css_portrait_card_safety),
    ("ice-climbers-place-cpu-nana", sc_ice_climbers_place_cpu_nana),
]


def cmd_test_fighter_swap(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-fighter-swap")
    ap.add_argument("rel")
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--list", action="store_true")
    opts = ap.parse_args(rest)

    wanted = [(name, fn) for name, fn in ALL_SCENARIOS if not opts.only or name in opts.only]
    if opts.list:
        for name, _ in wanted:
            print(name)
        return 0
    if not wanted:
        E.die(f"no scenarios matched --only {opts.only!r}")

    label = "test-fighter-swap"
    backend = E.headless_backend()
    t0 = time.monotonic()
    why, step, log_path, results = "", "boot", "", []

    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            try:
                nav.boot_to_training_css(emu)
                for name, fn in wanted:
                    step = name
                    emu.mark(f"fighter-swap: {name}")
                    try:
                        res = fn(emu)
                    except (SwapError, Timeout, nav.NavError, HarnessError, LT.LabError) as exc:
                        res = CT.Result(name)
                        res.check(f"{name} stopped: {exc}", False)
                    print(f"{res.name}: {'PASS' if res.ok else 'FAIL'}", flush=True)
                    for line in res.lines:
                        print("  " + line, flush=True)
                    results.append(res)
            except (Timeout, nav.NavError, HarnessError, SwapError, LT.LabError) as exc:
                why = f"{step}: {exc}"
    except (OSError, HarnessError, Timeout, ValueError) as exc:
        why = why or f"{step}: {exc}"

    log = E.read_log(log_path) if log_path else ""
    bad = L.problems(log)
    for line in bad:
        print(f"problem: {line}")
    if not why and bad:
        why = "problem lines in the log"
    if not why and any(not r.ok for r in results):
        why = "one or more scenarios failed"
    print(f"time: {time.monotonic() - t0:.1f}s")
    if why:
        return L.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0
