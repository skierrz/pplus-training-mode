#!/usr/bin/env python3
"""Comprehensive unit tests for scripts/analyze_ppc_stack.py and scripts/elf_profile.py.

Tests handcrafted big-endian PowerPC 32-bit ELFs (direct call chains, tail
calls, cycles/recursion, stwu/stwux, indirect calls, cross-module exports +
ExtraHooks + stub dispatch, ceiling failures, .o/symbol attribution, TMPK v2
packed REL + 16 B far-call trampolines, and --save-json / --diff) plus smoke
checks against real build/ artifacts when present.
"""
import io
import json
import os
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stdout

sys.dont_write_bytecode = True

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCRIPTS_DIR = os.path.join(ROOT, "scripts")
if SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, SCRIPTS_DIR)

import analyze_ppc_stack as S  # noqa: E402
import elf_profile as P  # noqa: E402


# ---------------------------------------------------------------------------
# Handcrafted Big-Endian PowerPC 32-bit Instruction & ELF/REL Builders
# ---------------------------------------------------------------------------

def insn_nop():
    return 0x60000000


def insn_blr():
    return 0x4E800020


def insn_bctrl():
    return 0x4E800421


def insn_blrl():
    return 0x4E800021


def insn_bctr():
    return 0x4E800420


def insn_stwu_r1(frame_bytes):
    assert frame_bytes > 0 and (frame_bytes % 4) == 0
    return 0x94210000 | ((-frame_bytes) & 0xFFFF)


def insn_addi_r1(pos_bytes):
    return 0x38210000 | (pos_bytes & 0xFFFF)


def insn_stwux_r1(rb=0):
    # stwux r1, r1, rB -> op=31, rs=1, ra=1, rb=rb, xo=183, Rc=0
    return (31 << 26) | (1 << 21) | (1 << 16) | ((rb & 0x1F) << 11) | (183 << 1)


def insn_bl(delta_bytes=0):
    return 0x48000000 | (delta_bytes & 0x03FFFFFC) | 1


def insn_b(delta_bytes=0):
    return 0x48000000 | (delta_bytes & 0x03FFFFFC)


def insn_lis(rd, imm=0):
    return (15 << 26) | ((rd & 0x1F) << 21) | (imm & 0xFFFF)


def insn_li(rd, imm):
    return (14 << 26) | ((rd & 0x1F) << 21) | (imm & 0xFFFF)


def insn_lwz(rd, ra, disp=0):
    return (32 << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | (disp & 0xFFFF)


def insn_lwzx(rd, ra, rb):
    return (31 << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | ((rb & 0x1F) << 11) | (23 << 1)


def build_ppc_elf(
    functions,
    rodata=b"",
    data_sec=b"",
    bss_size=0,
    extra_syms=None,
    text_relocs=None,
    rodata_relocs=None,
    use_rel_instead_of_rela=False,
    little_endian=False,
):
    """Build a valid 32-bit PowerPC ELF binary.

    functions: list of dicts:
      {"name": str, "insns": [u32, ...], "bind": 0|1|2 (default 1), "type": 2 (default STT_FUNC)}
    extra_syms: list of dicts:
      {"name": str, "section": ".rodata"|".data"|".bss"|"UNDEF", "value": int, "size": int, "bind": 1, "type": 1}
    text_relocs: list of tuples (r_offset, r_type, sym_name, r_addend)
    rodata_relocs: list of tuples (r_offset, r_type, sym_name, r_addend)
    """
    endian = "<" if little_endian else ">"
    extra_syms = list(extra_syms or [])
    text_relocs = list(text_relocs or [])
    rodata_relocs = list(rodata_relocs or [])

    # Assemble .text bytes and record function offsets.
    text_buf = bytearray()
    func_layout = []
    for fn in functions:
        off = len(text_buf)
        for w in fn["insns"]:
            text_buf += struct.pack(endian + "I", w)
        sz = len(text_buf) - off
        func_layout.append((fn, off, sz))
    text_bytes = bytes(text_buf)

    # Section indices:
    # 0: null
    # 1: .text
    # 2: .rodata
    # 3: .data
    # 4: .bss
    # 5: .symtab
    # 6: .strtab
    # 7: .shstrtab
    # 8: .rela.text or .rel.text (if text_relocs)
    # 9: .rela.rodata (if rodata_relocs)
    sec_index_by_name = {".text": 1, ".rodata": 2, ".data": 3, ".bss": 4, "UNDEF": 0}

    # Build .strtab and .symtab.
    strtab = bytearray(b"\x00")

    def add_str(s):
        if not s:
            return 0
        pos = len(strtab)
        strtab.extend(s.encode("ascii") + b"\x00")
        return pos

    # Entry 0: null symbol.
    sym_entries = [(0, 0, 0, 0, 0, 0)]
    sym_idx_by_name = {}

    # Local symbols first (ELF spec requires locals before globals).
    local_recs = []
    global_recs = []
    for fn, off, sz in func_layout:
        bind = fn.get("bind", 1)
        stype = fn.get("type", 2)
        rec = (fn["name"], off, sz, (bind << 4) | stype, 0, 1)
        (local_recs if bind == 0 else global_recs).append(rec)

    for s in extra_syms:
        bind = s.get("bind", 1)
        stype = s.get("type", 1)
        shndx = sec_index_by_name[s["section"]]
        rec = (s["name"], s.get("value", 0), s.get("size", 0), (bind << 4) | stype, 0, shndx)
        (local_recs if bind == 0 else global_recs).append(rec)

    # Auto-add UNDEF symbols referenced by relocations if not already declared.
    known_names = {r[0] for r in local_recs + global_recs}
    for _off, _rt, snm, _add in text_relocs + rodata_relocs:
        if snm not in known_names:
            known_names.add(snm)
            global_recs.append((snm, 0, 0, (1 << 4) | 0, 0, 0))

    for nm, val, sz, info, other, shndx in local_recs:
        idx = len(sym_entries)
        sym_idx_by_name[nm] = idx
        sym_entries.append((add_str(nm), val, sz, info, other, shndx))
    first_global = len(sym_entries)
    for nm, val, sz, info, other, shndx in global_recs:
        idx = len(sym_entries)
        sym_idx_by_name[nm] = idx
        sym_entries.append((add_str(nm), val, sz, info, other, shndx))

    symtab_bytes = b"".join(
        struct.pack(endian + "3I2BH", *e) for e in sym_entries
    )
    strtab_bytes = bytes(strtab)

    # Relocation section payloads.
    text_rel_bytes = b""
    if text_relocs:
        buf = bytearray()
        for r_off, r_type, snm, r_add in text_relocs:
            r_info = (sym_idx_by_name[snm] << 8) | (r_type & 0xFF)
            if use_rel_instead_of_rela:
                buf += struct.pack(endian + "II", r_off, r_info)
            else:
                buf += struct.pack(endian + "IIi", r_off, r_info, r_add)
        text_rel_bytes = bytes(buf)

    rodata_rel_bytes = b""
    if rodata_relocs:
        buf = bytearray()
        for r_off, r_type, snm, r_add in rodata_relocs:
            r_info = (sym_idx_by_name[snm] << 8) | (r_type & 0xFF)
            buf += struct.pack(endian + "IIi", r_off, r_info, r_add)
        rodata_rel_bytes = bytes(buf)

    # Build .shstrtab.
    shstrtab = bytearray(b"\x00")

    def add_shstr(s):
        if not s:
            return 0
        pos = len(shstrtab)
        shstrtab.extend(s.encode("ascii") + b"\x00")
        return pos

    sec_specs = [
        ("", 0, 0, 0, b"", 0, 0, 0, 0),
        (".text", 1, 0x6, 0, text_bytes, 0, 0, 4, 0),
        (".rodata", 1, 0x2, 0, rodata, 0, 0, 4, 0),
        (".data", 1, 0x3, 0, data_sec, 0, 0, 4, 0),
        (".bss", 8, 0x3, 0, b"", 0, 0, 4, 0),
        (".symtab", 2, 0, 0, symtab_bytes, 6, first_global, 4, 16),
        (".strtab", 3, 0, 0, strtab_bytes, 0, 0, 1, 0),
    ]
    shstr_idx = len(sec_specs)
    sec_specs.append((".shstrtab", 3, 0, 0, b"", 0, 0, 1, 0))
    if text_relocs:
        rname = ".rel.text" if use_rel_instead_of_rela else ".rela.text"
        rtype_sh = 9 if use_rel_instead_of_rela else 4
        entsz = 8 if use_rel_instead_of_rela else 12
        sec_specs.append((rname, rtype_sh, 0, 0, text_rel_bytes, 5, 1, 4, entsz))
    if rodata_relocs:
        sec_specs.append((".rela.rodata", 4, 0, 0, rodata_rel_bytes, 5, 2, 4, 12))

    name_offs = [add_shstr(sp[0]) for sp in sec_specs]
    # Plug finalized .shstrtab payload into sec_specs.
    sp = sec_specs[shstr_idx]
    sec_specs[shstr_idx] = (sp[0], sp[1], sp[2], sp[3], bytes(shstrtab), sp[5], sp[6], sp[7], sp[8])

    # Assemble ELF image: 52-byte header + section data + section headers.
    out = bytearray(52)
    sh_headers = []
    for idx, (nm, sh_type, sh_flags, sh_addr, payload, sh_link, sh_info, sh_align, sh_entsize) in enumerate(sec_specs):
        if idx == 0:
            sh_headers.append((0, 0, 0, 0, 0, 0, 0, 0, 0, 0))
            continue
        if sh_align > 1:
            pad = ((len(out) + sh_align - 1) & ~(sh_align - 1)) - len(out)
            if pad:
                out += bytes(pad)
        sh_off = len(out)
        if nm == ".bss":
            sh_size = bss_size
        else:
            out += payload
            sh_size = len(payload)
        sh_headers.append((
            name_offs[idx], sh_type, sh_flags, sh_addr, sh_off, sh_size,
            sh_link, sh_info, sh_align, sh_entsize,
        ))

    pad = ((len(out) + 3) & ~3) - len(out)
    if pad:
        out += bytes(pad)
    e_shoff = len(out)
    for sh in sh_headers:
        out += struct.pack(endian + "10I", *sh)

    # ELF32 header (52 bytes).
    e_ident = b"\x7fELF" + bytes([1, 1 if little_endian else 2, 1, 0]) + bytes(8)
    struct.pack_into(
        endian + "16sHHIIIIIHHHHHH",
        out,
        0,
        e_ident,
        1,              # ET_REL
        20,             # EM_PPC
        1,              # EV_CURRENT
        0,              # e_entry
        0,              # e_phoff
        e_shoff,
        0,              # e_flags
        52,             # e_ehsize
        0,              # e_phentsize
        0,              # e_phnum
        40,             # e_shentsize
        len(sh_headers),
        shstr_idx,
    )
    return bytes(out)


def encode_rel_relocs(records):
    buf = bytearray()
    by_sec = {}
    for idx, (cur_sec, cur_off, rtype, target_sec, addend) in enumerate(records):
        by_sec.setdefault(cur_sec, []).append((cur_off, idx, rtype, target_sec, addend))
    for cur_sec in sorted(by_sec):
        buf += struct.pack(">HBBI", 0, P.R_DOLPHIN_SECTION, cur_sec, 0)
        prev_off = 0
        for cur_off, _idx, rtype, target_sec, addend in sorted(by_sec[cur_sec]):
            diff = cur_off - prev_off
            while diff > 0xFFFF:
                buf += struct.pack(">HBBI", 0xFFFF, P.R_DOLPHIN_NOP, 0, 0)
                diff -= 0xFFFF
            buf += struct.pack(">HBBI", diff, rtype, target_sec, addend)
            prev_off = cur_off
    buf += struct.pack(">HBBI", 0, P.R_DOLPHIN_END, 0, 0)
    return bytes(buf)


def build_synthetic_rel(mod_id, text_bytes, data_bytes, bss_size, imp_relocs):
    num_sections = 4
    out = bytearray(P.REL_HEADER.size)
    sec_info = len(out)
    out += bytes(8 * num_sections)
    out += bytes(P._align(len(out), 32) - len(out))
    text_off = len(out)
    out += text_bytes
    out += bytes(P._align(len(out), 8) - len(out))
    data_off = len(out)
    out += data_bytes
    out += bytes(P._align(len(out), 4) - len(out))
    imp_off = len(out)
    imp_size = 8 * len(imp_relocs)
    out += bytes(imp_size)

    last = [i for i, (mid, _) in enumerate(imp_relocs) if mid in (0, mod_id)]
    first_dropped = last[0] if last else len(imp_relocs)

    rel_offsets = [0] * len(imp_relocs)
    for i in range(first_dropped):
        rel_offsets[i] = len(out)
        out += encode_rel_relocs(imp_relocs[i][1])
    fix_size = len(out)
    for i in range(first_dropped, len(imp_relocs)):
        rel_offsets[i] = len(out)
        out += encode_rel_relocs(imp_relocs[i][1])

    rel_off = rel_offsets[0] if rel_offsets else fix_size
    P.REL_HEADER.pack_into(
        out, 0,
        mod_id, 0, 0, num_sections, sec_info, 0, 0,
        3, bss_size, rel_off, imp_off, imp_size,
        1, 1, 1, 3,
        0, 4, 8, 32, 32, fix_size,
    )
    secs = [(0, 0), (text_off | 1, len(text_bytes)), (data_off, len(data_bytes)), (0, bss_size)]
    for s, (o, sz) in enumerate(secs):
        struct.pack_into(">2I", out, sec_info + 8 * s, o, sz)
    for i, (mid, _) in enumerate(imp_relocs):
        struct.pack_into(">2I", out, imp_off + 8 * i, mid, rel_offsets[i])
    return bytes(out)


def build_packed_tmpk(stub_rel, modules_list):
    """Pack stub_rel and [(tag_u32, mod_id, rel_bytes), ...] into TMPK v2."""
    out = bytearray(stub_rel)
    out += bytes(P._align(len(out), 32) - len(out))
    table = []
    for tag, mid, rel_bytes in modules_list:
        padded = bytearray(rel_bytes)
        padded += bytes(P._align(len(padded), 32) - len(padded))
        csum = P._fnv1a(padded)
        table.append(P.ENTRY_STRUCT.pack(mid, tag, len(out), len(padded), csum, 0, 0, 0))
        out += padded
    table_off = len(out)
    out += b"".join(table)
    out += struct.pack(">8I", P.TRAILER_MAGIC, P.TRAILER_VERSION, len(table), table_off, 0, 0, 0, 0)
    return bytes(out)


def build_extra_rel_with_trampolines(stub_specs, call_sites):
    """Build an extra REL (id 21584) with appended 16 B far-call trampoline island.

    stub_specs: [(target_mid, target_sec, target_addend), ...]
    call_sites: [(stub_index, is_bl), ...]
    """
    code = bytearray()
    for _ in range(len(call_sites)):
        code += struct.pack(">I", insn_nop())
    code += struct.pack(">I", insn_blr())
    island_base = P._align(len(code), 4)
    code += bytes(island_base - len(code))

    # Patch local branches at offsets 0, 4, 8, ... to their stubs.
    for idx, (stub_idx, is_bl) in enumerate(call_sites):
        site_pc = idx * 4
        stub_pc = island_base + stub_idx * P.STUB_BYTES
        delta = stub_pc - site_pc
        w = insn_bl(delta) if is_bl else insn_b(delta)
        struct.pack_into(">I", code, site_pc, w)

    code += P.STUB_TEMPLATE * len(stub_specs)

    by_mid = {}
    for stub_idx, (mid, sec, addend) in enumerate(stub_specs):
        stub_pc = island_base + stub_idx * P.STUB_BYTES
        recs = by_mid.setdefault(mid, [])
        recs.append((1, stub_pc + 2, P.R_PPC_ADDR16_HI, sec, addend))
        recs.append((1, stub_pc + 6, P.R_PPC_ADDR16_LO, sec, addend))

    # Keep non-0 imports before DOL (0) and self (21584).
    imp_relocs = []
    for mid in sorted(m for m in by_mid if m not in (0, 21584)):
        imp_relocs.append((mid, by_mid[mid]))
    if 0 in by_mid:
        imp_relocs.append((0, by_mid[0]))
    imp_relocs.append((21584, []))
    return build_synthetic_rel(21584, bytes(code), b"\x00" * 16, 0x40, imp_relocs)


# ---------------------------------------------------------------------------
# Tests for scripts/analyze_ppc_stack.py
# ---------------------------------------------------------------------------

class TestPpcStackAnalyzer(unittest.TestCase):
    def test_direct_call_chain_and_stwu_frames(self):
        # entry (32 B) @ 0x00 -> bl mid @ 0x18 (delta +20), bl alt_leaf @ 0x3C (delta +52)
        # mid (96 B) @ 0x18 -> bl leaf @ 0x2C (delta +16)
        # leaf (128 B) @ 0x2C
        # alt_leaf (64 B) @ 0x38
        elf_bytes = build_ppc_elf([
            {"name": "entry", "insns": [
                insn_stwu_r1(32),     # 0x00
                insn_bl(0x18 - 0x04), # 0x04 -> mid
                insn_bl(0x38 - 0x08), # 0x08 -> alt_leaf
                insn_addi_r1(32),     # 0x0C
                insn_blr(),           # 0x10
                insn_nop(),           # 0x14
            ]},
            {"name": "mid", "insns": [
                insn_stwu_r1(96),     # 0x18
                insn_bl(0x2C - 0x1C), # 0x1C -> leaf
                insn_addi_r1(96),     # 0x20
                insn_blr(),           # 0x24
                insn_nop(),           # 0x28
            ]},
            {"name": "leaf", "insns": [
                insn_stwu_r1(128),    # 0x2C
                insn_addi_r1(128),    # 0x30
                insn_blr(),           # 0x34
            ]},
            {"name": "alt_leaf", "insns": [
                insn_stwu_r1(64),     # 0x38
                insn_addi_r1(64),     # 0x3C
                insn_blr(),           # 0x40
            ]},
        ])
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "direct.elf")
            with open(p, "wb") as f:
                f.write(elf_bytes)
            mod = S.parse_ppc_elf(p, "direct")
            rep = S.analyze_module_graph(mod, top_n=5)

            self.assertEqual(rep["function_count"], 4)
            self.assertEqual(rep["max_local_frame"]["bytes"], 128)
            self.assertEqual(rep["max_local_frame"]["symbol"], "leaf")
            self.assertEqual(rep["max_cumulative"]["bytes"], 32 + 96 + 128)
            chain_syms = [c["symbol"] for c in rep["max_cumulative"]["chain"]]
            self.assertEqual(chain_syms, ["entry", "mid", "leaf"])
            self.assertEqual(rep["cycles"], [])
            self.assertEqual(rep["dynamic_stack"], [])

    def test_relocation_targets_rela_and_rel(self):
        # Test .rela.text with R_PPC_REL24 (10), R_PPC_ADDR24 (2), type 6 on branch,
        # and R_PPC_ADDR16_HA (6) on `lis` (must NOT create a call edge!).
        funcs = [
            {"name": "caller", "insns": [
                insn_stwu_r1(32),   # 0x00
                insn_bl(0),         # 0x04 -> reloc R_PPC_REL24 -> fn_a
                insn_lis(3, 0),     # 0x08 -> reloc type 6 (R_PPC_ADDR16_HA) -> fn_unused (NOT a call!)
                insn_addi_r1(32),   # 0x0C
                insn_blr(),         # 0x10
            ]},
            {"name": "fn_a", "insns": [
                insn_stwu_r1(48),   # 0x14
                insn_bl(0),         # 0x18 -> reloc R_PPC_ADDR24 (2) -> fn_b
                insn_addi_r1(48),   # 0x1C
                insn_blr(),         # 0x20
            ]},
            {"name": "fn_b", "insns": [
                insn_stwu_r1(64),   # 0x24
                insn_bl(0),         # 0x28 -> reloc type 6 on opcode-18 branch -> fn_c
                insn_addi_r1(64),   # 0x2C
                insn_blr(),         # 0x30
            ]},
            {"name": "fn_c", "insns": [
                insn_stwu_r1(80),   # 0x34
                insn_addi_r1(80),   # 0x38
                insn_blr(),         # 0x3C
            ]},
            {"name": "fn_unused", "insns": [
                insn_stwu_r1(512),  # 0x40
                insn_addi_r1(512),  # 0x44
                insn_blr(),         # 0x48
            ]},
        ]
        relocs = [
            (0x04, S.R_PPC_REL24, "fn_a", 0),
            (0x08, S.R_PPC_ADDR16_HA, "fn_unused", 0),
            (0x18, S.R_PPC_ADDR24, "fn_b", 0),
            (0x28, 6, "fn_c", 0),
        ]
        with tempfile.TemporaryDirectory() as td:
            p_rela = os.path.join(td, "rela.elf")
            with open(p_rela, "wb") as f:
                f.write(build_ppc_elf(funcs, text_relocs=relocs, use_rel_instead_of_rela=False))
            mod = S.parse_ppc_elf(p_rela, "rela")
            caller_fn = [f for f in mod["functions"].values() if f["name"] == "caller"][0]
            caller_targets = [mod["functions"][e["target_addr"]]["name"] for e in caller_fn["edges"]]
            self.assertEqual(caller_targets, ["fn_a"])
            self.assertNotIn("fn_unused", caller_targets)

            rep = S.analyze_module_graph(mod, top_n=5)
            # fn_unused alone is 512, caller->fn_a->fn_b->fn_c is 32+48+64+80 = 224.
            chain_by_root = {c["root"]: c["bytes"] for c in rep["top_chains"]}
            self.assertEqual(chain_by_root["caller"], 32 + 48 + 64 + 80)
            self.assertEqual(chain_by_root["fn_unused"], 512)

            # Also verify SHT_REL (.rel.text) works identically.
            p_rel = os.path.join(td, "rel.elf")
            with open(p_rel, "wb") as f:
                f.write(build_ppc_elf(funcs, text_relocs=relocs, use_rel_instead_of_rela=True))
            mod2 = S.parse_ppc_elf(p_rel, "rel")
            rep2 = S.analyze_module_graph(mod2, top_n=5)
            chain_by_root2 = {c["root"]: c["bytes"] for c in rep2["top_chains"]}
            self.assertEqual(chain_by_root2["caller"], 224)

    def test_tail_calls_frame_reuse_and_live_thunk(self):
        # 1. zero_wrap (0 B) -> b worker (160 B) => 160 B
        # 2. tail_restored (64 B) restores r1 then -> b worker (160 B) => max(64, 160) = 160 B
        # 3. tail_big (256 B) restores r1 then -> b tiny (32 B) => max(256, 32) = 256 B
        # 4. asm_thunk (48 B) does NOT restore r1 then -> b worker (160 B) => 48 + 160 = 208 B
        funcs = [
            {"name": "zero_wrap", "insns": [insn_b(0)]},
            {"name": "tail_restored", "insns": [
                insn_stwu_r1(64),
                insn_addi_r1(64),
                insn_b(0),
            ]},
            {"name": "tail_big", "insns": [
                insn_stwu_r1(256),
                insn_addi_r1(256),
                insn_b(0),
            ]},
            {"name": "asm_thunk", "insns": [
                insn_stwu_r1(48),
                insn_b(0),
            ]},
            {"name": "worker", "insns": [
                insn_stwu_r1(160),
                insn_addi_r1(160),
                insn_blr(),
            ]},
            {"name": "tiny", "insns": [
                insn_stwu_r1(32),
                insn_addi_r1(32),
                insn_blr(),
            ]},
        ]
        # Offsets: zero_wrap=0x00, tail_restored=0x04(b at 0x0C), tail_big=0x10(b at 0x18), asm_thunk=0x1C(b at 0x20)
        relocs = [
            (0x00, S.R_PPC_REL24, "worker", 0),
            (0x0C, S.R_PPC_REL24, "worker", 0),
            (0x18, S.R_PPC_REL24, "tiny", 0),
            (0x20, S.R_PPC_REL24, "worker", 0),
        ]
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "tail.elf")
            with open(p, "wb") as f:
                f.write(build_ppc_elf(funcs, text_relocs=relocs))
            mod = S.parse_ppc_elf(p, "tail")
            rep = S.analyze_module_graph(mod, top_n=10)
            by_root = {c["root"]: c["bytes"] for c in rep["top_chains"]}
            self.assertEqual(by_root["zero_wrap"], 160)
            self.assertEqual(by_root["tail_restored"], 160)
            self.assertEqual(by_root["tail_big"], 256)
            self.assertEqual(by_root["asm_thunk"], 208)

    def test_cycles_self_and_mutual_recursion(self):
        # root(32) -> ping(48) -> pong(80) -> ping (mutual cycle!) & pong -> leaf(112)
        # self_rec(64) -> self_rec (self cycle!)
        funcs = [
            {"name": "root", "insns": [insn_stwu_r1(32), insn_bl(0), insn_addi_r1(32), insn_blr()]},
            {"name": "ping", "insns": [insn_stwu_r1(48), insn_bl(0), insn_addi_r1(48), insn_blr()]},
            {"name": "pong", "insns": [insn_stwu_r1(80), insn_bl(0), insn_bl(0), insn_addi_r1(80), insn_blr()]},
            {"name": "leaf", "insns": [insn_stwu_r1(112), insn_addi_r1(112), insn_blr()]},
            {"name": "self_rec", "insns": [insn_stwu_r1(64), insn_bl(0), insn_addi_r1(64), insn_blr()]},
        ]
        # Offsets: root=0x00(bl@0x04), ping=0x10(bl@0x14), pong=0x20(bl@0x24, bl@0x28), leaf=0x34, self_rec=0x40(bl@0x44)
        relocs = [
            (0x04, S.R_PPC_REL24, "ping", 0),
            (0x14, S.R_PPC_REL24, "pong", 0),
            (0x24, S.R_PPC_REL24, "ping", 0),
            (0x28, S.R_PPC_REL24, "leaf", 0),
            (0x44, S.R_PPC_REL24, "self_rec", 0),
        ]
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "cycles.elf")
            with open(p, "wb") as f:
                f.write(build_ppc_elf(funcs, text_relocs=relocs))
            mod = S.parse_ppc_elf(p, "cycles")
            rep = S.analyze_module_graph(mod, top_n=10)

            self.assertEqual(len(rep["cycles"]), 2)
            cyc_sets = [set(c["symbol"] for c in cyc) for cyc in rep["cycles"]]
            self.assertIn({"ping", "pong"}, cyc_sets)
            self.assertIn({"self_rec"}, cyc_sets)
            self.assertEqual(rep["max_cumulative"]["bytes"], 32 + 48 + 80 + 112)
            self.assertEqual(
                [c["symbol"] for c in rep["max_cumulative"]["chain"]],
                ["root", "ping", "pong", "leaf"],
            )

            # Default --check passes if under ceilings; --fail-on-cycle fails.
            ok_default, _ = S.check_ceilings({"cycles": rep}, None, fail_on_cycle=False)
            self.assertTrue(ok_default)
            ok_strict, viols = S.check_ceilings({"cycles": rep}, None, fail_on_cycle=True)
            self.assertFalse(ok_strict)
            self.assertTrue(any("cycle" in v for v in viols))

            # Un-allowlisted cycles fail when an allowlist is enforced; matching ones pass.
            ok_allow_fail, viols_a = S.check_ceilings({"cycles": rep}, None, allowed_cycles=S.ALLOWED_CYCLES)
            self.assertFalse(ok_allow_fail)
            self.assertTrue(any("un-allowlisted" in v for v in viols_a))
            custom_allow = frozenset({
                ("cycles", ("ping", "pong")),
                ("cycles", ("self_rec",)),
            })
            ok_allow_pass, viols_b = S.check_ceilings({"cycles": rep}, None, allowed_cycles=custom_allow)
            self.assertTrue(ok_allow_pass, f"unexpected violations: {viols_b}")

    def test_stwux_dynamic_stack_and_indirect_calls(self):
        funcs = [
            {"name": "dyn_alloca", "insns": [
                insn_stwu_r1(32),
                insn_stwux_r1(rb=0),
                insn_blr(),
            ]},
            {"name": "indirect_hub", "insns": [
                insn_stwu_r1(48),
                insn_bctrl(),
                insn_bctrl(),
                insn_blrl(),
                insn_addi_r1(48),
                insn_bctr(),
            ]},
        ]
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "dyn.elf")
            with open(p, "wb") as f:
                f.write(build_ppc_elf(funcs))
            mod = S.parse_ppc_elf(p, "dyn")
            rep = S.analyze_module_graph(mod)

            self.assertEqual(len(rep["dynamic_stack"]), 1)
            self.assertEqual(rep["dynamic_stack"][0]["symbol"], "dyn_alloca")
            self.assertEqual(rep["indirect_calls"]["counts"], {"bctrl": 2, "blrl": 1, "bctr": 1})
            self.assertEqual(rep["indirect_calls"]["total"], 4)

            # CLI --check must fail on stwux, --allow-stwux must pass.
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc_fail = S.main(["--elf", p, "--check"])
            self.assertEqual(rc_fail, 1)
            self.assertIn("stwux", buf.getvalue())

            buf2 = io.StringIO()
            with redirect_stdout(buf2):
                rc_ok = S.main(["--elf", p, "--check", "--allow-stwux"])
            self.assertEqual(rc_ok, 0)

    def test_ceiling_failures_and_json_cli(self):
        elf_bytes = build_ppc_elf([
            {"name": "top", "insns": [insn_stwu_r1(200), insn_bl(16 - 4), insn_addi_r1(200), insn_blr()]},
            {"name": "bot", "insns": [insn_stwu_r1(300), insn_addi_r1(300), insn_blr()]},
        ])
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "ceil.elf")
            with open(p, "wb") as f:
                f.write(elf_bytes)

            # Per-function ceiling failure (300 > 256).
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = S.main(["--elf", p, "--check", "--func-limit", "ceil=256", "--json"])
            self.assertEqual(rc, 1)
            data = json.loads(buf.getvalue())
            self.assertFalse(data["check"]["passed"])
            self.assertTrue(any("max local stack frame" in v for v in data["check"]["violations"]))

            # Cumulative ceiling failure (500 > 400).
            buf2 = io.StringIO()
            with redirect_stdout(buf2):
                rc2 = S.main(["--elf", p, "--check", "--func-limit", "ceil=512", "--cum-limit", "ceil=400", "--json"])
            self.assertEqual(rc2, 1)
            data2 = json.loads(buf2.getvalue())
            self.assertTrue(any("cumulative" in v for v in data2["check"]["violations"]))

            # Passing ceiling check (func <= 512, cum <= 512).
            buf3 = io.StringIO()
            with redirect_stdout(buf3):
                rc3 = S.main(["--elf", p, "--check", "--func-limit", "ceil=512", "--cum-limit", "ceil=512", "--json"])
            self.assertEqual(rc3, 0)

    def test_cross_module_stub_main_extra_and_extrahooks(self):
        # Synthesize stub -> main -> extra -> main 3-hop chain + indexed helper hook.
        stub_elf = build_ppc_elf([
            {"name": "tmPreservingCall", "insns": [insn_stwu_r1(144), insn_bctrl(), insn_addi_r1(144), insn_blr()]},
            {"name": "tmRenderHookBody", "insns": [insn_stwu_r1(32), insn_bctrl(), insn_addi_r1(32), insn_blr()]},
        ])
        # main:
        #   0x00: onRender__Q22tm4mainFUl (48 B) -> bl extraDiDraw
        #   0x10: extraDiDraw (0 B) -> loads s_hooks__Q22tm4main into r5, lwz r12, 0(r5), bctr
        #   0x24: callVoid__Q22tm4mainFUl (0 B) -> loads s_hooks into r4, lwzx r12, r4, r3, bctr
        #   0x38: extraAlter (0 B) -> li r3, 4; b callVoid__Q22tm4mainFUl
        #   0x40: mainLeaf (128 B) -> exported via exports.lst!
        main_elf = build_ppc_elf(
            [
                {"name": "onRender__Q22tm4mainFUl", "insns": [
                    insn_stwu_r1(48),  # 0x00
                    insn_bl(0),        # 0x04 -> extraDiDraw
                    insn_addi_r1(48),  # 0x08
                    insn_blr(),        # 0x0C
                ]},
                {"name": "extraDiDraw", "insns": [
                    insn_lis(5, 0),    # 0x10 rel HA s_hooks
                    insn_lwz(5, 5, 0), # 0x14 rel LO s_hooks
                    insn_lwz(12, 5, 0),# 0x18 slot 0
                    insn_bctr(),       # 0x1C
                    insn_blr(),        # 0x20
                ]},
                {"name": "callVoid__Q22tm4mainFUl", "insns": [
                    insn_lis(4, 0),    # 0x24 rel HA s_hooks
                    insn_lwz(4, 4, 0), # 0x28 rel LO s_hooks
                    insn_lwzx(12, 4, 3), # 0x2C lwzx r12, r4, r3
                    insn_bctr(),       # 0x30
                    insn_blr(),        # 0x34
                ]},
                {"name": "extraAlter", "insns": [
                    insn_li(3, 4),     # 0x38 slot 4
                    insn_b(0),         # 0x3C -> callVoid
                ]},
                {"name": "mainLeaf", "insns": [
                    insn_stwu_r1(128), # 0x40
                    insn_addi_r1(128), # 0x44
                    insn_blr(),        # 0x48
                ]},
            ],
            bss_size=4,
            extra_syms=[
                {"name": "s_hooks__Q22tm4main", "section": ".bss", "value": 0, "size": 4, "bind": 0, "type": 1},
            ],
            text_relocs=[
                (0x04, S.R_PPC_REL24, "extraDiDraw", 0),
                (0x10, S.R_PPC_ADDR16_HA, "s_hooks__Q22tm4main", 0),
                (0x14, S.R_PPC_ADDR16_LO, "s_hooks__Q22tm4main", 0),
                (0x24, S.R_PPC_ADDR16_HA, "s_hooks__Q22tm4main", 0),
                (0x28, S.R_PPC_ADDR16_LO, "s_hooks__Q22tm4main", 0),
                (0x3C, S.R_PPC_REL24, "callVoid__Q22tm4mainFUl", 0),
            ],
        )
        # extra:
        #   0x00: diDraw (256 B) -> bl mainLeaf (UNDEF, resolved via exports.lst!)
        #   0x10: alter (64 B)
        #   .rodata: kHooks__Q22tm5extra (8 bytes: slot 0 -> diDraw, slot 4 -> alter)
        extra_elf = build_ppc_elf(
            [
                {"name": "diDraw", "insns": [
                    insn_stwu_r1(256), # 0x00
                    insn_bl(0),        # 0x04 -> mainLeaf (external)
                    insn_addi_r1(256), # 0x08
                    insn_blr(),        # 0x0C
                ]},
                {"name": "alter", "insns": [
                    insn_stwu_r1(64),  # 0x10
                    insn_addi_r1(64),  # 0x14
                    insn_blr(),        # 0x18
                ]},
            ],
            rodata=b"\x00" * 8,
            extra_syms=[
                {"name": "kHooks__Q22tm5extra", "section": ".rodata", "value": 0, "size": 8, "bind": 0, "type": 1},
            ],
            text_relocs=[
                (0x04, S.R_PPC_REL24, "mainLeaf", 0),
            ],
            rodata_relocs=[
                (0x00, S.R_PPC_ADDR32, "diDraw", 0),
                (0x04, S.R_PPC_ADDR32, "alter", 0),
            ],
        )

        with tempfile.TemporaryDirectory() as td:
            for sub, fn, payload in [
                ("stub", "TrainingModeStub.elf", stub_elf),
                ("main", "TrainingModeMain.elf", main_elf),
                ("extra", "TrainingModeExtra.elf", extra_elf),
            ]:
                os.makedirs(os.path.join(td, sub), exist_ok=True)
                with open(os.path.join(td, sub, fn), "wb") as f:
                    f.write(payload)
            with open(os.path.join(td, "main", "exports.lst"), "w", encoding="utf-8") as f:
                f.write("21582,1,00000040:mainLeaf\n")

            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = S.main(["--build-dir", td, "--check", "--cross-limit", "700", "--json"])
            self.assertEqual(rc, 0)
            out = json.loads(buf.getvalue())
            cm = out["cross_module"]
            self.assertEqual(cm["edge_summary"]["extra_to_main"], 1)
            self.assertEqual(cm["edge_summary"]["main_to_extra"], 2)
            self.assertEqual(cm["edge_summary"]["main_to_extra_slots"], 2)
            self.assertEqual(cm["preserving_call_frame"], 144)
            # 32 (tmRenderHookBody) + 48 (onRender) + 0 (extraDiDraw) + 256 (diDraw) + 128 (mainLeaf) = 464 B.
            self.assertEqual(cm["max_cumulative"]["bytes"], 464)
            self.assertEqual(cm["max_cumulative"]["max_with_preserving_call"], 464 + 144)
            chain = [(c["module"], c["symbol"]) for c in cm["max_cumulative"]["chain"]]
            self.assertEqual(
                chain,
                [
                    ("stub", "tmRenderHookBody"),
                    ("main", "onRender__Q22tm4mainFUl"),
                    ("main", "extraDiDraw"),
                    ("extra", "diDraw"),
                    ("main", "mainLeaf"),
                ],
            )

            # Tight cross-limit fails cleanly (608 > 500).
            buf_fail = io.StringIO()
            with redirect_stdout(buf_fail):
                rc_fail = S.main(["--build-dir", td, "--check", "--cross-limit", "500"])
            self.assertEqual(rc_fail, 1)

    def test_cross_module_slot2_mutual_exclusion(self):
        # Verify Slot-2 modules (extra_lab, extra_scen) are never combined in
        # the same cross-module call chain even when both hook into main.
        def insn_stw(rs, ra, disp=0):
            return (36 << 26) | ((rs & 0x1F) << 21) | ((ra & 0x1F) << 16) | (disp & 0xFFFF)

        main_elf = build_ppc_elf(
            [
                {"name": "entryMain", "insns": [
                    insn_stwu_r1(32),    # 0x00
                    insn_bl(0),          # 0x04 -> callSlot12
                    insn_addi_r1(32),    # 0x08
                    insn_blr(),          # 0x0C
                ]},
                {"name": "callSlot12", "insns": [
                    insn_lis(5, 0),      # 0x10 HA s_hooks
                    insn_lwz(5, 5, 0),   # 0x14 LO s_hooks
                    insn_lwz(12, 5, 12), # 0x18 slot 12
                    insn_bctr(),         # 0x1C
                    insn_blr(),          # 0x20
                ]},
                {"name": "mainHub", "insns": [
                    insn_stwu_r1(64),    # 0x24
                    insn_bl(0),          # 0x28 -> callSlot16
                    insn_addi_r1(64),    # 0x2C
                    insn_blr(),          # 0x30
                ]},
                {"name": "callSlot16", "insns": [
                    insn_lis(5, 0),      # 0x34 HA s_hooks
                    insn_lwz(5, 5, 0),   # 0x38 LO s_hooks
                    insn_lwz(12, 5, 16), # 0x3C slot 16
                    insn_bctr(),         # 0x40
                    insn_blr(),          # 0x44
                ]},
            ],
            bss_size=4,
            extra_syms=[
                {"name": "s_hooks__Q22tm4main", "section": ".bss", "value": 0, "size": 4, "bind": 0, "type": 1},
            ],
            text_relocs=[
                (0x04, S.R_PPC_REL24, "callSlot12", 0),
                (0x10, S.R_PPC_ADDR16_HA, "s_hooks__Q22tm4main", 0),
                (0x14, S.R_PPC_ADDR16_LO, "s_hooks__Q22tm4main", 0),
                (0x28, S.R_PPC_REL24, "callSlot16", 0),
                (0x34, S.R_PPC_ADDR16_HA, "s_hooks__Q22tm4main", 0),
                (0x38, S.R_PPC_ADDR16_LO, "s_hooks__Q22tm4main", 0),
            ],
        )
        # extra: registerExtra2 copies bridge+12 -> hooks+12 and bridge+16 -> hooks+16.
        extra_elf = build_ppc_elf(
            [
                {"name": "registerExtra2__Q22tm5extraFPCQ32tm5extra12Extra2Bridge", "insns": [
                    insn_lwz(4, 3, 12),  # 0x00
                    insn_stw(4, 5, 12),  # 0x04
                    insn_lwz(4, 3, 16),  # 0x08
                    insn_stw(4, 5, 16),  # 0x0C
                    insn_blr(),          # 0x10
                ]},
                {"name": "stubFn", "insns": [insn_blr()]},
            ],
            rodata=b"\x00" * 20,
            extra_syms=[
                {"name": "kHooks__Q22tm5extra", "section": ".rodata", "value": 0, "size": 20, "bind": 0, "type": 1},
            ],
            rodata_relocs=[
                (0x00, S.R_PPC_ADDR32, "stubFn", 0),
            ],
        )
        # extra_lab: heavy slot12 (240 B) -> mainHub, light slot16 (48 B).
        # extra_scen: light slot12 (48 B) -> mainHub, heavy slot16 (240 B).
        # Valid max in either resident config: 32 + 240 + 64 + 48 = 384 B (NOT 32 + 240 + 64 + 240 = 576 B!).
        extra_lab_elf = build_ppc_elf(
            [
                {"name": "labEntry", "insns": [insn_stwu_r1(240), insn_bl(0), insn_addi_r1(240), insn_blr()]},
                {"name": "labLeaf", "insns": [insn_stwu_r1(48), insn_addi_r1(48), insn_blr()]},
            ],
            rodata=b"\x00" * 20,
            extra_syms=[{"name": "kBridge", "section": ".rodata", "value": 0, "size": 20, "bind": 0, "type": 1}],
            text_relocs=[(0x04, S.R_PPC_REL24, "mainHub", 0)],
            rodata_relocs=[
                (0x0C, S.R_PPC_ADDR32, "labEntry", 0),
                (0x10, S.R_PPC_ADDR32, "labLeaf", 0),
            ],
        )
        extra_scen_elf = build_ppc_elf(
            [
                {"name": "scenEntry", "insns": [insn_stwu_r1(48), insn_bl(0), insn_addi_r1(48), insn_blr()]},
                {"name": "scenLeaf", "insns": [insn_stwu_r1(240), insn_addi_r1(240), insn_blr()]},
            ],
            rodata=b"\x00" * 20,
            extra_syms=[{"name": "kBridge", "section": ".rodata", "value": 0, "size": 20, "bind": 0, "type": 1}],
            text_relocs=[(0x04, S.R_PPC_REL24, "mainHub", 0)],
            rodata_relocs=[
                (0x0C, S.R_PPC_ADDR32, "scenEntry", 0),
                (0x10, S.R_PPC_ADDR32, "scenLeaf", 0),
            ],
        )

        with tempfile.TemporaryDirectory() as td:
            for sub, fn, payload in [
                ("main", "TrainingModeMain.elf", main_elf),
                ("extra", "TrainingModeExtra.elf", extra_elf),
                ("extra_lab", "TrainingModeExtraLab.elf", extra_lab_elf),
                ("extra_scen", "TrainingModeExtraScen.elf", extra_scen_elf),
            ]:
                os.makedirs(os.path.join(td, sub), exist_ok=True)
                with open(os.path.join(td, sub, fn), "wb") as f:
                    f.write(payload)
            with open(os.path.join(td, "main", "exports.lst"), "w", encoding="utf-8") as f:
                f.write("21582,1,00000024:mainHub\n")

            mods = {
                "main": S.parse_ppc_elf(os.path.join(td, "main", "TrainingModeMain.elf"), "main"),
                "extra": S.parse_ppc_elf(os.path.join(td, "extra", "TrainingModeExtra.elf"), "extra"),
                "extra_lab": S.parse_ppc_elf(os.path.join(td, "extra_lab", "TrainingModeExtraLab.elf"), "extra_lab"),
                "extra_scen": S.parse_ppc_elf(os.path.join(td, "extra_scen", "TrainingModeExtraScen.elf"), "extra_scen"),
            }
            cm = S.analyze_cross_module(mods, os.path.join(td, "main", "exports.lst"), top_n=5)
            self.assertEqual(cm["max_cumulative"]["bytes"], 384)
            slot2_in_chain = {c["module"] for c in cm["max_cumulative"]["chain"] if c["module"].startswith("extra_")}
            self.assertLessEqual(len(slot2_in_chain), 1)

    def test_invalid_elf_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            p_le = os.path.join(td, "le.elf")
            with open(p_le, "wb") as f:
                f.write(build_ppc_elf([{"name": "f", "insns": [insn_blr()]}], little_endian=True))
            with self.assertRaises(S.ELFError):
                S.parse_ppc_elf(p_le)

            p_bad = os.path.join(td, "bad.elf")
            with open(p_bad, "wb") as f:
                f.write(b"NOT_AN_ELF_FILE")
            with self.assertRaises(S.ELFError):
                S.parse_ppc_elf(p_bad)


# ---------------------------------------------------------------------------
# Tests for scripts/elf_profile.py
# ---------------------------------------------------------------------------

class TestElfProfileAndDiff(unittest.TestCase):
    def _write_synthetic_build(self, root_dir, v2=False):
        # Build main ELF + .o files + exports.lst + packed TrainingMode.rel.
        os.makedirs(os.path.join(root_dir, "main", "main"), exist_ok=True)
        os.makedirs(os.path.join(root_dir, "extra", "extra"), exist_ok=True)
        os.makedirs(os.path.join(root_dir, "stub", "stub"), exist_ok=True)

        # In v2: grow_fn grows +64 B (16 insns), shrink_fn shrinks -32 B (8 insns),
        # removed_fn (-16 B) disappears, added_fn (+48 B) appears; rodata grows +16 B.
        grow_len = (16 + 16) if v2 else 16
        shrink_len = (12 - 8) if v2 else 12

        a_funcs = [{"name": "grow_fn", "insns": [insn_nop()] * (grow_len - 1) + [insn_blr()]}]
        if v2:
            a_funcs.append({"name": "added_fn", "insns": [insn_nop()] * 11 + [insn_blr()]})
        b_funcs = [{"name": "shrink_fn", "insns": [insn_nop()] * (shrink_len - 1) + [insn_blr()]}]
        if not v2:
            b_funcs.append({"name": "removed_fn", "insns": [insn_nop()] * 3 + [insn_blr()]})

        ro_a = b"A" * (32 if v2 else 16)
        ro_b = b"B" * 24

        a_o = build_ppc_elf(a_funcs, rodata=ro_a, data_sec=b"\x01\x02\x03\x04", bss_size=8)
        b_o = build_ppc_elf(b_funcs, rodata=ro_b, data_sec=b"\x05\x06\x07\x08", bss_size=12)
        with open(os.path.join(root_dir, "main", "main", "a.o"), "wb") as f:
            f.write(a_o)
        with open(os.path.join(root_dir, "main", "main", "b.o"), "wb") as f:
            f.write(b_o)
        if v2:
            c_o = build_ppc_elf([{"name": "extra_obj_fn", "insns": [insn_nop(), insn_blr()]}], bss_size=4)
            with open(os.path.join(root_dir, "main", "main", "c.o"), "wb") as f:
                f.write(c_o)

        # Linked main ELF combines a_funcs + b_funcs (simulating link-time strip of c.o or folding).
        linked_funcs = a_funcs + b_funcs
        main_elf = build_ppc_elf(
            linked_funcs,
            rodata=ro_a + ro_b,
            data_sec=b"\x01\x02\x03\x04\x05\x06\x07\x08",
            bss_size=20,
            extra_syms=[
                {"name": "g_table", "section": ".rodata", "value": 0, "size": len(ro_a), "bind": 1, "type": 1},
            ],
        )
        with open(os.path.join(root_dir, "main", "TrainingModeMain.elf"), "wb") as f:
            f.write(main_elf)
        with open(os.path.join(root_dir, "main", "exports.lst"), "w", encoding="utf-8") as f:
            f.write("21582,1,00000000:grow_fn\n")
            f.write("21582,1,00000100:helper_main\n")

        # Synthetic packed TrainingMode.rel with TMPK v2 trailer and extra far-call trampolines.
        stub_rel = build_synthetic_rel(21581, struct.pack(">4I", insn_nop(), insn_nop(), insn_nop(), insn_blr()), b"\x00" * 16, 0x20, [(0, [])])
        match_rel = build_synthetic_rel(21582, b"\x60\x00\x00\x00" * (32 if v2 else 24), b"\x00" * 16, 0x40, [(0, [])])
        if not v2:
            stub_specs = [
                (21582, 1, 0x00000000),  # main: grow_fn
                (0, 0, 0x80005554),      # DOL
                (27, 1, 0x00002000),     # sora_melee
            ]
            call_sites = [(0, True), (0, True), (1, True), (1, False), (2, True)]  # 5 sites (4 bl, 1 b)
        else:
            stub_specs = [
                (21582, 1, 0x00000000),  # main: grow_fn
                (21582, 1, 0x00000100),  # main: helper_main (ADDED stub!)
                (0, 0, 0x80005554),      # DOL
                (27, 1, 0x00002000),     # sora_melee
            ]
            call_sites = [(0, True), (0, True), (1, True), (1, False), (2, True), (3, True), (3, True)]  # 7 sites
        extra_rel = build_extra_rel_with_trampolines(stub_specs, call_sites)
        packed = build_packed_tmpk(stub_rel, [
            (0x4D544348, 21582, match_rel),
            (0x58545241, 21584, extra_rel),
        ])
        with open(os.path.join(root_dir, "TrainingMode.rel"), "wb") as f:
            f.write(packed)

    def test_profile_sections_objects_trampolines_and_diff(self):
        with tempfile.TemporaryDirectory() as td:
            v1_dir = os.path.join(td, "v1")
            v2_dir = os.path.join(td, "v2")
            base_json = os.path.join(td, "baseline.json")
            self._write_synthetic_build(v1_dir, v2=False)
            self._write_synthetic_build(v2_dir, v2=True)

            # 1. Profile v1 and save JSON snapshot.
            buf1 = io.StringIO()
            with redirect_stdout(buf1):
                rc1 = P.main(["--build-dir", v1_dir, "--top", "10", "--save-json", base_json])
            self.assertEqual(rc1, 0)
            self.assertTrue(os.path.isfile(base_json))
            with open(base_json, encoding="utf-8") as f:
                p1 = json.load(f)

            # Verify v1 ELF sections, .o attribution, and packed REL far-call trampolines.
            m1 = p1["modules"]["main"]
            self.assertEqual(m1["object_count"], 2)
            self.assertEqual(m1["sections"][".text"], (16 + 12 + 4) * 4)
            self.assertEqual(m1["symbols"][".text:grow_fn"]["object"], "main/a.o")
            self.assertEqual(m1["symbols"][".text:shrink_fn"]["object"], "main/b.o")

            pr1 = p1["packed_rel"]
            self.assertEqual(pr1["trailer_version"], 2)
            self.assertTrue(pr1["modules"]["extra"]["checksum_ok"])
            self.assertEqual(pr1["modules"]["extra"]["ext_rel24"], 0)
            fc1 = pr1["far_calls"]
            self.assertEqual(fc1["stub_count"], 3)
            self.assertEqual(fc1["stub_bytes"], 48)
            self.assertEqual(fc1["site_count"], 5)
            self.assertEqual(fc1["bl_sites"], 4)
            self.assertEqual(fc1["b_sites"], 1)
            self.assertEqual(set(fc1["by_target"].keys()), {"main", "DOL", "sora_melee"})
            stub_syms1 = {s["symbol"] for s in fc1["stubs"]}
            self.assertIn("grow_fn", stub_syms1)

            # 2. Diff v2 against baseline v1 (JSON + human text).
            buf_diff_json = io.StringIO()
            with redirect_stdout(buf_diff_json):
                rc2 = P.main(["--build-dir", v2_dir, "--diff", base_json, "--top", "10", "--json"])
            self.assertEqual(rc2, 0)
            d = json.loads(buf_diff_json.getvalue())

            # Far-call trampoline deltas: +1 stub (+16 B), +2 sites, helper_main added.
            self.assertEqual(d["far_calls"]["stub_count"]["delta"], 1)
            self.assertEqual(d["far_calls"]["stub_bytes"]["delta"], 16)
            self.assertEqual(d["far_calls"]["site_count"]["delta"], 2)
            self.assertEqual(d["far_calls"]["by_target"]["main"]["stubs"]["delta"], 1)
            self.assertIn("helper_main", d["far_calls"]["added_stubs"])
            self.assertEqual(d["far_calls"]["removed_stubs"], [])

            # Main section deltas: .text = +64 (grow) + 48 (added) - 32 (shrink) - 16 (removed) = +64 B; .rodata = +16 B.
            dm = d["modules"]["main"]
            self.assertEqual(dm["sections"][".text"]["delta"], 64)
            self.assertEqual(dm["sections"][".rodata"]["delta"], 16)
            self.assertEqual(dm["sections"]["total_alloc"]["delta"], 80)

            # .o deltas: main/a.o grew (+64 + 48 + 16 = +128 B), main/c.o added (+12 B), main/b.o shrank (-48 B).
            og = {x["object"]: x["delta"] for x in dm["objects"]["top_growing"]}
            oshr = {x["object"]: x["delta"] for x in dm["objects"]["top_shrinking"]}
            self.assertEqual(og["main/a.o"], 128)
            self.assertEqual(og["main/c.o"], 12)
            self.assertEqual(oshr["main/b.o"], -48)

            # Symbol deltas: grow_fn (+64), added_fn (+48), g_table (+16), shrink_fn (-32), removed_fn (-16).
            sg = {x["name"]: (x["delta"], x["status"]) for x in dm["symbols"]["top_growing"]}
            sshr = {x["name"]: (x["delta"], x["status"]) for x in dm["symbols"]["top_shrinking"]}
            self.assertEqual(sg["grow_fn"], (64, "changed"))
            self.assertEqual(sg["added_fn"], (48, "added"))
            self.assertEqual(sg["g_table"], (16, "changed"))
            self.assertEqual(sshr["shrink_fn"], (-32, "changed"))
            self.assertEqual(sshr["removed_fn"], (-16, "removed"))

            # Verify human-readable diff report renders cleanly in pure ASCII.
            buf_text = io.StringIO()
            with redirect_stdout(buf_text):
                rc3 = P.main(["--build-dir", v2_dir, "--diff", base_json, "--top", "10"])
            self.assertEqual(rc3, 0)
            txt = buf_text.getvalue()
            self.assertIn("grow_fn", txt)
            self.assertIn("shrink_fn", txt)
            self.assertIn("helper_main", txt)
            txt.encode("ascii")

    def test_profile_ignores_stale_unlinked_objects_via_map(self):
        """Orphaned .o files left in build/<mod>/ must be ignored when a sibling .map exists."""
        with tempfile.TemporaryDirectory() as td:
            v1_dir = os.path.join(td, "v1")
            self._write_synthetic_build(v1_dir, v2=False)

            # Drop a stale unlinked .o file that also defines grow_fn (larger) and ghost_fn.
            stale_o = build_ppc_elf([
                {"name": "grow_fn", "insns": [insn_nop()] * 32},
                {"name": "ghost_fn", "insns": [insn_nop()] * 16},
            ])
            with open(os.path.join(v1_dir, "main", "stale_orphan.o"), "wb") as f:
                f.write(stale_o)

            # Write a sibling MWLD .map referencing only a.o and b.o.
            map_text = (
                "Link map of TrainingModeMain\n"
                "  00000000 000040 00000000 4 grow_fn\ta.o\n"
                "  00000040 000030 00000040 4 shrink_fn\tb.o\n"
            )
            with open(os.path.join(v1_dir, "main", "TrainingModeMain.map"), "w", encoding="utf-8") as f:
                f.write(map_text)

            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = P.main(["--build-dir", v1_dir, "--json"])
            self.assertEqual(rc, 0)
            prof = json.loads(buf.getvalue())
            m = prof["modules"]["main"]
            self.assertEqual(m["object_count"], 2)
            self.assertNotIn("main/stale_orphan.o", m["objects"])
            self.assertEqual(m["symbols"][".text:grow_fn"]["object"], "main/a.o")


# ---------------------------------------------------------------------------
# Smoke Tests Against Real build/ Artifacts (Skipped If Not Built)
# ---------------------------------------------------------------------------

class TestRealBuildSmoke(unittest.TestCase):
    def setUp(self):
        self.build_dir = os.path.join(ROOT, "build")
        self.expected_elfs = [
            os.path.join(self.build_dir, rel) for _, rel in S.DEFAULT_MODULES
        ]
        self.packed_rel = os.path.join(self.build_dir, "TrainingMode.rel")

    def test_real_build_ppc_stack_smoke(self):
        if not all(os.path.isfile(p) for p in self.expected_elfs):
            self.skipTest("built ELFs not present under build/")

        buf = io.StringIO()
        with redirect_stdout(buf):
            rc = S.main(["--build-dir", self.build_dir, "--check", "--top", "5", "--json"])
        self.assertEqual(rc, 0, "real build/ ELFs must pass default stack ceilings")
        payload = json.loads(buf.getvalue())

        self.assertEqual(
            set(payload["modules"].keys()),
            {"stub", "main", "menu", "extra", "extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char"},
        )
        for mod, rep in payload["modules"].items():
            self.assertGreater(rep["function_count"], 20, mod)
            self.assertEqual(rep["dynamic_stack"], [], f"{mod} should have zero stwux r1")

        cm = payload["cross_module"]
        self.assertIsNotNone(cm)
        self.assertGreater(cm["edge_summary"]["extra_to_main"], 100)
        self.assertGreaterEqual(cm["edge_summary"]["main_to_extra_slots"], 50)
        self.assertEqual(cm["preserving_call_frame"], 144)

        entries = {ep["entry"]: ep for ep in cm["entry_points"]}
        for required in ("tmRenderHookBody", "onSystemPads", "onGamePads", "onFighterInput", "onSceneStart", "onSceneExit"):
            self.assertIn(required, entries)
            self.assertGreater(entries[required]["bytes"], 0)
            self.assertLessEqual(entries[required]["total_hook_bytes"], S.DEFAULT_CROSS_LIMIT)

    def test_real_build_elf_profile_smoke_and_self_diff(self):
        if not (all(os.path.isfile(p) for p in self.expected_elfs) and os.path.isfile(self.packed_rel)):
            self.skipTest("built ELFs and TrainingMode.rel not present under build/")

        with tempfile.TemporaryDirectory() as td:
            snap = os.path.join(td, "snap.json")
            buf1 = io.StringIO()
            with redirect_stdout(buf1):
                rc1 = P.main(["--build-dir", self.build_dir, "--top", "10", "--save-json", snap])
            self.assertEqual(rc1, 0)
            buf1.getvalue().encode("ascii")

            with open(snap, encoding="utf-8") as f:
                prof = json.load(f)
            self.assertEqual(
                set(prof["modules"].keys()),
                {"stub", "main", "menu", "extra", "extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char"},
            )
            fc = prof["packed_rel"]["far_calls"]
            self.assertIsNotNone(fc)
            self.assertEqual(fc["ext_rel24"], 0)
            self.assertGreater(fc["stub_count"], 100)
            self.assertEqual(fc["stub_bytes"], fc["stub_count"] * 12 + 16)
            for bucket in ("main", "DOL", "sora_melee"):
                self.assertIn(bucket, fc["by_target"])
                self.assertGreater(fc["by_target"][bucket]["stubs"], 0)

            # Self-diff must report exact zero deltas everywhere.
            buf2 = io.StringIO()
            with redirect_stdout(buf2):
                rc2 = P.main(["--build-dir", self.build_dir, "--diff", snap, "--json"])
            self.assertEqual(rc2, 0)
            diff = json.loads(buf2.getvalue())
            self.assertEqual(diff["packed_rel"]["file_bytes"]["delta"], 0)
            self.assertEqual(diff["far_calls"]["stub_count"]["delta"], 0)
            for mod, md in diff["modules"].items():
                self.assertEqual(md["sections"]["total_alloc"]["delta"], 0, mod)
                self.assertEqual(md["objects"]["changed_count"], 0, mod)
                self.assertEqual(md["symbols"]["changed_count"], 0, mod)

    def test_verify_release_elf_telemetry_scrub_detects_mangled_syms_and_lis_addi_ori(self):
        import verify_release as VR

        def insn_ori(ra, rs, imm):
            return (24 << 26) | ((rs & 0x1F) << 21) | ((ra & 0x1F) << 16) | (imm & 0xFFFF)

        def insn_addi(rd, ra, imm):
            return (14 << 26) | ((rd & 0x1F) << 21) | ((ra & 0x1F) << 16) | (imm & 0xFFFF)

        elf_bytes = build_ppc_elf(
            functions=[
                {
                    "name": "emit_magics",
                    "insns": [
                        insn_lis(3, 0x544D),
                        insn_addi(0, 3, 0x5350),  # TMSP via MWCC lis+addi
                        insn_lis(4, 0x544D),
                        insn_ori(4, 4, 0x4252),   # TMBR via lis+ori
                        insn_blr(),
                    ],
                },
            ],
            rodata=struct.pack(">I", 0x544D414C),  # TMAL in .rodata
            extra_syms=[
                {"name": "g_probe__Q22tm9savestate", "section": ".data", "value": 0, "size": 4},
                {"name": "g_trackerTrace__Q22tm4game", "section": ".data", "value": 4, "size": 1},
            ],
            data_sec=b"\x00" * 8,
        )
        with tempfile.TemporaryDirectory() as td:
            elf_path = os.path.join(td, "Synthetic.elf")
            with open(elf_path, "wb") as f:
                f.write(elf_bytes)
            leaks = VR._scan_elf_telemetry_leaks(elf_path)
            joined = " | ".join(leaks)
            self.assertIn("sym(g_probe__Q22tm9savestate)", joined)
            self.assertIn("sym(g_trackerTrace__Q22tm4game)", joined)
            self.assertIn("lis/addi(TMSP)", joined)
            self.assertIn("lis/ori(TMBR)", joined)
            self.assertIn(".rodata(TMAL)", joined)

        # Clean ELF with TMRB (0x544D5242) followed by clobbered r3 + SDBR (0x53444252)
        # must report 0 leaks (must NOT pair old lis r3, 0x544D with later addi r0, r3, 0x4252).
        clean_bytes = build_ppc_elf(
            functions=[{
                "name": "clean_fn",
                "insns": [
                    insn_lis(3, 0x544D),
                    insn_addi(0, 3, 0x5242),  # TMRB (not a debug probe)
                    insn_lis(3, 0x5344),      # clobbers r3
                    insn_addi(0, 3, 0x4252),  # SDBR (not TMBR!)
                    insn_blr(),
                ],
            }]
        )
        # Verify callee-saved r31 survives bl (LK=1), nop does not clear r0,
        # and li r3, simm (addi r3, 0, simm) does not falsely pair with lis r0.
        bl_leak_bytes = build_ppc_elf(
            functions=[{
                "name": "callee_saved_bl",
                "insns": [
                    insn_lis(31, 0x544D),
                    insn_bl(8),
                    insn_addi(3, 31, 0x4954),  # TMIT across bl
                    insn_blr(),
                ],
            }, {
                "name": "nop_r0_leak",
                "insns": [
                    insn_lis(0, 0x544D),
                    0x60000000,                # nop (ori r0, r0, 0)
                    (24 << 26) | (0 << 21) | (0 << 16) | 0x4954,  # ori r0, r0, 0x4954 -> TMIT
                    insn_blr(),
                ],
            }, {
                "name": "li_not_r0",
                "insns": [
                    insn_lis(0, 0x544D),
                    insn_addi(3, 0, 0x4954),   # li r3, 0x4954 (ignores r0!)
                    insn_blr(),
                ],
            }]
        )
        with tempfile.TemporaryDirectory() as td:
            elf_path = os.path.join(td, "Clean.elf")
            with open(elf_path, "wb") as f:
                f.write(clean_bytes)
            self.assertEqual(VR._scan_elf_telemetry_leaks(elf_path), [])

            bl_path = os.path.join(td, "BlLeak.elf")
            with open(bl_path, "wb") as f:
                f.write(bl_leak_bytes)
            leaks = VR._scan_elf_telemetry_leaks(bl_path)
            self.assertEqual(leaks, ["BlLeak.elf:lis/addi(TMIT)", "BlLeak.elf:lis/ori(TMIT)"])

        # Confirm all 28 debug probe magics are registered and live TELEMETRY=1 build passes selftest when present.
        self.assertGreaterEqual(len(VR.RELEASE_PROBE_MAGICS), 28)
        if all(os.path.isfile(p) for p in self.expected_elfs):
            ok, row = VR.check_telemetry_scrub_selftest()
            self.assertTrue(ok, row)

    def test_check_network_heap_guard_catches_raw_alloc(self):
        import check_guardrails as CG

        with tempfile.TemporaryDirectory() as td:
            bad_alloc = os.path.join(td, "bad_alloc.cpp")
            with open(bad_alloc, "w", encoding="utf-8") as f:
                f.write("void* p = gfHeapManager::alloc(Heaps::Network, 64);\n")
            bad_get = os.path.join(td, "bad_get.cpp")
            with open(bad_get, "w", encoding="utf-8") as f:
                f.write("gfMemoryPool* pool = gfHeapManager::getHeap(Heaps::Network);\n")
            good = os.path.join(td, "good.cpp")
            with open(good, "w", encoding="utf-8") as f:
                f.write("void* p = game::allocNetworkReserve(64, game::kCostumeReserve, true);\n")

            errs = []
            CG.check_network_heap_guard(errs, src_root=td)
            joined = " | ".join(errs)
            self.assertIn("bad_alloc.cpp:1", joined)
            self.assertIn("bad_get.cpp:1", joined)
            self.assertNotIn("good.cpp", joined)

    def test_speed_mask_and_dead_text_rule_guards(self):
        import check_guardrails as CG
        import text_rules as TR
        import text_scan as TS

        with tempfile.TemporaryDirectory() as td:
            bad_spd = os.path.join(td, "bad_spd.cpp")
            with open(bad_spd, "w", encoding="utf-8") as f:
                f.write(
                    "Vec2f a = k->getSumSpeed(0);\n"
                    "Vec2f b = k->getSumSpeed(soKineticEnergy::AttributeFlag());\n"
                    "Vec2f c = k->getSumSpeed(soKineticEnergy::AttributeFlag(0x0));\n"
                    "Vec3f d = k->getSumSpeed3f(soKineticEnergy::ATTRIBUTE_MASK_NONE);\n"
                    "/* k->getSumSpeed(0); */\n"
                    "Vec2f w = k->getSumSpeed(soKineticEnergy::ATTRIBUTE_MASK_ALL);\n"
                )
            spd_errs = []
            CG.check_get_sum_speed_mask(spd_errs, src_root=td)
            self.assertEqual(len(spd_errs), 4, spd_errs)
            self.assertIn("bad_spd.cpp:1", spd_errs[0])
            self.assertIn("bad_spd.cpp:2", spd_errs[1])
            self.assertIn("bad_spd.cpp:3", spd_errs[2])
            self.assertIn("bad_spd.cpp:4", spd_errs[3])

        # Dead FILE_RULES matcher must be flagged as a problem by text_rules.apply_rules.
        src = TS.scan("extra/fake.cpp", 'void bar() { draw("Hello"); }\n')
        c = TR.Collector({"extra/fake.cpp": src})
        TR.apply_rules(c, src, [
            TR._fit_rule(lambda l: l.func == "renamedFunc", 10.0, 100.0),
            TR._fit_rule(lambda l: l.func == "bar", 10.0, 100.0),
        ])
        self.assertTrue(any("matched 0 literals" in p[1] for p in c.problems), c.problems)

    def test_menu_test_sync_catches_row_drift(self):
        import check_guardrails as CG

        # Live workspace must pass cleanly.
        live_errs = []
        CG.check_menu_test_sync(live_errs)
        self.assertEqual(live_errs, [])

        # Synthetic drifted tree must flag Boot Menu, Quick Setup, General Lab, and OSD row drift.
        with tempfile.TemporaryDirectory() as td:
            def w(rel, body):
                full = os.path.join(td, rel)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, "w", encoding="utf-8") as f:
                    f.write(body)

            w("src/menu/mode_select.cpp", (
                "static const u8 kAllModesIndices[] = { kIdxLab, kIdxReplays, kIdxLedgedash, "
                "kIdxCharTraining, kIdxQuickSetup, kIdxSavedSetups, kIdxCredits };\n"
                "static const u8 kScenariosIndices[] = { kIdxComboLab, kIdxTechchase, kIdxCrouchCancel };\n"
                "static const u8 kTechArcadeIndices[] = { kIdxLCancel, kIdxWavedash, kIdxLedgedash, "
                "kIdxPowershield, kIdxFloatDjc, kIdxFootstool, kIdxItemTraining, kIdxCharTraining, kIdxBreakTargets };\n"
            ))
            w("src/menu/quick_setup.cpp", (
                'static const QuickRow kMainRows[] = {\n'
                '    TM_QROW("OSD Preset", 0, 0, 0, 0, 0, 0, NULL),\n'
                '    TM_QROW("All OSDs", 0, 0, 0, 0, 0, 0, NULL)\n'
                '};\n'
            ))
            w("src/main/ui/pages/general.cpp", (
                'static const Option kRows[] = {\n'
                '    TM_INT("P1 Damage", a, 0, 1, 0, "", NULL),\n'
                '    TM_ROW(0, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Credits", NULL, NULL, NULL)\n'
                '};\n'
            ))
            w("src/main/ui/pages/osd_menu.cpp", (
                'static Option kIndivRows[] = {\n'
                '    TM_TOGGLE("Wavedash", a, 0, NULL),\n'
                '    TM_INT("L-Cancel", b, 0, 1, 0, "%d", NULL),\n'
                '    TM_TOGGLE("Act OoS", c, 0, NULL)\n'
                '};\n'
            ))
            w("scripts/drill_tests.py", (
                "ALL_MODES_REPLAYS = 1\nALL_MODES_LEDGEDASH = 2\nALL_MODES_CHAR_TRAINING = 3\n"
                "ALL_MODES_QUICK_SETUP = 4\nALL_MODES_SAVED_SETUPS = 5\nALL_MODES_CREDITS = 99\n"
                "ALL_MODES_LAST_ROW = 6\nSCENARIOS_TECHCHASE = 1\nSCENARIOS_LAST_ROW = 2\n"
                "TECH_ARCADE_LCANCEL = 0\nTECH_ARCADE_WAVEDASH = 1\nTECH_ARCADE_LEDGEDASH = 2\n"
                "TECH_ARCADE_POWERSHIELD = 3\nTECH_ARCADE_FLOAT_DJC = 4\nTECH_ARCADE_FOOTSTOOL = 5\n"
                "TECH_ARCADE_ITEM_TRAINING = 6\nTECH_ARCADE_CHAR_TRAINING = 7\nTECH_ARCADE_BTT = 7\n"
                "TECH_ARCADE_LAST_ROW = 8\nQUICK_SETUP_ALL_OSDS = 5\n"
            ))
            w("scripts/lab_tests.py", "GEN_RAIL_ROWS, GEN_TABS_ROWS = 9, 2\n")
            w("scripts/storage_tests.py", "OSD_WAVEDASH, OSD_LCANCEL, OSD_ACT_OOS = 0, 1, 9\n")

            drift_errs = []
            CG.check_menu_test_sync(drift_errs, root_dir=td)
            joined = " | ".join(drift_errs)
            for needle in ("ALL_MODES_CREDITS", "TECH_ARCADE_BTT", "QUICK_SETUP_ALL_OSDS",
                           "GEN_RAIL_ROWS", "OSD_ACT_OOS"):
                self.assertIn(needle, joined, drift_errs)

        # Synthetic TM_NIGHTLY-gated Boot Menu must verify both stable and nightly constants.
        with tempfile.TemporaryDirectory() as td:
            def w2(rel, body):
                full = os.path.join(td, rel)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, "w", encoding="utf-8") as f:
                    f.write(body)

            w2("src/menu/mode_select.cpp", (
                "static const u8 kAllModesIndices[] = { kIdxLab, kIdxReplays, kIdxLedgedash,\n"
                "#if defined(TM_NIGHTLY) && TM_NIGHTLY\n"
                "    kIdxCharTraining,\n"
                "#endif\n"
                "    kIdxQuickSetup, kIdxSavedSetups, kIdxCredits };\n"
                "static const u8 kScenariosIndices[] = { kIdxComboLab, kIdxTechchase, kIdxCrouchCancel };\n"
                "static const u8 kTechArcadeIndices[] = { kIdxLCancel, kIdxWavedash, kIdxLedgedash,\n"
                "    kIdxPowershield, kIdxFloatDjc, kIdxFootstool, kIdxItemTraining,\n"
                "#if defined(TM_NIGHTLY) && TM_NIGHTLY\n"
                "    kIdxCharTraining,\n"
                "#endif\n"
                "    kIdxBreakTargets };\n"
            ))
            w2("src/menu/quick_setup.cpp", (
                'static const QuickRow kMainRows[] = {\n'
                '    TM_QROW("OSD Preset", 0, 0, 0, 0, 0, 0, NULL),\n'
                '    TM_QROW("All OSDs", 0, 0, 0, 0, 0, 0, NULL)\n'
                '};\n'
            ))
            w2("src/main/ui/pages/general.cpp", (
                'static const Option kRows[] = {\n'
                '    TM_INT("P1 Damage", a, 0, 1, 0, "", NULL),\n'
                '    TM_ROW(0, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Credits", NULL, NULL, NULL)\n'
                '};\n'
            ))
            w2("src/main/ui/pages/osd_menu.cpp", (
                'static Option kIndivRows[] = {\n'
                '    TM_TOGGLE("Wavedash", a, 0, NULL),\n'
                '    TM_INT("L-Cancel", b, 0, 1, 0, "%d", NULL),\n'
                '    TM_TOGGLE("Act OoS", c, 0, NULL)\n'
                '};\n'
            ))
            w2("scripts/drill_tests.py", (
                "ALL_MODES_REPLAYS = 1\nALL_MODES_LEDGEDASH = 2\nALL_MODES_CHAR_TRAINING = 3\n"
                "ALL_MODES_QUICK_SETUP_STABLE = 3\nALL_MODES_SAVED_SETUPS_STABLE = 4\n"
                "ALL_MODES_CREDITS_STABLE = 99\nALL_MODES_LAST_ROW_STABLE = 5\n"
                "ALL_MODES_QUICK_SETUP_NIGHTLY = 4\nALL_MODES_SAVED_SETUPS_NIGHTLY = 5\n"
                "ALL_MODES_CREDITS_NIGHTLY = 6\nALL_MODES_LAST_ROW_NIGHTLY = 6\n"
                "SCENARIOS_TECHCHASE = 1\nSCENARIOS_LAST_ROW = 2\n"
                "TECH_ARCADE_LCANCEL = 0\nTECH_ARCADE_WAVEDASH = 1\nTECH_ARCADE_LEDGEDASH = 2\n"
                "TECH_ARCADE_POWERSHIELD = 3\nTECH_ARCADE_FLOAT_DJC = 4\nTECH_ARCADE_FOOTSTOOL = 5\n"
                "TECH_ARCADE_ITEM_TRAINING = 6\nTECH_ARCADE_CHAR_TRAINING = 7\n"
                "TECH_ARCADE_BTT_STABLE = 7\nTECH_ARCADE_LAST_ROW_STABLE = 7\n"
                "TECH_ARCADE_BTT_NIGHTLY = 99\nTECH_ARCADE_LAST_ROW_NIGHTLY = 8\n"
                "QUICK_SETUP_ALL_OSDS = 1\n"
            ))
            w2("scripts/lab_tests.py", "GEN_RAIL_ROWS, GEN_TABS_ROWS = 1, 2\n")
            w2("scripts/storage_tests.py", "OSD_WAVEDASH, OSD_LCANCEL, OSD_ACT_OOS = 0, 1, 2\n")

            ng_errs = []
            CG.check_menu_test_sync(ng_errs, root_dir=td)
            ng_joined = " | ".join(ng_errs)
            self.assertIn("ALL_MODES_CREDITS_STABLE", ng_joined, ng_errs)
            self.assertIn("TECH_ARCADE_BTT_NIGHTLY", ng_joined, ng_errs)
            self.assertEqual(len(ng_errs), 2, ng_errs)

    def test_cycle_frame_limit_catches_heavy_recursion(self):
        # Mutual recursion A(256) <-> B(320) = 576 B/iter must FAIL default 512 B/iter limit
        # and PASS when cycle_frame_limit >= 576 B.
        elf_bytes = build_ppc_elf(
            functions=[
                {"name": "recA", "insns": [insn_stwu_r1(256), insn_bl(12), insn_addi_r1(256), insn_blr()]},
                {"name": "recB", "insns": [insn_stwu_r1(320), insn_bl(-20), insn_addi_r1(320), insn_blr()]},
            ]
        )
        with tempfile.TemporaryDirectory() as td:
            elf_path = os.path.join(td, "HeavyRec.elf")
            with open(elf_path, "wb") as f:
                f.write(elf_bytes)
            mod = S.parse_ppc_elf(elf_path, module_name="heavy")
            rep = S.analyze_module_graph(mod)
            self.assertEqual(len(rep["cycles"]), 1)
            ok_fail, viols = S.check_ceilings({"heavy": rep}, None, cycle_frame_limit=512)
            self.assertFalse(ok_fail)
            self.assertTrue(any("576 B/iter" in v for v in viols), viols)
            ok_pass, viols2 = S.check_ceilings({"heavy": rep}, None, cycle_frame_limit=576)
            self.assertTrue(ok_pass, viols2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
