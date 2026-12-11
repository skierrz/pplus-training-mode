#!/usr/bin/env python3
"""Binary/module size, .o/symbol attribution, and extra far-call trampoline profiler.

Pure Python stdlib profiler for Project+ Training Mode Mod Wii PowerPC builds:
  - Parses build/{stub,main,menu,extra}/*.elf and every .o under each module dir.
  - Attributes linked symbols back to their source .o files and measures link-time
    code-merging / stripping savings vs raw .o section sums.
  - Decodes packed build/TrainingMode.rel (stub header, TMPK v2 trailer, FNV-1a
    checksums, per-module loaded footprints, load temp buffer, and extra 16 B
    far-call trampoline stubs targeting main, DOL, and sora_melee).
  - Supports --build-dir, --top N, --save-json <path>, --diff <baseline.json>,
    and --json.
"""
import argparse
import json
import os
import re
import struct
import sys

sys.dont_write_bytecode = True

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ELF32 big-endian PowerPC constants.
ELF_MAGIC = b"\x7fELF"
ELFCLASS32 = 1
ELFDATA2MSB = 2
EM_PPC = 20

SHT_SYMTAB = 2
SHT_NOBITS = 8
SHF_ALLOC = 0x2

STT_NOTYPE = 0
STT_OBJECT = 1
STT_FUNC = 2
STT_SECTION = 3
STT_FILE = 4

STB_NAMES = {0: "LOCAL", 1: "GLOBAL", 2: "WEAK"}
STT_NAMES = {0: "NOTYPE", 1: "OBJECT", 2: "FUNC"}

SHN_UNDEF = 0
SHN_LORESERVE = 0xFF00

KEPT_SECTIONS = (".init", ".text", ".ctors", ".dtors", ".rodata", ".data", ".bss")

# Packed TMPK v2 & REL v3 constants (mirrors scripts/pack-rel.py).
TRAILER_MAGIC = 0x544D504B  # "TMPK"
TRAILER_VERSION = 2
TRAILER_SIZE = 0x20
ENTRY_STRUCT = struct.Struct(">8I")
REL_HEADER = struct.Struct(">12I4B6I")  # OSModuleHeader, 0x4C bytes
KIND_NAMES = {
    0x4D544348: "match",        # "MTCH"
    0x4D454E55: "menu",         # "MENU"
    0x58545241: "extra",        # "XTRA"
    0x52504C59: "extra_replay", # "RPLY"
    0x584C4142: "extra_lab",    # "XLAB"
    0x5853434E: "extra_scen",   # "XSCN"
    0x5844524C: "extra_drills", # "XDRL"
    0x58434852: "extra_char",   # "XCHR"
}

R_PPC_ADDR32 = 1
R_PPC_ADDR16_LO = 4
R_PPC_ADDR16_HI = 5
R_PPC_ADDR16_HA = 6
R_PPC_REL24 = 10
R_DOLPHIN_NOP = 201
R_DOLPHIN_SECTION = 202
R_DOLPHIN_END = 203

STUB_BYTES = 16
STUB_TEMPLATE = struct.pack(">4I", 0x3D800000, 0x618C0000, 0x7D8903A6, 0x4E800420)
GOT_DISP_BYTES = 16
GOT_DISP_TEMPLATE = struct.pack(">4I", 0x3D8C0000, 0x818C0000, 0x7D8903A6, 0x4E800420)
GOT_STUB_BYTES = 8
GOT_ENTRY_BYTES = 4
GOT_PER_STUB_BYTES = GOT_STUB_BYTES + GOT_ENTRY_BYTES

DEFAULT_MODULES = (
    ("stub", "TrainingModeStub.elf"),
    ("main", "TrainingModeMain.elf"),
    ("menu", "TrainingModeMenu.elf"),
    ("extra", "TrainingModeExtra.elf"),
    ("extra_replay", "TrainingModeExtraReplay.elf"),
    ("extra_lab", "TrainingModeExtraLab.elf"),
    ("extra_scen", "TrainingModeExtraScen.elf"),
    ("extra_drills", "TrainingModeExtraDrills.elf"),
    ("extra_char", "TrainingModeExtraChar.elf"),
)


class ProfileError(Exception):
    """Raised on malformed ELF or packed REL input."""


def _align(n, a=32):
    return (n + a - 1) & ~(a - 1)


def _s26(word):
    raw = word & 0x03FFFFFC
    return raw - 0x04000000 if (raw & 0x02000000) else raw


def _fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def _cstr(data, offset):
    if offset < 0 or offset >= len(data):
        return ""
    end = data.find(b"\x00", offset)
    if end < 0:
        end = len(data)
    return data[offset:end].decode("ascii", "replace")


def demangle_mwcc(name):
    """Best-effort short readable form for MWCC C++ mangled symbol names."""
    if "__" not in name or name.startswith("__"):
        return name
    idx = name.find("__")
    base = name[:idx]
    rest = name[idx + 2:]
    if not rest:
        return name
    parts = []
    pos = 0
    if rest.startswith("Q") and len(rest) >= 2 and rest[1].isdigit():
        count = int(rest[1])
        pos = 2
        for _ in range(count):
            m = re.match(r"(\d+)", rest[pos:])
            if not m:
                return name
            n = int(m.group(1))
            pos += len(m.group(1))
            if pos + n > len(rest):
                return name
            seg = rest[pos:pos + n]
            if seg.startswith("@unnamed@"):
                seg = "(anon:" + seg[len("@unnamed@"):].rstrip("@") + ")"
            parts.append(seg)
            pos += n
    elif rest[0].isdigit():
        m = re.match(r"(\d+)", rest)
        if m:
            n = int(m.group(1))
            pos = len(m.group(1))
            if pos + n <= len(rest):
                parts.append(rest[pos:pos + n])
                pos += n
    if parts:
        return "::".join(parts) + "::" + base
    if rest.startswith("F") or rest.startswith("CF"):
        return base
    return name


def _canonical_section(name):
    for k in KEPT_SECTIONS:
        if name == k or name.startswith(k + "."):
            return k
    return None


def parse_elf_profile(path, collect_symbols=True):
    """Parse a 32-bit big-endian PPC ELF (.elf or .o) for section sizes and symbols."""
    with open(path, "rb") as f:
        data = f.read()

    if len(data) < 52 or data[:4] != ELF_MAGIC:
        raise ProfileError(f"{path}: not an ELF file")
    if data[4] != ELFCLASS32 or data[5] != ELFDATA2MSB:
        raise ProfileError(f"{path}: expected 32-bit big-endian ELF")
    _e_type, e_machine = struct.unpack_from(">HH", data, 16)
    if e_machine != EM_PPC:
        raise ProfileError(f"{path}: expected EM_PPC (20), got machine={e_machine}")

    e_shoff = struct.unpack_from(">I", data, 32)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 46)
    if e_shoff == 0 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise ProfileError(f"{path}: missing section header table")

    raw_secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        if off + 40 > len(data):
            raise ProfileError(f"{path}: truncated section header {i}")
        raw_secs.append(struct.unpack_from(">10I", data, off))

    shstr_off = raw_secs[e_shstrndx][4]
    sec_names = [_cstr(data, shstr_off + sh[0]) for sh in raw_secs]

    sec_sizes = {k: 0 for k in KEPT_SECTIONS}
    sec_canon = {}
    for i, sh in enumerate(raw_secs):
        canon = _canonical_section(sec_names[i])
        sec_canon[i] = canon
        if canon is not None:
            sec_sizes[canon] += sh[5]
    sec_sizes["total_alloc"] = sum(sec_sizes[k] for k in KEPT_SECTIONS)

    symbols = {}
    defined_names = set()
    if collect_symbols:
        sym_sh = None
        for sh in raw_secs:
            if sh[1] == SHT_SYMTAB:
                sym_sh = sh
                break
        if sym_sh is not None and sym_sh[9] >= 16 and sym_sh[6] < e_shnum:
            str_off = raw_secs[sym_sh[6]][4]
            raw_entries = []
            pair_counts = {}
            for off in range(sym_sh[4], sym_sh[4] + sym_sh[5], sym_sh[9]):
                st_name, st_value, st_size, st_info, _st_other, st_shndx = struct.unpack_from(">3I2BH", data, off)
                stype = st_info & 0xF
                bind = st_info >> 4
                if st_shndx == SHN_UNDEF or st_shndx >= SHN_LORESERVE:
                    continue
                if stype in (STT_SECTION, STT_FILE):
                    continue
                canon = sec_canon.get(st_shndx)
                if canon is None:
                    continue
                nm = _cstr(data, str_off + st_name)
                if not nm:
                    continue
                defined_names.add(nm)
                if st_size == 0:
                    continue
                pair = (canon, nm)
                pair_counts[pair] = pair_counts.get(pair, 0) + 1
                raw_entries.append((canon, nm, st_value, st_size, stype, bind))

            for canon, nm, st_value, st_size, stype, bind in raw_entries:
                if pair_counts[(canon, nm)] > 1:
                    key = f"{canon}:{nm}@0x{st_value:x}"
                else:
                    key = f"{canon}:{nm}"
                symbols[key] = {
                    "name": nm,
                    "display_name": demangle_mwcc(nm),
                    "section": canon,
                    "addr": st_value,
                    "size": st_size,
                    "type": STT_NAMES.get(stype, str(stype)),
                    "bind": STB_NAMES.get(bind, str(bind)),
                    "object": "",
                }

    return {
        "file_bytes": len(data),
        "sections": sec_sizes,
        "symbols": symbols,
        "defined_names": defined_names,
    }


def parse_symbol_lists(paths):
    """Parse elf2rel symbol lists (`ID,SEC,OFF:name` and `ADDR:name`) into reverse lookup."""
    lookup = {}  # (mod_id, sec, off_or_addr) -> name
    for path in paths:
        if not path or not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8", errors="replace") as f:
            for raw in f:
                line = raw.strip()
                if not line or line.startswith("//") or ":" not in line:
                    continue
                lhs, sym = line.split(":", 1)
                sym = sym.strip()
                if not sym:
                    continue
                if "," in lhs:
                    parts = [p.strip() for p in lhs.split(",")]
                    if len(parts) == 3:
                        try:
                            key = (int(parts[0], 0), int(parts[1], 0), int(parts[2], 16))
                            lookup.setdefault(key, sym)
                        except ValueError:
                            continue
                else:
                    try:
                        addr = int(lhs.strip(), 16)
                        lookup.setdefault((0, 0, addr), sym)
                    except ValueError:
                        continue
    return lookup


def _parse_rel_header(data, what):
    if len(data) < REL_HEADER.size:
        raise ProfileError(f"{what}: too small for REL v3 header ({len(data)} B)")
    fields = (
        "id", "next", "prev", "num_sections", "section_info", "name_offset", "name_size",
        "version", "bss_size", "rel_offset", "imp_offset", "imp_size", "prolog_section",
        "epilog_section", "unresolved_section", "bss_section", "prolog", "epilog",
        "unresolved", "align", "bss_align", "fix_size",
    )
    h = dict(zip(fields, REL_HEADER.unpack_from(data, 0)))
    if h["version"] != 3:
        raise ProfileError(f"{what}: REL version {h['version']}, expected 3")
    secs = []
    for i in range(h["num_sections"]):
        secs.append(struct.unpack_from(">2I", data, h["section_info"] + 8 * i))
    h["sections"] = secs
    return h


def _decode_rel_relocs(data, at):
    out = []
    cur_sec, cur_off = 0, 0
    while at + 8 <= len(data):
        delta, rtype, sec, addend = struct.unpack_from(">HBBI", data, at)
        at += 8
        if rtype == R_DOLPHIN_END:
            return out
        if rtype == R_DOLPHIN_SECTION:
            cur_sec, cur_off = sec, 0
            continue
        cur_off += delta
        if rtype == R_DOLPHIN_NOP:
            continue
        out.append((cur_sec, cur_off, rtype, sec, addend))
    return out


def _target_bucket(mod_id, match_id):
    if mod_id == 0:
        return "DOL"
    if mod_id == 27:
        return "sora_melee"
    if mod_id == match_id:
        return "main"
    return f"mod_{mod_id}"


def _analyze_far_call_trampolines(rel_bytes, h, match_id, symbol_lookup):
    """Detect far-call trampoline stubs (GOT-indexed or legacy 16-byte) in a packed REL slice's .text section."""
    if h["num_sections"] <= 1:
        return None
    t_raw, t_size = h["sections"][1]
    if (t_raw & 1) == 0 or (t_raw & ~1) == 0:
        return None
    t_off = t_raw & ~1

    imps = [
        struct.unpack_from(">2I", rel_bytes, h["imp_offset"] + i)
        for i in range(0, h["imp_size"], 8)
    ]

    ext_rel24 = 0
    stub_entries = {}  # stub_off -> dict
    per_stub_bytes = STUB_BYTES
    disp_overhead = 0
    island_base_override = None

    # Check for GOT-indexed dispatcher relocated by self-import R_PPC_ADDR16_HA + R_PPC_ADDR16_LO.
    got_disp_off = None
    got_table_off = None
    for mid, r_off in imps:
        if mid != h["id"]:
            continue
        recs = _decode_rel_relocs(rel_bytes, r_off)
        ha_map = {cur_off: (tsec, addend) for cur_sec, cur_off, rt, tsec, addend in recs if cur_sec == 1 and rt == R_PPC_ADDR16_HA}
        lo_map = {cur_off: (tsec, addend) for cur_sec, cur_off, rt, tsec, addend in recs if cur_sec == 1 and rt == R_PPC_ADDR16_LO}
        for ha_off, (tsec, addend) in sorted(ha_map.items()):
            cand = ha_off - 2
            if cand >= 0 and (cand & 3) == 0 and cand + GOT_DISP_BYTES <= t_size and tsec == 1:
                if lo_map.get(ha_off + 4) == (1, addend) and rel_bytes[t_off + cand:t_off + cand + GOT_DISP_BYTES] == GOT_DISP_TEMPLATE:
                    got_disp_off = cand
                    got_table_off = addend
                    break

    if got_disp_off is not None and got_table_off is not None and got_table_off >= got_disp_off + GOT_DISP_BYTES:
        per_stub_bytes = GOT_PER_STUB_BYTES
        disp_overhead = GOT_DISP_BYTES
        island_base_override = got_disp_off
        stubs_base = got_disp_off + GOT_DISP_BYTES
        for mid, r_off in imps:
            if mid == h["id"]:
                continue
            recs = _decode_rel_relocs(rel_bytes, r_off)
            bucket = _target_bucket(mid, match_id)
            for cur_sec, cur_off, rtype, target_sec, addend in recs:
                if rtype == R_PPC_REL24:
                    ext_rel24 += 1
                elif cur_sec == 1 and rtype == R_PPC_ADDR32 and cur_off >= got_table_off and ((cur_off - got_table_off) & 3) == 0:
                    stub_idx = (cur_off - got_table_off) // GOT_ENTRY_BYTES
                    stub_off = stubs_base + stub_idx * GOT_STUB_BYTES
                    if stub_off + GOT_STUB_BYTES > got_table_off:
                        continue
                    w0, w1 = struct.unpack_from(">2I", rel_bytes, t_off + stub_off)
                    if w0 != (0x39800000 | (stub_idx * GOT_ENTRY_BYTES)):
                        continue
                    if (w1 >> 26) != 18 or (w1 & 3) != 0 or (stub_off + 4 + _s26(w1)) != got_disp_off:
                        continue
                    sym = symbol_lookup.get((mid, target_sec, addend), "") if symbol_lookup else ""
                    if not sym:
                        sym = f"DOL:0x{addend:08x}" if mid == 0 else f"{bucket}:sec{target_sec}+0x{addend:x}"
                    stub_entries[stub_off] = {
                        "stub_offset": stub_off,
                        "target_module": bucket,
                        "target_mod_id": mid,
                        "target_sec": target_sec,
                        "target_addend": addend,
                        "symbol": sym,
                        "display_name": demangle_mwcc(sym),
                        "sites": 0,
                        "bl_sites": 0,
                        "b_sites": 0,
                    }
    else:
        for mid, r_off in imps:
            if mid == h["id"]:
                continue
            recs = _decode_rel_relocs(rel_bytes, r_off)
            hi_map = {}
            lo_map = {}
            for cur_sec, cur_off, rtype, target_sec, addend in recs:
                if rtype == R_PPC_REL24:
                    ext_rel24 += 1
                elif cur_sec == 1 and rtype == R_PPC_ADDR16_HI:
                    hi_map[cur_off] = (target_sec, addend)
                elif cur_sec == 1 and rtype == R_PPC_ADDR16_LO:
                    lo_map[cur_off] = (target_sec, addend)

            bucket = _target_bucket(mid, match_id)
            for hi_off, (target_sec, addend) in sorted(hi_map.items()):
                stub_off = hi_off - 2
                if stub_off < 0 or (stub_off & 3) != 0 or stub_off + STUB_BYTES > t_size:
                    continue
                if lo_map.get(hi_off + 4) != (target_sec, addend):
                    continue
                if rel_bytes[t_off + stub_off:t_off + stub_off + STUB_BYTES] != STUB_TEMPLATE:
                    continue
                sym = symbol_lookup.get((mid, target_sec, addend), "") if symbol_lookup else ""
                if not sym:
                    if mid == 0:
                        sym = f"DOL:0x{addend:08x}"
                    else:
                        sym = f"{bucket}:sec{target_sec}+0x{addend:x}"
                stub_entries[stub_off] = {
                    "stub_offset": stub_off,
                    "target_module": bucket,
                    "target_mod_id": mid,
                    "target_sec": target_sec,
                    "target_addend": addend,
                    "symbol": sym,
                    "display_name": demangle_mwcc(sym),
                    "sites": 0,
                    "bl_sites": 0,
                    "b_sites": 0,
                }

    island_base = island_base_override if (stub_entries and island_base_override is not None) else (min(stub_entries.keys()) if stub_entries else t_size)
    if stub_entries:
        for pc in range(0, island_base, 4):
            (w,) = struct.unpack_from(">I", rel_bytes, t_off + pc)
            if (w >> 26) == 18 and (w & 2) == 0:
                target = pc + _s26(w)
                st = stub_entries.get(target)
                if st is not None:
                    st["sites"] += 1
                    if w & 1:
                        st["bl_sites"] += 1
                    else:
                        st["b_sites"] += 1

    by_target = {}
    for st in stub_entries.values():
        b = by_target.setdefault(st["target_module"], {
            "stubs": 0,
            "bytes": 0,
            "sites": 0,
            "bl_sites": 0,
            "b_sites": 0,
        })
        b["stubs"] += 1
        b["bytes"] += per_stub_bytes
        b["sites"] += st["sites"]
        b["bl_sites"] += st["bl_sites"]
        b["b_sites"] += st["b_sites"]

    stubs_sorted = sorted(
        stub_entries.values(),
        key=lambda x: (-x["sites"], x["target_module"], x["symbol"]),
    )
    return {
        "stub_count": len(stub_entries),
        "stub_bytes": (len(stub_entries) * per_stub_bytes + disp_overhead) if stub_entries else 0,
        "site_count": sum(s["sites"] for s in stub_entries.values()),
        "bl_sites": sum(s["bl_sites"] for s in stub_entries.values()),
        "b_sites": sum(s["b_sites"] for s in stub_entries.values()),
        "ext_rel24": ext_rel24,
        "island_offset": island_base,
        "text_size": t_size,
        "by_target": by_target,
        "stubs": stubs_sorted,
    }


def profile_packed_rel(rel_path, symbol_lookup=None):
    """Decode packed TrainingMode.rel (stub, TMPK v2 trailer, modules, far-call stubs)."""
    with open(rel_path, "rb") as f:
        pkg = f.read()
    if len(pkg) < REL_HEADER.size + TRAILER_SIZE:
        raise ProfileError(f"{rel_path}: file too small ({len(pkg)} B)")

    sh = _parse_rel_header(pkg, f"{rel_path} (stub)")
    magic, ver, n_entries, table_off = struct.unpack_from(">4I", pkg, len(pkg) - TRAILER_SIZE)
    if magic != TRAILER_MAGIC or ver != TRAILER_VERSION:
        raise ProfileError(
            f"{rel_path}: invalid TMPK trailer (magic=0x{magic:08x}, version={ver})"
        )
    if table_off + n_entries * ENTRY_STRUCT.size > len(pkg) - TRAILER_SIZE:
        raise ProfileError(f"{rel_path}: TMPK table extends past trailer")

    # First pass to discover match module ID (default 21582).
    raw_entries = []
    match_id = 21582
    for i in range(n_entries):
        mid, tag, off, sz, csum = ENTRY_STRUCT.unpack_from(pkg, table_off + i * ENTRY_STRUCT.size)[:5]
        kind = KIND_NAMES.get(tag, struct.pack(">I", tag).decode("ascii", "replace"))
        if kind == "match":
            match_id = mid
        raw_entries.append((mid, tag, kind, off, sz, csum))

    stub_end = raw_entries[0][3] if raw_entries else (len(pkg) - TRAILER_SIZE)
    stub_fc = _analyze_far_call_trampolines(pkg[:stub_end], sh, match_id, symbol_lookup)
    packed_modules = {}
    packed_modules["stub"] = {
        "id": sh["id"],
        "kind": "stub",
        "fix_size": sh["fix_size"],
        "bss_size": sh["bss_size"],
        "loaded_bytes": _align(sh["fix_size"]) + _align(sh["bss_size"]),
        "padded_size": stub_end,
        "checksum_ok": True,
        "ext_rel24": stub_fc["ext_rel24"] if stub_fc is not None else 0,
    }

    max_temp = 0
    max_temp_kind = ""
    far_calls = None

    for mid, tag, kind, off, sz, csum in raw_entries:
        rel_slice = pkg[off:off + sz]
        h = _parse_rel_header(rel_slice, f"{rel_path} ({kind})")
        checksum_ok = (_fnv1a(rel_slice) == csum)
        loaded = _align(h["fix_size"]) + _align(h["bss_size"])
        fc = _analyze_far_call_trampolines(rel_slice, h, match_id, symbol_lookup)
        ext_rel24 = fc["ext_rel24"] if fc is not None else 0
        tail_size = (sz - (h["fix_size"] & ~31)) if h["fix_size"] < sz else 0
        if tail_size > max_temp:
            max_temp = tail_size
            max_temp_kind = kind
        packed_modules[kind] = {
            "id": mid,
            "kind": kind,
            "offset": off,
            "fix_size": h["fix_size"],
            "bss_size": h["bss_size"],
            "loaded_bytes": loaded,
            "padded_size": sz,
            "checksum": f"0x{csum:08x}",
            "checksum_ok": checksum_ok,
            "ext_rel24": ext_rel24,
        }
        if kind == "extra" and fc is not None:
            far_calls = fc

    return {
        "path": rel_path,
        "file_bytes": len(pkg),
        "trailer_version": ver,
        "entry_count": n_entries,
        "table_offset": table_off,
        "temp_buffer_bytes": max_temp,
        "temp_buffer_kind": max_temp_kind,
        "modules": packed_modules,
        "far_calls": far_calls,
    }


def _find_module_elf(mod_dir, default_name):
    cand = os.path.join(mod_dir, default_name)
    if os.path.isfile(cand):
        return cand
    if os.path.isdir(mod_dir):
        elfs = sorted(fn for fn in os.listdir(mod_dir) if fn.endswith(".elf"))
        if len(elfs) == 1:
            return os.path.join(mod_dir, elfs[0])
    return None


def _linked_objects_from_map(elf_path, mod_dir):
    """Return the exact set of relative .o paths linked into `elf_path` by
    parsing its sibling MWLD `.map` file, or None if no `.map` exists."""
    map_path = os.path.splitext(elf_path)[0] + ".map"
    if not os.path.isfile(map_path):
        return None
    mod_abs = os.path.normcase(os.path.abspath(mod_dir))
    linked_rel = set()
    linked_basenames = set()
    try:
        with open(map_path, encoding="utf-8", errors="ignore") as f:
            for line in f:
                s = line.strip()
                if s.startswith("Code folded in file:"):
                    raw_p = s.split(":", 1)[1].strip()
                    if raw_p.endswith(".o"):
                        norm_p = os.path.normcase(os.path.abspath(raw_p))
                        if norm_p.startswith(mod_abs + os.sep):
                            rel = os.path.relpath(os.path.abspath(raw_p), os.path.abspath(mod_dir)).replace("\\", "/")
                            linked_rel.add(rel)
                        else:
                            linked_basenames.add(os.path.basename(raw_p))
                elif "\t" in line:
                    tail = line.rsplit("\t", 1)[1].strip()
                    if tail.endswith(".o") and " " not in tail:
                        linked_basenames.add(os.path.basename(tail))
    except OSError:
        return None
    if not linked_rel and not linked_basenames:
        return None
    return linked_rel, linked_basenames


def _profile_module_dir(mod_name, mod_dir, elf_path):
    elf_prof = parse_elf_profile(elf_path, collect_symbols=True)

    # Walk .o files under mod_dir, filtering to the exact linked set from the
    # sibling `.map` file when available so stale orphaned .o files are ignored.
    map_filter = _linked_objects_from_map(elf_path, mod_dir)
    objects = {}
    sym_to_objs = {}  # symbol name -> sorted list of rel_o paths
    o_sec_sums = {k: 0 for k in KEPT_SECTIONS}
    o_sec_sums["total_alloc"] = 0

    for dirpath, _, filenames in os.walk(mod_dir):
        for fn in sorted(filenames):
            if not fn.endswith(".o"):
                continue
            full = os.path.join(dirpath, fn)
            rel_o = os.path.relpath(full, mod_dir).replace("\\", "/")
            if map_filter is not None:
                linked_rel, linked_basenames = map_filter
                if rel_o not in linked_rel:
                    has_rel_for_fn = any(r == fn or r.endswith("/" + fn) for r in linked_rel)
                    if has_rel_for_fn or fn not in linked_basenames:
                        continue
            oprof = parse_elf_profile(full, collect_symbols=True)
            objects[rel_o] = {
                "file_bytes": oprof["file_bytes"],
                "sections": oprof["sections"],
                "symbol_count": len(oprof["symbols"]),
            }
            for k in KEPT_SECTIONS:
                o_sec_sums[k] += oprof["sections"][k]
            o_sec_sums["total_alloc"] += oprof["sections"]["total_alloc"]
            for nm in oprof["defined_names"]:
                sym_to_objs.setdefault(nm, []).append(rel_o)

    # Attribute linked ELF symbols back to their .o file(s).
    for sym in elf_prof["symbols"].values():
        owners = sorted(set(sym_to_objs.get(sym["name"], ())))
        if len(owners) == 1:
            sym["object"] = owners[0]
        elif len(owners) > 1:
            sym["object"] = f"{owners[0]} (+{len(owners) - 1})"
        else:
            sym["object"] = ""

    link_delta = {
        k: elf_prof["sections"][k] - o_sec_sums[k]
        for k in list(KEPT_SECTIONS) + ["total_alloc"]
    }

    return {
        "module": mod_name,
        "elf_path": elf_path,
        "file_bytes": elf_prof["file_bytes"],
        "sections": elf_prof["sections"],
        "object_count": len(objects),
        "object_section_sums": o_sec_sums,
        "link_delta_bytes": link_delta,
        "objects": dict(sorted(objects.items())),
        "symbols": elf_prof["symbols"],
    }


def _has_any_profile_artifact(bdir):
    if os.path.isfile(os.path.join(bdir, "TrainingMode.rel")):
        return True
    for mod_name, elf_name in DEFAULT_MODULES:
        if _find_module_elf(os.path.join(bdir, mod_name), elf_name) is not None:
            return True
    return False


def _resolve_build_dir(build_dir, explicit=False):
    if os.path.isdir(build_dir) and (explicit or _has_any_profile_artifact(build_dir)):
        return build_dir
    alt = os.path.join(ROOT, build_dir)
    if os.path.isdir(alt):
        return alt
    return build_dir


def profile_build(build_dir, rel_path=None, repo_root=None, module_filter=None):
    """Profile all modules, .o files, symbols, and packed TrainingMode.rel in build_dir."""
    root = repo_root or ROOT
    sym_files = [
        os.path.join(build_dir, "main", "exports.lst"),
        os.path.join(root, "lib", "BrawlHeaders", "RSBE01.lst"),
        os.path.join(root, "link", "EXTRA.lst"),
    ]
    symbol_lookup = parse_symbol_lists(sym_files)

    wanted = set(module_filter) if module_filter else None
    modules = {}
    for mod_name, default_elf in DEFAULT_MODULES:
        if wanted is not None and mod_name not in wanted:
            continue
        mod_dir = os.path.join(build_dir, mod_name)
        elf_path = _find_module_elf(mod_dir, default_elf)
        if elf_path is not None:
            modules[mod_name] = _profile_module_dir(mod_name, mod_dir, elf_path)

    packed_rel_path = rel_path or os.path.join(build_dir, "TrainingMode.rel")
    packed = None
    if os.path.isfile(packed_rel_path):
        packed = profile_packed_rel(packed_rel_path, symbol_lookup=symbol_lookup)

    return {
        "schema_version": 1,
        "build_dir": build_dir,
        "packed_rel": packed,
        "modules": modules,
    }


def diff_profiles(baseline, current, top_n=15):
    """Compute exact byte deltas between a baseline JSON profile and current profile."""
    diff = {
        "schema_version": 1,
        "packed_rel": None,
        "far_calls": None,
        "modules": {},
    }

    bp = baseline.get("packed_rel")
    cp = current.get("packed_rel")
    if bp is not None or cp is not None:
        b_mods = (bp or {}).get("modules", {})
        c_mods = (cp or {}).get("modules", {})
        mod_deltas = {}
        for kind in sorted(set(b_mods.keys()) | set(c_mods.keys())):
            bm = b_mods.get(kind, {})
            cm = c_mods.get(kind, {})
            mod_deltas[kind] = {
                "fix_size": _delta_rec(bm.get("fix_size", 0), cm.get("fix_size", 0)),
                "bss_size": _delta_rec(bm.get("bss_size", 0), cm.get("bss_size", 0)),
                "loaded_bytes": _delta_rec(bm.get("loaded_bytes", 0), cm.get("loaded_bytes", 0)),
                "padded_size": _delta_rec(bm.get("padded_size", 0), cm.get("padded_size", 0)),
                "ext_rel24": _delta_rec(bm.get("ext_rel24", 0), cm.get("ext_rel24", 0)),
            }
        diff["packed_rel"] = {
            "file_bytes": _delta_rec((bp or {}).get("file_bytes", 0), (cp or {}).get("file_bytes", 0)),
            "temp_buffer_bytes": _delta_rec(
                (bp or {}).get("temp_buffer_bytes", 0),
                (cp or {}).get("temp_buffer_bytes", 0),
            ),
            "modules": mod_deltas,
        }

        bf = (bp or {}).get("far_calls")
        cf = (cp or {}).get("far_calls")
        if bf is not None or cf is not None:
            b_bt = (bf or {}).get("by_target", {})
            c_bt = (cf or {}).get("by_target", {})
            bt_deltas = {}
            for bucket in sorted(set(b_bt.keys()) | set(c_bt.keys())):
                bb = b_bt.get(bucket, {})
                cb = c_bt.get(bucket, {})
                bt_deltas[bucket] = {
                    "stubs": _delta_rec(bb.get("stubs", 0), cb.get("stubs", 0)),
                    "bytes": _delta_rec(bb.get("bytes", 0), cb.get("bytes", 0)),
                    "sites": _delta_rec(bb.get("sites", 0), cb.get("sites", 0)),
                }
            b_syms = {s["symbol"]: s for s in (bf or {}).get("stubs", [])}
            c_syms = {s["symbol"]: s for s in (cf or {}).get("stubs", [])}
            added_stubs = sorted(set(c_syms.keys()) - set(b_syms.keys()))
            removed_stubs = sorted(set(b_syms.keys()) - set(c_syms.keys()))
            diff["far_calls"] = {
                "stub_count": _delta_rec((bf or {}).get("stub_count", 0), (cf or {}).get("stub_count", 0)),
                "stub_bytes": _delta_rec((bf or {}).get("stub_bytes", 0), (cf or {}).get("stub_bytes", 0)),
                "site_count": _delta_rec((bf or {}).get("site_count", 0), (cf or {}).get("site_count", 0)),
                "ext_rel24": _delta_rec((bf or {}).get("ext_rel24", 0), (cf or {}).get("ext_rel24", 0)),
                "by_target": bt_deltas,
                "added_stubs": added_stubs,
                "removed_stubs": removed_stubs,
            }

    b_modules = baseline.get("modules", {})
    c_modules = current.get("modules", {})
    for mod in sorted(set(b_modules.keys()) | set(c_modules.keys())):
        bm = b_modules.get(mod, {})
        cm = c_modules.get(mod, {})
        b_secs = bm.get("sections", {})
        c_secs = cm.get("sections", {})
        sec_deltas = {}
        for k in list(KEPT_SECTIONS) + ["total_alloc"]:
            sec_deltas[k] = _delta_rec(b_secs.get(k, 0), c_secs.get(k, 0))

        # .o file deltas.
        b_objs = bm.get("objects", {})
        c_objs = cm.get("objects", {})
        obj_changes = []
        added_objs = 0
        removed_objs = 0
        for obj_name in sorted(set(b_objs.keys()) | set(c_objs.keys())):
            bo = b_objs.get(obj_name)
            co = c_objs.get(obj_name)
            b_tot = bo["sections"]["total_alloc"] if bo else 0
            c_tot = co["sections"]["total_alloc"] if co else 0
            delta = c_tot - b_tot
            if bo is None:
                added_objs += 1
                status = "added"
            elif co is None:
                removed_objs += 1
                status = "removed"
            else:
                status = "changed"
            if delta != 0 or status != "changed":
                sec_d = {}
                for k in (".text", ".rodata", ".data", ".bss"):
                    bv = bo["sections"].get(k, 0) if bo else 0
                    cv = co["sections"].get(k, 0) if co else 0
                    sec_d[k] = cv - bv
                obj_changes.append({
                    "object": obj_name,
                    "before": b_tot,
                    "after": c_tot,
                    "delta": delta,
                    "status": status,
                    "section_deltas": sec_d,
                })
        obj_growing = sorted([x for x in obj_changes if x["delta"] > 0], key=lambda x: (-x["delta"], x["object"]))
        obj_shrinking = sorted([x for x in obj_changes if x["delta"] < 0], key=lambda x: (x["delta"], x["object"]))

        # Symbol deltas.
        b_syms = bm.get("symbols", {})
        c_syms = cm.get("symbols", {})
        sym_changes = []
        for skey in sorted(set(b_syms.keys()) | set(c_syms.keys())):
            bs = b_syms.get(skey)
            cs = c_syms.get(skey)
            b_sz = bs["size"] if bs else 0
            c_sz = cs["size"] if cs else 0
            delta = c_sz - b_sz
            if delta == 0:
                continue
            ref = cs or bs
            status = "added" if bs is None else ("removed" if cs is None else "changed")
            sym_changes.append({
                "key": skey,
                "name": ref["name"],
                "display_name": ref.get("display_name", demangle_mwcc(ref["name"])),
                "section": ref["section"],
                "object": ref.get("object", ""),
                "before": b_sz,
                "after": c_sz,
                "delta": delta,
                "status": status,
            })
        sym_growing = sorted([x for x in sym_changes if x["delta"] > 0], key=lambda x: (-x["delta"], x["key"]))
        sym_shrinking = sorted([x for x in sym_changes if x["delta"] < 0], key=lambda x: (x["delta"], x["key"]))

        diff["modules"][mod] = {
            "file_bytes": _delta_rec(bm.get("file_bytes", 0), cm.get("file_bytes", 0)),
            "sections": sec_deltas,
            "objects": {
                "changed_count": len([x for x in obj_changes if x["delta"] != 0]),
                "added_count": added_objs,
                "removed_count": removed_objs,
                "top_growing": obj_growing[:top_n],
                "top_shrinking": obj_shrinking[:top_n],
            },
            "symbols": {
                "changed_count": len(sym_changes),
                "top_growing": sym_growing[:top_n],
                "top_shrinking": sym_shrinking[:top_n],
            },
        }

    return diff


def _delta_rec(before, after):
    return {"before": before, "after": after, "delta": after - before}


def _fmt_signed(n):
    return f"+{n}" if n > 0 else str(n)


def format_profile_report(profile, top_n=15, raw_symbols=False):
    """Format a plain-ASCII summary report of module sizes, .o files, symbols, and far-call stubs."""
    lines = []
    lines.append("PowerPC ELF & Packed REL Size Profile")
    lines.append("=" * 78)

    packed = profile.get("packed_rel")
    if packed is not None:
        lines.append(
            f"Packed REL: {packed['path']} ({packed['file_bytes']} B, "
            f"TMPK v{packed['trailer_version']}, {packed['entry_count']} packed module(s), "
            f"temp buf {packed['temp_buffer_bytes']} B [{packed['temp_buffer_kind']}])"
        )
        lines.append(
            f"{'Module':<8} {'ID':>6} {'fixSize':>10} {'.bss':>9} {'Loaded':>10} {'Padded':>10} {'ExtREL24':>9} {'CRC':>6}"
        )
        lines.append("-" * 78)
        for kind in ("stub", "match", "menu", "extra", "extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char"):
            pm = packed["modules"].get(kind)
            if pm is None:
                continue
            crc = "OK" if pm["checksum_ok"] else "FAIL"
            lines.append(
                f"{kind:<8} {pm['id']:>6} {pm['fix_size']:>8} B {pm['bss_size']:>7} B "
                f"{pm['loaded_bytes']:>8} B {pm['padded_size']:>8} B {pm['ext_rel24']:>9} {crc:>6}"
            )
        fc = packed.get("far_calls")
        if fc is not None:
            lines.append("")
            lines.append(
                f"[extra far-call trampolines] {fc['stub_count']} stubs ({fc['stub_bytes']} B, "
                f"16 B each) serving {fc['site_count']} call sites "
                f"({fc['bl_sites']} bl, {fc['b_sites']} tail-b), ext_rel24={fc['ext_rel24']}"
            )
            lines.append(f"  {'Target':<14} {'Stubs':>7} {'Bytes':>9} {'Sites':>8} {'bl':>7} {'b':>6}")
            lines.append("  " + "-" * 55)
            for bucket, stats in sorted(fc["by_target"].items(), key=lambda kv: (-kv[1]["stubs"], kv[0])):
                lines.append(
                    f"  {bucket:<14} {stats['stubs']:>7} {stats['bytes']:>7} B "
                    f"{stats['sites']:>8} {stats['bl_sites']:>7} {stats['b_sites']:>6}"
                )
            if fc["stubs"] and top_n > 0:
                lines.append(f"  Top {min(top_n, len(fc['stubs']))} Trampoline Targets (by call site count):")
                for i, st in enumerate(fc["stubs"][:top_n], 1):
                    nm = st["symbol"] if raw_symbols else st["display_name"]
                    lines.append(
                        f"    {i:2d}. {st['sites']:4d} sites ({st['bl_sites']:3d} bl, {st['b_sites']:2d} b) "
                        f"[{st['target_module']:<10}] {nm}"
                    )

    modules = profile.get("modules", {})
    if modules:
        lines.append("")
        lines.append("ELF Section Totals")
        lines.append("-" * 78)
        lines.append(
            f"{'Module':<8} {'.text':>9} {'.rodata':>9} {'.data':>8} {'.bss':>8} "
            f"{'AllocTot':>10} {'Objs':>5} {'LinkFold':>10}"
        )
        lines.append("-" * 78)
        for mod_name, m in modules.items():
            s = m["sections"]
            fold = m["link_delta_bytes"]["total_alloc"]
            lines.append(
                f"{mod_name:<8} {s['.text']:>7} B {s['.rodata']:>7} B {s['.data']:>6} B {s['.bss']:>6} B "
                f"{s['total_alloc']:>8} B {m['object_count']:>5} {_fmt_signed(fold):>8} B"
            )

        for mod_name, m in modules.items():
            lines.append("")
            lines.append(f"[{mod_name}] Top {min(top_n, len(m['objects']))} Largest .o Files")
            lines.append("-" * 78)
            ranked_objs = sorted(
                m["objects"].items(),
                key=lambda kv: (-kv[1]["sections"]["total_alloc"], kv[0]),
            )[:top_n]
            for i, (obj_path, o) in enumerate(ranked_objs, 1):
                os_ = o["sections"]
                lines.append(
                    f"  {i:2d}. {os_['total_alloc']:>7} B  "
                    f"(.text {os_['.text']:>6}, .rodata {os_['.rodata']:>5}, .data {os_['.data']:>4}, .bss {os_['.bss']:>4})  {obj_path}"
                )

            lines.append(f"[{mod_name}] Top {min(top_n, len(m['symbols']))} Largest Symbols")
            lines.append("-" * 78)
            ranked_syms = sorted(
                m["symbols"].values(),
                key=lambda x: (-x["size"], x["name"]),
            )[:top_n]
            for i, sym in enumerate(ranked_syms, 1):
                nm = sym["name"] if raw_symbols else sym["display_name"]
                obj_note = f"  [{sym['object']}]" if sym["object"] else ""
                lines.append(
                    f"  {i:2d}. {sym['size']:>7} B  {sym['section']:<8} {nm}{obj_note}"
                )

    return "\n".join(lines)


def format_diff_report(diff, top_n=15, raw_symbols=False):
    """Format a plain-ASCII byte-delta report produced by diff_profiles()."""
    lines = []
    lines.append("PowerPC ELF & Packed REL Size Diff")
    lines.append("=" * 78)

    pr = diff.get("packed_rel")
    if pr is not None:
        fb = pr["file_bytes"]
        tb = pr["temp_buffer_bytes"]
        lines.append(
            f"Packed REL file: {fb['before']} -> {fb['after']} B ({_fmt_signed(fb['delta'])} B) | "
            f"Temp buffer: {tb['before']} -> {tb['after']} B ({_fmt_signed(tb['delta'])} B)"
        )
        lines.append(
            f"{'Module':<8} {'fixSize':>12} {'.bss':>10} {'Loaded':>12} {'Padded':>12} {'ExtREL24':>10}"
        )
        lines.append("-" * 78)
        for kind, md in pr["modules"].items():
            lines.append(
                f"{kind:<8} {_fmt_signed(md['fix_size']['delta']):>10} B "
                f"{_fmt_signed(md['bss_size']['delta']):>8} B "
                f"{_fmt_signed(md['loaded_bytes']['delta']):>10} B "
                f"{_fmt_signed(md['padded_size']['delta']):>10} B "
                f"{_fmt_signed(md['ext_rel24']['delta']):>10}"
            )

    fc = diff.get("far_calls")
    if fc is not None:
        lines.append("")
        lines.append(
            f"[extra far-call trampolines] stubs: {fc['stub_count']['before']} -> {fc['stub_count']['after']} "
            f"({_fmt_signed(fc['stub_count']['delta'])}), bytes: {_fmt_signed(fc['stub_bytes']['delta'])} B, "
            f"sites: {_fmt_signed(fc['site_count']['delta'])}"
        )
        for bucket, bd in fc["by_target"].items():
            lines.append(
                f"  {bucket:<14} stubs {_fmt_signed(bd['stubs']['delta']):>4} "
                f"({_fmt_signed(bd['bytes']['delta']):>6} B), sites {_fmt_signed(bd['sites']['delta']):>5}"
            )
        if fc["added_stubs"]:
            lines.append(f"  Added stubs ({len(fc['added_stubs'])}): {', '.join(fc['added_stubs'][:top_n])}")
        if fc["removed_stubs"]:
            lines.append(f"  Removed stubs ({len(fc['removed_stubs'])}): {', '.join(fc['removed_stubs'][:top_n])}")

    for mod, md in diff.get("modules", {}).items():
        lines.append("")
        sd = md["sections"]
        lines.append(
            f"[{mod}] ELF alloc delta: {_fmt_signed(sd['total_alloc']['delta'])} B "
            f"(.text {_fmt_signed(sd['.text']['delta'])}, .rodata {_fmt_signed(sd['.rodata']['delta'])}, "
            f".data {_fmt_signed(sd['.data']['delta'])}, .bss {_fmt_signed(sd['.bss']['delta'])})"
        )
        lines.append("-" * 78)
        og = md["objects"]["top_growing"][:top_n]
        oshr = md["objects"]["top_shrinking"][:top_n]
        if og:
            lines.append(f"  Top Growing .o ({len(og)}):")
            for item in og:
                lines.append(
                    f"    {_fmt_signed(item['delta']):>8} B  ({item['before']} -> {item['after']})  "
                    f"{item['object']} [{item['status']}]"
                )
        if oshr:
            lines.append(f"  Top Shrinking .o ({len(oshr)}):")
            for item in oshr:
                lines.append(
                    f"    {_fmt_signed(item['delta']):>8} B  ({item['before']} -> {item['after']})  "
                    f"{item['object']} [{item['status']}]"
                )
        sg = md["symbols"]["top_growing"][:top_n]
        sshr = md["symbols"]["top_shrinking"][:top_n]
        if sg:
            lines.append(f"  Top Growing Symbols ({len(sg)}):")
            for item in sg:
                nm = item["name"] if raw_symbols else item["display_name"]
                obj_note = f" [{item['object']}]" if item["object"] else ""
                lines.append(
                    f"    {_fmt_signed(item['delta']):>8} B  {item['section']:<8} "
                    f"({item['before']} -> {item['after']})  {nm}{obj_note} ({item['status']})"
                )
        if sshr:
            lines.append(f"  Top Shrinking Symbols ({len(sshr)}):")
            for item in sshr:
                nm = item["name"] if raw_symbols else item["display_name"]
                obj_note = f" [{item['object']}]" if item["object"] else ""
                lines.append(
                    f"    {_fmt_signed(item['delta']):>8} B  {item['section']:<8} "
                    f"({item['before']} -> {item['after']})  {nm}{obj_note} ({item['status']})"
                )
        if not og and not oshr and not sg and not sshr:
            lines.append("  No object or symbol size changes.")

    return "\n".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Binary/module size, .o/symbol attribution, and extra far-call profiler.")
    ap.add_argument("--build-dir", default=None, help="Build directory containing stub/main/menu/extra and TrainingMode.rel (default: build)")
    ap.add_argument("--rel", default="", help="Override path to packed TrainingMode.rel")
    ap.add_argument("--module", action="append", default=[], help="Filter to specific module(s): stub, main, menu, extra")
    ap.add_argument("--top", type=int, default=15, help="Number of top .o files, symbols, and stubs to show (default: 15)")
    ap.add_argument("--save-json", default="", help="Save full profile snapshot JSON to path")
    ap.add_argument("--diff", default="", help="Compare current build profile against a saved baseline JSON")
    ap.add_argument("--raw-symbols", action="store_true", help="Print raw mangled symbol names")
    ap.add_argument("--json", dest="as_json", action="store_true", help="Emit profile (or diff with --diff) as JSON to stdout")
    args = ap.parse_args(argv)

    explicit_bdir = args.build_dir is not None
    bdir = _resolve_build_dir(args.build_dir or "build", explicit=explicit_bdir)
    profile = profile_build(bdir, rel_path=args.rel or None, module_filter=args.module or None)

    if not profile["modules"] and profile["packed_rel"] is None:
        raise SystemExit(f"error: no ELFs or TrainingMode.rel found under {bdir}")

    if args.save_json:
        parent = os.path.dirname(os.path.abspath(args.save_json))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(args.save_json, "w", encoding="utf-8", newline="\n") as f:
            json.dump(profile, f, indent=2)

    if args.diff:
        with open(args.diff, encoding="utf-8") as f:
            baseline = json.load(f)
        diff = diff_profiles(baseline, profile, top_n=args.top)
        if args.as_json:
            print(json.dumps(diff, indent=2))
        else:
            print(format_diff_report(diff, top_n=args.top, raw_symbols=args.raw_symbols))
        return 0

    if args.as_json:
        print(json.dumps(profile, indent=2))
    else:
        print(format_profile_report(profile, top_n=args.top, raw_symbols=args.raw_symbols))
    return 0


if __name__ == "__main__":
    sys.exit(main())
