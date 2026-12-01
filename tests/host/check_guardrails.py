"""Static CI guardrails run automatically on `make check-host`:

  1. Python/C++ ABI sync: checks scripts/storage_tests.py AREA_AT,
     scripts/test_common.py SET_* offsets, and scripts/record_tests.py
     SLOT_SIZE against C++ headers (src/main/settings.h, areas.cpp, slots.h).
  2. PowerPC ELF stack-frame ceilings: scans stwu r1, -N(r1) across built
     stub/main/menu/extra ELFs (when present) and fails if any function
     exceeds its real-Wii main-thread stack ceiling.
  3. #pragma force_active balance across src/ and zero external R_PPC_REL24
     relocations in built extra REL (when present).
"""
import ast
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read_text(rel_path):
    with open(os.path.join(ROOT, rel_path), encoding="utf-8") as f:
        return f.read()


def check_abi_sync(errors):
    areas_cpp = read_text("src/main/storage/areas.cpp")
    m_cnt = re.search(r"TM_STATIC_ASSERT\(kAreaCount\s*==\s*(\d+)", areas_cpp)
    if not m_cnt:
        errors.append("abi-sync: could not find kAreaCount static assert in areas.cpp")
        return
    cpp_area_count = int(m_cnt.group(1))

    # Parse AREA_AT dict in scripts/storage_tests.py
    st_py = read_text("scripts/storage_tests.py")
    m_dict = re.search(r"AREA_AT\s*=\s*(\{[^}]+\})", st_py, re.S)
    if not m_dict:
        errors.append("abi-sync: could not find AREA_AT in scripts/storage_tests.py")
        return
    area_at = ast.literal_eval(m_dict.group(1))
    if len(area_at) != cpp_area_count:
        errors.append(
            f"abi-sync: scripts/storage_tests.py AREA_AT has {len(area_at)} entries, "
            f"expected {cpp_area_count} (areas.cpp kAreaCount)"
        )
    expected_ids = set(range(1, cpp_area_count + 1))
    if set(area_at.keys()) != expected_ids:
        errors.append(f"abi-sync: AREA_AT keys {sorted(area_at.keys())} != 1..{cpp_area_count}")

    # Cross-check exact offsets against TM_STATIC_ASSERT(offsetof(Settings, ...) == N) in settings.h
    settings_h = read_text("src/main/settings.h")
    offset_map = {}
    for m in re.finditer(r"offsetof\(Settings,\s*([A-Za-z0-9_.\[\]]+)\)\s*==\s*(\d+)", settings_h):
        offset_map[m.group(1)] = int(m.group(2))

    area_field_by_id = {
        7: "cpu",
        9: "overlay",
        11: "techInvis",
        12: "cpuTables",
        13: "characterRng",
        14: "stageOptions",
        15: "comboTrainer",
        16: "fighterMechanics",
        17: "osdPresets",
        18: "drillOsds",
        19: "inputViewerOpts",
    }
    for aid, field in area_field_by_id.items():
        if field in offset_map and aid in area_at and area_at[aid] != offset_map[field]:
            errors.append(
                f"abi-sync: AREA_AT[{aid}] = {area_at[aid]}, but settings.h offsetof(Settings, {field}) = {offset_map[field]}"
            )

    # Check scripts/test_common.py SET_* constants against settings.h
    tc_py = read_text("scripts/test_common.py")
    tc_checks = [
        ("SET_CPU_PERCENT", "cpu", 0),
        ("SET_FM", "fighterMechanics", 0),
    ]
    for const_name, field, delta in tc_checks:
        m = re.search(rf"^{const_name}\s*=\s*(\d+)", tc_py, re.M)
        if m and field in offset_map:
            got = int(m.group(1))
            want = offset_map[field] + delta
            if got != want:
                errors.append(f"abi-sync: test_common.py {const_name}={got}, expected {want} (Settings.{field})")

    # Check scripts/record_tests.py SLOT_SIZE matches src/main/record/slots.h
    slots_h = read_text("src/main/record/slots.h")
    rec_py = read_text("scripts/record_tests.py")
    m_rec = re.search(r"^SLOT_SIZE\s*=\s*(\d+)", rec_py, re.M)
    if m_rec and "kMaxFrames = 3600" in slots_h:
        if int(m_rec.group(1)) != 34964:
            errors.append(f"abi-sync: record_tests.py SLOT_SIZE={m_rec.group(1)}, expected 34964")


def check_elf_stacks(errors):
    # Real-Wii per-function stack frame ceilings (bytes).
    specs = [
        ("stub", "build/stub/TrainingModeStub.elf", 512),
        ("menu", "build/menu/TrainingModeMenu.elf", 768),
        ("main", "build/main/TrainingModeMain.elf", 1024),
        ("extra", "build/extra/TrainingModeExtra.elf", 1024),
    ]
    checked = 0
    for mod, rel_elf, limit in specs:
        path = os.path.join(ROOT, rel_elf)
        if not os.path.isfile(path):
            continue
        checked += 1
        with open(path, "rb") as f:
            data = f.read()
        e_shoff = struct.unpack_from(">I", data, 32)[0]
        e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 46)
        shstr_off = struct.unpack_from(">I", data, e_shoff + e_shstrndx * e_shentsize + 16)[0]
        text_off = text_sz = 0
        for i in range(e_shnum):
            sh = e_shoff + i * e_shentsize
            nm_i, _t, _f, _a, sh_off, sh_size = struct.unpack_from(">IIIIII", data, sh)
            end = data.index(b"\x00", shstr_off + nm_i)
            if data[shstr_off + nm_i:end] == b".text":
                text_off, text_sz = sh_off, sh_size
                break
        max_frame = 0
        for p in range(0, text_sz, 4):
            w = struct.unpack_from(">I", data, text_off + p)[0]
            if (w & 0xFFFF0000) == 0x94210000:
                imm = struct.unpack(">h", struct.pack(">H", w & 0xFFFF))[0]
                if imm < 0 and -imm > max_frame:
                    max_frame = -imm
        if max_frame > limit:
            errors.append(f"stack-ceiling: {mod} ELF has stack frame {max_frame} B > ceiling {limit} B")
    return checked


def check_pragmas_and_rel24(errors):
    src_root = os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(src_root):
        for fn in filenames:
            if not fn.endswith((".h", ".hpp", ".cpp")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT)
            with open(full, encoding="utf-8", errors="ignore") as f:
                text = f.read()
            ons = len(re.findall(r"#pragma\s+force_active\s+on\b", text))
            resets = len(re.findall(r"#pragma\s+force_active\s+reset\b", text))
            if ons != resets:
                errors.append(f"pragma-balance: {rel} has {ons} 'force_active on' vs {resets} 'reset'")

    # Check packed extra REL inside build/TrainingMode.rel has zero external
    # R_PPC_REL24 relocations (type 10, imp module != self; MEM2 cannot branch
    # via REL24 to either MEM1 DOL (0) or MEM1 modules).
    packed_rel = os.path.join(ROOT, "build/TrainingMode.rel")
    if os.path.isfile(packed_rel):
        with open(packed_rel, "rb") as f:
            pkg = f.read()
        if len(pkg) >= 0x20:
            magic, ver, n_entries, table_off = struct.unpack_from(">4I", pkg, len(pkg) - 0x20)
            if magic != 0x544D504B or ver != 2:
                errors.append(f"rel24: build/TrainingMode.rel trailer invalid (magic=0x{magic:08x}, ver={ver})")
                return
            xtra_slice = None
            for i in range(n_entries):
                _mid, kind, off, sz = struct.unpack_from(">4I", pkg, table_off + i * 32)
                if kind == 0x58545241:  # "XTRA"
                    xtra_slice = pkg[off:off + sz]
                    break
            if xtra_slice is None or len(xtra_slice) < 0x4C:
                errors.append("rel24: build/TrainingMode.rel missing valid XTRA module")
                return
            self_id = struct.unpack_from(">I", xtra_slice, 0)[0]
            imp_off, imp_size = struct.unpack_from(">II", xtra_slice, 0x28)
            ext_rel24 = 0
            for pos in range(imp_off, imp_off + imp_size, 8):
                mod_id, r_off = struct.unpack_from(">II", xtra_slice, pos)
                if mod_id == self_id:
                    continue
                p = r_off
                while p + 8 <= len(xtra_slice):
                    _delta, r_type, _sec, _addend = struct.unpack_from(">HBBI", xtra_slice, p)
                    p += 8
                    if r_type == 203:  # R_DOLPHIN_END
                        break
                    if r_type == 10:   # R_PPC_REL24
                        ext_rel24 += 1
            if ext_rel24 != 0:
                errors.append(f"rel24: packed XTRA in build/TrainingMode.rel has {ext_rel24} external R_PPC_REL24 relocs")


def main():
    errors = []
    check_abi_sync(errors)
    elfs = check_elf_stacks(errors)
    check_pragmas_and_rel24(errors)
    if errors:
        for e in errors:
            print(f"guardrails: FAIL: {e}")
        return 1
    print(f"guardrails: PASS (ABI sync ok, {elfs} ELF(s) <= stack ceiling, pragmas balanced, 0 ext REL24)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
