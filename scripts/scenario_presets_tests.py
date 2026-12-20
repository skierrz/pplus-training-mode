"""Emulator tests for Unified P+ Lab Scenario Presets (src/extra/scenario_presets.*).

  test-scenarios REL [--only NAME ...] [--list]

Runs across Final Destination and Battlefield (Mario vs Fox, plus Mario vs Ness
for P+ Multi-Hit SDI PK Fire):
  - Off default (no warps / overrides) + Off -> Preset -> Preset -> Off exact
    byte-for-byte restoration of cpu.options and comboTrainer, plus opening
    General > Scenarios (row 12) via real controller input.
  - All 10 presets: Combo Lab, Techchase, Edgeguard, Shield Pressure,
    OoS / Reversal, Shield Drop (Battlefield live platform + Guard->Pass
    detection + FD platless fallback), Ledgetech (1-frame noclip Correct_None
    -> Correct_Air + auto-reset), Slide-Off (FD lip + Battlefield platform),
    Grab Escape (live capture frame count + escape detection), and
    P+ Multi-Hit SDI (live Ness PK Fire hitlag SDI displacement + escape).
"""
import argparse
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import plugin_input as PI  # noqa: E402
import recovery_combo_tests as RC  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

CHARS = {
    "mario": (0x00, 0x00),
    "fox": (0x07, 0x07),
    "pikachu": (0x08, 0x08),
    "ness": (0x0B, 0x0B),
    "bowser": (0x0C, 0x0C),
    "peach": (0x0D, 0x0D),
    "marth": (0x13, 0x11),
    "wario": (0x17, 0x15),
    "meta_knight": (0x18, 0x16),
    "olimar": (0x1A, 0x18),
    "lucas": (0x1B, 0x19),
    "diddy_kong": (0x1C, 0x1A),
    "ivysaur": (0x22, 0x2C),
    "jigglypuff": (0x27, 0x23),
    "snake": (0x2A, 0x26),
}

# ScenarioDebugBlock layout (src/extra/scenario_presets.cpp, 0x50 bytes).
SCENARIO_MAGIC = 0x544D5343  # "TMSC"
SCENARIO_LOG = re.compile(r"scenarios: debug block ([0-9a-f]{8})")
SCENARIO_FMT = ">9I6f20B"
SCENARIO_SIZE = 0x50

# Settings offsets (src/main/settings.h).
SET_PLAYER_INF_SHIELD = 20
SET_CPU_OPTIONS = 123
CPU_OPTIONS_SIZE = 61
SET_COMBO = 416
COMBO_SIZE = 16

# ScenarioId (src/extra/scenario_presets_core.h).
SCEN_OFF = 0
SCEN_COMBO_LAB = 1
SCEN_TECHCHASE = 2
SCEN_EDGEGUARD = 3
SCEN_SHIELD_PRESSURE = 4
SCEN_SHIELD_DROP = 5
SCEN_LEDGETECH = 6
SCEN_SLIDE_OFF = 7
SCEN_GRAB_ESCAPE = 8
SCEN_MULTI_HIT_SDI = 9
SCEN_CROUCH_CANCEL = 10

SIDE_RIGHT, SIDE_LEFT, SIDE_RANDOM, SIDE_ALTERNATE = 0, 1, 2, 3
VAR_OFF, VAR_LOW, VAR_MED, VAR_HIGH = 0, 1, 2, 3
MH_AUTO, MH_NAIR, MH_FAIR, MH_UP_AIR, MH_DOWN_AIR = 0, 1, 2, 3, 4
MH_RAPID_JAB, MH_UP_B, MH_SIDE_B, MH_DOWN_B = 5, 6, 7, 8
OOS_GRAB, OOS_UP_B, OOS_UPSMASH, OOS_DOWN_B, OOS_SPOTDODGE, OOS_ROLL_AWAY, OOS_SH_NAIR, OOS_SH_BAIR, OOS_WAVEDASH, OOS_RANDOM, OOS_CUSTOM = (
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10
)
LT_SPAWN_CLOSE_LOW, LT_SPAWN_DEEP_LOW, LT_SPAWN_FAR_OUT, LT_SPAWN_HIGH, LT_SPAWN_RANDOM = 0, 1, 2, 3, 4
LT_DJ_AVAIL, LT_DJ_SPENT = 0, 1
LT_ATK_FSMASH, LT_ATK_DSMASH, LT_ATK_DTILT, LT_ATK_FTILT, LT_ATK_OFF_DAIR, LT_ATK_LEDGE_BAIR, LT_ATK_RANDOM = (
    0, 1, 2, 3, 4, 5, 6
)
LT_ATK_DAIR = LT_ATK_OFF_DAIR
SD_PLAT_LEFT, SD_PLAT_RIGHT, SD_PLAT_TOP, SD_PLAT_RANDOM = 0, 1, 2, 3
SD_SPACE_CLOSE, SD_SPACE_UNDER, SD_SPACE_FAR, SD_SPACE_RANDOM = 0, 1, 2, 3
SD_FACE_TOWARD, SD_FACE_AWAY, SD_FACE_RANDOM = 0, 1, 2
GRAB_ACT_HOLD, GRAB_ACT_RAND_THROW, GRAB_ACT_FTHROW, GRAB_ACT_BTHROW, GRAB_ACT_UTHROW, GRAB_ACT_DTHROW, GRAB_ACT_STAND = (
    0, 1, 2, 3, 4, 5, 6
)
GRAB_PCT_RANDOM, GRAB_PCT_CURRENT = 0, 1
TECH_SETUP_TUMBLE, TECH_SETUP_FREE_HIT = 0, 1
TECH_ESC_FLASH, TECH_ESC_SPOTDODGE, TECH_ESC_JAB, TECH_ESC_JUMP, TECH_ESC_SHIELD, TECH_ESC_ROLL, TECH_ESC_NONE = (
    0, 1, 2, 3, 4, 5, 6
)
EG_SETUP_LAUNCH, EG_SETUP_SPAWN = 0, 1
EG_STR_WEAK, EG_STR_NORMAL, EG_STR_STRONG, EG_STR_RANDOM = 0, 1, 2, 3
EG_DIST_MID, EG_DIST_DEEP, EG_DIST_HIGH, EG_DIST_RANDOM = 0, 1, 2, 3
EG_DJ_AVAIL, EG_DJ_SPENT, EG_DJ_RANDOM = 0, 1, 2
EG_ROLE_OFFENSE, EG_ROLE_DEFENSE = 0, 1
EG_CPU_MIX, EG_CPU_HOLD_LEDGE, EG_CPU_SMASH, EG_CPU_AERIAL, EG_CPU_STAGE_CTRL = 0, 1, 2, 3, 4
LT_START_REVIVAL, LT_START_INSTANT = 0, 1
LT_TIME_HOLD, LT_TIME_TIMED = 0, 1
SHIELD_ROLE_OFFENSE, SHIELD_ROLE_DEFENSE = 0, 1
SHIELD_DEF_AERIAL, SHIELD_DEF_TILT, SHIELD_DEF_SMASH, SHIELD_DEF_DASH, SHIELD_DEF_GETUP, SHIELD_DEF_RANDOM = (
    0, 1, 2, 3, 4, 5
)
SD_ATK_FULL_HOP_UAIR, SD_ATK_SHFFL_AERIAL, SD_ATK_UP_TILT, SD_ATK_UP_SMASH, SD_ATK_ON_PLAT, SD_ATK_RANDOM, SD_ATK_CUSTOM_MIX, SD_ATK_OFF = (
    0, 1, 2, 3, 4, 5, 6, 7
)
SD_ATK_SH_AERIAL = SD_ATK_SHFFL_AERIAL
SLIDE_ATK_UNDER_UAIR, SLIDE_ATK_UNDER_FAIR, SLIDE_ATK_UNDER_NAIR, SLIDE_ATK_ON_PLAT_FTILT = 0, 1, 2, 3
SLIDE_START_STANDING, SLIDE_START_KNOCKDOWN, SLIDE_START_TUMBLE = 0, 1, 2
# ScenarioExtMenuState / ScenarioAuxMenuState offsets and Custom preset IDs (src/main/ui/scratch_layout.h, scenarios.h).
SCENARIO_EXT_DELTA = 92 - 36  # kScenarioExtScratchOffsetBase - kScenarioScratchOffsetBase
SCENARIO_AUX_DELTA = 156 - 36  # kScenarioAuxScratchOffset - kScenarioScratchOffsetBase
SDI_PRESET_CUSTOM = 5
LT_MODE_BELOW = 0
LT_BELOW_CUSTOM = 4
SLIDE_PRESET_CUSTOM = 3
CC_PRESET_CLOSE_PRESSURE, CC_PRESET_DASH_IN, CC_PRESET_ATTACK_VS_GRAB, CC_PRESET_CUTOFF = 0, 1, 2, 3
CC_PRESET_CUSTOM = 3
CC_MOVE_POKES, CC_MOVE_DASH_AERIALS, CC_MOVE_FULL_MIX, CC_MOVE_JAB, CC_MOVE_DTILT, CC_MOVE_FTILT, CC_MOVE_DASH, CC_MOVE_SHFFL = (
    0, 1, 2, 3, 4, 5, 6, 7
)

DEAD_OR_STANDBY = {CT.STATUS["Dead"], CT.STATUS["Standby"]}

CORRECT_NONE, CORRECT_GROUND_CLIFF_STOP, CORRECT_AIR, CORRECT_GROUND_CLIFF_STOP_FRONT = 0, 2, 5, 8
STATUS_PASS = 0x72
STATUS_GUARD_DAMAGE = 0x1D
STATUS_CATCH = 0x34
STATUS_CAPTURE_PULLED = 0x3D
STATUS_CAPTURE_WAIT = 0x3E
STATUS_CAPTURE_CUT = 0x40
STATUS_CAPTURE_JUMP = 0x41
STATUS_CLIFF_CATCH = 0x74
STATUS_CLIFF_WAIT = 0x75


class TestError(RuntimeError):
    pass


class ScenarioBlock:
    """Reads extra::ScenarioDebugBlock and writes ScenarioMenuState in menuScratch()."""

    def __init__(self, emu):
        self.emu = emu
        self.addr = None
        self.scratch_addr = None

    def find(self):
        found = SCENARIO_LOG.findall(self.emu.log_text())
        if not found:
            raise TestError("no scenarios debug block line in the log")
        self.addr = int(found[-1], 16)
        if self.emu.u32(self.addr) != SCENARIO_MAGIC:
            raise TestError(f"bad scenario debug magic at {self.addr:#x}")
        self.scratch_addr = self.emu.u32(self.addr + 8)
        if not self.emu.is_ram(self.scratch_addr):
            raise TestError(f"bad scenario scratch addr {self.scratch_addr:#x}")

    def read(self):
        raw = self.emu.read(self.addr, SCENARIO_SIZE)
        v = struct.unpack(SCENARIO_FMT, raw)
        return {
            "magic": v[0],
            "frame": v[1],
            "scratchAddr": v[2],
            "resetCount": v[3],
            "completionCount": v[4],
            "sdiHitCount": v[5],
            "sdiHitlagFrames": v[6],
            "grabEscapeFrames": v[7],
            "shieldHitCount": v[8],
            "hmnSpawnX": v[9],
            "hmnSpawnY": v[10],
            "cpuSpawnX": v[11],
            "cpuSpawnY": v[12],
            "sdiDispX": v[13],
            "sdiDispY": v[14],
            "activePreset": v[15],
            "hasPlatform": v[16],
            "snapshotActive": v[17],
            "sdiEscaped": v[18],
            "lastCorrectWritten": (v[19], v[20]),
            "observedCorrect": (v[21], v[22]),
            "restorePending": (v[23], v[24]),
            "sawShieldDrop": v[25],
            "sawWallTech": v[26],
            "sawSlideOff": v[27],
            "sawGrabEscape": v[28],
            "autoReset": v[29],
            "side": v[30],
            "multiHitMove": v[31],
            "resolvedMultiHit": v[32],
            "resolvedPlatformSlot": v[33],
            "resolvedLedgetechAtk": v[34],
        }

    def set_menu(self, preset, auto_reset=1, side=SIDE_RIGHT, move=MH_AUTO,
                 oos_action=OOS_GRAB, lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_AVAIL,
                 lt_atk=LT_ATK_DSMASH, sd_plat=SD_PLAT_LEFT, sd_space=SD_SPACE_RANDOM,
                 sd_face=SD_FACE_TOWARD, grab_action=GRAB_ACT_HOLD, grab_pct=GRAB_PCT_RANDOM,
                 tech_setup=TECH_SETUP_TUMBLE, tech_pos=0, tech_escape=TECH_ESC_FLASH,
                 tech_invis=0, tech_invis_delay=0, tech_sound=0, tech_pre_drift=0,
                 tech_tdi=0, tech_show_react=0,
                 eg_setup=EG_SETUP_LAUNCH, eg_str=EG_STR_NORMAL, eg_dist=EG_DIST_MID,
                 eg_dj=EG_DJ_AVAIL, eg_mixup=0,
                 lt_start=LT_START_REVIVAL, lt_timing=LT_TIME_HOLD,
                 shield_role=SHIELD_ROLE_OFFENSE, shield_def_atk=SHIELD_DEF_AERIAL,
                 sd_atk=SD_ATK_SH_AERIAL, slide_atk=SLIDE_ATK_UNDER_UAIR,
                 slide_start=SLIDE_START_KNOCKDOWN, eg_reset=0, variance=VAR_OFF,
                 leniency=1, sdi_preset=SDI_PRESET_CUSTOM, sdi_lucas_setup=0,
                 lt_mode=LT_MODE_BELOW, lt_preset=LT_BELOW_CUSTOM,
                 slide_preset=SLIDE_PRESET_CUSTOM, cc_preset=CC_PRESET_CUSTOM,
                 cc_move=0, cc_pct=0, grab_di_goal=0, grab_mixup=0,
                 random_percent=0, shield_def_delay=0, eg_role=0, eg_cpu_guard=0,
                 cc_random_delay=0, sd_mix_mask=0x3F, sdi_routine=0,
                 sdi_matchup_preset=0xFF, slide_timing_cue=1):
        ext_payload = bytes([
            leniency, sdi_preset, sdi_lucas_setup,
            lt_mode, lt_preset,
            slide_preset, cc_preset, cc_move, cc_pct,
            grab_di_goal, grab_mixup,
            random_percent, shield_def_delay,
            eg_role, eg_cpu_guard, cc_random_delay,
        ])
        self.emu.h.call("write_mem", addr=self.scratch_addr + SCENARIO_EXT_DELTA, hex=ext_payload.hex())
        aux_payload = bytes([
            sd_mix_mask & 0x3F, sdi_routine & 0xFF, sdi_matchup_preset & 0xFF, slide_timing_cue & 1,
        ])
        self.emu.h.call("write_mem", addr=self.scratch_addr + SCENARIO_AUX_DELTA, hex=aux_payload.hex())
        payload = bytes([
            preset, auto_reset, side, move,
            oos_action, lt_spawn, lt_dj, lt_atk,
            sd_plat, sd_space, sd_face,
            grab_action, grab_pct,
            tech_setup, tech_pos, tech_escape,
            tech_invis, tech_invis_delay, tech_sound, tech_pre_drift, tech_tdi, tech_show_react,
            eg_setup, eg_str, eg_dist, eg_dj, eg_mixup,
            lt_start, lt_timing,
            shield_role, shield_def_atk,
            sd_atk, slide_atk, slide_start, eg_reset, variance,
        ])
        self.emu.h.call("write_mem", addr=self.scratch_addr, hex=payload.hex())


def read_cpu_opts(emu, base):
    return emu.read(base + SET_CPU_OPTIONS, CPU_OPTIONS_SIZE)


def read_combo_cfg(emu, base):
    return emu.read(base + SET_COMBO, COMBO_SIZE)


def set_player_percent(emu, base, percent, lock=True):
    payload = struct.pack(">HB", int(percent), 1 if lock else 0)
    emu.h.call("write_mem", addr=base + LT.SET_PLAYER_PERCENT, hex=payload.hex())


def read_player_percent(emu, base):
    return struct.unpack(">HB", emu.read(base + LT.SET_PLAYER_PERCENT, 3))


def wait_settled_grounded(r, max_frames=120):
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    for _ in range(max_frames):
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if not hf["air"] and not cf["air"] and hf["status"] not in CT.GONE and cf["status"] not in CT.GONE:
            return hf, cf
        r.emu.advance(1)
    return r.g.fighter(h_en), r.g.fighter(c_en)


def scenario_off_snapshot_restore(r, sb):
    """Verify Off default, 7-category Lab separation (Scenarios moved to Mode Select),
    active-preset menu-close non-leak, and exact snapshot restore."""
    res = CT.Result("off-snapshot-restore")
    sb.set_menu(SCEN_OFF, auto_reset=1, side=SIDE_RIGHT, move=MH_UP_AIR)
    r.emu.advance(6)
    d0 = sb.read()
    res.row("Off default activePreset=0 snapshot=0", "preset=0 snap=0",
            f"preset={d0['activePreset']} snap={d0['snapshotActive']}",
            d0["activePreset"] == SCEN_OFF and d0["snapshotActive"] == 0)

    # General Lab keeps 7 categories with Scenarios separated into Boot Mode Select.
    lab = LT.Lab(r.emu, [])
    lab.find_settings()
    mdef = lab.read_menu_def()
    cat_titles = [lab.read_page(pid, mdef)["title"] for pid in mdef["cat_pages"]]
    res.row("General Lab keeps 7 categories without Scenarios", "7 cats, no Scenarios",
            f"{mdef['cat_count']} cats: {cat_titles}",
            mdef["cat_count"] == 7 and "Scenarios" not in cat_titles)

    # Verify closing the Lab menu while a preset is active does NOT treat the
    # preset's temporary cpu.options / comboTrainer overrides as persisted changes
    # (no save attempt / no write-protect save error on the locked card).
    sb.set_menu(SCEN_COMBO_LAB)
    r.emu.advance(4)
    d_menu_combo = sb.read()
    log_before_menu = r.emu.log_text()
    r.emu.press(0, ["START"], frames=2, after=8)   # Open Lab Menu while Combo Lab active
    r.emu.press(0, ["START"], frames=2, after=10)  # Close menu while Combo Lab active
    d_closed_combo = sb.read()
    combo_fix_live = read_combo_cfg(r.emu, r.opt.base)[2]
    menu_close_log = r.emu.log_text()[len(log_before_menu):]
    leaked_save = ("storage: settings saved" in menu_close_log
                   or "Lab settings not saved" in menu_close_log
                   or "settings save to" in menu_close_log)
    res.row("Menu close with active preset does not save", "active & no save",
            f"preset={d_closed_combo['activePreset']} fix={combo_fix_live} leaked={leaked_save}",
            d_closed_combo["activePreset"] == SCEN_COMBO_LAB and combo_fix_live == 1 and not leaked_save)

    # Switch Combo Lab -> Techchase -> Off and verify preset transitions cleanly.
    sb.set_menu(SCEN_TECHCHASE)
    r.emu.advance(4)
    d_menu_tech = sb.read()
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    res.row("Preset switches Combo Lab -> Techchase cleanly", "combo=1 tech=2",
            f"combo={d_menu_combo['activePreset']} tech={d_menu_tech['activePreset']}",
            d_menu_combo["activePreset"] == SCEN_COMBO_LAB and d_menu_tech["activePreset"] == SCEN_TECHCHASE)

    # Set distinctive non-default cpu.options & comboTrainer values before activating presets.
    r.opt.set(control=CT.LAB, behavior=CT.BEHAVIOR["Crouch"], tdi=CT.TDI["Outwards"],
              sdiAmount=2, counterGround=9, counterAir=11, counterShield=4,
              tech=CT.TECH["In Place"], getup=CT.GETUP["Attack"], grabEscape=1)
    RC.write_combo_settings(r.emu, r.opt.base, enabled=0, reset_target=1, fix_pos=0, rand_pos=1,
                            rand_ground=1, rand_dmg=1, recovery_trainer=0, timer_adj=7,
                            fixed_dmg=55, enabled_meters=RC.METER_HITSTUN | RC.METER_DI)
    r.emu.advance(4)
    orig_cpu = read_cpu_opts(r.emu, r.opt.base)
    orig_combo = read_combo_cfg(r.emu, r.opt.base)
    resets_before = sb.read()["resetCount"]

    # Also test live transitions Off -> Combo Lab -> Edgeguard -> Shield Pressure -> Off.
    sb.set_menu(SCEN_COMBO_LAB)
    r.emu.advance(3)
    sb.set_menu(SCEN_EDGEGUARD)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_PRESSURE)
    r.emu.advance(3)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)

    d_after = sb.read()
    after_cpu = read_cpu_opts(r.emu, r.opt.base)
    after_combo = read_combo_cfg(r.emu, r.opt.base)
    res.row("Off restores cpu.options byte-for-byte", "exact match",
            "match" if after_cpu == orig_cpu else "DIFF",
            after_cpu == orig_cpu)
    res.row("Off restores comboTrainer byte-for-byte", "exact match",
            "match" if after_combo == orig_combo else "DIFF",
            after_combo == orig_combo)
    res.row("snapshotActive cleared on Off", "0", str(d_after["snapshotActive"]),
            d_after["snapshotActive"] == 0 and d_after["resetCount"] > resets_before)
    return res


def scenario_combo_lab(r, sb, cb):
    """Verify Combo Lab settings, center spawn + 1-frame noclip (0->2), and hitstun auto-reset."""
    res = CT.Result("combo-lab")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    r.opt.cpu_percent(0, False)
    RC.write_combo_settings(r.emu, r.opt.base, enabled=0, reset_target=0)

    sb.set_menu(SCEN_COMBO_LAB, auto_reset=1, side=SIDE_RIGHT)
    r.emu.advance(1)
    d_warp = sb.read()
    r.emu.advance(1)
    d_next = sb.read()

    res.row("Combo Lab sets comboTrainer & CPU options", "en=1 fix=1 tgt=0 rec=1",
            f"en={read_combo_cfg(r.emu, r.opt.base)[0]} fix={read_combo_cfg(r.emu, r.opt.base)[2]} "
            f"tgt={read_combo_cfg(r.emu, r.opt.base)[1]} rec={read_cpu_opts(r.emu, r.opt.base)[39]}",
            read_combo_cfg(r.emu, r.opt.base)[0] == 1 and read_combo_cfg(r.emu, r.opt.base)[2] == 1
            and read_combo_cfg(r.emu, r.opt.base)[1] == 0 and read_cpu_opts(r.emu, r.opt.base)[39] == 1)
    valid_ground_obs = (CORRECT_GROUND_CLIFF_STOP, CORRECT_GROUND_CLIFF_STOP_FRONT)
    res.row("grounded unified warp keeps native ground collision (no Correct_None)", "warp=(2,2) next=(2,2) obs in {2,8} pend=(0,0)",
            f"warp={d_warp['lastCorrectWritten']} next={d_next['lastCorrectWritten']} obs={d_next['observedCorrect']} pend={d_warp['restorePending']}",
            d_warp["lastCorrectWritten"] == (CORRECT_GROUND_CLIFF_STOP, CORRECT_GROUND_CLIFF_STOP)
            and d_next["lastCorrectWritten"] == (CORRECT_GROUND_CLIFF_STOP, CORRECT_GROUND_CLIFF_STOP)
            and d_next["observedCorrect"][0] in valid_ground_obs
            and d_next["observedCorrect"][1] in valid_ground_obs
            and d_warp["restorePending"] == (0, 0))

    r.emu.advance(8)
    base_combo_resets = cb.slot(CT.CPU)["resetCount"]
    hit_ok = RC.move_p1_to_cpu_and_hit(r, CT.FSMASH)
    combo_reset_fired = False
    for _ in range(150):
        r.emu.advance(1)
        if cb.slot(CT.CPU)["resetCount"] > base_combo_resets:
            combo_reset_fired = True
            break
    res.row("Combo Lab hit triggers Combo Trainer reset", "hit & reset",
            f"hit={hit_ok} reset={combo_reset_fired}", hit_ok and combo_reset_fired)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_techchase(r, sb):
    """Verify Techchase Tumble Drop (default) + Free Hit knockdown/tech completion and auto-reset."""
    res = CT.Result("techchase")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    # 1. Default Tumble Drop: CPU spawns airborne in DamageFall and techs automatically without a setup hit.
    sb.set_menu(SCEN_TECHCHASE, auto_reset=1, side=SIDE_RIGHT, tech_setup=TECH_SETUP_TUMBLE)
    r.emu.advance(2)
    c_en = r.g.entry(CT.CPU)
    cf0 = r.g.fighter(c_en)
    d_td0 = sb.read()
    td_reset = False
    for _ in range(180):
        r.emu.advance(1)
        if sb.read()["resetCount"] > d_td0["resetCount"]:
            td_reset = True
            break
    d_td1 = sb.read()
    res.row("Techchase Tumble Drop spawns airborne & auto-resets", "air & resetCount+1",
            f"air={cf0['air']} st={cf0['status']:#x} resets={d_td0['resetCount']}->{d_td1['resetCount']} comp={d_td1['completionCount']}",
            cf0["air"] and td_reset and d_td1["completionCount"] >= 1)

    # 2. Free Hit mode: hit CPU with fsmash at 85% to force knockdown/tech and auto-reset.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_TECHCHASE, auto_reset=1, side=SIDE_RIGHT, tech_setup=TECH_SETUP_FREE_HIT)
    r.emu.advance(6)
    r.opt.cpu_percent(85, True)
    r.emu.advance(2)
    r.opt.cpu_percent(85, False)
    d0 = sb.read()

    hit_ok = RC.move_p1_to_cpu_and_hit(r, CT.FSMASH)
    auto_reset_ok = False
    for _ in range(260):
        r.emu.advance(1)
        d = sb.read()
        if d["resetCount"] > d0["resetCount"]:
            auto_reset_ok = True
            break
    d1 = sb.read()
    res.row("Techchase Free Hit & auto-reset after tech/getup", "hit & resetCount+1",
            f"hit={hit_ok} resets={d0['resetCount']}->{d1['resetCount']} comp={d1['completionCount']}",
            hit_ok and auto_reset_ok)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_edgeguard(r, sb, cb):
    """Verify Edgeguard Knockback Launch (default), Offstage Spawn, and PPlusAI recovery loop."""
    res = CT.Result("edgeguard")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    # 1. Default Knockback Launch: HMN near right ledge lip, CPU launched offstage in DamageFly.
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_LAUNCH)
    r.emu.advance(4)

    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    hf = r.g.fighter(h_en)
    cf = r.g.fighter(c_en)
    res.row("HMN placed near right ledge lip", "x in (60,85.5), !air",
            f"x={hf['x']:.1f} y={hf['y']:.1f} air={hf['air']}",
            60.0 < hf["x"] < 85.5 and not hf["air"])
    # Advance through brief launch hitlag so CPU flies cleanly offstage past x > 88.
    max_x = cf["x"]
    saw_launch_fly = cf["air"] and (0x43 <= cf["status"] <= 0x49)
    saw_rec_loop = False
    saw_special = False
    premature_lag_reset = False
    prev_rec_resets = cb.slot(CT.CPU)["recoveryResets"]
    for _ in range(360):
        r.emu.advance(1)
        cf = r.g.fighter(c_en)
        if cf["x"] > max_x:
            max_x = cf["x"]
        if 0x43 <= cf["status"] <= 0x49:
            saw_launch_fly = True
        if cf["status"] >= 0x112 or cf["status"] == CT.STATUS["Jump_Aerial"]:
            saw_special = True
        cur_rec_resets = cb.slot(CT.CPU)["recoveryResets"]
        if cur_rec_resets > prev_rec_resets:
            # Verify we did not reset on the exact LandingFallSpecial (0x19) frame.
            if cf["status"] == 0x19:
                premature_lag_reset = True
            saw_rec_loop = True
            break
    res.row("Knockback Launch sends CPU offstage", "fly & maxX>88",
            f"fly={saw_launch_fly} maxX={max_x:.1f}",
            saw_launch_fly and max_x > 88.0)
    res.row("Edgeguard CPU recovers & loops offstage", "special or recResets>=1",
            f"special={saw_special} recLoop={saw_rec_loop} lagReset={premature_lag_reset}",
            (saw_special or saw_rec_loop) and not premature_lag_reset)

    # 2. Offstage Spawn mode: CPU spawns directly offstage (x > 88) & airborne.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN, eg_dist=EG_DIST_MID)
    r.emu.advance(4)
    cf_sp = r.g.fighter(c_en)
    res.row("Offstage Spawn places CPU offstage right", "x>88 & air",
            f"x={cf_sp['x']:.1f} y={cf_sp['y']:.1f} air={cf_sp['air']}",
            cf_sp["x"] > 88.0 and cf_sp["air"])
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_shield_pressure(r, sb):
    """Verify Shield Pressure close spacing, CPU infinite shield, and OoS Grab counter."""
    res = CT.Result("shield-pressure")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_PRESSURE, auto_reset=1, side=SIDE_RIGHT)
    r.emu.advance(12)

    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    hf = r.g.fighter(h_en)
    cf = r.g.fighter(c_en)
    spacing = abs(cf["x"] - hf["x"])
    res.row("Shield Pressure spacing ~12 & CPU shields", "dx~12 & guard",
            f"dx={spacing:.1f} cpuSt={cf['status']:#x}",
            9.0 <= spacing <= 16.0 and cf["status"] in (0x1A, 0x1B))

    # P1 hits CPU shield with jab/fsmash and watches shieldHitCount + Grab counter.
    r.emu.press(0, ["A"], stick=(128, 128), frames=3, after=0)
    saw_hit = False
    saw_grab = False
    for _ in range(60):
        r.emu.advance(1)
        d = sb.read()
        cf = r.g.fighter(c_en)
        if d["shieldHitCount"] >= 1 or cf["status"] == STATUS_GUARD_DAMAGE:
            saw_hit = True
        if cf["status"] in (STATUS_CATCH, 0x35, 0x36, 0x39):
            saw_grab = True
            break
    res.row("CPU took shield hit & countered with Grab", "hit & grab",
            f"hit={saw_hit} grab={saw_grab} shieldHits={sb.read()['shieldHitCount']}",
            saw_hit and saw_grab)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_oos_reversal(r, sb):
    """Verify unified Shield Pressure / OoS with CPU OoS = Up B counters & auto-resets."""
    res = CT.Result("oos-reversal")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_PRESSURE, auto_reset=1, side=SIDE_RIGHT, oos_action=OOS_UP_B)
    r.emu.advance(12)
    d0 = sb.read()

    c_en = r.g.entry(CT.CPU)
    r.emu.press(0, ["A"], stick=(255, 128), frames=3, after=0)
    saw_upb = False
    saw_reset = False
    for _ in range(340):
        r.emu.advance(1)
        cf = r.g.fighter(c_en)
        if cf["status"] >= 0x112:
            saw_upb = True
        if sb.read()["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    res.row("CPU countered OoS with UpB & auto-reset", "upb & reset",
            f"upb={saw_upb} reset={saw_reset}", saw_upb and saw_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_shield_drop_fd(r, sb):
    """Verify Shield Drop on platless FD sets hasPlatform=0 and falls back safely to center."""
    res = CT.Result("shield-drop-fd-fallback")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=1, side=SIDE_RIGHT)
    r.emu.advance(6)

    d = sb.read()
    hf = r.g.fighter(r.g.entry(CT.P1))
    cf = r.g.fighter(r.g.entry(CT.CPU))
    res.row("FD platless fallback hasPlatform=0", "hasPlat=0 on floor",
            f"hasPlat={d['hasPlatform']} hmn=({hf['x']:.1f},{hf['y']:.1f}) cpu=({cf['x']:.1f},{cf['y']:.1f})",
            d["hasPlatform"] == 0 and abs(hf["y"]) < 2.0 and abs(cf["y"]) < 2.0 and abs(hf["x"]) < 30.0)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_ledgetech(r, sb):
    """Verify Ledgetech Revival Platform (default) + Instant Drop placement, 1-frame noclip, and auto-reset."""
    res = CT.Result("ledgetech")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT, lt_atk=LT_ATK_DTILT,
                lt_start=LT_START_REVIVAL, lt_timing=LT_TIME_HOLD)
    r.emu.advance(1)
    d_warp = sb.read()
    r.emu.advance(1)
    d_next = sb.read()

    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    hf = r.g.fighter(h_en)
    cf = r.g.fighter(c_en)
    res.row("Ledgetech unified warp (HMN Air=5, CPU Ground=2, no Correct_None)", "warp=(5,2) next=(5,2)",
            f"warp={d_warp['lastCorrectWritten']} next={d_next['lastCorrectWritten']} pend={d_warp['restorePending']}",
            d_warp["lastCorrectWritten"] == (CORRECT_AIR, CORRECT_GROUND_CLIFF_STOP)
            and d_next["lastCorrectWritten"] == (CORRECT_AIR, CORRECT_GROUND_CLIFF_STOP)
            and d_warp["restorePending"] == (0, 0))
    res.row("HMN Revival Platform near right ledge & CPU on lip", "hmnX in (88,104) st=0xbe",
            f"hmn=({hf['x']:.1f},{hf['y']:.1f}) st={hf['status']:#x} cpu=({cf['x']:.1f},{cf['y']:.1f})",
            88.0 < hf["x"] < 104.0 and abs(hf["y"] + 20.0) < 4.0 and hf["status"] == CT.STATUS["Rebirth"]
            and 60.0 < cf["x"] < 85.5)

    # Drift left off Revival Platform / Up-B into ledge to trigger hit / ledge grab / auto-reset.
    r.emu.hold(0, stick=(28, 228))
    r.emu.advance(8)
    r.emu.press(0, ["B"], stick=(60, 255), frames=3, after=0)
    r.emu.neutral(0)
    auto_reset = False
    for _ in range(180):
        r.emu.advance(1)
        if sb.read()["resetCount"] > d_warp["resetCount"]:
            auto_reset = True
            break
    res.row("Ledgetech auto-resets cleanly", "resetCount+1",
            f"resets={d_warp['resetCount']}->{sb.read()['resetCount']}", auto_reset)

    # Instant Drop mode spawns airborne directly in Fall (not Rebirth).
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT, lt_atk=LT_ATK_DTILT,
                lt_start=LT_START_INSTANT, lt_timing=LT_TIME_TIMED)
    r.emu.advance(2)
    hf_id = r.g.fighter(h_en)
    res.row("Ledgetech Instant Drop spawns airborne near ledge", "hmnX in (88,104) !Rebirth",
            f"hmn=({hf_id['x']:.1f},{hf_id['y']:.1f}) st={hf_id['status']:#x}",
            88.0 < hf_id["x"] < 104.0 and hf_id["status"] != CT.STATUS["Rebirth"] and hf_id["air"])
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_slide_off_fd(r, sb):
    """Verify Slide-Off on FD places HMN near lip and detects airborne tumble slide-off."""
    res = CT.Result("slide-off-fd")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    set_player_percent(r.emu, r.opt.base, 65, True)
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=1, side=SIDE_RIGHT)
    r.emu.advance(4)
    d0 = sb.read()
    hf = r.g.fighter(r.g.entry(CT.P1))
    cf = r.g.fighter(r.g.entry(CT.CPU))
    res.row("Slide-Off FD lip placement", "hasPlat=0 hmnX>76 cpuX<hmnX",
            f"hasPlat={d0['hasPlatform']} hmnX={hf['x']:.1f} cpuX={cf['x']:.1f}",
            d0["hasPlatform"] == 0 and hf["x"] > 76.0 and cf["x"] < hf["x"])

    # Wait neutrally (clears idleGate without waking DownWait), hold C-stick ASDI down
    # during hitlag, and DI right-down on the final hitlag frame to slide off FD's lip.
    saw_slide = False
    saw_reset = False
    for _ in range(240):
        hf_cur = r.g.fighter(r.g.entry(CT.P1))
        if hf_cur["hitlag"] == 1:
            r.emu.hold(0, stick=(245, 40), cstick=(128, 0))
        elif hf_cur["hitlag"] > 1:
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf_cur["hitstun"] > 0:
            r.emu.hold(0, stick=(245, 40))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sawSlideOff"]:
            saw_slide = True
        if d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    r.emu.neutral(0)
    res.row("Slide-Off detected tumble & auto-reset", "sawSlideOff & reset",
            f"sawSlide={saw_slide} reset={saw_reset}", saw_slide and saw_reset)
    set_player_percent(r.emu, r.opt.base, 0, False)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_grab_escape(r, sb):
    """Verify Grab Defense Hold (CPU grabs P1 -> P1 mashes out), F-Throw, and Stand (P1 grabs CPU)."""
    res = CT.Result("grab-escape")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    # 1. Default Hold (Mash Out): CPU approaches & grabs P1; P1 mashes out cleanly.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=1, side=SIDE_RIGHT,
                grab_action=GRAB_ACT_HOLD, grab_pct=GRAB_PCT_CURRENT)
    r.emu.advance(6)
    d_h0 = sb.read()
    cpu_grabbed_p1 = False
    p1_escaped = False
    for f in range(260):
        if cpu_grabbed_p1:
            # Mash A/B/stick to break out fast.
            btn = ["A"] if (f % 2 == 0) else ["B"]
            stk = (255, 128) if (f % 2 == 0) else (0, 128)
            r.emu.hold(0, btn, stick=stk)
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        d = sb.read()
        if hf["status"] in (STATUS_CAPTURE_PULLED, STATUS_CAPTURE_WAIT):
            cpu_grabbed_p1 = True
        if d["sawGrabEscape"]:
            p1_escaped = True
            break
    r.emu.neutral(0)
    res.row("Grab Defense Hold: CPU grabs P1 & P1 escapes", "grab & escape",
            f"grab={cpu_grabbed_p1} escape={p1_escaped} frames={sb.read()['grabEscapeFrames']}",
            cpu_grabbed_p1 and p1_escaped)

    # 2. F-Throw mode: CPU grabs and throws P1 (enters CaptureThrown 0x42 / hitstun).
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=1, side=SIDE_RIGHT,
                grab_action=GRAB_ACT_FTHROW, grab_pct=GRAB_PCT_CURRENT)
    r.emu.advance(6)
    saw_thrown = False
    for _ in range(180):
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        if hf["status"] == 0x42 or hf["hitstun"] > 0:
            saw_thrown = True
            break
    res.row("Grab Defense F-Throw: CPU grabs & throws P1", "thrown=True",
            f"thrown={saw_thrown}", saw_thrown)

    # 3. Stand (P1 Grabs CPU): P1 grabs CPU with Z and CPU (GrabEscape=High) mashes out!
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    r.opt.cpu_percent(0, False)
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=1, side=SIDE_RIGHT,
                grab_action=GRAB_ACT_STAND, grab_pct=GRAB_PCT_CURRENT)
    r.emu.advance(8)
    d0 = sb.read()

    r.emu.press(0, ["Z"], frames=3, after=0)
    saw_grab_frames = 0
    saw_escape = False
    saw_reset = False
    for _ in range(220):
        r.emu.advance(1)
        d = sb.read()
        if d["grabEscapeFrames"] > saw_grab_frames:
            saw_grab_frames = d["grabEscapeFrames"]
        if d["sawGrabEscape"]:
            saw_escape = True
        if d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    res.row("Grab Defense Stand: P1 grabs & CPU escapes", "frames>0 & escape & reset",
            f"frames={saw_grab_frames} escape={saw_escape} reset={saw_reset}",
            saw_grab_frames > 0 and saw_escape and saw_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_multi_hit_sdi(r, sb):
    """Verify P+ Multi-Hit SDI live hitlag SDI displacement & escape on Ness PK Fire."""
    res = CT.Result("multi-hit-sdi")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    set_player_percent(r.emu, r.opt.base, 20, True)
    sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=1, side=SIDE_RIGHT, move=MH_SIDE_B)
    r.emu.advance(4)
    d0 = sb.read()

    # Wait neutrally until PK Fire connects, then alternate distinct cardinal SDI
    # flicks during hitlag/hitstun so P1 registers real SDI inputs and escapes!
    h_en = r.g.entry(CT.P1)
    max_hits = 0
    max_lag = 0
    max_disp = 0.0
    saw_escaped = False
    saw_reset = False
    for i in range(280):
        hf = r.g.fighter(h_en)
        d = sb.read()
        if d["sdiHitCount"] >= 1 and (hf["hitlag"] > 0 or hf["hitstun"] > 0):
            # Alternate distinct directions every frame (right / up / neutral) for genuine P+ SDI flicks.
            stick = ((255, 128), (128, 255), (255, 228))[i % 3]
            r.emu.hold(0, stick=stick)
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sdiHitCount"] > max_hits:
            max_hits = d["sdiHitCount"]
        if d["sdiHitlagFrames"] > max_lag:
            max_lag = d["sdiHitlagFrames"]
        disp = abs(d["sdiDispX"]) + abs(d["sdiDispY"])
        if disp > max_disp:
            max_disp = disp
        if d["sdiEscaped"]:
            saw_escaped = True
        if d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    r.emu.neutral(0)
    set_player_percent(r.emu, r.opt.base, 0, False)
    res.row("PK Fire multi-hit links & hitlag counted", "hits>=2 lag>=2",
            f"hits={max_hits} lag={max_lag}", max_hits >= 2 and max_lag >= 2)
    res.row("live SDI displacement & escape detected", "disp>0.5 & escaped & reset",
            f"disp={max_disp:.2f} escaped={saw_escaped} reset={saw_reset}",
            max_disp > 0.5 and saw_escaped and saw_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_battlefield_platforms(r, sb):
    """Verify Battlefield Shield Drop platform cycling (D-Pad Up), P1 Infinite Shield,
    Guard->Pass detection, and Slide-Off."""
    res = CT.Result("battlefield-platforms")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)

    # 1. Shield Drop on Battlefield: Left default + P1 Infinite Shield On + D-Pad Up cycles Left -> Right -> Top.
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=1, side=SIDE_RIGHT,
                sd_plat=SD_PLAT_LEFT, sd_space=SD_SPACE_UNDER, sd_face=SD_FACE_TOWARD)
    r.emu.advance(6)
    d_left = sb.read()
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    hf_l = r.g.fighter(h_en)
    inf_sh = r.emu.u8(r.opt.base + SET_PLAYER_INF_SHIELD)
    res.row("Shield Drop Left plat & P1 Infinite Shield On", "slot=0 x<-20 y~27 inf=2",
            f"slot={d_left['resolvedPlatformSlot']} hmn=({hf_l['x']:.1f},{hf_l['y']:.1f}) inf={inf_sh}",
            d_left["hasPlatform"] == 1 and d_left["resolvedPlatformSlot"] == SD_PLAT_LEFT
            and -58.0 < hf_l["x"] < -20.0 and 24.0 < hf_l["y"] < 31.0 and inf_sh == 2)

    # Press D-Pad Up once -> cycles to Right platform; press again -> Top platform; press again -> Left, then Right.
    r.emu.press(0, ["DUP"], frames=2, after=6)
    d_right = sb.read()
    hf_r = r.g.fighter(h_en)
    r.emu.press(0, ["DUP"], frames=2, after=6)
    d_top = sb.read()
    hf_t = r.g.fighter(h_en)
    res.row("D-Pad Up cycles Left -> Right -> Top platforms", "R(slot=1 x>20) T(slot=2 y>45)",
            f"R=(slot={d_right['resolvedPlatformSlot']},x={hf_r['x']:.1f},y={hf_r['y']:.1f}) "
            f"T=(slot={d_top['resolvedPlatformSlot']},x={hf_t['x']:.1f},y={hf_t['y']:.1f})",
            d_right["resolvedPlatformSlot"] == SD_PLAT_RIGHT and 20.0 < hf_r["x"] < 58.0 and 24.0 < hf_r["y"] < 31.0
            and d_top["resolvedPlatformSlot"] == SD_PLAT_TOP and abs(hf_t["x"]) < 20.0 and hf_t["y"] > 45.0)

    # Select Right platform explicitly for the Guard->Pass shield drop check.
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=1, side=SIDE_RIGHT,
                sd_plat=SD_PLAT_RIGHT, sd_space=SD_SPACE_CLOSE, sd_face=SD_FACE_TOWARD)
    r.emu.advance(6)
    d0 = sb.read()
    hf = r.g.fighter(h_en)
    cf = r.g.fighter(c_en)
    res.row("Battlefield Shield Drop spawns on Right plat", "hasPlat=1 hmnY~27 cpuY~0",
            f"hasPlat={d0['hasPlatform']} hmn=({hf['x']:.1f},{hf['y']:.1f}) cpu=({cf['x']:.1f},{cf['y']:.1f})",
            d0["hasPlatform"] == 1 and 20.0 < hf["x"] < 58.0 and 24.0 < hf["y"] < 31.0 and abs(cf["y"]) < 2.0)

    # Hold L to enter Guard on platform, then tilt stick down-right (~65% down) for clean P+ shield drop.
    r.emu.hold(0, ["L"], stick=(128, 128))
    r.emu.advance(8)
    # Tilt stick to straight-down / axe-notch to drop through platform without spotdodging.
    r.emu.hold(0, ["L"], stick=(196, 62))
    saw_drop = False
    saw_reset = False
    for i in range(160):
        r.emu.advance(1)
        if i == 10:
            r.emu.neutral(0)
        d = sb.read()
        if d["sawShieldDrop"]:
            saw_drop = True
        if d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    r.emu.neutral(0)
    res.row("Shield Drop Guard->Pass (0x72) & auto-reset", "sawDrop & reset",
            f"sawDrop={saw_drop} reset={saw_reset} comp={sb.read()['completionCount']}",
            saw_drop and saw_reset)

    # 2a. Slide-Off on Battlefield right platform: Under-Platform Nair (CPU on floor below platform).
    set_player_percent(r.emu, r.opt.base, 75, True)
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=1, side=SIDE_RIGHT, slide_atk=SLIDE_ATK_UNDER_NAIR)
    r.emu.advance(5)
    d1 = sb.read()
    hf2 = r.g.fighter(h_en)
    cf2 = r.g.fighter(c_en)
    res.row("Battlefield Slide-Off Under-Plat spawns HMN on plat & CPU below", "hasPlat=1 hmnY~27 cpu<hmn",
            f"hasPlat={d1['hasPlatform']} hmn=({hf2['x']:.1f},{hf2['y']:.1f}) cpu=({cf2['x']:.1f},{cf2['y']:.1f})",
            d1["hasPlatform"] == 1 and 24.0 < hf2["y"] < 31.0 and cf2["y"] < hf2["y"] - 2.0)

    # Wait neutrally (clears idleGate), hold C-stick ASDI down during hitlag, and DI left on final hitlag frame.
    saw_under_hit = False
    saw_under_slide = False
    saw_under_reset = False
    for _ in range(240):
        hf_cur = r.g.fighter(h_en)
        if hf_cur["hitlag"] == 1:
            saw_under_hit = True
            r.emu.hold(0, stick=(0, 128), cstick=(128, 0))
        elif hf_cur["hitlag"] > 1:
            saw_under_hit = True
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf_cur["hitstun"] > 0:
            saw_under_hit = True
            r.emu.hold(0, stick=(0, 128))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sawSlideOff"]:
            saw_under_slide = True
        if d["resetCount"] > d1["resetCount"]:
            saw_under_reset = True
            break
    r.emu.neutral(0)
    res.row("Battlefield Under-Plat Nair hits & slides off", "hit & sawSlide & reset",
            f"hit={saw_under_hit} sawSlide={saw_under_slide} reset={saw_under_reset}",
            saw_under_hit and saw_under_slide and saw_under_reset)

    # 2b. Slide-Off On-Plat Ftilt mode: both on platform, ftilt slides P1 off the left edge with ASDI Down.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    set_player_percent(r.emu, r.opt.base, 95, True)
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=1, side=SIDE_RIGHT, slide_atk=SLIDE_ATK_ON_PLAT_FTILT)
    r.emu.advance(5)
    d2 = sb.read()
    hf3 = r.g.fighter(h_en)
    cf3 = r.g.fighter(c_en)
    res.row("Battlefield Slide-Off On-Plat spawns both on platform", "hasPlat=1 both Y~27",
            f"hasPlat={d2['hasPlatform']} hmn=({hf3['x']:.1f},{hf3['y']:.1f}) cpu=({cf3['x']:.1f},{cf3['y']:.1f})",
            d2["hasPlatform"] == 1 and 24.0 < hf3["y"] < 31.0 and 24.0 < cf3["y"] < 31.0)

    saw_slide = False
    saw_slide_reset = False
    for _ in range(260):
        hf_cur = r.g.fighter(h_en)
        if hf_cur["hitlag"] == 1:
            r.emu.hold(0, stick=(20, 40), cstick=(128, 0))
        elif hf_cur["hitlag"] > 1:
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf_cur["hitstun"] > 0:
            r.emu.hold(0, stick=(20, 40))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sawSlideOff"]:
            saw_slide = True
        if d["resetCount"] > d2["resetCount"]:
            saw_slide_reset = True
            break
    r.emu.neutral(0)
    set_player_percent(r.emu, r.opt.base, 0, False)
    res.row("Battlefield Slide-Off On-Plat detected & auto-reset", "sawSlideOff & reset",
            f"sawSlide={saw_slide} reset={saw_slide_reset}", saw_slide and saw_slide_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_slide_off_zero_and_offstage_switch(r, sb):
    """Verify Slide-Off from default 0% tumbles & restores P1 percent cleanly, and offstage switch has no ghost KO."""
    res = CT.Result("slide-off-zero-and-offstage-switch")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    # 1. Activate Slide-Off directly from default 0% (unlocked) and confirm tumble + slide-off.
    set_player_percent(r.emu, r.opt.base, 0, True)
    r.emu.advance(2)
    set_player_percent(r.emu, r.opt.base, 0, False)
    r.emu.advance(2)
    log_pos = len(r.emu.log_text())
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=0, side=SIDE_RIGHT)
    r.emu.advance(4)
    live_pct, live_lock = read_player_percent(r.emu, r.opt.base)
    hf0 = r.g.fighter(h_en)
    saw_hit = False
    saw_slide = False
    for _ in range(180):
        hf = r.g.fighter(h_en)
        if hf["hitlag"] == 1:
            r.emu.hold(0, stick=(245, 40), cstick=(128, 0))
        elif hf["hitlag"] > 1:
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf["hitstun"] > 0:
            r.emu.hold(0, stick=(245, 40))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        if hf["hitstun"] > 0 or (0x45 <= hf["status"] <= 0x4E):
            saw_hit = True
        if sb.read()["sawSlideOff"]:
            saw_slide = True
            break
    r.emu.neutral(0)
    res.row("Slide-Off at default 0% raises dmg & slides off", "pct>=75 hit slide",
            f"pct={live_pct} dmg={hf0['damage']:.0f} hit={saw_hit} slide={saw_slide}",
            live_pct >= 75 and hf0["damage"] >= 75.0 and saw_hit and saw_slide)

    # 2. Switch Slide-Off -> Grab Defense (Random 0-79%) -> Off: P1 percent & lock restore cleanly to 0% with 0 SD saves.
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=1, side=SIDE_RIGHT,
                grab_action=GRAB_ACT_HOLD, grab_pct=GRAB_PCT_RANDOM)
    r.emu.advance(4)
    mid_pct, mid_lock = read_player_percent(r.emu, r.opt.base)
    mid_dmg = r.g.fighter(h_en)["damage"]
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    end_pct, end_lock = read_player_percent(r.emu, r.opt.base)
    end_dmg = r.g.fighter(h_en)["damage"]
    log_tail = r.emu.log_text()[log_pos:]
    leaked_save = ("storage: settings saved" in log_tail or "Lab settings not saved" in log_tail)
    res.row("Slide-Off -> Grab Defense -> Off restores P1 0% & 0 SD save", "mid<=79 end=(0,0,0)",
            f"mid=({mid_pct},{mid_lock},{mid_dmg:.0f}) end=({end_pct},{end_lock},{end_dmg:.0f}) save={leaked_save}",
            mid_pct == 0 and mid_lock == 0 and 0.0 <= mid_dmg < 80.0
            and end_pct == 0 and end_lock == 0 and end_dmg < 1.0 and not leaked_save)

    # 3. Idle 45f in Ledgetech (Revival Platform: 0 Dead/Standby; Instant Drop: 0 GONE) then switch to Grab Defense: 0 GONE.
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT, lt_start=LT_START_REVIVAL)
    r.emu.advance(4)
    rev_ko = False
    for _ in range(45):
        r.emu.advance(1)
        if r.g.fighter(h_en)["status"] in DEAD_OR_STANDBY or r.g.fighter(c_en)["status"] in CT.GONE:
            rev_ko = True
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT, lt_start=LT_START_INSTANT)
    r.emu.advance(4)
    lt_died = False
    for _ in range(45):
        r.emu.advance(1)
        if r.g.fighter(h_en)["status"] in CT.GONE or r.g.fighter(c_en)["status"] in CT.GONE:
            lt_died = True
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=1, side=SIDE_RIGHT)
    r.emu.advance(4)
    ge_died = False
    for _ in range(45):
        r.emu.advance(1)
        if r.g.fighter(h_en)["status"] in CT.GONE or r.g.fighter(c_en)["status"] in CT.GONE:
            ge_died = True
    res.row("Ledgetech idle -> Grab Defense has zero KO/Rebirth", "revKo=0 ltDied=0 geDied=0",
            f"revKo={rev_ko} ltDied={lt_died} geDied={ge_died}", not rev_ko and not lt_died and not ge_died)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_pikachu_grab_and_multihit_aerials(r, sb):
    """Verify short-arm Pikachu Grab Escape, Fox Up/Down Air Multi-Hit SDI, and Ledgetech dtilt."""
    res = CT.Result("pikachu-grab-and-multihit-aerials")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    # 1. Grab Defense (Stand mode): Pikachu standing grab connects immediately after reset and Fox CPU escapes.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_GRAB_ESCAPE, auto_reset=0, side=SIDE_RIGHT,
                grab_action=GRAB_ACT_STAND, grab_pct=GRAB_PCT_CURRENT)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break
    d_ge = sb.read()
    grab_dx = abs(d_ge["cpuSpawnX"] - d_ge["hmnSpawnX"])
    r.emu.advance(3)
    r.emu.hold(0, ["Z"])
    r.emu.advance(3)
    r.emu.neutral(0)
    grabbed = False
    escaped = False
    for _ in range(70):
        r.emu.advance(1)
        if r.g.fighter(c_en)["status"] in (STATUS_CAPTURE_PULLED, STATUS_CAPTURE_WAIT):
            grabbed = True
        if sb.read()["sawGrabEscape"]:
            escaped = True
            break
    res.row("Pikachu standing grab connects in Grab Escape", "dx<=7 & grab & escape",
            f"dx={grab_dx:.1f} grab={grabbed} escape={escaped}",
            grab_dx <= 7.0 and grabbed and escaped)

    # 2. P+ Multi-Hit SDI: Fox CPU Up Air and Down Air both deliver >= 2 hits on Pikachu.
    for mv, label in ((MH_UP_AIR, "Up Air"), (MH_DOWN_AIR, "Down Air")):
        sb.set_menu(SCEN_OFF)
        r.emu.advance(4)
        set_player_percent(r.emu, r.opt.base, 30, True)
        sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=0, side=SIDE_RIGHT, move=mv)
        r.emu.advance(4)
        max_hits = 0
        for _ in range(110):
            r.emu.advance(1)
            d = sb.read()
            if d["sdiHitCount"] > max_hits:
                max_hits = d["sdiHitCount"]
        set_player_percent(r.emu, r.opt.base, 0, False)
        res.row(f"Fox CPU {label} multi-hits short Pikachu", "sdiHitCount>=2",
                f"hits={max_hits}", max_hits >= 2)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_fox_ledgetech_and_offstage_switch(r, sb):
    """Verify Fox vs Fox Ledgetech dtilt connects and fastfaller offstage switch has zero KO/Rebirth."""
    res = CT.Result("fox-ledgetech-and-offstage-switch")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    # 1a. Ledgetech (Revival Platform + Hold Active): Fox P1 drops/Up-Bs from (93.5,-20.0) into Fox CPU's held dtilt.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    set_player_percent(r.emu, r.opt.base, 80, True)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT, lt_atk=LT_ATK_DTILT,
                lt_start=LT_START_REVIVAL, lt_timing=LT_TIME_HOLD)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break
    r.emu.advance(6)
    saw_lt_hit = False
    lt_trace = []
    for f in range(90):
        if f < 4:
            # Drop gently off Revival Platform then Fire Fox diagonally up-left into the ledge lip.
            r.emu.hold(0, [], stick=(128, 30))
        elif f < 8:
            r.emu.hold(0, ["B"], stick=(70, 228))
        else:
            r.emu.hold(0, [], stick=(50, 228))
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if f in (0, 2, 5, 10, 20, 35, 50, 65):
            lt_trace.append(f"f{f}:h=({hf['x']:.1f},{hf['y']:.1f},{hf['status']:#x})c=({cf['x']:.1f},{cf['status']:#x})")
        if hf["hitlag"] > 0 or hf["hitstun"] > 0:
            saw_lt_hit = True
            break
    r.emu.neutral(0)
    set_player_percent(r.emu, r.opt.base, 0, False)
    res.row("Fox Ledgetech Revival+Hold dtilt hits recovering Fox", "sawHit=True",
            f"sawHit={saw_lt_hit}" + ("" if saw_lt_hit else " " + " ".join(lt_trace)), saw_lt_hit)

    # 2. Idle 45f in Ledgetech Instant Drop (fastfaller Fox proactively resets before y=-139.1)
    # and Revival Platform (0 Dead/Standby), then switch Off -> Slide-Off -> Grab Defense: 0 KO/Rebirth!
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT, lt_start=LT_START_INSTANT)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break
    r.emu.advance(3)
    lt_died = False
    for _ in range(45):
        r.emu.advance(1)
        if r.g.fighter(h_en)["status"] in CT.GONE or r.g.fighter(c_en)["status"] in CT.GONE:
            lt_died = True
    follow_died = False
    for nxt in (SCEN_SLIDE_OFF, SCEN_GRAB_ESCAPE):
        sb.set_menu(SCEN_OFF)
        r.emu.advance(4)
        before_rst = sb.read()["resetCount"]
        sb.set_menu(nxt, auto_reset=1, side=SIDE_RIGHT)
        for _ in range(20):
            r.emu.advance(1)
            if sb.read()["resetCount"] > before_rst:
                break
        r.emu.advance(3)
        for _ in range(45):
            r.emu.advance(1)
            if r.g.fighter(h_en)["status"] in CT.GONE or r.g.fighter(c_en)["status"] in CT.GONE:
                follow_died = True
    res.row("Fox Ledgetech idle -> Slide-Off -> Grab Escape 0 KO", "ltDied=0 follow=0",
            f"ltDied={lt_died} followDied={follow_died}", not lt_died and not follow_died)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_ledgetech_cypher_dj_and_pause(r, sb):
    """Verify Snake Ledgetech Cypher refresh across repeated resets, 60% auto-seed,
    P1 Double Jump = Spent, and Brawl Training Pause preservation."""
    res = CT.Result("ledgetech-cypher-dj-and-pause")
    h_en = r.g.entry(CT.P1)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    set_player_percent(r.emu, r.opt.base, 0, False)
    r.emu.advance(3)

    # 1. Activate Ledgetech from 0% -> auto-seeds P1 to 60%, and Up-B Cypher works on rep 1 AND rep 2!
    sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT,
                lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_AVAIL, lt_atk=LT_ATK_DTILT)
    r.emu.advance(4)
    pct_live, _ = read_player_percent(r.emu, r.opt.base)
    dmg_live = r.g.fighter(h_en)["damage"]
    res.row("Ledgetech auto-seeds P1 to 60% from 0%", "pct=60 dmg>=59",
            f"pct={pct_live} dmg={dmg_live:.1f}", pct_live == 60 and dmg_live >= 59.0)

    cypher_reps = []
    for rep in range(2):
        if rep > 0:
            # Force a fresh rep via menu reset (same path as auto-reset / Reset Now).
            sb.set_menu(SCEN_OFF)
            r.emu.advance(2)
            sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT,
                        lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_AVAIL, lt_atk=LT_ATK_DTILT)
            r.emu.advance(3)
        saw_upb = False
        r.emu.press(0, ["B"], stick=(128, 255), frames=4, after=0)
        for _ in range(24):
            r.emu.advance(1)
            if r.g.fighter(h_en)["status"] >= 0x112:
                saw_upb = True
                break
        cypher_reps.append(saw_upb)
    res.row("Snake Cypher (Up-B) works across repeated resets", "[True, True]",
            str(cypher_reps), cypher_reps == [True, True])

    # 2. P1 Double Jump = Spent: pressing X in air must NOT enter Jump_Aerial (0x0C).
    sb.set_menu(SCEN_OFF)
    r.emu.advance(2)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT,
                lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_SPENT, lt_atk=LT_ATK_DTILT)
    r.emu.advance(4)
    saw_dj = False
    r.emu.press(0, ["X"], frames=4, after=0)
    for _ in range(16):
        r.emu.advance(1)
        if r.g.fighter(h_en)["status"] == CT.STATUS["Jump_Aerial"]:
            saw_dj = True
            break
    res.row("Snake P1 Double Jump Spent blocks midair jump", "sawDj=False",
            f"sawDj={saw_dj}", not saw_dj)

    # 3. Brawl Training Pause -> unpause preserves active Ledgetech & triggers reset.
    # Re-warp Snake alive before pausing so KO respawn sleep does not defer the reset.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(2)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_RIGHT,
                lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_AVAIL, lt_atk=LT_ATK_DTILT)
    r.emu.advance(4)
    resets_pre_pause = sb.read()["resetCount"]
    nav.pause_training(r.emu)
    r.emu.advance(12)
    nav.resume_training(r.emu)
    r.emu.advance(8)
    d_post_pause = sb.read()
    res.row("Brawl Training Pause preserves & resets Ledgetech", "preset=6 resets+",
            f"preset={d_post_pause['activePreset']} resets={resets_pre_pause}->{d_post_pause['resetCount']}",
            d_post_pause["activePreset"] == SCEN_LEDGETECH and d_post_pause["resetCount"] > resets_pre_pause)

    # 4. Off restores P1 percent cleanly to 0% unlocked.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    pct_end, lock_end = read_player_percent(r.emu, r.opt.base)
    res.row("Ledgetech Off restores P1 0% unlocked", "(0, 0)",
            f"({pct_end}, {lock_end})", pct_end == 0 and lock_end == 0)
    return res


def scenario_jigglypuff_dj_spent(r, sb):
    """Verify P1 Double Jump = Spent exhausts all 5 air jumps on multi-jump Jigglypuff."""
    res = CT.Result("jigglypuff-dj-spent")
    h_en = r.g.entry(CT.P1)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT,
                lt_spawn=LT_SPAWN_FAR_OUT, lt_dj=LT_DJ_SPENT, lt_atk=LT_ATK_DTILT)
    r.emu.advance(4)
    saw_air_jump = False
    r.emu.press(0, ["X"], frames=4, after=0)
    for _ in range(18):
        r.emu.advance(1)
        st = r.g.fighter(h_en)["status"]
        if st in (CT.STATUS["Jump_Aerial"], 0x0D):  # Jump_Aerial or Fly
            saw_air_jump = True
            break
    res.row("Jigglypuff DJ Spent blocks all multi-jumps", "sawAirJump=False",
            f"sawAirJump={saw_air_jump}", not saw_air_jump)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_techchase_air_and_edgeguard_sides(r, sb):
    """Verify Edgeguard Left/Right side spawns + 35% CPU seed, and Techchase air escape auto-reset."""
    res = CT.Result("techchase-air-and-edgeguard-sides")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    r.opt.cpu_percent(0, False)
    r.emu.advance(3)

    # 1. Edgeguard Left spawns left + auto-seeds CPU to 70% (kEdgeguardTargetCpuPercent); Right spawns right; Off restores 0%.
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_LEFT, eg_setup=EG_SETUP_SPAWN, eg_dist=EG_DIST_MID)
    r.emu.advance(5)
    hf_l, cf_l = r.g.fighter(h_en), r.g.fighter(c_en)
    cpu_pct_live = r.emu.u16(r.opt.base + LT.SET_CPU_PERCENT)
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN, eg_dist=EG_DIST_MID)
    r.emu.advance(5)
    hf_r, cf_r = r.g.fighter(h_en), r.g.fighter(c_en)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    cpu_pct_end = r.emu.u16(r.opt.base + LT.SET_CPU_PERCENT)
    res.row("Edgeguard Left/Right sides & 70% CPU seed/restore", "L<0 R>0 pct=70->0",
            f"L=({hf_l['x']:.1f},{cf_l['x']:.1f}) R=({hf_r['x']:.1f},{cf_r['x']:.1f}) pct={cpu_pct_live}->{cpu_pct_end}",
            hf_l["x"] < -60.0 and cf_l["x"] < -88.0 and hf_r["x"] > 60.0 and cf_r["x"] > 88.0
            and cpu_pct_live == 70 and cpu_pct_end == 0)

    # 2. Techchase airborne escape: launch Fox high at 115% with Up Smash so he recovers/escapes in air -> auto-reset!
    sb.set_menu(SCEN_TECHCHASE, auto_reset=1, side=SIDE_RIGHT, tech_setup=TECH_SETUP_FREE_HIT)
    r.emu.advance(6)
    r.opt.cpu_percent(115, True)
    r.emu.advance(2)
    r.opt.cpu_percent(115, False)
    d0 = sb.read()
    hit_ok = RC.move_p1_to_cpu_and_hit(r, CT.USMASH)
    auto_reset = False
    for _ in range(260):
        r.emu.advance(1)
        if sb.read()["resetCount"] > d0["resetCount"]:
            auto_reset = True
            break
    res.row("Techchase airborne escape triggers auto-reset", "hit & resetCount+",
            f"hit={hit_ok} resets={d0['resetCount']}->{sb.read()['resetCount']}", hit_ok and auto_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_multihit_sdi_auto(r, sb, cpu_label, want_move, sdi_routine=0):
    """Verify Multi-Hit SDI Auto (Best) selects expected move and delivers >= 2 hits."""
    res = CT.Result(f"multihit-sdi-auto-{cpu_label}")
    sb.set_menu(SCEN_OFF)
    r.emu.advance(4)
    set_player_percent(r.emu, r.opt.base, 25, True)
    sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=0, side=SIDE_RIGHT, move=MH_AUTO, sdi_routine=sdi_routine)
    r.emu.advance(5)
    d0 = sb.read()
    max_hits = 0
    for _ in range(130):
        r.emu.advance(1)
        d = sb.read()
        if d["sdiHitCount"] > max_hits:
            max_hits = d["sdiHitCount"]
            if max_hits >= 2:
                break
    set_player_percent(r.emu, r.opt.base, 0, False)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    res.row(f"Auto (Best) {cpu_label} move={want_move} & hits>=2",
            f"move={want_move} hits>=2",
            f"move={d0['resolvedMultiHit']} hits={max_hits}",
            d0["resolvedMultiHit"] == want_move and max_hits >= 2)
    return res


def scenario_edgeguard_defense(r, sb):
    """Verify Pass D Edgeguard > Role: Defense (Recovery Practice) spawn, launch, CPU guard & stage-safe clear."""
    res = CT.Result("edgeguard-defense")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    # 1. Knockback Launch Defense: CPU stays onshore near right ledge, P1 launches offstage right.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_LAUNCH,
                eg_str=EG_STR_NORMAL, eg_role=EG_ROLE_DEFENSE, eg_cpu_guard=EG_CPU_SMASH)
    r.emu.advance(6)
    hf = r.g.fighter(h_en)
    cf = r.g.fighter(c_en)
    res.row("Defense Launch places CPU onshore & launches P1", "cpu onshore & hmn air/fly",
            f"cpu=({cf['x']:.1f},{cf['y']:.1f},air={cf['air']}) hmn=({hf['x']:.1f},{hf['y']:.1f},st={hf['status']:#x})",
            60.0 < cf["x"] < 88.0 and not cf["air"] and hf["air"] and (0x43 <= hf["status"] <= 0x49 or hf["x"] > 80.0))

    # 2. Offstage Spawn Defense: P1 spawns offstage high/mid, holds left + jumps back onto stage -> completionCount >= 1 & auto-reset.
    # Use Hold Ledge so high recovery onstage clears deterministically across all random EG_DIST_HIGH spawns
    # (Stage Control actively anti-airs high onstage landings near anchorX).
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN,
                eg_dist=EG_DIST_HIGH, eg_dj=EG_DJ_AVAIL, eg_reset=0,
                eg_role=EG_ROLE_DEFENSE, eg_cpu_guard=EG_CPU_HOLD_LEDGE)
    r.emu.advance(4)
    d0 = sb.read()
    hf0 = r.g.fighter(h_en)
    res.row("Defense Spawn places P1 offstage right", "hmn x>85 & air",
            f"x={hf0['x']:.1f} y={hf0['y']:.1f} air={hf0['air']}",
            hf0["x"] > 85.0 and hf0["air"])

    # Drift left back onstage and settle so Defense FSM resolves Recovered -> completionCount >= 1 & auto-reset.
    r.emu.press(0, ["X"], stick=(20, 128), frames=6, after=0)
    saw_clear = False
    saw_reset = False
    for f in range(200):
        if f < 45:
            r.emu.press(0, [], stick=(20, 128), frames=1, after=0)
        else:
            r.emu.advance(1)
        d = sb.read()
        if d["completionCount"] > d0["completionCount"]:
            saw_clear = True
        if saw_clear and d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    res.row("Defense P1 stage recovery clears & auto-resets", "clear & reset",
            f"clear={saw_clear} reset={saw_reset} comp={sb.read()['completionCount']}",
            saw_clear and saw_reset)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_ledgetech_djc_tether(r, sb):
    """Verify Pass D Ledgetech wall-aware Ness DJC clearance on sloped Battlefield + Rebirth DJ hygiene."""
    res = CT.Result("ledgetech-djc-tether")
    h_en = r.g.entry(CT.P1)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    # Ness on Battlefield left side, Deep Low, Instant Drop -> must spawn with >=16u wall clearance & stay recoverable.
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_LEFT, lt_spawn=1, lt_dj=LT_DJ_AVAIL,
                lt_start=LT_START_INSTANT, lt_timing=LT_TIME_TIMED, lt_mode=LT_MODE_BELOW,
                lt_preset=LT_BELOW_CUSTOM, lt_atk=LT_ATK_DSMASH)
    r.emu.advance(4)
    d = sb.read()
    hf = r.g.fighter(h_en)
    # Battlefield left ledge is at ~-68.4, wall slopes inward; Ness spawnX must be well left of -80.
    res.row("Ness Deep Low spawn has wall clearance", "spawnX < -80 & air",
            f"spawn=({d['hmnSpawnX']:.1f},{d['hmnSpawnY']:.1f}) live=({hf['x']:.1f},{hf['y']:.1f})",
            d["hmnSpawnX"] < -80.0 and hf["air"])

    # Revival Platform exit with DJ Available must cleanly exit Rebirth into airborne Fall/Jump without hanging.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_LEDGETECH, auto_reset=1, side=SIDE_LEFT, lt_spawn=0, lt_dj=LT_DJ_AVAIL,
                lt_start=LT_START_REVIVAL, lt_timing=LT_TIME_TIMED, lt_mode=LT_MODE_BELOW,
                lt_preset=LT_BELOW_CUSTOM, lt_atk=LT_ATK_DSMASH)
    r.emu.advance(6)
    r.emu.press(0, [], stick=(128, 20), frames=8, after=4)
    hf2 = r.g.fighter(h_en)
    res.row("Ness exits Revival Platform cleanly", "status != Rebirth(0xBE)",
            f"st={hf2['status']:#x} air={hf2['air']}",
            hf2["status"] != 0xBE and hf2["air"])
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_shield_drop_tilts_custom_mix(r, sb):
    """Verify Shield Drop Up-Tilt, Up-Smash, u8 Custom Mix, and zero bogus shield-break animation."""
    res = CT.Result("shield-drop-tilts-custom-mix")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    SHIELD_BREAK_STATUSES = set(range(0x56, 0x5F))

    # 1. Up-Tilt below platform hits shielding P1 with zero CPU shield-break statuses.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=0, side=SIDE_RIGHT,
                sd_plat=SD_PLAT_LEFT, sd_space=SD_SPACE_UNDER, sd_face=SD_FACE_TOWARD,
                sd_atk=SD_ATK_UP_TILT)
    r.emu.advance(4)
    d0 = sb.read()
    saw_utilt = False
    saw_sh_hit = False
    saw_bad_sb = False
    r.emu.hold(0, ["L"], stick=(128, 128))
    for _ in range(110):
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if cf["status"] == 0x28:  # AttackHi3 (Up-Tilt)
            saw_utilt = True
        if cf["status"] in SHIELD_BREAK_STATUSES:
            saw_bad_sb = True
        if hf["status"] == STATUS_GUARD_DAMAGE or hf["hitlag"] > 0:
            saw_sh_hit = True
            break
    r.emu.neutral(0)
    res.row("Shield Drop Up-Tilt swings & hits P1 shield", "utilt & hit & noSb",
            f"utilt={saw_utilt} hit={saw_sh_hit} badSb={saw_bad_sb}",
            saw_utilt and saw_sh_hit and not saw_bad_sb)

    # 2. Up-Smash below platform swings cleanly with zero CPU shield-break statuses.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=0, side=SIDE_RIGHT,
                sd_plat=SD_PLAT_LEFT, sd_space=SD_SPACE_UNDER, sd_face=SD_FACE_TOWARD,
                sd_atk=SD_ATK_UP_SMASH)
    r.emu.advance(4)
    saw_usm = False
    saw_usm_hit = False
    r.emu.hold(0, ["L"], stick=(128, 128))
    for _ in range(110):
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if cf["status"] in (0x30, 0x31, 0x32):  # AttackHi4Start / Hold / Attack
            saw_usm = True
        if cf["status"] in SHIELD_BREAK_STATUSES:
            saw_bad_sb = True
        if hf["status"] == STATUS_GUARD_DAMAGE or hf["hitlag"] > 0:
            saw_usm_hit = True
            break
    r.emu.neutral(0)
    res.row("Shield Drop Up-Smash swings & hits P1 shield", "usm & hit & noSb",
            f"usm={saw_usm} hit={saw_usm_hit} badSb={saw_bad_sb}",
            saw_usm and saw_usm_hit and not saw_bad_sb)

    # 3. Custom Mix bitmask (0x10 = On Plat D-Air only) spawns CPU on platform with 0 bogus shield-break anims.
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    sb.set_menu(SCEN_SHIELD_DROP, auto_reset=0, side=SIDE_RIGHT,
                sd_plat=SD_PLAT_RIGHT, sd_space=SD_SPACE_CLOSE, sd_face=SD_FACE_TOWARD,
                sd_atk=SD_ATK_CUSTOM_MIX, sd_mix_mask=0x10)
    r.emu.advance(4)
    hf_op = r.g.fighter(h_en)
    cf_op = r.g.fighter(c_en)
    on_plat_bad_sb = False
    on_plat_hit = False
    r.emu.hold(0, ["L"], stick=(128, 128))
    for _ in range(120):
        r.emu.advance(1)
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if cf["status"] in SHIELD_BREAK_STATUSES:
            on_plat_bad_sb = True
        if hf["status"] == STATUS_GUARD_DAMAGE or hf["hitlag"] > 0:
            on_plat_hit = True
            break
    r.emu.neutral(0)
    res.row("Custom Mix On-Plat D-Air spawns on plat & 0 shield-break", "cpuY~27 & hit & noSb",
            f"hmnY={hf_op['y']:.1f} cpuY={cf_op['y']:.1f} hit={on_plat_hit} badSb={on_plat_bad_sb}",
            24.0 < cf_op["y"] < 32.0 and on_plat_hit and not on_plat_bad_sb)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_ledgetech_marth_loaded_cpu(r, sb):
    """Verify Ledgetech loaded-CPU attacks work cleanly with Marth CPU (F-Smash & D-Tilt connect on P1)."""
    res = CT.Result("ledgetech-marth-loaded-cpu")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    for atk_id, atk_name in ((LT_ATK_FSMASH, "F-Smash"), (LT_ATK_DTILT, "D-Tilt")):
        sb.set_menu(SCEN_OFF)
        r.emu.advance(3)
        set_player_percent(r.emu, r.opt.base, 80, True)
        before_rst = sb.read()["resetCount"]
        sb.set_menu(SCEN_LEDGETECH, auto_reset=0, side=SIDE_RIGHT,
                    lt_spawn=LT_SPAWN_CLOSE_LOW, lt_dj=LT_DJ_AVAIL, lt_atk=atk_id,
                    lt_start=LT_START_REVIVAL, lt_timing=LT_TIME_HOLD)
        for _ in range(20):
            r.emu.advance(1)
            if sb.read()["resetCount"] > before_rst:
                break
        r.emu.advance(4)
        d0 = sb.read()
        saw_hit = False
        saw_swing = False
        trace = []
        for f in range(95):
            if f < 4:
                r.emu.hold(0, [], stick=(128, 25))
            elif f < 8:
                r.emu.hold(0, ["B"], stick=(65, 255))
            else:
                r.emu.hold(0, [], stick=(40, 228))
            r.emu.advance(1)
            hf = r.g.fighter(h_en)
            cf = r.g.fighter(c_en)
            if 0x2B <= cf["status"] <= 0x35:
                saw_swing = True
            if f in (0, 6, 14, 24, 40, 60):
                trace.append(f"f{f}:h=({hf['x']:.1f},{hf['y']:.1f},{hf['status']:#x})c=({cf['x']:.1f},{cf['status']:#x})")
            if hf["hitlag"] > 0 or hf["hitstun"] > 0:
                saw_hit = True
                break
        r.emu.neutral(0)
        res.row(f"Marth CPU {atk_name} connects on recovering P1", f"atk={atk_id} & hit",
                f"atk={d0['resolvedLedgetechAtk']} swing={saw_swing} hit={saw_hit}"
                + ("" if saw_hit else " " + " ".join(trace)),
                d0["resolvedLedgetechAtk"] == atk_id and saw_hit)

    set_player_percent(r.emu, r.opt.base, 0, False)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_sdi_routine_matchup_swap_rapid_pause(emu, r, sb):
    """Verify curated SDI Routine filtering, Matchup Preset instant CPU swap (Fox -> Lucas),
    and aggressive Start mashing during swap NEVER drops into a broken Training Lab hybrid state."""
    res = CT.Result("sdi-routine-matchup-swap-rapid-pause")
    lab = LT.Lab(emu, [])
    lab.find_settings()

    # 1. Open curated SDI pause menu and inspect Tab 0 (Routine + Matchup Preset >, zero Load Preset CPU).
    emu.press(0, ["START"], frames=2, after=8)
    mdef = lab.read_menu_def()
    tab0_id = mdef["cat_pages"][0] if mdef["cat_pages"] else -1
    tab0 = lab.read_page(tab0_id, mdef) if tab0_id >= 0 else {"title": "", "options": []}
    opt_names = [o["name"] for o in tab0["options"]]

    # Read Fox's NUL-separated Routine choices directly from option[0].data in RAM.
    fox_labels = []
    if tab0["options"]:
        pptr = mdef["page_ptrs"][tab0_id]
        opts_ptr = emu.u32(pptr + 4)
        data_ptr = emu.u32(opts_ptr + 12)
        cnt = tab0["options"][0]["max"] + 1
        if emu.is_ram(data_ptr) and cnt > 0:
            raw = emu.read(data_ptr, 80)
            parts = raw.split(b"\x00")[:cnt]
            fox_labels = [p.decode("ascii", "replace") for p in parts]

    foreign_fox = any(w in " ".join(fox_labels) for w in ("Lucas", "Squirtle", "Peach", "Ness", "Sonic", "MK"))
    # Also inspect Difficulty choice order (index 3 on Tab 0: Forgiving / Normal / Strict).
    diff_labels = []
    if len(tab0["options"]) > 3:
        pptr = mdef["page_ptrs"][tab0_id]
        opts_ptr = emu.u32(pptr + 4)
        d_ptr = emu.u32(opts_ptr + 3 * 24 + 12)
        d_cnt = tab0["options"][3]["max"] + 1
        if emu.is_ram(d_ptr) and d_cnt > 0:
            raw_d = emu.read(d_ptr, 48)
            diff_labels = [p.decode("ascii", "replace") for p in raw_d.split(b"\x00")[:d_cnt]]

    res.row("Curated SDI menu has 4 tabs, CPU Attack (Fox), Matchup Presets", "4 cats, 9 rows, Forgiving..Strict",
            f"cats={mdef['cat_count']} title={tab0['title']!r} rows={len(opt_names)} opts={opt_names[:4]} "
            f"labels={fox_labels} diff={diff_labels}",
            mdef["cat_count"] == 4 and tab0["title"] == "SDI Training" and len(opt_names) == 9
            and opt_names[0] == "CPU Attack" and opt_names[1] == "Matchup Presets"
            and "Load Preset CPU" not in opt_names and len(fox_labels) == 3 and not foreign_fox
            and diff_labels == ["Forgiving", "Normal", "Strict"])

    # 2. Navigate via real controller: A (enter Tab 0) -> DDOWN (Matchup Presets >) -> A -> DDOWN x2 (Lucas U-Smash) -> A!
    emu.press(0, ["A"], frames=2, after=6)
    emu.press(0, ["DDOWN"], frames=2, after=4)
    emu.press(0, ["A"], frames=2, after=6)
    aux_state = lab.read_menu_state()
    aux_pid = aux_state["stack"][aux_state["depth"]]
    aux_page = lab.read_page(aux_pid, mdef)
    aux_names = [o["name"] for o in aux_page["options"]]
    aux_badges = []
    aux_pptr = mdef["page_ptrs"][aux_pid]
    aux_opts_ptr = emu.u32(aux_pptr + 4)
    for bi in range(aux_page["count"]):
        dp = emu.u32(aux_opts_ptr + bi * 24 + 12)
        aux_badges.append(emu.cstr(dp, 16) if emu.is_ram(dp) else "")
    res.row("Matchup Presets subpage lists 10 curated drills + Active badge", "10 drills, Active on row 0",
            f"cnt={aux_page['count']} first3={aux_names[:3]} badges={aux_badges[:3]}",
            aux_page["count"] == 10 and len(aux_names) >= 3 and aux_names[2] == "Lucas U-Smash"
            and aux_badges[0] == "Active" and aux_badges[2] == "")

    log_pos = len(emu.log_text())
    emu.press(0, ["DDOWN"], frames=2, after=4)
    emu.press(0, ["DDOWN"], frames=2, after=4)
    emu.press(0, ["A"], frames=2, after=1)  # Triggers Fox -> Lucas hot-swap!

    # 3. Aggressively mash Start every 2-3 frames across the ENTIRE hot-swap while CPU is despawned/reloading!
    saw_lucas = False
    brawl_pause_leaked = False
    for f in range(180):
        if f < 90 and (f % 3) == 0:
            emu.hold(0, ["START"])
        else:
            emu.neutral(0)
        emu.advance(1)
        # Check whether Brawl's native pause screen leaked during swap.
        if emu.u32(LT.GAME_PAUSED_ADDR) != 0 if hasattr(LT, "GAME_PAUSED_ADDR") else False:
            brawl_pause_leaked = True
        try:
            c_en = r.g.entry(CT.CPU)
            if c_en["kinds"][c_en["active"]] == 0x1A:  # Lucas ftKind
                saw_lucas = True
                if f >= 95:
                    break
        except Exception:
            pass
    emu.neutral(0)
    emu.advance(18)

    # 4. Re-open Pause Menu cleanly AFTER swap and verify SDI Training 4-tab curated menu (NEVER Training Lab)!
    swap_log = emu.log_text()[log_pos:]
    emu.press(0, ["START"], frames=2, after=10)
    mdef_post = lab.read_menu_def()
    st_post = lab.read_menu_state()
    post_pid = st_post["stack"][st_post["depth"]]
    tab0_post_id = mdef_post["cat_pages"][0] if mdef_post["cat_pages"] else -1
    tab0_post = lab.read_page(tab0_post_id, mdef_post) if tab0_post_id >= 0 else {"title": "", "options": []}
    cur_page_post = lab.read_page(post_pid, mdef_post) if post_pid < len(mdef_post["page_ptrs"]) else {"title": ""}

    lucas_labels = []
    if tab0_post["options"]:
        pptr = mdef_post["page_ptrs"][tab0_post_id]
        opts_ptr = emu.u32(pptr + 4)
        data_ptr = emu.u32(opts_ptr + 12)
        cnt = tab0_post["options"][0]["max"] + 1
        if emu.is_ram(data_ptr) and cnt > 0:
            raw = emu.read(data_ptr, 80)
            parts = raw.split(b"\x00")[:cnt]
            lucas_labels = [p.decode("ascii", "replace") for p in parts]

    emu.press(0, ["START"], frames=2, after=6)  # Close menu cleanly
    d_post = sb.read()
    curated_intact = (
        mdef_post["cat_count"] == 4
        and tab0_post["title"] == "SDI Training"
        and cur_page_post["title"] == "SDI Training"
        and post_pid == tab0_post_id
        and d_post["activePreset"] == SCEN_MULTI_HIT_SDI
    )
    res.row("Rapid Start mashing during Matchup swap keeps SDI curated menu",
            "Lucas loaded, 4-tab SDI menu, no Lab hybrid",
            f"lucas={saw_lucas} cats={mdef_post['cat_count']} page={cur_page_post['title']!r} "
            f"preset={d_post['activePreset']} labels={lucas_labels} leaked={brawl_pause_leaked}",
            saw_lucas and curated_intact and not brawl_pause_leaked
            and len(lucas_labels) >= 2 and lucas_labels[0] == "Offense Up U-Sm"
            and "U-Throw" not in " ".join(lucas_labels))
    return res


def _run_sdi_fox_uthrow_reps(r, sb, mode, n_reps=2, hold_stick=None):
    """Run n_reps of Fox U-Throw -> U-Air and return per-rep (hits, reset_f, disp_x)."""
    emu = r.emu
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)
    if hold_stick is None:
        emu.neutral(0)
    sb.set_menu(SCEN_OFF)
    emu.advance(4)
    prev_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=1, side=SIDE_RIGHT, sdi_routine=0, leniency=1)
    for _ in range(30):
        if hold_stick is not None:
            emu.hold(0, [], stick=hold_stick)
        emu.advance(1)
        if sb.read()["resetCount"] > prev_rst:
            break
    out = []
    for _ in range(n_reps):
        d0 = sb.read()
        base_rst = d0["resetCount"]
        away_x = 0 if d0["hmnSpawnX"] <= d0["cpuSpawnX"] else 255
        max_hits = 0
        max_disp = 0.0
        saw_grab_or_throw = False
        rst_f = None
        lag_f = 0
        for f in range(1, 180):
            hf = r.g.fighter(h_en)
            cf = r.g.fighter(c_en)
            d = sb.read()
            if d["resetCount"] > base_rst:
                rst_f = f
                break
            if hf["status"] in (0x3D, 0x3E, 0x3F, 0x42) or cf["status"] in (0x34, 0x35, 0x39, 0x3C):
                saw_grab_or_throw = True
            if d["sdiHitCount"] > max_hits:
                max_hits = d["sdiHitCount"]
            if abs(d["sdiDispX"]) > max_disp:
                max_disp = abs(d["sdiDispX"])
            if mode == "di_left" and saw_grab_or_throw:
                emu.hold(0, [], stick=(28, 128))
            elif mode == "di_right" and saw_grab_or_throw:
                emu.hold(0, [], stick=(228, 128))
            elif mode == "hold_left":
                emu.hold(0, [], stick=(28, 128))
            elif mode == "sdi_1" and hf["hitlag"] > 0 and max_hits >= 1:
                lag_f += 1
                emu.hold(0, [], stick=(away_x, 128) if lag_f == 1 else (128, 128))
            else:
                lag_f = 0
                emu.neutral(0)
            emu.advance(1)
        out.append((max_hits, rst_f, round(max_disp, 2)))
    emu.neutral(0)
    sb.set_menu(SCEN_OFF)
    emu.advance(3)
    return out


def scenario_sdi_hardening_diddy_fox(r, sb, stage_tag):
    """Verify Diddy Kong (45%) vs Fox U-Throw -> U-Air across Neutral, DI-L, DI-R, Hold-Left, and SDI."""
    res = CT.Result(f"sdi-fox-uthrow-diddy-{stage_tag}")
    for mode, label, hold_stk in (
        ("neutral", "Neutral DI", None),
        ("di_left", "DI-Left (Away)", None),
        ("di_right", "DI-Right (Toward)", None),
        ("hold_left", "Hold-Left across reset", (28, 128)),
    ):
        reps = _run_sdi_fox_uthrow_reps(r, sb, mode, n_reps=2, hold_stick=hold_stk)
        ok = all(h == 2 and rf is not None and 60 <= rf <= 140 for h, rf, _ in reps)
        res.row(f"Diddy/Fox {stage_tag} {label}", "2/2 hits=2 & clean reset", str(reps), ok)

    sdi_reps = _run_sdi_fox_uthrow_reps(r, sb, "sdi_1", n_reps=2)
    sdi_ok = all(h >= 1 and rf is not None and rf <= 140 and dx > 1.0 for h, rf, dx in sdi_reps)
    res.row(f"Diddy/Fox {stage_tag} 1-input SDI flick", "hit & dispX>1.0 & reset", str(sdi_reps), sdi_ok)
    return res


def scenario_sdi_hardening_bowser_fox(r, sb):
    """Verify heavy Bowser (45%) vs Fox U-Throw -> U-Air connects on Neutral and DI-Left."""
    res = CT.Result("sdi-fox-uthrow-bowser-fd")
    for mode, label in (("neutral", "Neutral DI"), ("di_left", "DI-Left (Away)")):
        reps = _run_sdi_fox_uthrow_reps(r, sb, mode, n_reps=2)
        ok = all(h == 2 and rf is not None and 65 <= rf <= 145 for h, rf, _ in reps)
        res.row(f"Bowser/Fox FD {label}", "2/2 hits=2 & clean reset", str(reps), ok)
    return res


def scenario_sdi_hardening_routines_and_cleanup(emu, r, sb, ensure_match):
    """Verify Fox Drill->Shine Rep 2+ non-fake grading, Univ D-Air finite rep, Peach D-Smash knockdown, and Ness PK Fire D-Pad Left cleanup."""
    res = CT.Result("sdi-hardening-routines-and-cleanup")

    # 1. Fox Drill -> Shine (rt=1) & Universal D-Air (rt=2): 2 clean reps each, zero instant fake grades or infinite loops.
    ensure_match("final_destination", "fox", p1_name="mario")
    for rt_slot, label, min_rst, max_rst in (
        (1, "Fox Drill->Shine", 50, 140),
        (2, "Univ D-Air (Fox rt2)", 45, 130),
    ):
        sb.set_menu(SCEN_OFF)
        emu.advance(4)
        prev_rst = sb.read()["resetCount"]
        sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=1, side=SIDE_RIGHT, sdi_routine=rt_slot, leniency=1)
        for _ in range(25):
            emu.advance(1)
            if sb.read()["resetCount"] > prev_rst:
                break
        reps = []
        for _ in range(2):
            base_rst = sb.read()["resetCount"]
            max_h = 0
            rf = None
            for f in range(1, 160):
                emu.advance(1)
                d = sb.read()
                if d["sdiHitCount"] > max_h:
                    max_h = d["sdiHitCount"]
                if d["resetCount"] > base_rst:
                    rf = f
                    break
            reps.append((max_h, rf))
        ok = all(h >= 2 and rf is not None and min_rst <= rf <= max_rst for h, rf in reps)
        res.row(f"{label} 2 clean finite reps", f"hits>=2 & {min_rst}<=rst<={max_rst}", str(reps), ok)

    # 2. Peach D-Smash (rt=0): knockdown grades cleanly (< 125f, no 300f hang).
    ensure_match("final_destination", "peach", p1_name="mario")
    sb.set_menu(SCEN_OFF)
    emu.advance(4)
    prev_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=1, side=SIDE_RIGHT, sdi_routine=0, leniency=1)
    for _ in range(25):
        emu.advance(1)
        if sb.read()["resetCount"] > prev_rst:
            break
    peach_reps = []
    for _ in range(2):
        base_rst = sb.read()["resetCount"]
        max_h = 0
        rf = None
        for f in range(1, 150):
            emu.advance(1)
            d = sb.read()
            if d["sdiHitCount"] > max_h:
                max_h = d["sdiHitCount"]
            if d["resetCount"] > base_rst:
                rf = f
                break
        peach_reps.append((max_h, rf))
    res.row("Peach D-Smash knockdown grades without hang", "2/2 hits>=1 & rst<=125",
            str(peach_reps), all(h >= 1 and rf is not None and 40 <= rf <= 125 for h, rf in peach_reps))

    # 3. Ness PK Fire D-Pad Left mid-hitlag: clean immediate warp (Wait, hitlag=0) & clean follow-up rep.
    ensure_match("final_destination", "ness", p1_name="mario")
    h_en = r.g.entry(CT.P1)
    sb.set_menu(SCEN_OFF)
    emu.advance(4)
    prev_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_MULTI_HIT_SDI, auto_reset=1, side=SIDE_RIGHT, sdi_routine=0, leniency=1)
    for _ in range(25):
        emu.advance(1)
        if sb.read()["resetCount"] > prev_rst:
            break
    base_rst = sb.read()["resetCount"]
    dpad_rst = None
    for f in range(1, 120):
        hf = r.g.fighter(h_en)
        if hf["hitlag"] > 0:
            for df in range(5):
                emu.hold(0, ["DLEFT"], stick=(128, 128))
                emu.advance(1)
                if sb.read()["resetCount"] > base_rst:
                    dpad_rst = f + df + 1
                    break
            break
        emu.advance(1)
    emu.neutral(0)
    hf_post = r.g.fighter(h_en)
    base_rst2 = sb.read()["resetCount"]
    rep2_hits = 0
    rep2_rst = None
    for f in range(1, 160):
        emu.advance(1)
        d = sb.read()
        if d["sdiHitCount"] > rep2_hits:
            rep2_hits = d["sdiHitCount"]
        if d["resetCount"] > base_rst2:
            rep2_rst = f
            break
    res.row("Ness PK Fire D-Pad Left mid-hitlag cleans pillar", "Wait, hl=0, clean rep2",
            f"dpadRst={dpad_rst} post=(st={hf_post['status']:#x},hl={hf_post['hitlag']}) rep2=(h={rep2_hits},rst={rep2_rst})",
            dpad_rst is not None and hf_post["status"] == 0 and hf_post["hitlag"] == 0
            and rep2_hits >= 3 and rep2_rst is not None and 70 <= rep2_rst <= 150)

    sb.set_menu(SCEN_OFF)
    emu.advance(3)
    return res


def scenario_slideoff_sync_and_timing_cue(r, sb):
    """Verify Slide-Off synced rep start (~10-20f reaction window), tumble + grounded platform slide-off grading."""
    res = CT.Result("slideoff-sync-and-timing-cue")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    # 1. Marth preset (slide_preset=0) on Battlefield: measure exact warp-to-hit frame count + tumble slide-off!
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=1, side=SIDE_RIGHT,
                slide_preset=0, slide_timing_cue=1)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break
    hf0 = r.g.fighter(h_en)
    cf0 = r.g.fighter(c_en)
    frames_to_hit = -1
    saw_slide = False
    saw_reset = False
    d0 = sb.read()
    trace = [f"rst={before_rst}->{d0['resetCount']} spY={d0['cpuSpawnY']:.1f} f0c=({cf0['y']:.1f},{cf0['status']:#x},{cf0['air']})"]
    for f in range(1, 140):
        hf = r.g.fighter(h_en)
        cf = r.g.fighter(c_en)
        if f in (2, 5, 8, 11, 14, 18):
            trace.append(f"f{f}:h=({hf['x']:.1f},{hf['y']:.1f},{hf['status']:#x},hl={hf['hitlag']})c=({cf['y']:.1f},{cf['status']:#x})")
        if hf["hitlag"] > 0 and frames_to_hit < 0:
            frames_to_hit = f
        if 0 < hf["hitlag"] <= 2:
            r.emu.hold(0, stick=(0, 128), cstick=(128, 0))
        elif hf["hitlag"] > 2:
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf["hitstun"] > 0:
            r.emu.hold(0, stick=(0, 128))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sawSlideOff"]:
            saw_slide = True
        if d["resetCount"] > d0["resetCount"]:
            saw_reset = True
            break
    r.emu.neutral(0)
    res.row("Slide-Off synced rep start hits in ~10-16f & grades tumble slide-off",
            "cpuAir & hitF in [9..18] & slide & reset",
            f"hmnY={hf0['y']:.1f} cpu=({cf0['y']:.1f},air={cf0['air']}) hitF={frames_to_hit} slide={saw_slide} reset={saw_reset} "
            + (" ".join(trace) if not (9 <= frames_to_hit <= 18 and saw_slide) else ""),
            24.0 < hf0["y"] < 31.0 and cf0["air"] and 9 <= frames_to_hit <= 18 and saw_slide and saw_reset)

    # 2. Grounded (non-tumble) low-% platform hit (15% On-Plat F-Tilt): verify grounded 0x43/44 -> 0x16 -> 0x0E slide-off grades cleanly!
    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_SLIDE_OFF, auto_reset=1, side=SIDE_RIGHT,
                slide_preset=SLIDE_PRESET_CUSTOM, slide_atk=SLIDE_ATK_ON_PLAT_FTILT,
                slide_timing_cue=1)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break
    # Override to 15% after entering Custom mode (below the 20% auto-seed floor) to force non-tumble 0x43/0x44 knockback.
    set_player_percent(r.emu, r.opt.base, 15, True)
    r.emu.advance(1)
    saw_gnd_dmg = False
    saw_gnd_slide = False
    seen_dmg_st = set()
    for _ in range(180):
        hf = r.g.fighter(h_en)
        if 0x43 <= hf["status"] <= 0x46:
            seen_dmg_st.add(hf["status"])
        if hf["status"] in (0x43, 0x44):  # Grounded Damage / DamageAir (non-tumble)
            saw_gnd_dmg = True
        if 0 < hf["hitlag"] <= 2:
            r.emu.hold(0, stick=(0, 128), cstick=(128, 0))
        elif hf["hitlag"] > 2:
            r.emu.hold(0, stick=(128, 128), cstick=(128, 0))
        elif hf["hitstun"] > 0:
            r.emu.hold(0, stick=(0, 128))
        else:
            r.emu.neutral(0)
        r.emu.advance(1)
        d = sb.read()
        if d["sawSlideOff"]:
            saw_gnd_slide = True
            break
    r.emu.neutral(0)
    set_player_percent(r.emu, r.opt.base, 0, False)
    res.row("Slide-Off grounded non-tumble hit grades cleanly", "gndDmg(0x43/44) & slide",
            f"gndDmg={saw_gnd_dmg} st={[hex(x) for x in sorted(seen_dmg_st)]} slide={saw_gnd_slide}",
            saw_gnd_dmg and saw_gnd_slide)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def scenario_crouch_cancel_dash_in_marth(r, sb):
    """Verify Crouch Cancel CPU Dash-In with Marth Dash Attack reliably connects on crouching P1 & grades CC -> Punish."""
    res = CT.Result("crouch-cancel-dash-in-marth")
    h_en = r.g.entry(CT.P1)
    c_en = r.g.entry(CT.CPU)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    before_rst = sb.read()["resetCount"]
    sb.set_menu(SCEN_CROUCH_CANCEL, auto_reset=1, side=SIDE_RIGHT,
                cc_preset=CC_PRESET_DASH_IN, cc_move=CC_MOVE_DASH, cc_pct=1)
    for _ in range(20):
        r.emu.advance(1)
        if sb.read()["resetCount"] > before_rst:
            break

    rep_hits = []
    saw_punish_clear = False
    for rep in range(2):
        d_start = sb.read()
        got_hit = False
        punished = False
        post_hit_f = 0
        for _ in range(150):
            hf = r.g.fighter(h_en)
            if not got_hit:
                r.emu.hold(0, stick=(128, 10))  # Hold crouch
            elif rep == 1 and post_hit_f < 14:
                # Rep 2: counter-attack right out of CC hitstun!
                if (post_hit_f % 3) == 0:
                    r.emu.hold(0, ["A"], stick=(255, 128))
                else:
                    r.emu.hold(0, stick=(128, 128))
                post_hit_f += 1
            else:
                r.emu.neutral(0)
            r.emu.advance(1)
            hf = r.g.fighter(h_en)
            cf = r.g.fighter(c_en)
            if hf["hitlag"] > 0 or hf["hitstun"] > 0 or hf["status"] == 0x43:
                got_hit = True
            if got_hit and (cf["hitlag"] > 0 or cf["hitstun"] > 0):
                punished = True
            d_cur = sb.read()
            if d_cur["completionCount"] > d_start["completionCount"]:
                saw_punish_clear = True
            if d_cur["resetCount"] > d_start["resetCount"]:
                break
        r.emu.neutral(0)
        rep_hits.append((got_hit, punished))

    res.row("Marth CPU Dash-In Dash Attack connects on crouching P1 across 2 reps",
            "rep1 hit & rep2 hit+punish",
            f"reps={rep_hits} cleared={saw_punish_clear}",
            rep_hits[0][0] and rep_hits[1][0] and (rep_hits[1][1] or saw_punish_clear))

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


def read_olimar_pikmin(emu, fighter_ptr):
    """Read all active Pikmin across ftPikmin's PikminManager lists 0..2 (+0x1FD08)."""
    if not emu.is_ram(fighter_ptr):
        return []
    mgr = fighter_ptr + 0x1FD08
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
                    posture = struct.unpack_from(">I", mods, 0x0C)[0]
                    sit = struct.unpack_from(">I", mods, 0x14)[0]
                    status_mod = struct.unpack_from(">I", mods, 0x70)[0]
                    if emu.is_ram(posture) and emu.is_ram(sit) and emu.is_ram(status_mod):
                        px, py = struct.unpack(">2f", emu.read(posture + 0x0C, 8))
                        plr = struct.unpack(">f", emu.read(posture + 0x40, 4))[0]
                        p_air = (emu.u32(sit + 0x2C) == 2)
                        p_st = struct.unpack(">i", emu.read(status_mod + 0x34, 4))[0]
                        color = struct.unpack(">i", emu.read(pik + 0x24FC, 4))[0]
                        out.append({
                            "ptr": pik, "list": list_idx, "color": color,
                            "x": px, "y": py, "lr": plr, "air": p_air, "status": p_st,
                        })
            idx = nxt
    return out


def scenario_olimar_edgeguard_pikmin_warp(r, sb):
    """Verify Olimar Pikmin warp with Olimar across Edgeguard Trainer side flips,
    Random Side resets, thrown/clinging recall, and airborne Defense warps."""
    res = CT.Result("olimar-edgeguard-pikmin-warp")
    h_en = r.g.entry(CT.P1)
    sb.set_menu(SCEN_OFF)
    r.emu.advance(10)

    def oli_state():
        hf = r.g.fighter(h_en)
        return hf, read_olimar_pikmin(r.emu, h_en["fighters"][0])

    # Pluck until Olimar has at least 4 live Pikmin (spawns with 3).
    for _ in range(3):
        _, piks = oli_state()
        if len(piks) >= 4:
            break
        r.emu.press(0, ["B"], frames=3, after=22)
    hf0, piks0 = oli_state()
    base_count = len(piks0)
    res.row("Olimar starts with >=4 live Pikmin", ">=4",
            f"count={base_count} colors={[p['color'] for p in piks0]}",
            base_count >= 4)

    def all_near(hf, piks, max_dx=35.0, same_sign=True, min_y=-5.0):
        if len(piks) != base_count:
            return False
        for p in piks:
            if abs(p["x"] - hf["x"]) > max_dx:
                return False
            if same_sign and (p["x"] * hf["x"] <= 0.0):
                return False
            if min_y is not None and p["y"] < min_y:
                return False
        return True

    # 1. Right -> Left grounded Offense flip + 45f follow-history stability check.
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(3)
    hf_r0, piks_r0 = oli_state()
    r.emu.advance(45)
    hf_r45, piks_r45 = oli_state()
    res.row("Edgeguard Right: Pikmin warp & hold 45f", "all right, dx<35",
            f"oli={hf_r0['x']:.1f}->{hf_r45['x']:.1f} x0={[round(p['x'], 1) for p in piks_r0]} x45={[round(p['x'], 1) for p in piks_r45]}",
            hf_r0["x"] > 55.0 and all_near(hf_r0, piks_r0) and all_near(hf_r45, piks_r45))

    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_LEFT, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(3)
    hf_l0, piks_l0 = oli_state()
    r.emu.advance(45)
    hf_l45, piks_l45 = oli_state()
    res.row("Edgeguard Right->Left flip: Pikmin warp & hold 45f", "all left, dx<35, y>=-5",
            f"oli={hf_l0['x']:.1f}->{hf_l45['x']:.1f} x0={[round(p['x'], 1) for p in piks_l0]} x45={[round(p['x'], 1) for p in piks_l45]}",
            hf_l0["x"] < -55.0 and all_near(hf_l0, piks_l0) and all_near(hf_l45, piks_l45))

    # 2. Edgeguard Random Side across real D-Pad Left manual resets.
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RANDOM, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(3)
    saw_left = False
    saw_right = False
    rand_ok = True
    rand_log = []
    for rep in range(8):
        if rep > 0:
            prev_resets = sb.read()["resetCount"]
            r.emu.press(0, ["DLEFT"], frames=3, after=3)
            if sb.read()["resetCount"] == prev_resets:
                r.emu.advance(4)
        hf_a, piks_a = oli_state()
        r.emu.advance(30)
        hf_b, piks_b = oli_state()
        if hf_a["x"] < -50.0:
            saw_left = True
        elif hf_a["x"] > 50.0:
            saw_right = True
        ok_rep = (abs(hf_a["x"]) > 50.0) and all_near(hf_a, piks_a) and all_near(hf_b, piks_b)
        if not ok_rep:
            rand_ok = False
        rand_log.append((round(hf_a["x"], 1), [round(p["x"], 1) for p in piks_b]))
    res.row("Edgeguard Random Side (8 D-Pad Left resets): 0 stranded", "both sides & all near",
            f"L={saw_left} R={saw_right} ok={rand_ok} sample={rand_log[:3]}",
            saw_left and saw_right and rand_ok)

    # 3. Thrown Pikmin (List 2) recalled cleanly back to List 0 on side flip.
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(6)
    r.emu.press(0, ["B"], stick=(255, 128), frames=3, after=10)
    _, piks_thrown = oli_state()
    had_detached = any(p["list"] != 0 for p in piks_thrown)
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_LEFT, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(3)
    hf_rec0, piks_rec0 = oli_state()
    r.emu.advance(35)
    hf_rec35, piks_rec35 = oli_state()
    all_list0 = all(p["list"] == 0 for p in piks_rec0)
    res.row("Thrown Pikmin recalled to List 0 on side flip", "detached->all list0 left",
            f"detached={had_detached} list0={all_list0} x0={[round(p['x'], 1) for p in piks_rec0]} x35={[round(p['x'], 1) for p in piks_rec35]}",
            had_detached and all_list0 and all_near(hf_rec0, piks_rec0) and all_near(hf_rec35, piks_rec35))

    # 3b. Active SpecialSCling (status 23) recalled cleanly and remains throwable (slot 3 restored).
    c_en = r.g.entry(CT.CPU)
    sb.set_menu(SCEN_COMBO_LAB, auto_reset=0, side=SIDE_RIGHT)
    r.emu.advance(10)
    hf_c, cf_c = r.g.fighter(h_en), r.g.fighter(c_en)
    stick_to_cpu = (255, 128) if cf_c["x"] > hf_c["x"] else (0, 128)
    r.emu.press(0, ["B"], stick=stick_to_cpu, frames=3, after=0)
    saw_cling = False
    for _ in range(45):
        r.emu.advance(1)
        _, piks_cl = oli_state()
        if any(p["status"] == 23 for p in piks_cl):
            saw_cling = True
            break
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_LEFT, eg_setup=EG_SETUP_SPAWN, eg_role=EG_ROLE_OFFENSE)
    r.emu.advance(3)
    hf_cl0, piks_cl0 = oli_state()
    r.emu.advance(30)
    hf_cl30, piks_cl30 = oli_state()
    # Throw after cling recall to prove link slot 3 points cleanly back to Olimar (no null parent deref).
    r.emu.press(0, ["B"], stick=(255, 128), frames=3, after=10)
    _, piks_post_throw = oli_state()
    rethrow_ok = any(p["list"] != 0 for p in piks_post_throw)
    res.row("SpecialSCling (st=23) recalled to List 0 & re-throwable", "cling->list0 left & rethrow",
            f"cling={saw_cling} list0={all(p['list'] == 0 for p in piks_cl0)} rethrow={rethrow_ok} "
            f"x0={[round(p['x'], 1) for p in piks_cl0]} x30={[round(p['x'], 1) for p in piks_cl30]}",
            saw_cling and all(p["list"] == 0 for p in piks_cl0) and rethrow_ok
            and all_near(hf_cl0, piks_cl0) and all_near(hf_cl30, piks_cl30))

    # 4. Edgeguard Defense (Olimar warped offstage airborne right <-> left).
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_RIGHT, eg_setup=EG_SETUP_SPAWN,
                eg_dist=EG_DIST_MID, eg_role=EG_ROLE_DEFENSE)
    r.emu.advance(2)
    hf_dr, piks_dr = oli_state()
    sb.set_menu(SCEN_EDGEGUARD, auto_reset=1, side=SIDE_LEFT, eg_setup=EG_SETUP_SPAWN,
                eg_dist=EG_DIST_MID, eg_role=EG_ROLE_DEFENSE)
    r.emu.advance(2)
    hf_dl, piks_dl = oli_state()
    def_ok = (hf_dr["x"] > 80.0 and hf_dl["x"] < -80.0
              and all_near(hf_dr, piks_dr, max_dx=15.0, same_sign=True, min_y=None)
              and all_near(hf_dl, piks_dl, max_dx=15.0, same_sign=True, min_y=None)
              and all(abs(p["y"] - hf_dr["y"]) < 15.0 for p in piks_dr)
              and all(abs(p["y"] - hf_dl["y"]) < 15.0 for p in piks_dl))
    res.row("Edgeguard Defense airborne offstage warp R->L", "tight group at Olimar",
            f"R=({hf_dr['x']:.1f},{hf_dr['y']:.1f})->{[(round(p['x'],1),round(p['y'],1)) for p in piks_dr]} "
            f"L=({hf_dl['x']:.1f},{hf_dl['y']:.1f})->{[(round(p['x'],1),round(p['y'],1)) for p in piks_dl]}",
            def_ok)

    sb.set_menu(SCEN_OFF)
    r.emu.advance(3)
    return res


ALL_SCENARIOS = [
    "off-snapshot-restore",
    "combo-lab",
    "techchase",
    "edgeguard",
    "edgeguard-defense",
    "shield-pressure",
    "oos-reversal",
    "shield-drop-fd-fallback",
    "shield-drop-tilts-custom-mix",
    "ledgetech",
    "ledgetech-marth-loaded-cpu",
    "ledgetech-djc-tether",
    "slide-off-fd",
    "slideoff-sync-and-timing-cue",
    "grab-escape",
    "multi-hit-sdi",
    "sdi-routine-matchup-swap-rapid-pause",
    "sdi-hardening-fox-uthrow-and-routines",
    "crouch-cancel-dash-in-marth",
    "battlefield-platforms",
    "slide-off-zero-and-offstage-switch",
    "pikachu-grab-and-multihit-aerials",
    "fox-ledgetech-and-offstage-switch",
    "techchase-air-and-edgeguard-sides",
    "ledgetech-cypher-dj-and-pause",
    "jigglypuff-dj-spent",
    "multihit-sdi-auto-ivysaur",
    "multihit-sdi-auto-wario",
    "multihit-sdi-auto-meta-knight",
    "multihit-sdi-auto-fox",
    "olimar-edgeguard-pikmin-warp",
]


def cmd_test_scenarios(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-scenarios")
    ap.add_argument("rel")
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--list", action="store_true")
    opts = ap.parse_args(rest)

    wanted = [s for s in ALL_SCENARIOS if not opts.only or s in opts.only]
    if opts.list:
        for s in wanted:
            print(s)
        return 0
    if not wanted:
        E.die(f"no scenarios matched --only {opts.only!r}")

    label = "test-scenarios"
    backend = E.headless_backend()
    t0 = time.monotonic()
    why, step, log_path, results, times = "", "boot", "", [], []

    def run_one(name, fn):
        t1 = time.monotonic()
        try:
            res = fn()
        except (KeyError, IndexError, TypeError, ValueError, AttributeError,
                ZeroDivisionError, CT.CpuError, TestError) as exc:
            import traceback
            res = CT.Result(name)
            res.check(f"{name} stopped: {exc!r}", False)
            for line in traceback.format_exc().splitlines()[-6:]:
                res.note(line)
        res.key = name
        print(f"{res.name}: {'PASS' if res.ok else 'FAIL'}", flush=True)
        for line in res.lines:
            print("  " + line, flush=True)
        results.append(res)
        times.append((name, time.monotonic() - t1))

    try:
        with E.harness_run(backend, E.DETERMINISTIC_ARGS, allow_null=True) as (_proc, emu):
            log_path = emu.log_path
            r = CT.Runner(emu)
            sb = ScenarioBlock(emu)
            cb = RC.ComboBlock(emu)
            current_match = None

            def ensure_match(stage_name, cpu_name, p1_name="mario"):
                nonlocal current_match
                key = (stage_name, p1_name, cpu_name)
                emu.h.call("resume")
                if current_match != key:
                    if nav.scene(emu)[0] == "scMelee":
                        nav.finish_training(emu)
                    nav.start_quick_match(emu, stage_name, p1=CHARS[p1_name], cpu=CHARS[cpu_name],
                                          pending_scenario=0xFF)
                    emu.advance(45)
                    current_match = key
                r.refresh()
                sb.find()
                cb.find()

            try:
                step = "boot"
                nav.boot_to_training_css(emu)

                fd_fox_map = {
                    "off-snapshot-restore": lambda: scenario_off_snapshot_restore(r, sb),
                    "combo-lab": lambda: scenario_combo_lab(r, sb, cb),
                    "techchase": lambda: scenario_techchase(r, sb),
                    "edgeguard": lambda: scenario_edgeguard(r, sb, cb),
                    "edgeguard-defense": lambda: scenario_edgeguard_defense(r, sb),
                    "shield-pressure": lambda: scenario_shield_pressure(r, sb),
                    "oos-reversal": lambda: scenario_oos_reversal(r, sb),
                    "shield-drop-fd-fallback": lambda: scenario_shield_drop_fd(r, sb),
                    "ledgetech": lambda: scenario_ledgetech(r, sb),
                    "slide-off-fd": lambda: scenario_slide_off_fd(r, sb),
                    "grab-escape": lambda: scenario_grab_escape(r, sb),
                    "slide-off-zero-and-offstage-switch": lambda: scenario_slide_off_zero_and_offstage_switch(r, sb),
                    "techchase-air-and-edgeguard-sides": lambda: scenario_techchase_air_and_edgeguard_sides(r, sb),
                    "multihit-sdi-auto-fox": lambda: scenario_multihit_sdi_auto(r, sb, "fox", MH_DOWN_AIR, sdi_routine=2),
                }
                for name in wanted:
                    if name in fd_fox_map:
                        step = name
                        ensure_match("final_destination", "fox")
                        run_one(name, fd_fox_map[name])

                if "pikachu-grab-and-multihit-aerials" in wanted:
                    step = "pikachu-grab-and-multihit-aerials"
                    ensure_match("final_destination", "fox", p1_name="pikachu")
                    run_one("pikachu-grab-and-multihit-aerials",
                            lambda: scenario_pikachu_grab_and_multihit_aerials(r, sb))

                if "fox-ledgetech-and-offstage-switch" in wanted:
                    step = "fox-ledgetech-and-offstage-switch"
                    ensure_match("final_destination", "fox", p1_name="fox")
                    run_one("fox-ledgetech-and-offstage-switch",
                            lambda: scenario_fox_ledgetech_and_offstage_switch(r, sb))

                if "ledgetech-cypher-dj-and-pause" in wanted:
                    step = "ledgetech-cypher-dj-and-pause"
                    ensure_match("final_destination", "fox", p1_name="snake")
                    run_one("ledgetech-cypher-dj-and-pause",
                            lambda: scenario_ledgetech_cypher_dj_and_pause(r, sb))

                if "jigglypuff-dj-spent" in wanted:
                    step = "jigglypuff-dj-spent"
                    ensure_match("final_destination", "fox", p1_name="jigglypuff")
                    run_one("jigglypuff-dj-spent",
                            lambda: scenario_jigglypuff_dj_spent(r, sb))

                for sc_name, cpu_key, label_key, want_mv in (
                    ("multihit-sdi-auto-ivysaur", "ivysaur", "ivysaur", MH_NAIR),
                    ("multihit-sdi-auto-wario", "wario", "wario", MH_UP_B),
                    ("multihit-sdi-auto-meta-knight", "meta_knight", "meta-knight", MH_SIDE_B),
                ):
                    if sc_name in wanted:
                        step = sc_name
                        ensure_match("final_destination", cpu_key)
                        run_one(sc_name, lambda lk=label_key, wm=want_mv: scenario_multihit_sdi_auto(r, sb, lk, wm))

                if "multi-hit-sdi" in wanted:
                    step = "multi-hit-sdi"
                    ensure_match("final_destination", "ness")
                    run_one("multi-hit-sdi", lambda: scenario_multi_hit_sdi(r, sb))

                if "battlefield-platforms" in wanted:
                    step = "battlefield-platforms"
                    ensure_match("battlefield", "fox")
                    run_one("battlefield-platforms", lambda: scenario_battlefield_platforms(r, sb))

                if "shield-drop-tilts-custom-mix" in wanted:
                    step = "shield-drop-tilts-custom-mix"
                    ensure_match("battlefield", "marth")
                    run_one("shield-drop-tilts-custom-mix", lambda: scenario_shield_drop_tilts_custom_mix(r, sb))

                if "slideoff-sync-and-timing-cue" in wanted:
                    step = "slideoff-sync-and-timing-cue"
                    ensure_match("battlefield", "marth")
                    run_one("slideoff-sync-and-timing-cue", lambda: scenario_slideoff_sync_and_timing_cue(r, sb))

                if "ledgetech-marth-loaded-cpu" in wanted:
                    step = "ledgetech-marth-loaded-cpu"
                    ensure_match("final_destination", "marth")
                    run_one("ledgetech-marth-loaded-cpu", lambda: scenario_ledgetech_marth_loaded_cpu(r, sb))

                if "crouch-cancel-dash-in-marth" in wanted:
                    step = "crouch-cancel-dash-in-marth"
                    ensure_match("final_destination", "marth")
                    run_one("crouch-cancel-dash-in-marth", lambda: scenario_crouch_cancel_dash_in_marth(r, sb))

                if "sdi-routine-matchup-swap-rapid-pause" in wanted:
                    step = "sdi-routine-matchup-swap-rapid-pause"
                    emu.h.call("resume")
                    if nav.scene(emu)[0] == "scMelee":
                        nav.finish_training(emu)
                    nav.start_quick_match(emu, "final_destination", p1=CHARS["mario"], cpu=CHARS["fox"],
                                          pending_scenario=SCEN_MULTI_HIT_SDI)
                    emu.advance(45)
                    current_match = None
                    r.refresh()
                    sb.find()
                    cb.find()
                    run_one("sdi-routine-matchup-swap-rapid-pause",
                            lambda: scenario_sdi_routine_matchup_swap_rapid_pause(emu, r, sb))

                if "sdi-hardening-fox-uthrow-and-routines" in wanted:
                    step = "sdi-hardening-fox-uthrow-and-routines"
                    ensure_match("final_destination", "fox", p1_name="diddy_kong")
                    run_one("sdi-hardening-fox-uthrow-and-routines",
                            lambda: scenario_sdi_hardening_diddy_fox(r, sb, "fd"))
                    ensure_match("battlefield", "fox", p1_name="diddy_kong")
                    run_one("sdi-hardening-fox-uthrow-and-routines",
                            lambda: scenario_sdi_hardening_diddy_fox(r, sb, "bf"))
                    ensure_match("final_destination", "fox", p1_name="bowser")
                    run_one("sdi-hardening-fox-uthrow-and-routines",
                            lambda: scenario_sdi_hardening_bowser_fox(r, sb))
                    run_one("sdi-hardening-fox-uthrow-and-routines",
                            lambda: scenario_sdi_hardening_routines_and_cleanup(emu, r, sb, ensure_match))

                if "ledgetech-djc-tether" in wanted:
                    step = "ledgetech-djc-tether"
                    ensure_match("battlefield", "fox", p1_name="ness")
                    run_one("ledgetech-djc-tether", lambda: scenario_ledgetech_djc_tether(r, sb))

                if "olimar-edgeguard-pikmin-warp" in wanted:
                    step = "olimar-edgeguard-pikmin-warp"
                    ensure_match("final_destination", "fox", p1_name="olimar")
                    run_one("olimar-edgeguard-pikmin-warp",
                            lambda: scenario_olimar_edgeguard_pikmin_warp(r, sb))

                step = "finish"
                emu.h.call("resume")
                if nav.scene(emu)[0] == "scMelee":
                    nav.finish_training(emu)
                emu.advance(40)
            except (Timeout, nav.NavError, HarnessError, CT.CpuError, LT.LabError, PI.InputError, TestError) as exc:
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
    print()
    print(f"{'scenario':<26} {'check':<42} {'expected':<24} observed")
    for res in results:
        for name, what, exp, obs, ok in res.table:
            print(f"{'' if ok else '!'}{name:<25} {what[:42]:<42} {exp[:24]:<24} {obs}")
    if times:
        print("seconds per scenario: " + ", ".join(f"{name} {t:.0f}" for name, t in times))
    print(f"time: {time.monotonic() - t0:.1f}s")
    if not why and not all(res.ok for res in results):
        print("failed --only: " + " ".join(res.key for res in results if not res.ok))
        why = "a scenario failed: " + ", ".join(res.name for res in results if not res.ok)
    if not why and not results:
        why = "no scenario ran"
    if why:
        return L.report(log_path, why, label)
    print(f"{label}: PASS")
    return 0
