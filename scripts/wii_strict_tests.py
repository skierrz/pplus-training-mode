"""Strict Nintendo Wii hardware-accuracy & torture suite.

Run through emu.py (`make test-wii-strict` or `make test-wii-torture`):
  test-wii-strict REL [--tier core|all] [--only NAME ...] [--list]
                      [--interpreter] [--shots]

Every scenario enforces real-Wii Broadway hardware accuracy:
  - CPUCore=5 (Cached Interpreter) or CPUCore=0 (Pure Interpreter, --interpreter)
  - MMU=True, Fastmem=False, PageTableFastmem=False (strict BAT/MMU trapping)
  - AccurateCPUCache=True (Broadway L1 D-Cache / I-Cache coherency!)
  - LowDCBZHack=False, FPRF=True, AccurateNaNs=True, RAMOverrideEnable=False
  - Synchronous deterministic DSP LLE (-a LLE, DSPHLE=False, DSPThread=False)
    for audio/savestate/controller/GX scenarios
  - Real Wii disc timing (FastDiscSpeed=False) where DVD streaming is stressed

Core scenarios (--tier core, default for `make test-wii-strict`):
  strict-mmu
      Full flow under Strict MMU + AccurateCPUCache=True + FastDiscSpeed=False:
      cold boot -> match -> extra MEM2 load -> D-pad savestate save/restore ->
      Fighter Swap -> Break the Targets! DVDReadPrio streaming -> Heaps::Network
      contiguous free >= 0x10BA20 -> clean unload back to heap baseline.
  strict-dsp-lle
      Strict MMU + AccurateCPUCache=True + synchronous DSP LLE (-a LLE,
      DSPThread=False): Lab Menu sound playback (clearReverbSend IRQ lock),
      D-pad savestate save/restore, clock advance verification, clean exit.
  strict-4p-heap-frag
      Strict MMU + AccurateCPUCache=True + synchronous DSP LLE + 4 controllers +
      writable SD card: recording export -> 4P match with PSA Debugger + Action
      Log -> 3 heavy Fighter Swaps -> CSS Recordings Browser -> re-enter 4P ->
      asserts Heaps::Network largest contiguous free >= 0x10BA20 at every step.
  strict-ps-zoom
      Strict MMU + AccurateCPUCache=True + AccurateNaNs=True: live Powershield
      Projectile <-> Physical toggle via Lab Menu, then Wavedash soloZoomCam
      across Final Destination, Battlefield, and Yoshi's Story verifying finite
      zoomed camera geometry.

Extended Wii hardware torture scenarios (--tier all / `make test-wii-torture`):
  strict-gx-d3d-mmu
      Real -v D3D with SyncGPU=True, SyncOnSkipIdle=True, BBoxEnable=True,
      EFBAccessEnable=True, SafeTextureCacheColorSamples=0 + Strict MMU +
      AccurateCPUCache=True + AccurateNaNs=True + synchronous DSP LLE: turns on
      Hitboxes, Colored Hitboxes, Launch Arrows, Heatmap + Bounds, Grab Viz,
      DI Display + Guides, Input Viewer, Timing Meter, Action Log, and PSA
      Inspector simultaneously; performs attacks, Fighter Swap, Savestate
      save/restore, 16:9 + 4:3 D3D captures, and verifies non-blank PNG variance.
  strict-savestate-lle-storm
      Strict MMU + AccurateCPUCache=True + synchronous DSP LLE + writable SD:
      Snake (C4/Grenade) vs Olimar (Pikmin) multi-slot savestates (Slot 0 & 1)
      -> Fighter Swap to Zelda vs Ice Climbers -> Zelda <-> Sheik transform
      across savestates -> Recording capture + Frame-Decrement Rewind -> SD
      recording export -> verifies zero DSP LLE / sndHeapSys corruption.
  strict-replay-takeover-mmu
      Strict MMU + AccurateCPUCache=True + synchronous DSP LLE: full Unified
      Replay Takeover External Bridge (TMRB) flow (attach, watch HUD, bookmark,
      2x speed, Start modal freeze, Take Over P1 + .brep opponent slice, live
      control, Return-to-Watch, clean exit).
  strict-wiimote-4ctrl-mmu
      Strict MMU + AccurateCPUCache=True + synchronous DSP LLE + mixed GC and
      emulated Wii Remotes (wiimotes=(1, 1, 0, 0)): hot-plugs Wii port 5 through
      Classic -> Nunchuk -> Sideways Wii Remote on CSS Drill List (verifying '-'
      non-hijack and '- + B' reopen), enters Training match, drives Lab Menu +
      Savestate + Slow-Mo (1/2) on Wii port 5, and exits cleanly.
"""
import argparse
import os
import re
import struct
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import drill_tests as DT  # noqa: E402
import emu as E  # noqa: E402
import fighter_set_tests as FS  # noqa: E402
import fighter_swap_tests as FSW  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import memdump  # noqa: E402
import nav  # noqa: E402
import psa_inspector_tests as PSA  # noqa: E402
import record_tests as RT  # noqa: E402
import replay_takeover_tests as RPT  # noqa: E402
import savestate_tests as SS  # noqa: E402
import shots as SH  # noqa: E402
import skill_drills_ui_tests as SD  # noqa: E402
import storage_tests as ST  # noqa: E402
import test_common as TC  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

CORE_SCENARIOS = [
    "strict-mmu",
    "strict-dsp-lle",
    "strict-4p-heap-frag",
    "strict-ps-zoom",
]

TORTURE_SCENARIOS = [
    "strict-gx-d3d-mmu",
    "strict-savestate-lle-storm",
    "strict-replay-takeover-mmu",
    "strict-wiimote-4ctrl-mmu",
]

SCENARIOS = CORE_SCENARIOS + TORTURE_SCENARIOS

MIN_COSTUME_FREE = 0x10BA20  # P+'s 0x10BA20 costume decompression contiguous free requirement
HEAP_NETWORK = 6             # sr_common.h Heaps::Network = 0x6
CAMERA_MGR_ADDR = 0x805B6D20 # gfCameraManager::getManager()
GF_FILE_IO_MGR = 0x8059FFF4  # g_gfFileIOManager (RSBE01.lst)

# Verified main::Settings offsets (src/main/settings.h TM_STATIC_ASSERTs).
SET_GAME_SPEED = 17          # general.gameSpeed (0=1x, 1=2/3, 2=1/2, 3=1/4)
SET_DI_DISPLAY = 19          # general.diDisplay
SET_ACTION_LOG = 22          # general.actionLog
SET_HITBOXES = 42            # display.hitboxes
SET_ENV_COLLISION = 44       # display.envCollision
SET_HEATMAP = 47             # display.heatmap
SET_HEATMAP_BOUNDS = 48      # display.heatmapBounds
SET_GRAB_VIZ = 51            # display.grabVisualizer
SET_INPUT_VIEWER = 52        # display.inputViewer
SET_HITBOX_COLOR_MODE = 53   # display.hitboxColorMode
SET_DI_VECTOR_MODE = 54      # display.diVectorMode
SET_TIMING_METER = 115       # osd.timingMeter
SET_HITBOX_ARROWS = 707      # inputViewerOpts.hitboxArrows (2=Always)

TMBR_MAGIC = TC.TMBR_MAGIC
TMBR_CMD_OFF = TC.TMBR_CMD_OFF
RUSH_BLOCK_RE = TC.RUSH_BLOCK_RE


class StrictError(RuntimeError):
    pass


def strict_mmu_args(cpu_core=5, slow_disc=False):
    args = E.DETERMINISTIC_ARGS + [
        "-C", f"Dolphin.Core.CPUCore={cpu_core}",
        "-C", "Dolphin.Core.MMU=True",
        "-C", "Dolphin.Core.Fastmem=False",
        "-C", "Dolphin.Core.PageTableFastmem=False",
        "-C", "Dolphin.Core.AccurateCPUCache=True",
        "-C", "Dolphin.Core.LowDCBZHack=False",
        "-C", "Dolphin.Core.FPRF=True",
        "-C", "Dolphin.Core.AccurateNaNs=True",
        "-C", "Dolphin.Core.RAMOverrideEnable=False",
    ]
    if slow_disc:
        args += ["-C", "Dolphin.Core.FastDiscSpeed=False"]
    return args


def strict_lle_args(cpu_core=5, slow_disc=False):
    return strict_mmu_args(cpu_core=cpu_core, slow_disc=slow_disc) + [
        "-a", "LLE",
        "-C", "Dolphin.Core.DSPHLE=False",
        "-C", "Dolphin.Core.DSPThread=False",
    ]


def strict_gx_d3d_args(cpu_core=5):
    return strict_lle_args(cpu_core=cpu_core) + [
        "-C", "Dolphin.Core.SyncGPU=True",
        "-C", "Dolphin.Core.SyncOnSkipIdle=True",
        "-C", "GFX.Hacks.BBoxEnable=True",
        "-C", "GFX.Hacks.EFBAccessEnable=True",
        "-C", "GFX.Settings.SafeTextureCacheColorSamples=0",
    ]


def parse_args(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-wii-strict")
    ap.add_argument("rel")
    ap.add_argument("--tier", choices=("core", "all"), default="core",
                    help="scenario tier when --only is omitted: core (4) or all (8)")
    ap.add_argument("--only", nargs="+", choices=SCENARIOS, default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--interpreter", action="store_true",
                    help="use CPUCore=0 Pure Interpreter instead of CPUCore=5 Cached Interpreter")
    ap.add_argument("--shots", action="store_true", help="capture D3D screenshots during scenarios")
    return ap.parse_args(rest)


def _network_heap_stats(emu):
    """Returns (largest_free_payload, total_free_payload, free_block_count, allocated_count) for Heaps::Network.
    Mirrors src/shared/game/heap.cpp:heapUsage() by walking gfMemoryPool's sentinel free list directly."""
    name_p, pool, _size, _ = struct.unpack(">IIII", emu.read(memdump.HEAP_INFOS + 16 * HEAP_NETWORK, 16))
    if not emu.is_ram(pool):
        raise StrictError(f"Heaps::Network pool {pool:#x} not in RAM")
    name = emu.cstr(name_p, 24)
    if name != "Network":
        raise StrictError(f"heap slot {HEAP_NETWORK} is {name!r}, expected 'Network'")
    h = emu.read(pool, 0x24)
    start, end = struct.unpack_from(">II", h, 4)
    allocated = struct.unpack_from(">H", h, 0x14)[0]
    sentinel = struct.unpack_from(">I", h, 0x20)[0]
    block = emu.u32(sentinel + 8)
    free_sizes = []
    for _ in range(512):
        if not start <= block < end:
            break
        sz = emu.u32(block + 4)
        if sz < 0x20:
            break
        free_sizes.append(sz - 0x20)
        nxt = emu.u32(block + 8)
        if nxt <= block:
            break
        block = nxt
    largest = max(free_sizes) if free_sizes else 0
    total_free = sum(free_sizes)
    return largest, total_free, len(free_sizes), allocated


def _files_loading(emu):
    """True while gfFileIOManager has pending async DVD/SD requests
    (mirrors savestate::loadingFiles() in src/main/savestate/savestate.cpp)."""
    io = emu.u32(GF_FILE_IO_MGR)
    if not emu.is_ram(io):
        return True
    for q_off in (0x8, 0xC):
        q = emu.u32(io + q_off)
        if not emu.is_ram(q):
            return True
        ring = emu.u32(q + 0x18)
        if not emu.is_ram(ring):
            return True
        if emu.u16(ring + 0x2) != 0:
            return True
    return False


def _assert_clean_unload(emu, since_pos, label):
    tail = emu.log_text()[since_pos:]
    bad = L.problems(tail)
    if bad:
        raise StrictError(f"{label}: log problems: {bad[:3]}")
    if "back to baseline: NO" in tail:
        raise StrictError(f"{label}: heap did not return to baseline on unload")


def _assert_nonblank_png(path, label):
    w, h, ch, rows = SH.read_png(path)
    if w < 320 or h < 200:
        raise StrictError(f"{label}: unexpected screenshot geometry {w}x{h}")
    samples = []
    step_y = max(1, h // 32)
    step_x = max(1, w // 32)
    for y in range(0, h, step_y):
        row = rows[y]
        for x in range(0, w, step_x):
            off = x * ch
            samples.append((row[off], row[off + 1], row[off + 2]))
    unique_rgb = len(set(samples))
    non_black = sum(1 for r, g, b in samples if (r + g + b) > 24)
    if unique_rgb < 16 or non_black < len(samples) // 8:
        raise StrictError(
            f"{label}: D3D frame appears blank/corrupt (unique_rgb={unique_rgb}, non_black={non_black}/{len(samples)})"
        )
    return w, h, unique_rgb


def run_strict_mmu(rel, cpu_core=5):
    print(f"=== [strict-mmu] CPUCore={cpu_core}, MMU=True, AccurateCPUCache=True, FastDiscSpeed=False ===")
    strict_args = strict_mmu_args(cpu_core=cpu_core, slow_disc=True)
    with E.harness_run(E.headless_backend(), strict_args, allow_null=True, css_cache=False) as (_proc, emu):
        match_pos = len(emu.log_text())
        nav.boot_to_training_css(emu)
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(45)

        table = L.heap_table(emu)
        poke = table.get("PokemonResource")
        assist = table.get("AssistFigureResource")
        if poke is None or poke[2] != 2:
            raise StrictError(f"strict-mmu: PokemonResource expected 2 blocks (extra + extra2), got {poke}")
        if assist is None or assist[2] < 1:
            raise StrictError(f"strict-mmu: AssistFigureResource expected native Assist preload (>=1 blk), got {assist}")
        print(f"  extra/extra2 MEM2 loaded OK: PokemonResource={poke}, AssistFigureResource={assist}")

        # Save + load savestate via real controller D-pad path under strict MMU + AccurateCPUCache.
        gf0 = nav.game_frame(emu)
        slot, err = FS.dpad_save(emu)
        if err is not None:
            raise StrictError(f"strict-mmu: D-pad save failed: {err}")
        emu.advance(25)
        gf1, lerr = FS.dpad_load(emu)
        if lerr is not None or gf1 < gf0:
            raise StrictError(f"strict-mmu: D-pad load failed: gf={gf1}, err={lerr}")
        emu.advance(15)
        gf2 = nav.game_frame(emu)
        if gf2 <= gf1:
            raise StrictError(f"strict-mmu: clock did not advance after savestate load ({gf1} -> {gf2})")
        print(f"  savestate D-pad save/restore OK (slot {slot}, frame {gf1} -> {gf2})")

        # Fighter Swap via Stage & Cast > Fighter Swap.
        sb = FSW.SwapBlock(emu)
        sb.find()
        sw = FSW.apply_swap_via_menu(emu, sb, p1="Peach", p1_cos=0)
        if sw["completedCount"] < 1:
            raise StrictError(f"strict-mmu: fighter swap did not complete ({sw})")
        print(f"  fighter swap OK (Mario -> Peach, completed={sw['completedCount']})")

        largest_net, total_net, _blocks, _alloc = _network_heap_stats(emu)
        if largest_net < MIN_COSTUME_FREE:
            raise StrictError(f"strict-mmu: Heaps::Network largest={largest_net:#x} < {MIN_COSTUME_FREE:#x}")
        print(f"  Heaps::Network OK (largest={largest_net:#x}, free={total_net:#x})")

        nav.finish_training(emu)
        emu.advance(30)
        after_tbl = L.heap_table(emu)
        poke_after = after_tbl.get("PokemonResource")
        assist_after = after_tbl.get("AssistFigureResource")
        if poke_after is not None and poke_after[2] != 0:
            raise StrictError(f"strict-mmu: PokemonResource leaked after exit: {poke_after}")
        if assist_after is not None and assist_after[2] != 0:
            raise StrictError(f"strict-mmu: AssistFigureResource leaked after exit: {assist_after}")
        _assert_clean_unload(emu, match_pos, "strict-mmu")

        # Break the Targets! DVDReadPrio streaming under real disc speed + AccurateCPUCache (XDRL).
        btt_pos = len(emu.log_text())
        nav.start_quick_match(emu, stage="final_destination", seed_rng=True, drill=0xFF)
        emu.advance(30)
        tmbr_addr = TC.find_debug_block(emu, RUSH_BLOCK_RE, "TMBR", since_pos=btt_pos, synced=False)
        TC.write_u8(emu, tmbr_addr + TMBR_CMD_OFF, 3)
        t_st = None
        for _ in range(120):
            emu.advance(2)
            t_st = TC.read_tmbr(emu, tmbr_addr)
            if t_st["active"] == 1 and t_st["texLoaded"] == 1 and t_st["activeTargets"] >= 2:
                break
        if not t_st or t_st["active"] != 1 or t_st["texLoaded"] != 1 or t_st["activeTargets"] < 2:
            raise StrictError(f"strict-mmu: BTT DVD stream failed ({t_st})")
        emu.advance(30)
        print(f"  BTT DVD stream OK (texLoaded={t_st['texLoaded']}, targets={t_st['activeTargets']})")
        nav.finish_training(emu)
        emu.advance(30)
        _assert_clean_unload(emu, btt_pos, "strict-mmu-btt")
    print("strict-mmu: PASS")


def run_strict_dsp_lle(rel, cpu_core=5):
    print(f"=== [strict-dsp-lle] CPUCore={cpu_core}, MMU=True, AccurateCPUCache=True, DSP LLE (DSPThread=False) ===")
    lle_args = strict_lle_args(cpu_core=cpu_core)
    with E.harness_run(E.headless_backend(), lle_args, allow_null=True, css_cache=False) as (_proc, emu):
        match_pos = len(emu.log_text())
        nav.boot_to_training_css(emu)
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(45)

        lle_tbl = L.heap_table(emu)
        poke = lle_tbl.get("PokemonResource")
        assist = lle_tbl.get("AssistFigureResource")
        if poke is None or poke[2] != 2:
            raise StrictError(f"strict-dsp-lle: PokemonResource expected 2 blocks (extra + extra2), got {poke}")
        if assist is None or assist[2] < 1:
            raise StrictError(f"strict-dsp-lle: AssistFigureResource expected native Assist preload (>=1 blk), got {assist}")

        # Exercise Lab Menu navigation sounds under synchronous DSP LLE (clearReverbSend IRQ lock).
        lab = LT.Lab(emu, [])
        lab.find_settings()
        snd_pos = len(emu.log_text())
        lab.open_menu()
        lab.tap(stick=LT.DOWN)
        lab.tap(stick=LT.DOWN)
        lab.tap(stick=LT.UP)
        lab.close_menu()
        emu.advance(10)
        snd_tail = emu.log_text()[snd_pos:]
        if "ui: sound " not in snd_tail:
            raise StrictError("strict-dsp-lle: expected menu sound calls during Lab Menu nav")

        slot, err = FS.dpad_save(emu)
        if err is not None:
            raise StrictError(f"strict-dsp-lle: D-pad save failed: {err}")
        emu.advance(30)
        gf_loaded, lerr = FS.dpad_load(emu)
        if lerr is not None:
            raise StrictError(f"strict-dsp-lle: D-pad load failed: {lerr}")
        emu.advance(45)
        gf_after = nav.game_frame(emu)
        if gf_after <= gf_loaded + 20:
            raise StrictError(f"strict-dsp-lle: match hung after LLE savestate restore ({gf_loaded} -> {gf_after})")
        largest_net, total_net, _blocks, _alloc = _network_heap_stats(emu)
        if largest_net < MIN_COSTUME_FREE:
            raise StrictError(f"strict-dsp-lle: Heaps::Network largest={largest_net:#x} < {MIN_COSTUME_FREE:#x}")
        print(f"  DSP LLE menu sounds + savestate OK (slot {slot}, frame {gf_loaded} -> {gf_after}, netFree={largest_net:#x})")

        nav.finish_training(emu)
        emu.advance(30)
        lle_after = L.heap_table(emu)
        poke_after = lle_after.get("PokemonResource")
        assist_after = lle_after.get("AssistFigureResource")
        if poke_after is not None and poke_after[2] != 0:
            raise StrictError(f"strict-dsp-lle: PokemonResource leaked after exit: {poke_after}")
        if assist_after is not None and assist_after[2] != 0:
            raise StrictError(f"strict-dsp-lle: AssistFigureResource leaked after exit: {assist_after}")
        _assert_clean_unload(emu, match_pos, "strict-dsp-lle")
    print("strict-dsp-lle: PASS")


def run_strict_4p_heap_frag(rel, cpu_core=5):
    print(f"=== [strict-4p-heap-frag] Strict MMU + AccurateCPUCache + DSP LLE 4P Heap Fragmentation ===")
    img = E.storage_image(rel)
    try:
        args = strict_lle_args(cpu_core=cpu_core) + E.FOUR_PADS_ARGS
        with E.harness_run(E.headless_backend(), args, allow_null=True,
                           writable_image=img, locked=False, css_cache=False) as (_proc, emu):
            nav.boot_to_training_css(emu)
            nav.start_training_match(emu, "mario", "fox", stage="battlefield", seed_rng=True)
            emu.advance(30)

            lab = LT.Lab(emu, [])
            settings = lab.find_settings()
            # Export a recording first (1P+1CPU) so Browser has a real file to list and read into Heaps::Network.
            r = RT.Runner(emu)
            r.refresh()
            emu.advance(20)
            r.run_request("save")
            RT.record_hmn(r)
            emu.h.call("resume")
            nav.pause_training(emu)
            lab.open_menu()
            lab.menu_nav_to("Recording > Export Recording")
            pos_exp = lab.log_pos()
            lab.tap(["A"])
            ST.wait_line(emu, "strict-4p export", r"storage: exported \S+", pos_exp, 300)
            lab.close_menu()
            emu.advance(15)

            nav.set_training_cpus(emu, 3)
            emu.advance(20)
            emu.wait_for("4P CPU fighter files loaded", lambda: not _files_loading(emu), 300, every=5)

            # Turn on PSA Inspector + Action Log together during 4P gameplay.
            emu.h.call("write_mem", addr=settings + PSA.S_PSA_INSPECTOR, hex="01")
            emu.h.call("write_mem", addr=settings + SET_ACTION_LOG, hex="01")
            emu.advance(45)

            def check_heap(step_name):
                largest, total_free, nfree, allocs = _network_heap_stats(emu)
                print(f"  [{step_name}] Heaps::Network: largest={largest:#x} (min {MIN_COSTUME_FREE:#x}), "
                      f"free={total_free:#x} in {nfree} block(s), alloc={allocs}")
                if largest < MIN_COSTUME_FREE:
                    raise StrictError(f"strict-4p-heap-frag ({step_name}): largest free {largest:#x} < {MIN_COSTUME_FREE:#x}")

            check_heap("4p-psa-actionlog-active")

            sb = FSW.SwapBlock(emu)
            sb.find()
            for p1_name, p1_cos, cpu_name, cpu_cos in (
                ("Ice Climbers", 1, "Dedede", 2),
                ("Peach", 3, "Kirby", 1),
                ("Olimar", 2, "Samus", 3),
            ):
                d_before = sb.read()
                lab.open_menu(keep=True)
                lab.menu_nav_to("Stage & Cast > Fighter Swap > Apply Swap")
                sb.write_scratch(FSW.ROSTER_IDX[p1_name], p1_cos, FSW.ROSTER_IDX[cpu_name], cpu_cos)
                lab.tap(["A"])
                sw = FSW.wait_swap_done(emu, sb, d_before["completedCount"])
                emu.advance(20)
                if sw["refusalCount"] != 0:
                    raise StrictError(f"strict-4p-heap-frag: swap refused ({sw})")
                check_heap(f"post-swap-{p1_name}-c{p1_cos}")

            pos_exit = len(emu.log_text())
            nav.finish_training(emu)
            emu.advance(30)
            _assert_clean_unload(emu, pos_exit, "strict-4p-exit1")
            check_heap("css-post-exit1")

            cnt, _ = ST.open_browser(emu)
            if cnt < 1:
                raise StrictError("strict-4p-heap-frag: expected exported recording in Browser")
            emu.advance(30)
            check_heap("css-browser-open")
            emu.press(0, ["B"], frames=4, after=12)
            check_heap("css-browser-closed")

            pos_m2 = len(emu.log_text())
            nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
            emu.advance(30)
            nav.set_training_cpus(emu, 3)
            emu.advance(30)
            emu.wait_for("4P match2 CPU fighter files loaded", lambda: not _files_loading(emu), 300, every=5)
            check_heap("4p-match2-with-psa-actionlog")
            nav.finish_training(emu)
            emu.advance(30)
            _assert_clean_unload(emu, pos_m2, "strict-4p-exit2")
    finally:
        E.remove_storage_image(img)
    print("strict-4p-heap-frag: PASS")


def run_strict_ps_zoom(rel, cpu_core=5, take_shots=False):
    print(f"=== [strict-ps-zoom] Strict MMU + AccurateCPUCache + AccurateNaNs Powershield & soloZoomCam ===")
    backend = "D3D" if take_shots else E.headless_backend()
    args = strict_mmu_args(cpu_core=cpu_core)
    with E.harness_run(backend, args, allow_null=(not take_shots), css_cache=False) as (_proc, emu):
        class Helper(SD.Runner):
            pass

        t = Helper(emu)
        t.ensure_page_open("Tech & Arcade")
        _p1, cpu, _tmdh = t.arm_skill_drill_and_enter(3, 5, "mario", "fox", aspect="16:9", freeze_cpu=False)
        emu.h.call("pause")
        emu.h.call("frame_advance", n=2)
        p0 = SD.read_tmpd(emu, t.tmpd)
        if p0["activeDrill"] != 5 or p0["psResolvedMode"] != 0:
            raise StrictError(f"strict-ps-zoom: expected Powershield Projectile (0), got {p0}")

        emu.h.call("resume")
        lab = LT.Lab(emu, [])
        lab.find_settings()
        lab.open_menu()
        lab.menu_nav_to("Powershield > Attack Mode")
        lab.tap(stick=LT.RIGHT)
        lab.close_menu()
        emu.h.call("pause")
        emu.h.call("frame_advance", n=4)
        p_phys = SD.read_tmpd(emu, t.tmpd)
        if p_phys["psResolvedMode"] != 1:
            raise StrictError(f"strict-ps-zoom: Attack Mode did not switch to Physical: {p_phys}")

        cpu_ptr = cpu["fighter"]
        phys_attacks, lasers = 0, 0
        for _ in range(150):
            emu.h.call("frame_advance", n=1)
            cp = TC.read_fighter_full(emu, cpu_ptr)
            if 0x24 <= cp["status"] <= 0x33:
                phys_attacks += 1
            elif cp["status"] >= 0x112:
                lasers += 1
        if phys_attacks == 0 or lasers > 0:
            raise StrictError(f"strict-ps-zoom: Physical mode wrong CPU moves (phys={phys_attacks}, lasers={lasers})")
        print(f"  Powershield Physical toggle OK (physFrames={phys_attacks}, lasers={lasers})")

        emu.h.call("resume")
        lab.open_menu()
        lab.menu_nav_to("Powershield > Attack Mode")
        lab.tap(stick=LT.LEFT)
        lab.close_menu()
        emu.h.call("pause")
        emu.h.call("frame_advance", n=4)
        p_proj2 = SD.read_tmpd(emu, t.tmpd)
        if p_proj2["psResolvedMode"] != 0:
            raise StrictError(f"strict-ps-zoom: Attack Mode did not switch back to Projectile: {p_proj2}")
        lasers2 = 0
        for _ in range(150):
            emu.h.call("frame_advance", n=1)
            if TC.read_fighter_full(emu, cpu_ptr)["status"] >= 0x112:
                lasers2 += 1
        if lasers2 == 0:
            raise StrictError("strict-ps-zoom: Fox CPU did not resume firing lasers after Physical -> Projectile")
        print(f"  Powershield Projectile restore OK (laserFrames={lasers2})")
        emu.h.call("resume")
        nav.finish_training(emu)
        emu.advance(20)
        _assert_clean_unload(emu, 0, "strict-ps-zoom-powershield")

        for s_name in ("final_destination", "battlefield", "yoshis_story"):
            t.ensure_page_open("Tech & Arcade")
            DT.go_to_row(emu, 1)
            emu.advance(4)
            emu.press(0, ["A"], frames=4, after=8)
            emu.wait_for("wavedash drill armed", lambda: nav.drill_list_state(emu) == "closed", 120, every=2)
            mpos = len(emu.log_text())
            nav.start_training_match(emu, "fox", "mario", stage=s_name, seed_rng=True)
            emu.advance(40)
            tmpd_a = SD.find_tmpd(emu, mpos)
            pd = SD.read_tmpd(emu, tmpd_a)
            if pd["activeDrill"] != 2 or pd["cpuInStandby"] != 1 or pd["wdZoneActive"] != 0:
                raise StrictError(f"strict-ps-zoom ({s_name}): expected Wavedash soloZoomCam standby, got {pd}")
            cam_raw = emu.read(CAMERA_MGR_ADDR + 0x60, 0x18)
            tx, ty, tz, cx, cy, cz = struct.unpack(">6f", cam_raw)
            if not (80.0 < cz < 315.0) or abs(tx) > 120.0 or abs(ty) > 120.0 or any(v != v or abs(v) > 2000.0 for v in (tx, ty, tz, cx, cy, cz)):
                raise StrictError(f"strict-ps-zoom ({s_name}): implausible soloZoomCam target={(tx, ty, tz)} eye={(cx, cy, cz)}")
            if take_shots:
                emu.screenshot(f"strict-solocam-{s_name}")
            print(f"  soloZoomCam {s_name}: camera target=({tx:.1f},{ty:.1f},{tz:.1f}) eye=({cx:.1f},{cy:.1f},{cz:.1f})")
            nav.finish_training(emu)
            emu.advance(20)
            _assert_clean_unload(emu, mpos, f"strict-ps-zoom-{s_name}")
        bad_all = L.problems(emu.log_text())
        if bad_all:
            raise StrictError(f"strict-ps-zoom: log problems: {bad_all[:3]}")
    print("strict-ps-zoom: PASS")


def run_strict_gx_d3d_mmu(rel, cpu_core=5):
    print(f"=== [strict-gx-d3d-mmu] Real D3D + SyncGPU + BBox + EFBAccess + Strict MMU + AccurateCPUCache + DSP LLE ===")
    args = strict_gx_d3d_args(cpu_core=cpu_core)
    with E.harness_run("D3D", args, allow_null=False, css_cache=False) as (_proc, emu):
        match_pos = len(emu.log_text())
        nav.boot_to_training_css(emu)
        nav.start_training_match(emu, "mario", "fox", stage="battlefield", seed_rng=True)
        emu.advance(45)

        lab = LT.Lab(emu, [])
        cfg = lab.find_settings()
        # Enable EVERY 2D & 3D GX overlay simultaneously to stress GX FIFO, TEV,
        # CharWriter font texture cache invalidation, and AccurateNaNs vertex math.
        overlay_writes = (
            (SET_DI_DISPLAY, 1),
            (SET_ACTION_LOG, 1),
            (SET_HITBOXES, 3),
            (SET_ENV_COLLISION, 1),
            (SET_HEATMAP, 3),
            (SET_HEATMAP_BOUNDS, 1),
            (SET_GRAB_VIZ, 3),
            (SET_INPUT_VIEWER, 3),
            (SET_HITBOX_COLOR_MODE, 1),
            (SET_DI_VECTOR_MODE, 3),
            (PSA.S_PSA_INSPECTOR, 1),
            (SET_TIMING_METER, 2),
            (SET_HITBOX_ARROWS, 2),
        )
        for off, val in overlay_writes:
            TC.write_u8(emu, cfg + off, val)
        emu.advance(15)

        # Throw grounded + aerial attacks and grabs so colored bubbles, arrows,
        # heatmap capsules, grab spheres, PSA panel, and action log all render live.
        emu.press(0, ["A"], frames=4, after=12)
        emu.press(0, ["Z"], frames=4, after=12)
        emu.hold(0, stick=(220, 128), buttons=["A"])
        emu.advance(10)
        emu.neutral(0)
        emu.advance(15)

        shot16 = emu.screenshot("strict-gx-d3d-16x9")[0]
        w16, h16, u16 = _assert_nonblank_png(shot16, "strict-gx-d3d-16x9")
        print(f"  16:9 D3D capture OK ({w16}x{h16}, uniqueRGB={u16})")

        # Switch to 4:3 aspect ratio and verify D3D GX draw + non-blank variance.
        LT.set_aspect(emu, "4:3", lambda _m: None)
        emu.press(0, ["A"], frames=4, after=10)
        shot43 = emu.screenshot("strict-gx-d3d-4x3")[0]
        w43, h43, u43 = _assert_nonblank_png(shot43, "strict-gx-d3d-4x3")
        print(f"  4:3 D3D capture OK ({w43}x{h43}, uniqueRGB={u43})")
        LT.set_aspect(emu, "16:9", lambda _m: None)
        emu.advance(6)

        # Savestate save + load with all GX overlays live under SyncGPU + AccurateCPUCache.
        slot, err = FS.dpad_save(emu)
        if err is not None:
            raise StrictError(f"strict-gx-d3d-mmu: D-pad save failed: {err}")
        emu.advance(20)
        gf_load, lerr = FS.dpad_load(emu)
        if lerr is not None:
            raise StrictError(f"strict-gx-d3d-mmu: D-pad load failed: {lerr}")
        emu.advance(20)
        if nav.game_frame(emu) <= gf_load:
            raise StrictError("strict-gx-d3d-mmu: clock stalled after GX savestate restore")

        # Fighter Swap under live SyncGPU + D3D + overlays.
        sb = FSW.SwapBlock(emu)
        sb.find()
        sw = FSW.apply_swap_via_menu(emu, sb, p1="Fox", p1_cos=0)
        if sw["completedCount"] < 1:
            raise StrictError(f"strict-gx-d3d-mmu: fighter swap failed ({sw})")
        emu.advance(20)
        shot_post = emu.screenshot("strict-gx-d3d-post-swap")[0]
        wp, hp, up = _assert_nonblank_png(shot_post, "strict-gx-d3d-post-swap")
        print(f"  post-savestate + swap D3D OK (slot {slot}, {wp}x{hp}, uniqueRGB={up})")

        nav.finish_training(emu)
        emu.advance(30)
        _assert_clean_unload(emu, match_pos, "strict-gx-d3d-mmu")
    print("strict-gx-d3d-mmu: PASS")


def run_strict_savestate_lle_storm(rel, cpu_core=5):
    print(f"=== [strict-savestate-lle-storm] Multi-slot + Snake/Olimar/Zelda-Sheik/ICs + Rewind + SD under DSP LLE ===")
    img = E.storage_image(rel)
    try:
        args = strict_lle_args(cpu_core=cpu_core)
        with E.harness_run(E.headless_backend(), args, allow_null=True,
                           writable_image=img, locked=False, css_cache=False) as (_proc, emu):
            match_pos = len(emu.log_text())
            nav.boot_to_training_css(emu)
            nav.start_training_match(emu, "snake", "olimar", stage="final_destination", seed_rng=True)
            emu.advance(45)

            lab = LT.Lab(emu, [])
            lab.find_settings()

            # Spawn Snake Grenade (B) & C4 (Down+B) while Olimar starts with Pikmin, then save Slot 0.
            emu.press(0, ["B"], frames=6, after=12)
            emu.hold(0, stick=(128, 30), buttons=["B"])
            emu.advance(8)
            emu.neutral(0)
            emu.advance(20)
            slot0, err0 = FS.dpad_save(emu)
            if err0 is not None:
                raise StrictError(f"strict-savestate-lle-storm: Snake/Olimar slot 0 save failed: {err0}")
            emu.advance(30)

            # Save a second simultaneous timeline in the Recording savestate slot (kSlotRecording)
            # alongside Quick Slot 0, then ping-pong restores across both slots under DSP LLE.
            r0 = RT.Runner(emu)
            r0.refresh()
            r0.run_request("save")
            emu.h.call("resume")
            emu.advance(25)
            r0.run_request("restore")
            emu.h.call("resume")
            gf_rec = nav.game_frame(emu)
            emu.advance(15)
            gf_s0, lerr0 = FS.dpad_load(emu)
            if lerr0 is not None:
                raise StrictError(f"strict-savestate-lle-storm: slot 0 load failed: {lerr0}")
            emu.advance(20)
            if nav.game_frame(emu) <= gf_s0:
                raise StrictError("strict-savestate-lle-storm: clock hung after Snake/Olimar multi-slot restore")
            print(f"  Snake vs Olimar dual-slot LLE OK (quick slot {slot0} + recording slot, frames {gf_rec} -> {gf_s0})")

            # Fighter Swap to Zelda vs Ice Climbers -> transform Zelda -> Sheik -> savestate storm.
            sb = FSW.SwapBlock(emu)
            sb.find()
            sw = FSW.apply_swap_via_menu(emu, sb, p1="Zelda", p1_cos=0, cpu="Ice Climbers", cpu_cos=0)
            if sw["completedCount"] < 1:
                raise StrictError(f"strict-savestate-lle-storm: swap to Zelda/ICs failed ({sw})")
            emu.advance(30)
            slot_z, err_z = FS.dpad_save(emu)
            if err_z is not None:
                raise StrictError(f"strict-savestate-lle-storm: Zelda/ICs pre-transform save failed: {err_z}")
            # Trigger Zelda Down-B transform to Sheik (m_activeInstanceIndex == 1):
            # 1) Verify mid-transform Down-B refuses cleanly both pre-swap (0x115)
            #    and post-swap during Sheik materialization (0x11E).
            def _p1_status_uncached():
                en = CT.Game(emu).entry(0)
                act = en["active"]
                ft = en["fighters"][act] if 0 <= act < 4 else 0
                if not emu.is_ram(ft):
                    return -1
                acc = emu.u32(ft + 0x60)
                if not emu.is_ram(acc):
                    return -1
                enum_ptr = emu.u32(acc + 0xD8)
                if not emu.is_ram(enum_ptr):
                    return -1
                sm = emu.u32(enum_ptr + 0x70)
                return emu.u32(sm + 0x34) if emu.is_ram(sm) else -1

            emu.hold(0, stick=(128, 30), buttons=["B"])
            emu.advance(8)
            emu.neutral(0)
            _, mid_err = FS.dpad_load(emu)
            if mid_err != "transformation or Final Smash":
                raise StrictError(f"strict-savestate-lle-storm: expected mid-transform refusal (0x115), got {mid_err!r}")
            emu.wait_for("Sheik 0x11E materialization", lambda: _p1_status_uncached() == 0x11E, 60, every=1)
            _, mat_err = FS.dpad_load(emu)
            if mat_err != "transformation or Final Smash":
                raise StrictError(f"strict-savestate-lle-storm: expected materialization refusal (0x11E), got {mat_err!r}")
            emu.wait_for("Sheik steady-state Wait", lambda: _p1_status_uncached() == 0x0, 90, every=2)
            emu.advance(10)
            # 2) Once steady-state as Sheik (index 1): cross-form Zelda slot MUST refuse cleanly
            #    with "files loaded since the save", while fresh Sheik save + load SUCCEEDS under LLE!
            _, cross_err = FS.dpad_load(emu)
            if cross_err != "files loaded since the save":
                raise StrictError(f"strict-savestate-lle-storm: expected cross-form refusal as Sheik, got {cross_err!r}")
            slot_sh, err_sh = FS.dpad_save(emu)
            if err_sh is not None:
                raise StrictError(f"strict-savestate-lle-storm: steady-state Sheik save failed: {err_sh}")
            emu.advance(25)
            gf_sh, lerr_sh = FS.dpad_load(emu)
            if lerr_sh is not None:
                raise StrictError(f"strict-savestate-lle-storm: steady-state Sheik restore failed: {lerr_sh}")
            emu.advance(20)
            if nav.game_frame(emu) <= gf_sh:
                raise StrictError("strict-savestate-lle-storm: clock hung after steady-state Sheik restore")
            # 3) Transform Sheik -> Zelda (m_activeInstanceIndex == 0):
            #    verify stale Sheik slot refuses cleanly ("files loaded since the save"),
            #    then verify a fresh Zelda/ICs save+load works!
            emu.hold(0, stick=(128, 30), buttons=["B"])
            emu.advance(10)
            emu.neutral(0)
            emu.advance(110)
            _, stale_err = FS.dpad_load(emu)
            if stale_err != "files loaded since the save":
                raise StrictError(f"strict-savestate-lle-storm: expected stale-files refusal after Sheik->Zelda, got {stale_err!r}")
            slot_z2, err_z2 = FS.dpad_save(emu)
            if err_z2 is not None:
                raise StrictError(f"strict-savestate-lle-storm: post-transform Zelda/ICs save failed: {err_z2}")
            emu.advance(30)
            gf_z, lerr_z = FS.dpad_load(emu)
            if lerr_z is not None:
                raise StrictError(f"strict-savestate-lle-storm: post-transform Zelda/ICs restore failed: {lerr_z}")
            emu.advance(25)
            if nav.game_frame(emu) <= gf_z:
                raise StrictError("strict-savestate-lle-storm: clock hung after Zelda/Sheik restore")
            print(f"  Zelda -> Sheik mid-refusal + cross-form guard + steady-state Sheik (slot {slot_sh}) & Zelda (slot {slot_z2}) LLE restore OK")

            # Recording capture + playback + Frame-Decrement Rewind (OSDisableInterrupts forgetFrames!) + SD export.
            r = RT.Runner(emu)
            r.refresh()
            emu.advance(15)
            r.run_request("save")
            RT.record_hmn(r)
            rec = r.rec
            rec.set_setting(RT.SET_DECREMENT, RT.DECREMENT_X)
            rec.set(hmnMode=RT.HMN_MODE["Playback"], hmnSlot=1, cpuMode=0,
                    loop=0, autoRestore=0, startPaused=0)
            r.run_request("hmn-mode")
            rows = RT.held_at(r, 15, None)
            rw0 = rec.rewind_status()
            emu.h.call("resume")
            emu.press(0, ["X"], frames=2, after=2)
            emu.wait_for("LLE rewind", lambda: rec.rewind_status()["rewound"] > rw0["rewound"], 240, every=2)
            r.settle()
            back = r.snaps.read()
            rw1 = rec.rewind_status()
            rw_diff = RT.same(back, rows[-2])
            if rw_diff or rw1["rewinds"] != rw0["rewinds"] + 1 or rw1["target"] != 14:
                raise StrictError(
                    f"strict-savestate-lle-storm: Frame-Decrement Rewind mismatch "
                    f"(diff={rw_diff}, rewinds={rw0['rewinds']}->{rw1['rewinds']}, target={rw1['target']})"
                )
            rec.set_setting(RT.SET_FRAME_ADVANCE, 0)
            rec.set(hmnMode=0)
            r.run_request("hmn-mode")
            emu.h.call("resume")
            emu.advance(5)
            nav.pause_training(emu)
            lab.open_menu()
            lab.menu_nav_to("Recording > Export Recording")
            pos_exp = lab.log_pos()
            lab.tap(["A"])
            ST.wait_line(emu, "strict-storm export", r"storage: exported \S+", pos_exp, 300)
            lab.close_menu()
            emu.advance(15)

            largest_net, total_net, _blocks, _alloc = _network_heap_stats(emu)
            if largest_net < MIN_COSTUME_FREE:
                raise StrictError(f"strict-savestate-lle-storm: Heaps::Network largest={largest_net:#x} < {MIN_COSTUME_FREE:#x}")
            print(f"  Recording + Frame-Decrement Rewind + SD export + Heaps::Network OK (largest={largest_net:#x}, free={total_net:#x})")

            nav.finish_training(emu)
            emu.advance(30)
            _assert_clean_unload(emu, match_pos, "strict-savestate-lle-storm")
    finally:
        E.remove_storage_image(img)
    print("strict-savestate-lle-storm: PASS")


def run_strict_replay_takeover_mmu(rel, cpu_core=5):
    print(f"=== [strict-replay-takeover-mmu] Strict MMU + AccurateCPUCache + DSP LLE External Replay Bridge ===")
    args = strict_lle_args(cpu_core=cpu_core) + ["-C", "Dolphin.Core.SIDevice1=6"]
    RPT.run_ext_bridge(shots_dir="", extra_args=args)
    print("strict-replay-takeover-mmu: PASS")


def run_strict_wiimote_4ctrl_mmu(rel, cpu_core=5):
    print(f"=== [strict-wiimote-4ctrl-mmu] Strict MMU + AccurateCPUCache + DSP LLE + GC + Emulated Wiimotes ===")
    args = strict_lle_args(cpu_core=cpu_core) + ["-C", "Dolphin.Core.SIDevice1=6"]
    with E.harness_run(E.headless_backend(), args, allow_null=True,
                       wiimotes=(1, 1, 0, 0), css_cache=False) as (_proc, emu):
        match_pos = len(emu.log_text())
        nav.boot_to_training_css(emu, drill_list="keep")
        emu.advance(20)

        # Hot-plug Wii port 5 (emulated Wiimote 1) across ALL 3 Wii controller types on CSS:
        # Classic -> Nunchuk -> Sideways Wiimote, verifying live gfPadSystem recognition & '- + B' reopen.
        DT.wii_set_extension(emu, "classic", DT.PAD_TYPE_CLASSIC, port=4)
        # Claim drill list with Classic B (first press transfers ownership), then close with B
        # (rebuilding CSS with port 5 as driver).
        DT.wii_press(emu, {"classic": {"Buttons/B": 1}}, port=4)
        DT.wii_press(emu, {"classic": {"Buttons/B": 1}}, port=4)
        emu.wait_for("drill list closed by Classic", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
        emu.advance(25)
        emu.wait_for("CSS ready after port 5 handoff",
                     lambda: nav.drill_list_state(emu) == "closed" and nav._css_panels_ready(emu), 240, every=2)
        # Reopen with Classic L+R.
        DT.wii_press(emu, {"classic": {"Triggers/L": 1, "Triggers/R": 1}}, port=4)
        emu.wait_for("drill list reopened by Classic L+R", lambda: nav.drill_list_state(emu) == "open", 120, every=2)
        DT.wii_press(emu, {"classic": {"Buttons/B": 1}}, port=4)
        emu.wait_for("drill list closed before Nunchuk", lambda: nav.drill_list_state(emu) == "closed", 120, every=2)

        DT.wii_set_extension(emu, "nunchuk", DT.PAD_TYPE_NUNCHUK, port=4)
        DT.wii_press(emu, {"nunchuk": {"Buttons/C": 1, "Buttons/Z": 1}}, port=4)
        emu.wait_for("drill list reopened by Nunchuk C+Z", lambda: nav.drill_list_state(emu) == "open", 120, every=2)
        DT.wii_press(emu, {"wiimote": {"Buttons/B": 1}}, port=4)
        emu.wait_for("drill list closed before Sideways", lambda: nav.drill_list_state(emu) == "closed", 120, every=2)

        DT.wii_set_extension(emu, "none", DT.PAD_TYPE_WIIMOTE, port=4)
        before_css = DT.css_snapshot(emu)
        DT.check_sideways_reopen(emu, before_css, "strict-wiimote-4ctrl-mmu")
        DT.wii_press(emu, {"wiimote": {"Buttons/1": 1}}, port=4)
        emu.wait_for("drill list closed by Sideways 1", lambda: nav.drill_list_state(emu) == "closed", 120, every=2)
        print("  CSS Wiimote hot-plug (Classic -> Nunchuk -> Sideways) & reopen chords OK")

        # Hand CSS ownership cleanly back to GC port 1 (L+R reopen -> B close rebuilds CSS for port 1)
        # so nav.start_training_match drives CSS with GC port 1 while Wii port 5 stays active as Classic.
        DT.wii_set_extension(emu, "classic", DT.PAD_TYPE_CLASSIC, port=4)
        emu.press(0, ["L", "R"], frames=4, after=12)
        emu.wait_for("drill list reopened by GC port 1 L+R", lambda: nav.drill_list_state(emu) == "open", 120, every=2)
        emu.press(0, ["B"], frames=4, after=12)
        emu.advance(25)
        emu.wait_for("CSS ready after GC port 1 handoff",
                     lambda: nav.drill_list_state(emu) == "closed" and nav._css_panels_ready(emu), 240, every=2)
        emu.advance(15)
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(45)

        lab = LT.Lab(emu, [])
        cfg = lab.find_settings()
        # Enable slow-mo so display::systemPads exercises 8-port slow-mo press latching on Wii port 5,
        # then assert Wii port 5 Classic '+' genuinely opens, navigates, and closes the Lab Menu.
        TC.write_u8(emu, cfg + SET_GAME_SPEED, 2)
        emu.advance(15)
        DT.wii_press(emu, {"classic": {"Buttons/A": 1}}, frames=6, after=10, port=4)
        pos_wii_open = lab.log_pos()
        DT.wii_press(emu, {"classic": {"Buttons/+": 1}}, frames=6, after=12, port=4)
        lab.wait_log("Wii port 5 Lab Menu open", r"lab: menu opened by port 5\b", pos_wii_open, frames=120)
        DT.wii_press(emu, {"classic": {"D-Pad/Down": 1}}, frames=4, after=8, port=4)
        pos_wii_close = lab.log_pos()
        DT.wii_press(emu, {"classic": {"Buttons/+": 1}}, frames=6, after=12, port=4)
        lab.wait_log("Wii port 5 Lab Menu close", r"lab: menu closed", pos_wii_close, frames=120)
        # Restore normal speed and verify D-pad savestate roundtrip.
        TC.write_u8(emu, cfg + SET_GAME_SPEED, 0)
        emu.advance(15)
        slot, err = FS.dpad_save(emu)
        if err is not None:
            raise StrictError(f"strict-wiimote-4ctrl-mmu: savestate save failed: {err}")
        emu.advance(20)
        gf_l, lerr = FS.dpad_load(emu)
        if lerr is not None:
            raise StrictError(f"strict-wiimote-4ctrl-mmu: savestate load failed: {lerr}")
        emu.advance(20)
        if nav.game_frame(emu) <= gf_l:
            raise StrictError("strict-wiimote-4ctrl-mmu: clock stalled after savestate restore")
        print(f"  In-match mixed GC + Wiimote slow-mo + Lab Menu + savestate OK (slot {slot}, frame {gf_l})")

        nav.finish_training(emu)
        emu.advance(30)
        _assert_clean_unload(emu, match_pos, "strict-wiimote-4ctrl-mmu")
    print("strict-wiimote-4ctrl-mmu: PASS")


def cmd_test_wii_strict(rest):
    opts = parse_args(rest)
    if opts.list:
        for name in SCENARIOS:
            tag = "core" if name in CORE_SCENARIOS else "torture"
            print(f"{name:<30} [{tag}]")
        return 0
    selected = opts.only if opts.only is not None else (SCENARIOS if opts.tier == "all" else CORE_SCENARIOS)
    cpu_core = 0 if opts.interpreter else 5
    t0 = time.monotonic()
    for sc in selected:
        if sc == "strict-mmu":
            run_strict_mmu(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-dsp-lle":
            run_strict_dsp_lle(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-4p-heap-frag":
            run_strict_4p_heap_frag(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-ps-zoom":
            run_strict_ps_zoom(opts.rel, cpu_core=cpu_core, take_shots=opts.shots)
        elif sc == "strict-gx-d3d-mmu":
            run_strict_gx_d3d_mmu(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-savestate-lle-storm":
            run_strict_savestate_lle_storm(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-replay-takeover-mmu":
            run_strict_replay_takeover_mmu(opts.rel, cpu_core=cpu_core)
        elif sc == "strict-wiimote-4ctrl-mmu":
            run_strict_wiimote_4ctrl_mmu(opts.rel, cpu_core=cpu_core)
    print(f"test-wii-strict: ALL {len(selected)} scenarios PASS in {time.monotonic() - t0:.1f}s")
    return 0
