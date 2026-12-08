"""Stage-0 real-Wii (--strict-wii MMU) itManager / itArchive leak & safety probe.

Tests common items and fighter-article items on a non-owner fighter (Fox) in a
headless Dolphin --strict-wii MMU session, recording Heaps::ItemInstance,
Heaps::ItemResource, Heaps::ItemExtraResource, Heaps::Network, and total MEM2
free bytes before and after 64 rapid refills, item swaps, and archive cleanup.

Usage (from repo root, using env vars or local.mk):
  py -3.10 -I tests/dolphin/item_archive_probe.py [--rel build/TrainingMode.rel]
  py -3.10 -I tests/dolphin/item_archive_probe.py --probe-article 0x55
"""
import argparse
import os
import re
import struct
import sys

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SCRIPTS = os.path.join(REPO, "scripts")
if SCRIPTS not in sys.path:
    sys.path.insert(0, SCRIPTS)


def _load_local_mk_env(env_dir=None):
    """Populate Dolphin/ISO/SD environment from repo local.mk unless already set."""
    local_mk = os.path.join(REPO, "local.mk")
    if os.path.isfile(local_mk):
        with open(local_mk, encoding="utf-8") as f:
            for line in f:
                m = re.match(r"^\s*([A-Z0-9_]+)\s*:?=\s*(.+?)\s*$", line)
                if m:
                    os.environ.setdefault(m.group(1), m.group(2))
    if env_dir:
        base = os.path.abspath(env_dir).replace("\\", "/")
        os.environ["DOLPHIN_USER"] = f"{base}/dolphin-user"
        os.environ["SD_FOLDER"] = f"{base}/sd"
        os.environ["SD_IMAGE"] = f"{base}/sd.raw"
        os.environ["SCREENSHOT_DIR"] = f"{base}/screenshots"
    os.environ["VIDEO_BACKEND"] = "Null"


TMIT_MAGIC = 0x544D4954
TMIT_RE = re.compile(r"item_training: debug block at ([0-9a-f]{8})")

# ItemTrainingDebugBlock offsets (src/extra/item_training.h)
OFF_CMD_SEQ = 0x0C
OFF_CMD_DONE = 0x10
OFF_CMD_OP = 0x14
OFF_CMD_ARG0 = 0x18
OFF_CMD_ARG1 = 0x1C
OFF_SIZE = 0x84

OP_PRELOAD = 1
OP_CHECK_READY = 2
OP_SPAWN_GIVE = 3
OP_REMOVE = 4
OP_CLEANUP_TEMP = 5
OP_SET_MODE = 6
OP_REQUEST_REFILL = 7
OP_DETACH_CLEANUP = 8

COMMON_ITEMS = [
    (0x02, "BananaPeel"),
    (0x21, "HomeRunBat"),
    (0x09, "Capsule"),
    (0x13, "MrSaturn"),
    (0x06, "BobOmb"),
]

COMMON_PACKED_ARTICLES = [
    (0x56, "PeachTurnip"),
    (0x55, "LinkBomb"),
    (0x59, "SnakeGrenade"),
]

OWNER_PAC_ARTICLES = [
    (0x5B, "ToonLinkBomb"),
    (0x57, "RobGyro"),
]


def read_tmit(emu, addr):
    raw = emu.read(addr, OFF_SIZE)
    (
        magic, version, frame, cmd_seq, cmd_done, cmd_op,
        cmd_arg0, cmd_arg1, cmd_res,
        arc_ptr, arc_type, arc_kind, item_ptr,
        tracked_id, arc_cnt, item_cnt,
        spawn_cnt, spawn_fail, remove_cnt, temp_marked,
    ) = struct.unpack_from(">IIIIIIiiiIiiIiIiIIII", raw, 0)
    p1_held_kind, preload_ready, have_ok, item_status = struct.unpack_from(">hBBb3x", raw, 0x50)
    (
        active, focus, choice, refill_mode, resolved_kind,
        native_art, item_alive, holding, hud_refill_pend, hud_refill_cd,
        timing_max, ev_seq, _pad1, hud_att, recatch_cnt, _pad2,
    ) = struct.unpack_from(">BBBBhBBBBBBBBHHH", raw, 0x58)
    (
        hud_hits, hud_miss, hud_streak, hud_best_streak,
        hud_chain, hud_best_chain, best_metric,
        hud_tech, hud_grade, hud_timing, last_on_plat, last_ev_frame,
    ) = struct.unpack_from(">HHHHHHHBBBB2xi", raw, 0x6C)
    return {
        "magic": magic,
        "version": version,
        "frame": frame,
        "cmdSeq": cmd_seq,
        "cmdDoneSeq": cmd_done,
        "cmdOp": cmd_op,
        "cmdArg0": cmd_arg0,
        "cmdArg1": cmd_arg1,
        "cmdResult": cmd_res,
        "probeArcPtr": arc_ptr,
        "probeArcType": arc_type,
        "probeArcKind": arc_kind,
        "probeItemPtr": item_ptr,
        "trackedInstanceId": tracked_id,
        "archiveListSize": arc_cnt,
        "itemListSize": item_cnt,
        "spawnCount": spawn_cnt,
        "spawnFailures": spawn_fail,
        "removeCount": remove_cnt,
        "tempMarkedCount": temp_marked,
        "active": active,
        "focus": focus,
        "itemChoice": choice,
        "refillMode": refill_mode,
        "resolvedItKind": resolved_kind,
        "nativeArticle": native_art,
        "p1HoldingItem": holding,
        "p1HeldKind": p1_held_kind,
        "lastPreloadReady": preload_ready,
        "lastHaveOk": have_ok,
        "lastItemStatus": item_status,
        "hudLastTech": hud_tech,
        "hudLastGrade": hud_grade,
        "hudLastTiming": hud_timing,
        "hudAttempts": hud_att,
        "hudHits": hud_hits,
        "hudMisses": hud_miss,
        "hudStreak": hud_streak,
        "hudBestStreak": hud_best_streak,
        "hudChain": hud_chain,
        "hudBestChain": hud_best_chain,
        "hudRefillPending": hud_refill_pend,
        "hudRefillCountdown": hud_refill_cd,
    }


def write_bytes(emu, addr, data):
    emu.h.call("write_mem", addr=addr, hex=data.hex())


def send_cmd(emu, addr, op, arg0=0, arg1=0, max_wait=40):
    cur = read_tmit(emu, addr)
    next_seq = cur["cmdSeq"] + 1
    write_bytes(emu, addr + OFF_CMD_OP, struct.pack(">Iii", op, arg0, arg1))
    write_bytes(emu, addr + OFF_CMD_SEQ, struct.pack(">I", next_seq))
    for _ in range(max_wait):
        emu.advance(1)
        st = read_tmit(emu, addr)
        if st["cmdDoneSeq"] == next_seq:
            return st
    raise RuntimeError(f"TMIT command op={op} arg0={arg0:#x} timed out waiting for seq {next_seq}")


def snapshot_heaps(emu, loader_mod):
    table = loader_mod.heap_table(emu)
    keys = ("ItemInstance", "ItemResource", "IteamResource", "ItemExtraResource", "Network", "PokemonResource")
    out = {}
    mem2_free = 0
    mem2_used = 0
    for name, (start, end, allocs, used) in table.items():
        if start >= 0x90000000:
            size = max(0, end - start)
            mem2_used += used
            mem2_free += max(0, size - used)
        if name in keys or "Item" in name or "Iteam" in name:
            size = max(0, end - start)
            canon = "ItemResource" if name == "IteamResource" else name
            out[canon] = {
                "size": size,
                "free": max(0, size - used),
                "used": used,
                "allocs": allocs,
            }
    out["MEM2_TOTAL"] = {"free": mem2_free, "used": mem2_used}
    return out


def format_heaps(h):
    parts = []
    for k in ("ItemInstance", "ItemResource", "ItemExtraResource", "Network"):
        if k in h:
            v = h[k]
            parts.append(f"{k}(free={v['free']},used={v['used']},blk={v['allocs']})")
    parts.append(f"MEM2(free={h['MEM2_TOTAL']['free']},used={h['MEM2_TOTAL']['used']})")
    return " | ".join(parts)


def diff_heaps(before, after):
    deltas = {}
    for k in ("ItemInstance", "ItemResource", "ItemExtraResource", "Network", "MEM2_TOTAL"):
        if k in before and k in after:
            deltas[k] = {
                "dFree": after[k]["free"] - before[k]["free"],
                "dUsed": after[k]["used"] - before[k]["used"],
                "dAllocs": after[k].get("allocs", 0) - before[k].get("allocs", 0),
            }
    return deltas


def read_item_scn_mdl(emu, item_ptr):
    if not item_ptr or not emu.is_ram(item_ptr):
        return 0
    # BaseItem::moduleAccesser at +0xCC; m_moduleEnumeration at +0x0C -> m_modelModule at +0x04 (+0xDC total)
    model_mod = emu.u32(item_ptr + 0xDC)
    if not emu.is_ram(model_mod):
        return 0
    return emu.u32(model_mod + 0x0C)


def probe_single_item(emu, tmit_addr, loader_mod, kind, name, test_throw=False, throw_frames=75):
    h0 = snapshot_heaps(emu, loader_mod)
    st_pre = send_cmd(emu, tmit_addr, OP_PRELOAD, kind)
    ready = st_pre["cmdResult"] == 1
    if not ready:
        for _ in range(45):
            st_chk = send_cmd(emu, tmit_addr, OP_CHECK_READY, kind)
            if st_chk["cmdResult"] == 1:
                ready = True
                break
    if not ready:
        return {
            "kind": kind,
            "name": name,
            "preloaded": False,
            "arcPtr": st_pre["probeArcPtr"],
            "arcType": st_pre["probeArcType"],
            "arcKind": st_pre["probeArcKind"],
            "spawned": False,
            "heldOk": False,
            "deltas": diff_heaps(h0, snapshot_heaps(emu, loader_mod)),
        }

    st_sp = send_cmd(emu, tmit_addr, OP_SPAWN_GIVE, kind)
    spawned = st_sp["cmdResult"] == 1 and st_sp["probeItemPtr"] != 0
    held_ok = spawned and st_sp["p1HoldingItem"] == 1 and st_sp["p1HeldKind"] == kind
    emu.advance(10)
    st_mid = read_tmit(emu, tmit_addr)
    scn_mdl = read_item_scn_mdl(emu, st_sp["probeItemPtr"]) if spawned else 0

    throw_notes = ""
    if held_ok and test_throw:
        # Throw forward (Z + Right) and observe for throw release, explosions, or extra items.
        emu.hold(0, buttons=["Z"], stick=(228, 128))
        emu.advance(4)
        emu.neutral(0)
        max_items = st_mid["itemListSize"]
        released = False
        for _ in range(throw_frames):
            emu.advance(1)
            cur = read_tmit(emu, tmit_addr)
            if cur["p1HoldingItem"] == 0:
                released = True
            if cur["itemListSize"] > max_items:
                max_items = cur["itemListSize"]
        st_after_throw = read_tmit(emu, tmit_addr)
        throw_notes = f"afterThrow(released={released},maxItems={max_items},endItems={st_after_throw['itemListSize']})"

    send_cmd(emu, tmit_addr, OP_REMOVE)
    send_cmd(emu, tmit_addr, OP_CLEANUP_TEMP)
    emu.advance(15)
    st_end = read_tmit(emu, tmit_addr)
    h1 = snapshot_heaps(emu, loader_mod)
    return {
        "kind": kind,
        "name": name,
        "preloaded": ready,
        "arcPtr": st_pre["probeArcPtr"],
        "arcType": st_pre["probeArcType"],
        "arcKind": st_pre["probeArcKind"],
        "spawned": spawned,
        "heldOk": held_ok,
        "scnMdl": f"{scn_mdl:#010x}",
        "hasModel": emu.is_ram(scn_mdl),
        "midHolding": st_mid["p1HoldingItem"],
        "midItems": st_mid["itemListSize"],
        "midStatus": st_mid["lastItemStatus"],
        "endItems": st_end["itemListSize"],
        "endArchives": st_end["archiveListSize"],
        "throwNotes": throw_notes,
        "deltas": diff_heaps(h0, h1),
    }


def run_main_probe(rel, strict_args_fn):
    import emu as E
    import loader_tests as L
    import nav
    import test_common as TC

    E.install_plugin(rel)
    strict_args = strict_args_fn(cpu_core=5, slow_disc=False)
    print(f"=== Stage-0 Strict-Wii Item Archive Probe (rel={rel}) ===")
    with E.harness_run(E.headless_backend(), strict_args, allow_null=True, css_cache=False) as (_proc, emu):
        match_pos = len(emu.log_text())
        nav.boot_to_training_css(emu)
        nav.start_training_match(emu, "fox", "mario", stage="final_destination", seed_rng=True)
        emu.advance(45)

        tmit_addr = TC.find_debug_block(emu, TMIT_RE, "TMIT", since_pos=match_pos, synced=False, magic=TMIT_MAGIC)
        base_st = read_tmit(emu, tmit_addr)
        base_heaps = snapshot_heaps(emu, L)
        print(f"  TMIT block @ {tmit_addr:#010x}; baseline archives={base_st['archiveListSize']} items={base_st['itemListSize']}")
        print(f"  baseline heaps: {format_heaps(base_heaps)}")

        # Phase 1: Common items + common-packed fighter articles on non-owner Fox.
        print("\n--- Phase 1: Common Items + Common-Packed Fighter Articles (Fox on FD) ---")
        passing_kinds = []
        for kind, name in COMMON_ITEMS + COMMON_PACKED_ARTICLES:
            do_throw = kind in (0x02, 0x09, 0x06, 0x56, 0x55, 0x59)
            res = probe_single_item(emu, tmit_addr, L, kind, name, test_throw=do_throw)
            print(
                f"  0x{kind:02X} {name:14s}: preloaded={res['preloaded']} arcType={res['arcType']} "
                f"arcKind={res['arcKind']} spawned={res['spawned']} heldOk={res['heldOk']} "
                f"hasModel={res['hasModel']} midHold={res['midHolding']} midItems={res.get('midItems', -1)} "
                f"endItems={res['endItems']} endArcs={res['endArchives']} "
                f"dInst={res['deltas'].get('ItemInstance', {}).get('dUsed', 'n/a')} "
                f"dRes={res['deltas'].get('ItemResource', {}).get('dUsed', 'n/a')} "
                f"dExRes={res['deltas'].get('ItemExtraResource', {}).get('dUsed', 'n/a')} "
                f"dNet={res['deltas'].get('Network', {}).get('dUsed', 'n/a')} "
                f"dMEM2={res['deltas'].get('MEM2_TOTAL', {}).get('dFree', 'n/a')} {res['throwNotes']}"
            )
            if res["preloaded"] and res["spawned"] and res["heldOk"] and res["hasModel"]:
                passing_kinds.append((kind, name))

        # Wait 15f so any thrown/despawned items settle cleanly before Phase 2 baseline.
        emu.advance(15)
        st_p2_start = read_tmit(emu, tmit_addr)
        h_p2_start = snapshot_heaps(emu, L)
        refill_iters = 64
        print(f"\n--- Phase 2: {refill_iters} Rapid Refills + Item Swaps across {len(passing_kinds)} Verified Items ---")
        print(f"  before {refill_iters} refills: archives={st_p2_start['archiveListSize']} items={st_p2_start['itemListSize']} | {format_heaps(h_p2_start)}")

        refill_ok = 0
        for i in range(refill_iters):
            kind, _name = passing_kinds[i % len(passing_kinds)]
            st = send_cmd(emu, tmit_addr, OP_SPAWN_GIVE, kind)
            if st["cmdResult"] != 1 or st["p1HoldingItem"] != 1 or st["p1HeldKind"] != kind:
                raise RuntimeError(f"rapid refill #{i} failed for 0x{kind:02X}: {st}")
            if st["itemListSize"] != 1:
                raise RuntimeError(f"1-item cap violated on refill #{i}: itemListSize={st['itemListSize']}")
            refill_ok += 1
            if (i % 5) == 4:
                emu.advance(1)
        send_cmd(emu, tmit_addr, OP_REMOVE)
        send_cmd(emu, tmit_addr, OP_CLEANUP_TEMP)
        emu.advance(20)

        st_p2_end = read_tmit(emu, tmit_addr)
        h_p2_end = snapshot_heaps(emu, L)
        d_p2 = diff_heaps(h_p2_start, h_p2_end)
        print(f"  after  {refill_iters} refills: ok={refill_ok}/{refill_iters} archives={st_p2_end['archiveListSize']} items={st_p2_end['itemListSize']} | {format_heaps(h_p2_end)}")
        print(f"  {refill_iters}-refill deltas:  {d_p2}")

        if st_p2_end["itemListSize"] != 0:
            raise RuntimeError(f"items leaked after cleanup: itemListSize={st_p2_end['itemListSize']}")
        if st_p2_end["archiveListSize"] != st_p2_start["archiveListSize"]:
            raise RuntimeError(
                f"archive list grew: {st_p2_start['archiveListSize']} -> {st_p2_end['archiveListSize']}"
            )
        for hk in ("ItemInstance", "ItemResource", "ItemExtraResource", "Network"):
            if hk in d_p2 and (d_p2[hk]["dUsed"] != 0 or d_p2[hk]["dAllocs"] != 0):
                raise RuntimeError(f"heap leak in {hk}: {d_p2[hk]}")

        # Phase 3: Live ItemTraining mode E2E (initial hand, 20f On-Empty refill, D-Pad Right forced refill).
        print("\n--- Phase 3: Live ItemTraining Mode (Auto-Refill 20f + D-Pad Right Forced Refill) ---")
        # Enable: focus=FreeLab(0), itemChoice=Banana(1), refillMode=OnEmpty(0)
        send_cmd(emu, tmit_addr, OP_SET_MODE, 1, (0) | (1 << 8) | (0 << 16))
        emu.advance(3)
        st_live = read_tmit(emu, tmit_addr)
        if st_live["p1HoldingItem"] != 1 or st_live["p1HeldKind"] != 0x02:
            raise RuntimeError(f"live mode failed to hand initial Banana: {st_live}")
        id1 = st_live["trackedInstanceId"]
        print(f"  live mode handed initial Banana OK (instanceId={id1})")

        # Trigger D-Pad Right forced refill while item is held.
        send_cmd(emu, tmit_addr, OP_REQUEST_REFILL)
        emu.advance(2)
        st_rf = read_tmit(emu, tmit_addr)
        if st_rf["p1HoldingItem"] != 1 or st_rf["p1HeldKind"] != 0x02 or st_rf["trackedInstanceId"] == id1:
            raise RuntimeError(f"D-Pad Right refill failed: {st_rf}")
        id2 = st_rf["trackedInstanceId"]
        print(f"  D-Pad Right forced refill OK (instanceId {id1} -> {id2}, items={st_rf['itemListSize']})")

        # Remove tracked item to simulate despawn -> verify 20f On-Empty Auto-Refill.
        send_cmd(emu, tmit_addr, OP_REMOVE)
        emu.advance(10)
        st_mid_cd = read_tmit(emu, tmit_addr)
        if st_mid_cd["p1HoldingItem"] != 0 or st_mid_cd["hudRefillPending"] != 1:
            raise RuntimeError(f"expected pending 20f refill at +10f: {st_mid_cd}")
        emu.advance(14)
        st_auto = read_tmit(emu, tmit_addr)
        if st_auto["p1HoldingItem"] != 1 or st_auto["p1HeldKind"] != 0x02:
            raise RuntimeError(f"20f On-Empty Auto-Refill did not hand fresh Banana: {st_auto}")
        print(f"  20f On-Empty Auto-Refill OK (midCountdown={st_mid_cd['hudRefillCountdown']}, newId={st_auto['trackedInstanceId']})")

        # Disable & clean exit back to CSS.
        send_cmd(emu, tmit_addr, OP_DETACH_CLEANUP)
        emu.advance(15)
        h_final = snapshot_heaps(emu, L)
        print(f"  match pre-exit heaps: {format_heaps(h_final)}")
        print(f"  total match deltas vs baseline: {diff_heaps(base_heaps, h_final)}")

        nav.finish_training(emu)
        emu.advance(30)
        tail = emu.log_text()[match_pos:]
        bad = L.problems(tail)
        if bad:
            raise RuntimeError(f"strict-wii log problems detected: {bad[:5]}")
        if "back to baseline: NO" in tail:
            raise RuntimeError("heap did not return to baseline on exit")
    print("\nStage-0 Main Probe: PASS (0 leaks, 0 DSI/exceptions)")


def run_single_article_probe(rel, strict_args_fn, kind):
    import emu as E
    import loader_tests as L
    import nav
    import test_common as TC

    name_map = {k: n for k, n in COMMON_ITEMS + COMMON_PACKED_ARTICLES + OWNER_PAC_ARTICLES}
    name = name_map.get(kind, f"Kind_{kind:#x}")
    E.install_plugin(rel)
    strict_args = strict_args_fn(cpu_core=5, slow_disc=False)
    print(f"=== Isolated Strict-Wii Non-Owner Fighter-Article Probe: 0x{kind:02X} ({name}) on Fox ===")
    try:
        with E.harness_run(E.headless_backend(), strict_args, allow_null=True, css_cache=False) as (_proc, emu):
            match_pos = len(emu.log_text())
            nav.boot_to_training_css(emu)
            nav.start_training_match(emu, "fox", "mario", stage="final_destination", seed_rng=True)
            emu.advance(45)
            tmit_addr = TC.find_debug_block(emu, TMIT_RE, "TMIT", since_pos=match_pos, synced=False, magic=TMIT_MAGIC)
            res = probe_single_item(emu, tmit_addr, L, kind, name, test_throw=True, throw_frames=160)
            tail = emu.log_text()[match_pos:]
            bad = L.problems(tail)
            print(f"  RESULT 0x{kind:02X} {name}: {res}")
            if bad:
                print(f"  LOG PROBLEMS: {bad[:5]}")
            else:
                print("  LOG PROBLEMS: none")
    except Exception as exc:
        print(f"  EXCEPTION/CRASH on 0x{kind:02X} {name}: {exc}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--env-dir", default=None, help="optional directory containing dolphin-user/ and sd/")
    ap.add_argument("--rel", default=os.path.join(REPO, "build", "TrainingMode.rel"))
    ap.add_argument("--probe-article", default=None, help="isolated probe for a single hex itKind (e.g. 0x55)")
    args = ap.parse_args()

    _load_local_mk_env(args.env_dir)
    import wii_strict_tests as WST

    if args.probe_article is not None:
        run_single_article_probe(args.rel, WST.strict_mmu_args, int(args.probe_article, 0))
    else:
        run_main_probe(args.rel, WST.strict_mmu_args)


if __name__ == "__main__":
    main()
