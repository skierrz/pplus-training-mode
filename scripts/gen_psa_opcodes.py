#!/usr/bin/env python3
"""Generate Canonical Huffman + LZSS compressed PSA opcode/module name tables (build/gen/psa_opcodes_data.inc).

Opcode and module names are derived from fudgepop01's Brawl/P+ AnimCmd
specification (credited to fudgepop01; see CREDITS.md).

Usage:
  python scripts/gen_psa_opcodes.py          # regenerate build/gen/psa_opcodes_data.inc
  python scripts/gen_psa_opcodes.py --check  # verify generated file is up to date
"""
import pathlib
import sys

_SCRIPT_DIR = str(pathlib.Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from gen_codec import check_or_write, decode_huff_lzss, encode_huff_lzss, format_u8_array

# All 41 module prefixes from fudgepop01's AnimCmd spec (0x00..0x23, 0x64..0x6A).
# Short readable prefixes used as fallback "<prefix>:<code:02X>" when a command
# code is not in the named opcode table.
MODULES = [
    (0x00, "flow"),
    (0x01, "loop"),
    (0x02, "status"),
    (0x03, "model"),
    (0x04, "motion"),
    (0x05, "posture"),
    (0x06, "coll"),
    (0x07, "ctrl"),
    (0x08, "ground"),
    (0x09, "sit"),
    (0x0A, "sfx"),
    (0x0B, "vis"),
    (0x0C, "ft"),
    (0x0D, "acmd"),
    (0x0E, "kin"),
    (0x0F, "link"),
    (0x10, "art"),
    (0x11, "gfx"),
    (0x12, "work"),
    (0x13, "combo"),
    (0x14, "area"),
    (0x15, "terr"),
    (0x16, "srch"),
    (0x17, "phys"),
    (0x18, "slope"),
    (0x19, "shdw"),
    (0x1A, "cam"),
    (0x1B, "proc"),
    (0x1C, "stop"),
    (0x1D, "shake"),
    (0x1E, "dmg"),
    (0x1F, "item"),
    (0x20, "turn"),
    (0x21, "blend"),
    (0x22, "team"),
    (0x23, "slow"),
    (0x64, "cancel"),
    (0x65, "sse65"),
    (0x66, "sse66"),
    (0x69, "sse69"),
    (0x6A, "sse6a"),
]

# High-value PSA opcodes keyed by (module, code) from fudgepop01's spec.
# Names are concise PascalCase to fit the PSA Debugger card cleanly while
# remaining immediately recognizable to Brawl/P+ PSA modders.
OPCODES = [
    # 0x00: control_flow
    (0x00, 0x01, "SyncWait"),
    (0x00, 0x02, "AsyncWait"),
    (0x00, 0x04, "SetLoop"),
    (0x00, 0x05, "ExecLoop"),
    (0x00, 0x06, "LoopBreak"),
    (0x00, 0x07, "SubRout"),
    (0x00, 0x08, "Return"),
    (0x00, 0x09, "Goto"),
    (0x00, 0x0A, "If"),
    (0x00, 0x0B, "And"),
    (0x00, 0x0C, "Or"),
    (0x00, 0x0D, "ElseIf"),
    (0x00, 0x0E, "Else"),
    (0x00, 0x0F, "EndIf"),
    (0x00, 0x10, "Switch"),
    (0x00, 0x11, "Case"),
    (0x00, 0x12, "Default"),
    (0x00, 0x13, "EndSwitch"),
    (0x00, 0x18, "Break"),
    # 0x01: control_flow_loop
    (0x01, 0x00, "LoopRest1"),
    (0x01, 0x01, "LoadRest"),
    # 0x02: status
    (0x02, 0x00, "ChgActSt"),
    (0x02, 0x01, "ChgAct"),
    (0x02, 0x04, "AddReq"),
    (0x02, 0x05, "AddIntReq"),
    (0x02, 0x06, "EnActSt"),
    (0x02, 0x08, "DisActSt"),
    (0x02, 0x0A, "AllowSpec"),
    (0x02, 0x0B, "PrevSpec"),
    (0x02, 0x0C, "ClrPrevInt"),
    # 0x04: motion
    (0x04, 0x00, "ChgSubAct"),
    (0x04, 0x02, "SetReq"),
    (0x04, 0x03, "SetExReq"),
    (0x04, 0x06, "SetAnimF"),
    (0x04, 0x07, "SetFSM"),
    (0x04, 0x08, "BoneMot"),
    (0x04, 0x0C, "RevSubAct"),
    (0x04, 0x14, "SetTimerF"),
    # 0x05: posture
    (0x05, 0x00, "RevDir"),
    (0x05, 0x01, "FaceLeft"),
    (0x05, 0x02, "FaceRight"),
    (0x05, 0x03, "SetDir"),
    (0x05, 0x04, "DecideDir"),
    # 0x06: collision
    (0x06, 0x00, "Hitbox"),
    (0x06, 0x01, "HitDmg"),
    (0x06, 0x02, "HitSize"),
    (0x06, 0x03, "DelHitbox"),
    (0x06, 0x04, "TermHits"),
    (0x06, 0x05, "BodyColl"),
    (0x06, 0x06, "UndoBoneC"),
    (0x06, 0x08, "BoneColl"),
    (0x06, 0x0A, "CatchBox"),
    (0x06, 0x0C, "DelCatch"),
    (0x06, 0x0D, "TermCatch"),
    (0x06, 0x0E, "ThrowAtk"),
    (0x06, 0x0F, "ThrowColl"),
    (0x06, 0x10, "InertBox"),
    (0x06, 0x14, "AddHitDmg"),
    (0x06, 0x15, "SpecHit"),
    (0x06, 0x17, "DefColl"),
    (0x06, 0x18, "DelDefC"),
    (0x06, 0x1B, "MoveHit"),
    (0x06, 0x2B, "ThrownHit"),
    (0x06, 0x2C, "CollatHit"),
    # 0x07: controller
    (0x07, 0x00, "RstFlkX"),
    (0x07, 0x01, "RstFlkY"),
    (0x07, 0x02, "RstBtn"),
    (0x07, 0x07, "Rumble"),
    (0x07, 0x0C, "ClrBuf"),
    # 0x08: ground
    (0x08, 0x00, "SetAirGnd"),
    (0x08, 0x01, "CliffChk"),
    (0x08, 0x04, "PassChk"),
    (0x08, 0x07, "PassFloor"),
    (0x08, 0x08, "AttachGnd"),
    (0x08, 0x0A, "GndColl"),
    (0x08, 0x16, "InitECB"),
    # 0x0A: sound
    (0x0A, 0x00, "Sfx"),
    (0x0A, 0x01, "StepSfx"),
    (0x0A, 0x02, "TransSfx"),
    (0x0A, 0x03, "StopSfx"),
    (0x0A, 0x09, "LandSfx"),
    (0x0A, 0x0A, "ImpactSfx"),
    # 0x0B: visibility
    (0x0B, 0x00, "ModelChg"),
    (0x0B, 0x01, "ModelPerm"),
    (0x0B, 0x02, "SetVis"),
    # 0x0C: ft_specific
    (0x0C, 0x04, "SetAerial"),
    (0x0C, 0x05, "TermArt"),
    (0x0C, 0x06, "EnterFS"),
    (0x0C, 0x09, "LedgeGrab"),
    (0x0C, 0x19, "DmgSfx"),
    (0x0C, 0x1C, "StaleId"),
    (0x0C, 0x23, "SlowEnemy"),
    (0x0C, 0x2B, "RstCombo"),
    # 0x0D: anim_cmd
    (0x0D, 0x00, "ConcLoop"),
    (0x0D, 0x01, "EndConc"),
    # 0x0E: kinetic
    (0x0E, 0x00, "KinAirGnd"),
    (0x0E, 0x01, "AddMom"),
    (0x0E, 0x02, "ResetMom"),
    (0x0E, 0x04, "EnMove"),
    (0x0E, 0x05, "DisMove"),
    (0x0E, 0x06, "DenyMove"),
    (0x0E, 0x07, "AllowMove"),
    (0x0E, 0x08, "SetMom"),
    # 0x10: generate_article_manage
    (0x10, 0x00, "GenArt"),
    (0x10, 0x03, "RemArt"),
    (0x10, 0x04, "ArtAct"),
    (0x10, 0x05, "ArtVis"),
    (0x10, 0x0A, "LinkArt"),
    (0x10, 0x0C, "ArtFSM"),
    # 0x11: effect
    (0x11, 0x00, "GfxEff"),
    (0x11, 0x01, "GfxAttach"),
    (0x11, 0x03, "SwordGlow"),
    (0x11, 0x05, "EndGlow"),
    (0x11, 0x14, "TermAllGfx"),
    (0x11, 0x15, "TermGfx"),
    (0x11, 0x1A, "StepGfx"),
    (0x11, 0x1B, "LandGfx"),
    (0x11, 0x1E, "FlashOn"),
    (0x11, 0x1F, "FlashOff"),
    # 0x12: work_manage
    (0x12, 0x00, "IntSet"),
    (0x12, 0x01, "IntAdd"),
    (0x12, 0x02, "IntSub"),
    (0x12, 0x03, "IntInc"),
    (0x12, 0x04, "IntDec"),
    (0x12, 0x05, "IntRand"),
    (0x12, 0x06, "FltSet"),
    (0x12, 0x07, "FltAdd"),
    (0x12, 0x08, "FltSub"),
    (0x12, 0x0A, "BitSet"),
    (0x12, 0x0B, "BitClear"),
    (0x12, 0x0D, "IntMul"),
    (0x12, 0x0F, "FltMul"),
    # 0x1A: camera
    (0x1A, 0x00, "ScrShake"),
    # 0x1C: ft_stop
    (0x1C, 0x00, "SetHitlag"),
    (0x1C, 0x01, "ForceLag"),
    # 0x1E: damage
    (0x1E, 0x00, "Armor"),
    (0x1E, 0x03, "AddDmg"),
    # 0x1F: item_manage
    (0x1F, 0x01, "ThrowItem"),
    (0x1F, 0x03, "UseItem"),
    (0x1F, 0x06, "FireProj"),
    (0x1F, 0x08, "GenItem"),
    (0x1F, 0x0A, "DelItem"),
    # 0x21: color_blend
    (0x21, 0x00, "EndFlash"),
    (0x21, 0x01, "FlashOv"),
    (0x21, 0x02, "FlashCol"),
    # 0x64: ft_cancel
    (0x64, 0x00, "AllowInt"),
    (0x64, 0x01, "DenyInt"),
]


def generate_inc():
    mods = sorted(MODULES, key=lambda x: x[0])
    ops = sorted(OPCODES, key=lambda x: (x[0] << 8) | x[1])
    seen_mods = set()
    for mid, name in mods:
        if mid in seen_mods:
            raise ValueError(f"Duplicate module id {mid:#x}")
        seen_mods.add(mid)
    seen_ops = set()
    for mid, code, name in ops:
        key = (mid << 8) | code
        if key in seen_ops:
            raise ValueError(f"Duplicate opcode {mid:#04x}:{code:#04x}")
        seen_ops.add(key)

    strings = [name for _, name in mods] + [name for _, _, name in ops]
    for s in strings:
        for ch in s:
            if ord(ch) < 0x20 or ord(ch) >= 0x7F:
                raise ValueError(f"Non-printable ASCII in {s!r}")

    # Expect contiguous 0x00..0x23 followed by the 5 high SSE/cancel module IDs.
    low_count = sum(1 for mid, _ in mods if mid <= 0x23)
    if [mid for mid, _ in mods[:low_count]] != list(range(low_count)):
        raise ValueError("Expected contiguous low module IDs 0x00..0x23")
    hi_mods = [mid for mid, _ in mods[low_count:]]

    # Pack (mod, count) spans + u8 opcode codes right into the LZ77 stream
    # (every byte is < 0x80) before the NUL-terminated names.
    op_spans = []
    op_codes = []
    for mid, code, _ in ops:
        op_codes.append(code)
        if not op_spans or op_spans[-1][0] != mid:
            op_spans.append([mid, 1])
        else:
            op_spans[-1][1] += 1
    span_bytes = bytes(b for pair in op_spans for b in pair)
    code_bytes = bytes(op_codes)
    str_raw = b"".join(s.encode("ascii") + b"\x00" for s in strings)
    raw = span_bytes + code_bytes + str_raw
    comp = encode_huff_lzss(raw)
    if decode_huff_lzss(comp, len(raw)) != raw:
        raise AssertionError("Huff+LZSS round-trip mismatch in PSA opcode table")

    inc = f"""// Generated by scripts/gen_psa_opcodes.py - do not edit by hand.
// Included inside namespace tm::extra by src/extra/psa_opcodes.cpp.
    enum {{
        kPsaLowMods = {low_count},
        kPsaHiMods = {len(hi_mods)},
        kPsaModCount = {len(mods)},
        kPsaOpCount = {len(ops)},
        kPsaSpanCount = {len(op_spans)},
        kPsaSpanBytes = kPsaSpanCount * 2,
        kPsaStrCount = kPsaModCount + kPsaOpCount,
        kPsaStrBytes = {len(str_raw)},
        kPsaRawBytes = {len(raw)},
        kPsaCompBytes = {len(comp)}
    }};

    static const u8 kHiMods[kPsaHiMods] = {{
{format_u8_array(hi_mods)}
    }};

    // Canonical Huffman + LZSS packed spans + opcode codes + module/opcode names
    // ({len(comp)} B vs {len(raw)} B raw).
    static const u8 kPsaBlobComp[kPsaCompBytes] = {{
{format_u8_array(comp)}
    }};
"""
    return inc, len(mods), len(ops), len(raw), len(comp)


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    out_path = root / "build" / "gen" / "psa_opcodes_data.inc"
    inc, n_mods, n_ops, raw_b, comp_b = generate_inc()
    stats = f"({n_mods} modules, {n_ops} opcodes, {comp_b} B compressed / {raw_b} B raw)"
    return check_or_write(
        [(out_path, inc)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_psa_opcodes.py",
        ok_msg=f"psa_opcodes: up to date {stats}",
        wrote_msg=f"wrote {out_path} {stats}",
    )


if __name__ == "__main__":
    sys.exit(main())
