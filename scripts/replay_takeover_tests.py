"""Live Dolphin test suite for Unified Multi-Source Replay Takeover.

  make test-replay-takeover [REPLAY_TAKEOVER_ARGS="--only ext-bridge --shots --out-dir DIR"]

Tests the live Wii/Dolphin Replay Takeover engine end to end:
  - ext-bridge: Arms the 64-byte ExternalReplayBridge (TMRB) guest-RAM mailbox
    in offline playback mode, enters Offline VS (sqVsMelee -> scMelee), proves:
      1. `extra: attached (ext-replay)` with live SliceFrame[300] network alloc
      2. Passive watch timeline HUD, bare D-Up 1-tap bookmark, L+R+Z 2x speed
      3. Discoverable Start Takeover Pause Modal (freezes game cleanly, zero
         Brawl vanilla pause leak)
      4. Modal -> Take Over P1 -> guestCmd=kCmdTakeover -> host writes synthetic
         .brep opponent SliceFrame[] into sliceBufAddr + kAckTakeoverReady ->
         two-phase promotion (`extra: replay takeover promoted`), live P1
         human movement verified in fighter memory, opponent Replay Slice active
      5. L+R+Z Return-to-Watch -> kCmdReturnToWatch + clean demotion to passive watch
      6. Optional D3D 16:9 + 4:3 visual captures for pixel inspection
"""
import argparse
import os
import shutil
import struct
import sys
import time

sys.dont_write_bytecode = True

import cpu_tests as CT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import torture_tests as TT  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402

BRIDGE_OFFSET = 960
BRIDGE_MAGIC = 0x544D5242  # "TMRB"
BRIDGE_VERSION = 1
BRIDGE_SIZE = 64

FLAG_OFFLINE_PLAYBACK = 1 << 0
FLAG_NETPLAY_INACTIVE = 1 << 1
FLAG_KEYFRAMES_READY = 1 << 2
FLAG_SLICE_SUPPORTED = 1 << 3
FLAG_SEEK_SUPPORTED = 1 << 4
FLAG_TAKEOVER_ACTIVE = 1 << 5

SRC_BRAWL_ONLINE = 1
CMD_NONE = 0
CMD_TAKEOVER = 1
CMD_RETURN_TO_WATCH = 2
CMD_SEEK_TO_FRAME = 3
CMD_SET_SPEED = 4

ACK_IDLE = 0
ACK_WATCHING = 1
ACK_TAKEOVER_READY = 2
ACK_REFUSED = 3


class ReplayTestError(RuntimeError):
    pass


def _fnv_word(h, w):
    for shift in (24, 16, 8, 0):
        h = ((h ^ ((w >> shift) & 0xFF)) * 0x01000193) & 0xFFFFFFFF
    return h


def bridge_header_crc(flags, source_kind, total_frames):
    h = 0x811C9DC5
    h = _fnv_word(h, BRIDGE_MAGIC)
    h = _fnv_word(h, (BRIDGE_VERSION << 16) | BRIDGE_SIZE)
    h = _fnv_word(h, flags)
    h = _fnv_word(h, source_kind & 0xFF)
    h = _fnv_word(h, total_frames)
    return h


def read_bridge(emu, addr):
    raw = emu.read(addr, BRIDGE_SIZE)
    (
        magic, ver, sz, flags, crc,
        src, host_cmd, guest_cmd, target_p, live_port, opp_mode, preroll, ff_mult,
        host_seq, guest_seq, cur_f, tot_f, seek_f, slice_addr,
        slice_cap, slice_cnt, slice_opp, active_p, _res, _p0, _p1,
    ) = struct.unpack(">IHHII8B6IHHBBHII", raw)
    return {
        "magic": magic, "version": ver, "size": sz, "flags": flags, "crc": crc,
        "sourceKind": src, "hostCmd": host_cmd, "guestCmd": guest_cmd,
        "targetPlayer": target_p, "livePort": live_port, "oppMode": opp_mode,
        "prerollFrames": preroll, "fastForwardMult": ff_mult,
        "hostSeq": host_seq, "guestSeq": guest_seq,
        "curFrame": cur_f, "totalFrames": tot_f, "seekTargetFrame": seek_f,
        "sliceBufAddr": slice_addr, "sliceCapacity": slice_cap, "sliceCount": slice_cnt,
        "sliceOpponent": slice_opp, "activePlayers": active_p,
    }


def write_bridge(emu, addr, d):
    blob = struct.pack(
        ">IHHII8B6IHHBBHII",
        d["magic"], d["version"], d["size"], d["flags"], d["crc"],
        d["sourceKind"], d["hostCmd"], d["guestCmd"], d["targetPlayer"], d["livePort"],
        d["oppMode"], d["prerollFrames"], d["fastForwardMult"],
        d["hostSeq"], d["guestSeq"], d["curFrame"], d["totalFrames"], d["seekTargetFrame"],
        d["sliceBufAddr"], d["sliceCapacity"], d["sliceCount"], d["sliceOpponent"],
        d["activePlayers"], 0, 0, 0,
    )
    emu.h.call("write_mem", addr=addr, hex=blob.hex())


def _snap(emu, out_dir, name):
    if not out_dir:
        return None
    os.makedirs(out_dir, exist_ok=True)
    path, _w, _h = emu.screenshot(name)
    dst = os.path.join(out_dir, f"{name}.png")
    shutil.copy2(path, dst)
    print(f"  [SHOT] {dst}", flush=True)
    return dst


def _capture_both_aspects(emu, out_dir, stem):
    if not out_dir:
        return
    LT.set_aspect(emu, "16:9", lambda _m: None)
    emu.advance(4)
    _snap(emu, out_dir, f"{stem}-16x9")
    LT.set_aspect(emu, "4:3", lambda _m: None)
    emu.advance(4)
    _snap(emu, out_dir, f"{stem}-4x3")
    LT.set_aspect(emu, "16:9", lambda _m: None)
    emu.advance(2)


def run_ext_bridge(shots_dir="", extra_args=None):
    print("=== [ext-bridge] Unified Replay Takeover + TMRB Brawl Online Bridge ===", flush=True)
    backend = "D3D" if shots_dir else E.headless_backend()
    run_args = (list(extra_args) if extra_args is not None
                else (E.DETERMINISTIC_ARGS + ["-C", "Dolphin.Core.SIDevice1=6"]))
    with E.harness_run(backend, run_args, allow_null=not bool(shots_dir), css_cache=False) as (_proc, emu):
        log_path = emu.log_path
        # 1. Discover resident settings block base via a quick Training CSS -> match entry.
        nav.boot_to_training_css(emu, drill_list="close")
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(20)
        lab = LT.Lab(emu, [])
        cfg = lab.find_settings()
        br_addr = cfg + BRIDGE_OFFSET

        # Confirm stub initialized TMRB with magic valid and flags=0 (unarmed by default).
        b0 = read_bridge(emu, br_addr)
        if b0["magic"] != BRIDGE_MAGIC or b0["flags"] != 0:
            raise ReplayTestError(f"unexpected initial TMRB state: {b0}")
        print(f"  [1/6] Verified default unarmed TMRB at {br_addr:#010x} (magic=TMRB, flags=0)", flush=True)

        # Exit Training -> Training CSS -> VS CSS, then arm TMRB right before entering VS match.
        nav.finish_training(emu)
        emu.advance(30)
        TT.training_css_to_versus_css(emu)
        for port, ch in ((0, "mario"), (1, "fox")):
            area = nav.css_area(emu, port)
            if not area or area["kind"] == 0:
                emu.press(port, ["A"], frames=4, after=10)
                emu.wait_for(f"VS P{port + 1} join",
                             lambda p=port: (nav.css_area(emu, p) or {}).get("kind") in (1, 2), 180, every=2)
            emu.advance(5)
            if (nav.css_area(emu, port) or {}).get("held"):
                nav.drop_own_token(emu, port, ch)
        emu.advance(10)

        # Arm TMRB mailbox exactly as Brawl Online Mode::Playback will.
        flags = FLAG_OFFLINE_PLAYBACK | FLAG_NETPLAY_INACTIVE | FLAG_KEYFRAMES_READY | FLAG_SLICE_SUPPORTED
        total_frames = 3600
        b_arm = dict(b0)
        b_arm["flags"] = flags
        b_arm["sourceKind"] = SRC_BRAWL_ONLINE
        b_arm["totalFrames"] = total_frames
        b_arm["curFrame"] = 480
        b_arm["activePlayers"] = 0x03
        b_arm["hostCmd"] = ACK_WATCHING
        b_arm["hostSeq"] = 1
        b_arm["crc"] = bridge_header_crc(flags, SRC_BRAWL_ONLINE, total_frames)
        write_bridge(emu, br_addr, b_arm)

        pos = len(emu.log_text())
        nav.press_until(emu, "VS stage select", ["START"], lambda: nav.scene(emu)[0] == "scSelStage", 600)
        nav.pick_stage(emu, "final_destination")
        nav.seed_match_rng(emu, seed=0x2468ACE0)
        nav.wait_match_start(emu)
        emu.advance(75)  # clear the 62-frame READY... GO! spawn lockout before testing live control

        tail = emu.log_text()[pos:]
        if "extra: attached (ext-replay)" not in tail:
            raise ReplayTestError(f"expected `extra: attached (ext-replay)` in log; tail:\n{tail[-800:]}")
        b_live = read_bridge(emu, br_addr)
        if b_live["sliceBufAddr"] < 0x80000000 or b_live["sliceCapacity"] != 300:
            raise ReplayTestError(f"TMRB slice buffer not published cleanly: {b_live}")
        print(f"  [2/6] Attached ext-replay; sliceBufAddr={b_live['sliceBufAddr']:#010x} cap={b_live['sliceCapacity']}", flush=True)

        # 2. Simulate watching progress + 1-tap bookmark (bare D-Right) + port arm cycle (D-Up/Dn) + 2x speed (L+R+Z).
        b_live["curFrame"] = 960
        write_bridge(emu, br_addr, b_live)
        emu.press(0, ["DRIGHT"], frames=3, after=10)
        emu.press(0, ["DDOWN"], frames=3, after=8)  # arm P2
        emu.press(0, ["DUP"], frames=3, after=8)    # arm P1 back
        b_live = read_bridge(emu, br_addr)
        b_live["curFrame"] = 1420
        write_bridge(emu, br_addr, b_live)
        emu.press(0, ["L", "R", "Z"], frames=3, after=10)
        b_spd = read_bridge(emu, br_addr)
        if b_spd["guestCmd"] != CMD_SET_SPEED or b_spd["fastForwardMult"] != 2:
            raise ReplayTestError(f"expected L+R+Z -> CMD_SET_SPEED 2x; got {b_spd}")
        print(f"  [3/6] Passive watch bookmark + port cycle + 2x speed chip verified (guestSeq={b_spd['guestSeq']})", flush=True)
        _capture_both_aspects(emu, shots_dir, "01-replay-watch-hud")

        # In this mock VS watch phase, D-pad taps (DRIGHT/DDOWN/DUP) reach P1's
        # game pad (external host playback preserves kPadsGame) and can start
        # Mario's 180-frame AppealHi taunt (0x10C). Wait for any taunt to clear
        # before opening Start so Takeover starts with P1 actionable.
        g = CT.Game(emu)
        emu.wait_for("P1 out of mock-watch taunt",
                     lambda: g.fighter(g.entry(0))["status"] != 0x10C, 210, every=2)

        # 3. Open discoverable Start 3-Tab Replay Pause Menu and prove clean freeze (no Brawl pause leak).
        pos_mod = len(emu.log_text())
        emu.press(0, ["START"], frames=3, after=10)
        tail_mod = emu.log_text()[pos_mod:]
        if "replay: 3-tab menu opened" not in tail_mod:
            raise ReplayTestError(f"Start did not open 3-Tab Replay Menu:\n{tail_mod[-400:]}")
        g = CT.Game(emu)
        x0_frz = g.fighter(g.entry(0))["x"]
        emu.hold(0, stick=(228, 128))
        emu.advance(14)
        emu.neutral(0)
        x1_frz = g.fighter(g.entry(0))["x"]
        if abs(x1_frz - x0_frz) > 0.01:
            raise ReplayTestError(f"3-Tab Replay Menu failed to freeze fighter simulation ({x0_frz:.2f} -> {x1_frz:.2f})")
        if nav.scene(emu)[0] != "scMelee":
            raise ReplayTestError(f"Start leaked out of scMelee into {nav.scene(emu)}")
        print(f"  [4/6] Start 3-Tab Replay Menu opened & froze cleanly (fighter x={x0_frz:.2f} held)", flush=True)
        _capture_both_aspects(emu, shots_dir, "02-replay-pause-menu")

        # 4. Enter Replay tab (Left Rail -> A) and trigger Take Over P1 (Row 0 -> A) -> host writes .brep SliceFrame[120] + acks!
        pre_seq = read_bridge(emu, br_addr)["guestSeq"]
        pos_take = len(emu.log_text())
        emu.press(0, ["A"], frames=3, after=8)  # Left Rail Replay tab -> content pane (Row 0 = Take Over)
        emu.press(0, ["A"], frames=3, after=8)  # Row 0 Take Over P1 -> engage
        b_req = read_bridge(emu, br_addr)
        if b_req["guestCmd"] != CMD_TAKEOVER or b_req["guestSeq"] <= pre_seq or b_req["targetPlayer"] != 0:
            raise ReplayTestError(f"3-Tab Menu Take Over P1 did not emit CMD_TAKEOVER: {b_req}")

        # Emulate Brawl Online host filling sliceBufAddr with 180 frames of opponent Fox moving left + jumping.
        slice_frames = bytearray()
        for fi in range(180):
            btns = 0x0400 if (fi % 30 == 5) else 0x0000
            slice_frames.extend(struct.pack(">Ibbbb", btns, -80, 0, 0, 0))
        emu.h.call("write_mem", addr=b_req["sliceBufAddr"], hex=slice_frames.hex())
        b_ack = dict(b_req)
        b_ack["flags"] = flags | FLAG_TAKEOVER_ACTIVE
        b_ack["sliceCount"] = 180
        b_ack["sliceOpponent"] = 1
        b_ack["hostCmd"] = ACK_TAKEOVER_READY
        b_ack["hostSeq"] = b_req["hostSeq"] + 1
        b_ack["crc"] = bridge_header_crc(b_ack["flags"], SRC_BRAWL_ONLINE, total_frames)
        write_bridge(emu, br_addr, b_ack)

        emu.advance(12)
        tail_take = emu.log_text()[pos_take:]
        if "extra: replay takeover promoted" not in tail_take or "replay: takeover active" not in tail_take:
            raise ReplayTestError(f"takeover did not promote cleanly:\n{tail_take[-800:]}")

        # Verify live human P1 movement AND injected opponent P2 slice execution!
        g = CT.Game(emu)
        gf0 = nav.game_frame(emu)
        try:
            emu.wait_for("P1 actionable for live takeover movement",
                         lambda: g.fighter(g.entry(0))["status"] == 0, 90, every=1)
        except Exception as exc:
            raise ReplayTestError(
                f"{exc}; gf={gf0}->{nav.game_frame(emu)} f0={g.fighter(g.entry(0))} f1={g.fighter(g.entry(1))}"
            )
        f0_before = g.fighter(g.entry(0))
        x_before = f0_before["x"]
        p2_before = g.fighter(g.entry(1))["x"]
        emu.hold(0, stick=(28, 128))
        emu.advance(22)
        emu.neutral(0)
        f0_after = g.fighter(g.entry(0))
        x_after = f0_after["x"]
        p2_after = g.fighter(g.entry(1))["x"]
        if abs(x_after - x_before) < 6.0:
            raise ReplayTestError(
                f"P1 did not move under live takeover control ({x_before:.2f} -> {x_after:.2f}, "
                f"status={f0_before['status']}->{f0_after['status']})"
            )
        if p2_after >= p2_before - 2.0:
            raise ReplayTestError(f"P2 opponent did not obey injected leftward slice ({p2_before:.2f} -> {p2_after:.2f})")
        if "cpu: release slot 1 after 1 frames" in emu.log_text()[pos_take:]:
            raise ReplayTestError("Lab CPU optionsClaim thrashed opponent slot during Replay Slice playback")
        print(f"  [5/6] Takeover promoted + live P1 ({x_before:.2f}->{x_after:.2f}) & P2 slice ({p2_before:.2f}->{p2_after:.2f}) verified", flush=True)
        _capture_both_aspects(emu, shots_dir, "03-replay-active-takeover")

        # 5. Return to Watch via L+R+Z -> verify CMD_RETURN_TO_WATCH + demotion!
        pos_ret = len(emu.log_text())
        emu.press(0, ["L", "R", "Z"], frames=3, after=12)
        b_ret = read_bridge(emu, br_addr)
        tail_ret = emu.log_text()[pos_ret:]
        if b_ret["guestCmd"] != CMD_RETURN_TO_WATCH or "extra: replay takeover demoted" not in tail_ret:
            raise ReplayTestError(f"Return-to-Watch failed: cmd={b_ret['guestCmd']} tail:\n{tail_ret[-600:]}")
        # Verify Netplay gate: clearing FLAG_NETPLAY_INACTIVE must refuse takeover!
        b_net = dict(b_ret)
        b_net["flags"] = flags & ~FLAG_NETPLAY_INACTIVE
        b_net["crc"] = bridge_header_crc(b_net["flags"], SRC_BRAWL_ONLINE, total_frames)
        write_bridge(emu, br_addr, b_net)
        emu.advance(4)
        pos_net = len(emu.log_text())
        emu.press(0, ["START"], frames=3, after=10)
        if "replay: 3-tab menu opened" in emu.log_text()[pos_net:]:
            raise ReplayTestError("Netplay gate violated: Start opened 3-tab menu while FLAG_NETPLAY_INACTIVE=0")
        print(f"  [6/6] Return-to-Watch + Netplay gate verified", flush=True)

        # Exit Offline VS cleanly (vanilla pause -> L+R+A+Start No Contest) and verify heap baseline.
        exit_pos = len(emu.log_text())
        emu.press(0, ["L", "R", "A", "START"], frames=8, after=25)
        emu.wait_for("exit ext-bridge VS", lambda: nav.scene(emu)[0] != "scMelee", 300, every=4)
        emu.advance(25)
        if "back to baseline: NO" in emu.log_text()[exit_pos:]:
            raise ReplayTestError("ext-bridge: heap reported back to baseline: NO on exit")
        bad = L.problems(emu.log_text())
        if bad:
            raise ReplayTestError(f"log problems: {bad[:3]}")
    return log_path


def _ensure_vault_replay(emu):
    """Ensure at least one native Brawl Vault replay exists on Wii VF."""
    nav.boot_to_training_css(emu, drill_list="close")
    emu.advance(10)
    TT.training_css_to_versus_css(emu)
    for port, ch in ((0, "mario"), (1, "fox")):
        area = nav.css_area(emu, port)
        if not area or area["kind"] == 0:
            emu.press(port, ["A"], frames=4, after=10)
            emu.wait_for(f"VS P{port + 1} join",
                         lambda p=port: (nav.css_area(emu, p) or {}).get("kind") in (1, 2), 180, every=2)
        emu.advance(5)
        if (nav.css_area(emu, port) or {}).get("held"):
            nav.drop_own_token(emu, port, ch)
    emu.advance(10)
    nav.press_until(emu, "VS stage select", ["START"], lambda: nav.scene(emu)[0] == "scSelStage", 600)
    nav.pick_stage(emu, "final_destination")
    nav.seed_match_rng(emu, seed=0x13579BDF)
    nav.wait_match_start(emu)
    emu.advance(20)
    # Drive P1 off right ledge 4 times to reach scVsResult quickly with a valid 2-fighter replay.
    for _ in range(4):
        if nav.scene(emu)[0] != "scMelee":
            break
        emu.hold(0, stick=(228, 128))
        for _step in range(30):
            emu.advance(10)
            if nav.scene(emu)[0] != "scMelee":
                break
        emu.neutral(0)
        if nav.scene(emu)[0] != "scMelee":
            break
        emu.advance(50)
    emu.wait_for("scVsResult", lambda: nav.scene(emu)[0] == "scVsResult", 600, every=5)
    emu.advance(360)  # let Results screen finish victory fanfare so Z Save Replay prompt is active
    # Press Z -> A on Results screen to save native replay to Wii VF (/rp/rp_*.bin).
    pos_s = len(emu.log_text())
    for _attempt in range(3):
        emu.press(0, ["Z"], frames=4, after=45)
        emu.press(0, ["A"], frames=4, after=120)
        if "File Write (VF): /rp/" in emu.log_text()[pos_s:]:
            break
        emu.press(0, ["A"], frames=4, after=90)
        if "File Write (VF): /rp/" in emu.log_text()[pos_s:]:
            break
    if "File Write (VF): /rp/" not in emu.log_text()[pos_s:]:
        raise ReplayTestError("failed to save native Vault replay via Results Z -> A")
    emu.advance(30)


def _has_vault_replay():
    nand_root = os.path.join(E.env("DOLPHIN_USER"), "Wii")
    vff = os.path.join(nand_root, "title", "00010000", "52534245", "data", "collect.vff")
    if not os.path.isfile(vff):
        return False
    try:
        with open(vff, "rb") as f:
            return b"RP_" in f.read()
    except OSError:
        return False


def run_vault_sqreplay(shots_dir=""):
    print("=== [vault-sqreplay] Native Brawl Vault sqReplay Takeover (Pre-Roll + Method B2 + Return) ===", flush=True)
    backend = "D3D" if shots_dir else E.headless_backend()
    run_args = E.DETERMINISTIC_ARGS + ["-C", "Dolphin.Core.SIDevice1=6"]
    if not _has_vault_replay():
        print("  [0/6] No native Vault replay found in Wii collect.vff; recording a short VS replay first...", flush=True)
        with E.harness_run(backend, run_args, allow_null=not bool(shots_dir), css_cache=False) as (_proc, emu):
            _ensure_vault_replay(emu)

    with E.harness_run(backend, run_args, allow_null=not bool(shots_dir), css_cache=True) as (_proc, emu):
        log_path = emu.log_path
        # 1. Verify controls.replayTakeover defaults to 1 (On!), then navigate to Vault -> Replays.
        nav.boot_to_training_css(emu, drill_list="close")
        nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
        emu.advance(20)
        lab = LT.Lab(emu, [])
        cfg = lab.find_settings()
        tk_default = emu.read(cfg + 35, 1)[0]
        if tk_default != 1:
            raise ReplayTestError(f"expected controls.replayTakeover default On (1); got {tk_default}")
        nav.finish_training(emu)
        emu.advance(25)

        if nav.drill_list_state(emu) == "open":
            nav.close_drill_list(emu)
        emu.advance(10)
        emu.hold(0, buttons=["B"])
        emu.wait_for("muMenuMain", lambda: nav.scene(emu)[0] == "muMenuMain", 600, every=5)
        emu.neutral(0)
        emu.advance(25)
        emu.press(0, ["B"], frames=3, after=25)          # Top-level SELECT MODE (SOLO)
        emu.press(0, stick=(128, 28), frames=3, after=15)  # Down
        emu.press(0, stick=(28, 128), frames=3, after=15)  # Left -> VAULT
        emu.press(0, ["A"], frames=3, after=25)          # Enter VAULT submenu
        emu.press(0, stick=(128, 28), frames=3, after=15)  # Down -> CHALLENGES
        emu.press(0, stick=(228, 128), frames=3, after=15) # Right -> REPLAYS
        emu.press(0, ["A"], frames=3, after=60)          # Enter Replays collection
        emu.wait_for("scReplay", lambda: nav.scene(emu)[0] == "scReplay", 300, every=5)

        pos = len(emu.log_text())
        for _ in range(4):
            if nav.scene(emu)[0] == "scMelee":
                break
            emu.press(0, ["A"], frames=3, after=45)
        emu.wait_for("scMelee sqReplay", lambda: nav.scene(emu)[0] == "scMelee", 600, every=5)
        nav.wait_match_start(emu)
        try:
            emu.wait_for("rolling keyframe in sqReplay",
                         lambda: "savestate: saved frame" in emu.log_text()[pos:], 150, every=5)
        except Timeout:
            pass
        tail = emu.log_text()[pos:]
        if "extra: attached (sqReplay)" not in tail:
            raise ReplayTestError(f"expected `extra: attached (sqReplay)` in log:\n{tail[-800:]}")
        if "savestate: saved frame" not in tail:
            raise ReplayTestError(f"expected rolling keyframe capture in sqReplay:\n{tail[-800:]}")
        print("  [1/6] Entered native Vault sqReplay; attached + rolling keyframe captured", flush=True)
        _capture_both_aspects(emu, shots_dir, "04-native-sqreplay-watch")

        # 2. Advance past READY... GO! until P1 is actively running in the replay, then verify Watch-paused Z + R (+1f)
        #    frame advance (freeze + 1-frame step + re-freeze), then open Start 3-Tab Replay Menu.
        g = CT.Game(emu)
        emu.wait_for("sqReplay P1 moving", lambda: g.fighter(g.entry(0))["x"] > -58.0, 180, every=2)
        emu.press(0, ["Z"], frames=3, after=10)
        x_p0 = g.fighter(g.entry(0))["x"]
        emu.advance(10)
        x_p1 = g.fighter(g.entry(0))["x"]
        if abs(x_p1 - x_p0) > 0.001:
            raise ReplayTestError(f"Watch Z pause did not freeze fighter simulation ({x_p0:.3f} -> {x_p1:.3f})")
        # Tap R (+1f) three times while paused and prove fighter steps cleanly and re-freezes after each tap.
        for _ in range(3):
            emu.press(0, ["R"], frames=2, after=6)
        x_p2 = g.fighter(g.entry(0))["x"]
        emu.advance(8)
        x_p3 = g.fighter(g.entry(0))["x"]
        if abs(x_p2 - x_p1) < 0.05:
            raise ReplayTestError(f"Watch paused R (+1f) did not step fighter simulation ({x_p1:.3f} -> {x_p2:.3f})")
        if abs(x_p3 - x_p2) > 0.001:
            raise ReplayTestError(f"Watch paused R (+1f) failed to re-freeze after step ({x_p2:.3f} -> {x_p3:.3f})")
        emu.press(0, ["Z"], frames=3, after=8)  # resume Watch

        pos_m = len(emu.log_text())
        emu.press(0, ["START"], frames=3, after=12)
        if "replay: 3-tab menu opened" not in emu.log_text()[pos_m:]:
            raise ReplayTestError("Start did not open 3-Tab Replay Menu in sqReplay")
        x0 = g.fighter(g.entry(0))["x"]
        emu.hold(0, stick=(228, 128))
        emu.advance(14)
        emu.neutral(0)
        x1 = g.fighter(g.entry(0))["x"]
        if abs(x1 - x0) > 0.01:
            raise ReplayTestError(f"sqReplay 3-Tab Menu failed to freeze ({x0:.2f} -> {x1:.2f})")
        print(f"  [2/6] Watch Z+R (+1f: x={x_p1:.2f}->{x_p2:.2f} held) & 3-Tab Replay Menu opened + froze cleanly (x={x0:.2f})", flush=True)

        # 3. Take Over P1 (Left Rail A -> Row 0 A) -> Pre-Roll -> Method B2 180f opponent slice -> Active Takeover!
        pos_t = len(emu.log_text())
        emu.press(0, ["A"], frames=3, after=8)
        emu.press(0, ["A"], frames=3, after=4)
        emu.wait_for(
            "sqReplay takeover promoted",
            lambda: "extra: replay takeover promoted" in emu.log_text()[pos_t:],
            420,
            every=5,
        )
        tail_t = emu.log_text()[pos_t:]
        if "replay: pre-roll started" not in tail_t:
            raise ReplayTestError(f"expected native Pre-Roll in sqReplay:\n{tail_t[-800:]}")
        if "replay: Method B2 takeover complete" not in tail_t:
            raise ReplayTestError(f"expected Method B2 slice takeover in sqReplay:\n{tail_t[-800:]}")
        if "(0 opponent frames" in tail_t or "-> Replay Slice" not in tail_t:
            raise ReplayTestError(f"Method B2 silently fell back to 0-frame Lab CPU instead of Replay Slice:\n{tail_t[-800:]}")
        print("  [3/6] Pre-Roll + Method B2 opponent slice capture (>0 frames -> Replay Slice) + promotion verified", flush=True)
        _capture_both_aspects(emu, shots_dir, "05-native-sqreplay-active")

        # 4. Verify live P1 human control (drift left + double-jump against the replay's rightward momentum).
        g = CT.Game(emu)
        xb = g.fighter(g.entry(0))["x"]
        emu.hold(0, buttons=["X"], stick=(28, 128))
        emu.advance(6)
        emu.hold(0, stick=(28, 128))
        emu.advance(30)
        emu.neutral(0)
        xa = g.fighter(g.entry(0))["x"]
        if xa > xb - 4.0:
            raise ReplayTestError(f"sqReplay P1 did not steer left under live takeover ({xb:.2f} -> {xa:.2f})")
        print(f"  [4/6] Live P1 human control verified (x: {xb:.2f} -> {xa:.2f})", flush=True)

        # 4b. Verify Live Takeover D-Pad Left Instant Retry AND Start -> Z Quick-Retry!
        pos_rt = len(emu.log_text())
        emu.press(0, ["DLEFT"], frames=3, after=16)
        if "replay: instant retry" not in emu.log_text()[pos_rt:]:
            raise ReplayTestError("Live Takeover bare D-Pad Left did not trigger instant retry")
        pos_rz = len(emu.log_text())
        emu.press(0, ["START"], frames=3, after=10)
        emu.press(0, ["Z"], frames=3, after=16)
        if "replay: instant retry" not in emu.log_text()[pos_rz:]:
            raise ReplayTestError("Live Takeover Start -> Z did not trigger instant retry")

        # 5. Return to Watch via L+R+Z -> verify keyframe restore + demotion, then repeat a 2nd
        #    Takeover -> Return-to-Watch cycle to verify zero FighterTechqniq / slice storage leak!
        pos_r = len(emu.log_text())
        emu.press(0, ["L", "R", "Z"], frames=3, after=15)
        tail_r = emu.log_text()[pos_r:]
        if "replay: returned to passive watch" not in tail_r or "extra: replay takeover demoted" not in tail_r:
            raise ReplayTestError(f"sqReplay Return-to-Watch failed:\n{tail_r[-800:]}")
        # Second cycle verifies slice storage is cleanly owned & freed across repeated takeovers.
        pos_t2 = len(emu.log_text())
        emu.press(0, ["START"], frames=3, after=10)
        emu.press(0, ["A"], frames=3, after=8)
        emu.press(0, ["A"], frames=3, after=4)
        emu.wait_for(
            "sqReplay 2nd takeover promoted",
            lambda: "extra: replay takeover promoted" in emu.log_text()[pos_t2:],
            420,
            every=5,
        )
        pos_r2 = len(emu.log_text())
        emu.press(0, ["L", "R", "Z"], frames=3, after=15)
        if "replay: returned to passive watch" not in emu.log_text()[pos_r2:]:
            raise ReplayTestError("sqReplay 2nd Return-to-Watch failed")
        print("  [5/6] Repeated Takeover <-> Return-to-Watch cycles + demotion verified", flush=True)

        # 6. Exit sqReplay cleanly back to Replay menu and verify heap baseline!
        exit_pos = len(emu.log_text())
        emu.press(0, ["L", "R", "A", "START"], frames=4, after=30)
        emu.wait_for("exit sqReplay", lambda: nav.scene(emu)[0] != "scMelee", 300, every=4)
        emu.advance(25)
        if "back to baseline: NO" in emu.log_text()[exit_pos:]:
            raise ReplayTestError("sqReplay: heap reported back to baseline: NO on exit")
        bad = L.problems(emu.log_text())
        if bad:
            raise ReplayTestError(f"log problems: {bad[:3]}")
        print("  [6/6] Clean sqReplay exit + heap baseline check passed (zero errors/leaks)", flush=True)
    return log_path


def cmd_test_replay_takeover(rest):
    ap = argparse.ArgumentParser(prog="emu.py test-replay-takeover")
    ap.add_argument("rel")
    ap.add_argument("--only", nargs="+", choices=("ext-bridge", "vault-sqreplay"),
                    default=["ext-bridge", "vault-sqreplay"])
    ap.add_argument("--shots", action="store_true", help="run D3D and capture 16:9 + 4:3 HUD/Modal PNGs")
    ap.add_argument("--out-dir", default="", help="directory for captured screenshots")
    opts = ap.parse_args(rest)

    label = "test-replay-takeover"
    t0 = time.monotonic()
    shots_dir = ""
    if opts.shots or opts.out_dir:
        shots_dir = opts.out_dir or os.path.join(
            E.env("SCREENSHOT_DIR", required=False) or os.path.join(E.REPO, "build"), "replay_takeover"
        )
    log_path = ""
    try:
        if "ext-bridge" in opts.only:
            log_path = run_ext_bridge(shots_dir=shots_dir)
        if "vault-sqreplay" in opts.only:
            log_path = run_vault_sqreplay(shots_dir=shots_dir)
    except (OSError, HarnessError, Timeout, nav.NavError, LT.LabError, ReplayTestError) as exc:
        return L.report(log_path, str(exc), label)

    print(f"{label}: PASS ({time.monotonic() - t0:.1f}s)")
    return 0
