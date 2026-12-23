#!/usr/bin/env python3
"""Comprehensive host unit tests for tools/tm_cli.py.

Verifies all 6 subcommands (share, tmr, sd, pack, atk, tms), bit-exact parity
with src/main/storage/share_code.h, areas.cpp, format.h, file_io.cpp, and
recording_file.cpp, an independent ISO/IEC 18004 QR matrix decoder + RS
syndrome verifier, FAT32 sd.raw image parsing, and Zip-Slip traversal defense.
"""

import contextlib
import io
import json
import os
import re
import struct
import sys
import tempfile
import unittest
import zipfile
import zlib

sys.dont_write_bytecode = True  # no __pycache__ in the repo

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOLS_DIR = os.path.join(ROOT, "tools")
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import tm_cli  # noqa: E402


def read_text(path):
    with open(path, "r", encoding="utf-8") as f:
        return f.read()


def write_text(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def write_bytes(path, data):
    with open(path, "wb") as f:
        f.write(data)


def run_cli(*argv):
    """Run tm_cli.main(argv) capturing stdout, stderr, and exit code."""
    out = io.StringIO()
    err = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        rc = tm_cli.main(list(argv))
    return rc, out.getvalue(), err.getvalue()


def make_sample_settings_bytes(sequence=1):
    """Build a valid 19-area big-endian TMSF v1 settings file with distinctive values."""
    areas = []
    for defn in tm_cli.AREA_DEFS:
        aid = defn["id"]
        fields = {}
        if aid == 1:
            fields = {"playerPercent": 291, "ledgeMaxFrames": 48, "diDisplay": 1, "comboCounter": 1}
        elif aid == 2:
            fields = {"advanceButton": 2, "startOpensMenu": 1, "skipReadyGo": 1}
        elif aid == 3:
            fields = {"hitboxes": 2, "inputViewer": 1, "hitboxColorMode": 1}
        elif aid == 6:
            fields = {"wavedash": 1, "lCancel": 1, "maxMessages": 4, "suggestedOsds": 1}
        elif aid == 7:
            fields = {"percent": 75, "control": 1, "tdi": 3, "tech": 2, "shieldHealth": 60}
        elif aid == 12:
            fields = {"ready": 1, "poolReady": 1, "customDiX": -50, "customDiY": 80}
        elif aid == 13:
            fields = {"peachTurnip": 8, "peachSmash": 2, "gnwHammer": 9, "luigiMisfire": 1}
        elif aid == 14:
            fields = {"hazards": 2, "fodLeft": 6, "wolfFlashGuide": 1}
        elif aid == 15:
            fields = {"fixPosition": 1, "comboTimerAdjustment": -12, "fixedDamage": 42, "enabledMeters": 0x7F}
        elif aid == 16:
            fields = {"samusBeam": 2, "mewtwoHover": 1, "olimarStartLineup": 0x0543}
        elif aid == 17:
            fields = {"customMask": [0x80012345, 0x800000FF, 0], "techSparkleStyle": 3}
        elif aid == 19:
            fields = {"mode": 1, "labels": 1}
        payload = tm_cli.encode_area_fields(aid, fields)
        areas.append((aid, defn["gen"], payload))
    return tm_cli.build_settings_file(areas, sequence=sequence, layout=2)


def make_sample_bests_v1_bytes(scores_by_slot, sequence=1):
    """Build a valid big-endian TMBF v1 bests file."""
    slot_count = 32
    head_end = tm_cli.FILE_HEADER_SIZE + tm_cli.BESTS_HEAD_V1_STRUCT.size
    logical = head_end + slot_count * 2
    buf = bytearray(tm_cli.padded32(logical))
    tm_cli.BESTS_HEAD_V1_STRUCT.pack_into(buf, tm_cli.FILE_HEADER_SIZE, slot_count, 1)
    arr = [0] * slot_count
    for sl, val in scores_by_slot.items():
        arr[sl] = val
    struct.pack_into(">%dH" % slot_count, buf, head_end, *arr)
    tm_cli.FILE_HEADER_STRUCT.pack_into(
        buf, 0, tm_cli.BESTS_MAGIC, 1, 32, logical, 0, sequence & 0xFFFFFFFF, b"\x00" * 12
    )
    struct.pack_into(">I", buf, 12, tm_cli.fnv1a_32(buf[16:logical]))
    return bytes(buf)


def make_sample_tmr_v1_bytes():
    """Build a valid big-endian TMRF v1 recording (raw frames, slots 0..5 only)."""
    frames = [
        (0x0001, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 0),
        (0x0001, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 0),
        (0x0004, -0.75, 0.25, 0.0, 0.0, 0.5, 0.0, 1),
        (0x0008, 0.0, -1.0, 0.0, 0.0, 0.5, 0.0, 2),
    ]
    x_tab = [tm_cli._f32_bits(0.5), tm_cli._f32_bits(-0.75), tm_cli._f32_bits(0.0)]
    y_tab = [tm_cli._f32_bits(0.0), tm_cli._f32_bits(0.25), tm_cli._f32_bits(-1.0)]
    z_tab = [tm_cli._f32_bits(0.0)]
    lr_tab = [(tm_cli._f32_bits(0.0), tm_cli._f32_bits(0.0)), (tm_cli._f32_bits(0.5), tm_cli._f32_bits(0.0))]

    slot_buf = bytearray()
    slot_buf.extend(tm_cli.SLOT_HEAD_STRUCT.pack(0, 0, 2, 6, len(x_tab), len(y_tab), 1, 1, len(lr_tab), 0))
    for w in x_tab + y_tab + z_tab + z_tab:
        slot_buf.extend(struct.pack(">I", w))
    for lb, rb in lr_tab:
        slot_buf.extend(struct.pack(">II", lb, rb))
    slot_buf.extend(tm_cli.PACKED_FRAME_STRUCT.pack(0x0001, 0, 0, 0, 0, 0, 0))
    slot_buf.extend(tm_cli.PACKED_FRAME_STRUCT.pack(0x0001, 0, 0, 0, 0, 0, 0))
    slot_buf.extend(tm_cli.PACKED_FRAME_STRUCT.pack(0x0004, 1, 1, 0, 0, 1, 1))
    slot_buf.extend(tm_cli.PACKED_FRAME_STRUCT.pack(0x0008, 2, 2, 0, 0, 1, 2))

    areas = tm_cli.default_recording_areas()
    head_off = tm_cli.FILE_HEADER_SIZE + tm_cli.RECORDING_INFO_STRUCT.size
    table_off = head_off + tm_cli.RECORDING_HEAD_STRUCT.size
    cur = table_off + len(areas) * tm_cli.AREA_ENTRY_STRUCT.size
    area_tbl = bytearray()
    area_body = bytearray()
    for a in areas:
        raw = a["bytes"]
        room = tm_cli.padded4(len(raw))
        area_tbl.extend(tm_cli.AREA_ENTRY_STRUCT.pack(a["id"], a["generation"], len(raw), cur))
        area_body.extend(raw + b"\x00" * (room - len(raw)))
        cur += room
    placements_off = cur
    place_buf = (
        tm_cli.PLACEMENT_STRUCT.pack(-10.0, 0.0, 0.0, 1.0, 12.0, 60.0, 1, b"\x00" * 7)
        + tm_cli.PLACEMENT_STRUCT.pack(15.0, 0.0, 0.0, -1.0, 34.0, 0.0, 0, b"\x00" * 7)
    )
    logical = placements_off + len(place_buf) + len(slot_buf)
    buf = bytearray(tm_cli.padded32(logical))
    name_b = b"sample-v1" + b"\x00" * (32 - 9)
    tm_cli.RECORDING_INFO_STRUCT.pack_into(
        buf, tm_cli.FILE_HEADER_SIZE,
        name_b, 0x00, 0, 0, 0x00, 0x07, 0, 0, 0x07,
        0x01, 0, 6, 0x01, 0x00, 2026, 5, 1, 12, 30, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    )
    tm_cli.RECORDING_HEAD_STRUCT.pack_into(buf, head_off, len(areas), 1, placements_off)
    buf[table_off:table_off + len(area_tbl)] = area_tbl
    buf[table_off + len(area_tbl):placements_off] = area_body
    buf[placements_off:placements_off + len(place_buf)] = place_buf
    buf[placements_off + len(place_buf):logical] = slot_buf
    tm_cli.FILE_HEADER_STRUCT.pack_into(buf, 0, tm_cli.RECORDING_MAGIC, 1, 32, logical, 0, 0, b"\x00" * 12)
    csum = tm_cli.fnv1a_32(buf[16:logical])
    struct.pack_into(">I", buf, 12, csum)
    return bytes(buf), frames


def make_synthetic_fat32_image(files_by_relpath):
    """Build a minimal valid FAT32 disk image containing files under /Project+/tm/."""
    bps = 512
    spc = 1
    rsvd = 32
    nfats = 1
    fatsz = 8
    total_secs = rsvd + nfats * fatsz + 256
    img = bytearray(total_secs * bps)
    fat_off = rsvd * bps
    data_off = (rsvd + nfats * fatsz) * bps

    img[0:3] = b"\xEB\x58\x90"
    img[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBH", img, 11, bps, spc, rsvd, nfats, 0)
    struct.pack_into("<I", img, 32, total_secs)
    struct.pack_into("<I", img, 36, fatsz)
    struct.pack_into("<I", img, 44, 2)
    img[0x52:0x5A] = b"FAT32   "
    img[510:512] = b"\x55\xAA"

    struct.pack_into("<III", img, fat_off, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)
    next_free = [3]

    def alloc_clusters(n):
        first = next_free[0]
        for i in range(n):
            c = first + i
            nxt = (c + 1) if i + 1 < n else 0x0FFFFFFF
            struct.pack_into("<I", img, fat_off + c * 4, nxt)
        next_free[0] += n
        return first

    def write_cluster_data(first, data):
        pos = 0
        c = first
        while pos < len(data):
            chunk = data[pos:pos + bps]
            off = data_off + (c - 2) * bps
            img[off:off + len(chunk)] = chunk
            pos += bps
            c += 1

    def lfn_checksum(short11):
        s = 0
        for b in short11:
            s = (((s & 1) << 7) + (s >> 1) + b) & 0xFF
        return s

    dir_slots = {2: []}
    short_counter = [1]

    def add_entry(dir_clus, name, attr, first_clus, size):
        short_num = short_counter[0]
        short_counter[0] += 1
        short11 = ("FILE~%d  " % short_num)[:8].encode("ascii") + b"BIN"
        units = name.encode("utf-16-le")
        chars = [units[i:i + 2] for i in range(0, len(units), 2)] + [b"\x00\x00"]
        while len(chars) % 13:
            chars.append(b"\xFF\xFF")
        parts = [chars[i:i + 13] for i in range(0, len(chars), 13)]
        csum = lfn_checksum(short11)
        for k, part in enumerate(reversed(parts)):
            seq = len(parts) - k
            e = bytearray(32)
            e[0] = seq | (0x40 if k == 0 else 0)
            e[1:11] = b"".join(part[0:5])
            e[11] = 0x0F
            e[13] = csum
            e[14:26] = b"".join(part[5:11])
            e[28:32] = b"".join(part[11:13])
            dir_slots[dir_clus].append(bytes(e))
        e = bytearray(32)
        e[0:11] = short11
        e[11] = attr
        struct.pack_into("<H", e, 20, first_clus >> 16)
        struct.pack_into("<H", e, 26, first_clus & 0xFFFF)
        struct.pack_into("<I", e, 28, size)
        dir_slots[dir_clus].append(bytes(e))

    dir_map = {"": 2}

    def ensure_dir(path_parts):
        cur = 2
        acc = []
        for part in path_parts:
            acc.append(part)
            key = "/".join(acc)
            if key not in dir_map:
                c = alloc_clusters(1)
                dir_slots[c] = []
                add_entry(cur, part, 0x10, c, 0)
                dir_map[key] = c
            cur = dir_map[key]
        return cur

    for rel, blob in files_by_relpath.items():
        parts = [p for p in rel.strip("/").split("/") if p]
        parent = ensure_dir(parts[:-1])
        nclus = max(1, (len(blob) + bps - 1) // bps) if blob else 0
        first = alloc_clusters(nclus) if nclus else 0
        if blob:
            write_cluster_data(first, blob)
        add_entry(parent, parts[-1], 0x20, first, len(blob))

    for clus, entries in dir_slots.items():
        raw_dir = b"".join(entries)
        assert len(raw_dir) <= bps
        off = data_off + (clus - 2) * bps
        img[off:off + len(raw_dir)] = raw_dir

    return bytes(img)


def independent_decode_qr_matrix(matrix):
    """Independent ISO/IEC 18004 QR decoder + BCH & RS GF(256) syndrome verifier."""
    size = len(matrix)
    assert all(len(r) == size for r in matrix)
    assert (size - 17) % 4 == 0
    version = (size - 17) // 4
    assert 1 <= version <= 20

    for top, left in ((0, 0), (0, size - 7), (size - 7, 0)):
        for dr in range(7):
            for dc in range(7):
                exp = 1 if (dr in (0, 6) or dc in (0, 6) or (2 <= dr <= 4 and 2 <= dc <= 4)) else 0
                assert matrix[top + dr][left + dc] == exp
    assert matrix[size - 8][8] == 1

    for i in range(8, size - 8):
        exp = 1 if (i % 2 == 0) else 0
        assert matrix[6][i] == exp
        assert matrix[i][6] == exp

    coords1 = [
        (8, 0), (8, 1), (8, 2), (8, 3), (8, 4), (8, 5), (8, 7), (8, 8),
        (7, 8), (5, 8), (4, 8), (3, 8), (2, 8), (1, 8), (0, 8),
    ]
    coords2 = [
        (size - 1, 8), (size - 2, 8), (size - 3, 8), (size - 4, 8),
        (size - 5, 8), (size - 6, 8), (size - 7, 8),
        (8, size - 8), (8, size - 7), (8, size - 6), (8, size - 5),
        (8, size - 4), (8, size - 3), (8, size - 2), (8, size - 1),
    ]
    fmt1 = 0
    fmt2 = 0
    for idx in range(15):
        fmt1 = (fmt1 << 1) | matrix[coords1[idx][0]][coords1[idx][1]]
        fmt2 = (fmt2 << 1) | matrix[coords2[idx][0]][coords2[idx][1]]
    assert fmt1 == fmt2
    unmasked_fmt = fmt1 ^ 0x5412
    rem = unmasked_fmt
    for sh in range(4, -1, -1):
        if rem & (1 << (sh + 10)):
            rem ^= (0x537 << sh)
    assert rem == 0
    ecc_bits = (unmasked_fmt >> 13) & 0x3
    mask = (unmasked_fmt >> 10) & 0x7
    ecc = {0b01: "L", 0b00: "M"}[ecc_bits]

    if version >= 7:
        v1 = 0
        v2 = 0
        for i in range(18):
            a = size - 11 + (i % 3)
            b = i // 3
            v1 |= (matrix[a][b] << i)
            v2 |= (matrix[b][a] << i)
        assert v1 == v2
        vrem = v1
        for sh in range(5, -1, -1):
            if vrem & (1 << (sh + 12)):
                vrem ^= (0x1F25 << sh)
        assert vrem == 0
        assert (v1 >> 12) == version

    is_func = [[False] * size for _ in range(size)]
    for top, left in ((0, 0), (0, size - 7), (size - 7, 0)):
        for dr in range(-1, 8):
            for dc in range(-1, 8):
                r, c = top + dr, left + dc
                if 0 <= r < size and 0 <= c < size:
                    is_func[r][c] = True
    for i in range(8, size - 8):
        is_func[6][i] = True
        is_func[i][6] = True
    for cy in tm_cli._QR_ALIGN[version]:
        for cx in tm_cli._QR_ALIGN[version]:
            if (cy <= 8 and cx <= 8) or (cy <= 8 and cx >= size - 9) or (cy >= size - 9 and cx <= 8):
                continue
            for dr in range(-2, 3):
                for dc in range(-2, 3):
                    exp = 1 if max(abs(dr), abs(dc)) != 1 else 0
                    assert matrix[cy + dr][cx + dc] == exp
                    is_func[cy + dr][cx + dc] = True
    for r, c in coords1 + coords2 + [(size - 8, 8)]:
        is_func[r][c] = True
    if version >= 7:
        for i in range(18):
            a = size - 11 + (i % 3)
            b = i // 3
            is_func[a][b] = True
            is_func[b][a] = True

    raw_bits = []
    col = size - 1
    upward = True
    while col > 0:
        if col == 6:
            col -= 1
        rows = range(size - 1, -1, -1) if upward else range(size)
        for r in rows:
            for dc in (0, -1):
                c = col + dc
                if not is_func[r][c]:
                    bit = matrix[r][c] ^ (1 if tm_cli._qr_mask_cond(mask, r, c) else 0)
                    raw_bits.append(bit)
        upward = not upward
        col -= 2

    ec_len, b1, d1, b2, d2 = tm_cli._QR_EC_TABLES[ecc][version]
    total_cw = b1 * (d1 + ec_len) + b2 * (d2 + ec_len)
    codewords = []
    for i in range(total_cw):
        val = 0
        for b in raw_bits[i * 8:(i + 1) * 8]:
            val = (val << 1) | b
        codewords.append(val)

    n_blocks = b1 + b2
    data_lens = [d1] * b1 + [d2] * b2
    d_blocks = [[] for _ in range(n_blocks)]
    e_blocks = [[] for _ in range(n_blocks)]
    pos = 0
    max_d = max(data_lens)
    for idx in range(max_d):
        for bi in range(n_blocks):
            if idx < data_lens[bi]:
                d_blocks[bi].append(codewords[pos])
                pos += 1
    for _ in range(ec_len):
        for bi in range(n_blocks):
            e_blocks[bi].append(codewords[pos])
            pos += 1

    for bi in range(n_blocks):
        full = d_blocks[bi] + e_blocks[bi]
        for root_idx in range(ec_len):
            alpha = tm_cli._GF_EXP[root_idx]
            acc = 0
            for cw in full:
                acc = tm_cli._gf_mul(acc, alpha) ^ cw
            assert acc == 0

    all_data = []
    for blk in d_blocks:
        all_data.extend(blk)
    dbits = []
    for b in all_data:
        for sh in range(7, -1, -1):
            dbits.append((b >> sh) & 1)

    def read_int(start, width):
        v = 0
        for bit in dbits[start:start + width]:
            v = (v << 1) | bit
        return v

    mode = read_int(0, 4)
    assert mode == 0b0100
    cnt_w = 8 if version <= 9 else 16
    length = read_int(4, cnt_w)
    out = bytearray()
    bit_pos = 4 + cnt_w
    for _ in range(length):
        out.append(read_int(bit_pos, 8))
        bit_pos += 8
    return version, ecc, mask, bytes(out)


class TestCrossParityWithCppHeaders(unittest.TestCase):
    """Verify bit-exact parity against src/main/storage/ C++ headers & sources."""

    def test_share_code_header_constants_and_crc16(self):
        hdr = read_text(os.path.join(ROOT, "src", "main", "storage", "share_code.h"))
        self.assertIn("kShareMagic = 0x54u", hdr)
        self.assertIn("kShareVersion = 1u", hdr)
        self.assertIn("kShareFlagRle = 0x10u", hdr)
        self.assertIn("kShareMaxRaw = 800u", hdr)
        self.assertIn("kShareMaxWire = 832u", hdr)
        self.assertIn("0x1021u", hdr)
        self.assertIn("0xFFFFu", hdr)
        self.assertEqual(0x29B1, tm_cli.crc16_ccitt_false(b"123456789"))
        self.assertEqual(0xFFFF, tm_cli.crc16_ccitt_false(b""))

    def test_fnv1a_constants_and_vectors_match_file_io(self):
        cpp = read_text(os.path.join(ROOT, "src", "main", "storage", "file_io.cpp"))
        h = read_text(os.path.join(ROOT, "src", "main", "storage", "file_io.h"))
        self.assertIn("0x01000193u", cpp)
        self.assertIn("0x811C9DC5u", h)
        self.assertEqual(0x811C9DC5, tm_cli.fnv1a_32(b""))
        self.assertEqual(0xE40C292C, tm_cli.fnv1a_32(b"a"))
        self.assertEqual(0xBF9CF968, tm_cli.fnv1a_32(b"foobar"))

    def test_all_22_areas_match_areas_cpp_and_settings_h(self):
        settings_h = read_text(os.path.join(ROOT, "src", "main", "settings.h"))
        areas_cpp = read_text(os.path.join(ROOT, "src", "main", "storage", "areas.cpp"))
        self.assertIn("kAreaCount == 22", areas_cpp)
        self.assertEqual(22, len(tm_cli.AREA_DEFS))

        expected_offsets = {
            1: ("general", 8, 16, 16, 1),
            2: ("controls", 24, 16, 16, 1),
            3: ("display", 40, 16, 16, 1),
            4: ("info_hmn", 56, 10, 16, 1),
            5: ("info_cpu", 72, 10, 16, 1),
            6: ("osd", 88, 32, 32, 1),
            7: ("cpu", 120, 64, 64, 2),
            8: ("recording", 184, 42, 64, 1),
            9: ("overlay_hmn", 248, 18, 20, 1),
            10: ("overlay_cpu", 268, 18, 20, 1),
            11: ("tech_invis", 288, 3, 4, 1),
            12: ("cpu_tables", 296, 98, 104, 2),
            13: ("character_rng", 292, 4, 4, 1),
            14: ("stage_options", 400, 9, 16, 1),
            15: ("combo_trainer", 416, 16, 16, 3),
            16: ("fighter_mechanics", 432, 32, 32, 1),
            17: ("osd_presets", 464, 16, 16, 1),
            18: ("drill_osds", 480, 224, 224, 1),
            19: ("input_viewer", 704, 8, 8, 1),
            20: ("fighter_kits", 712, 16, 16, 1),
            21: ("replay_controls", 728, 10, 12, 1),
            22: ("input_history", 740, 2, 4, 1),
        }
        self.assertIn("offsetof(Settings, inputViewerOpts) == 704", settings_h)
        self.assertIn("offsetof(Settings, fighterKits) == 712", settings_h)
        self.assertIn("offsetof(Settings, replayControls) == 728", settings_h)
        self.assertIn("offsetof(Settings, inputHistory) == 740", settings_h)
        self.assertIn("sizeof(Settings) == 744", settings_h)

        for aid, (name, off, used, sz, gen) in expected_offsets.items():
            d = tm_cli.AREA_BY_ID[aid]
            self.assertEqual(name, d["name"])
            self.assertEqual(off, d["offset"])
            self.assertEqual(used, d["used"])
            self.assertEqual(sz, d["size"])
            self.assertEqual(gen, d["gen"])
            covered = set()
            for fname, foff, ffmt, fcnt in d["fields"]:
                span = tm_cli._FMT_SIZE[ffmt] * fcnt
                for b in range(foff, foff + span):
                    self.assertNotIn(b, covered)
                    self.assertLess(b, used)
                    covered.add(b)
            self.assertEqual(used, len(covered))

    def test_share_wire_parity_with_cpp_test_vectors(self):
        gen_bytes = tm_cli.encode_area_fields(1, {"playerPercent": 0x0123})
        osd_p_bytes = tm_cli.encode_area_fields(17, {"customMask": [0x80012345, 0, 0]})
        enc = tm_cli.encode_share_code_areas([(1, 1, gen_bytes), (17, 1, osd_p_bytes)])
        dec = tm_cli.decode_share_code(enc["code"])
        self.assertEqual(1, dec["raw"][0])
        self.assertEqual(1, dec["raw"][1])
        self.assertEqual(16, dec["raw"][2])
        self.assertEqual(0x01, dec["raw"][3])
        self.assertEqual(0x23, dec["raw"][4])
        self.assertTrue(dec["compressed"])
        self.assertLess(dec["wireBytes"], dec["rawBytes"])

        craft_mask = (1 << 7) | (1 << 13) | (1 << 25)
        wire = bytearray([0x54, 0x01])
        wire.extend(struct.pack(">I", craft_mask))
        wire.extend([7, 99, 2, 0xAA, 0xBB])
        wire.extend([13, 1, 2, 9, 2])
        wire.extend([25, 1, 3, 1, 2, 3])
        wire.extend(struct.pack(">H", tm_cli.crc16_ccitt_false(wire)))
        code = tm_cli.crockford_b32_encode(bytes(wire), hyphen_groups=True)

        dec2 = tm_cli.decode_share_code(code)
        self.assertEqual(craft_mask, dec2["areaMask"])
        self.assertEqual(3, dec2["areaCount"])
        self.assertFalse(dec2["compressed"])
        self.assertFalse(dec2["areas"][0]["generationMatch"])
        self.assertEqual(2, dec2["areas"][1]["length"])
        self.assertEqual(9, dec2["areas"][1]["fields"]["peachTurnip"])
        self.assertEqual(2, dec2["areas"][1]["fields"]["peachSmash"])
        self.assertEqual("area_25", dec2["areas"][2]["name"])
        self.assertEqual("010203", dec2["areas"][2]["hex"])

    def test_zero_rle_and_crockford_edge_cases(self):
        zeros = b"\x00" * 300
        rle = tm_cli.share_zero_rle_encode(zeros)
        self.assertEqual(b"\x00\xff\x00\x2d", rle)
        self.assertEqual(zeros, tm_cli.share_zero_rle_decode(rle))
        with self.assertRaises(tm_cli.CliError):
            tm_cli.share_zero_rle_decode(b"\x00\x00")
        with self.assertRaises(tm_cli.CliError):
            tm_cli.share_zero_rle_decode(b"\x01\x00")

        non_zero = bytes([1, 2, 3, 4])
        enc = tm_cli.encode_share_code_areas([(13, 1, non_zero)])
        self.assertFalse(enc["compressed"])
        self.assertEqual(0x01, enc["wire"][1])

        messy = " \t" + enc["code"].lower().replace("-", "\n").replace("0", "o").replace("1", "l") + " "
        dec = tm_cli.decode_share_code(messy)
        self.assertEqual(non_zero, dec["areas"][0]["bytes"])

        with self.assertRaises(tm_cli.CliError):
            tm_cli.crockford_b32_decode("UUUU-UUUU")
        with self.assertRaises(tm_cli.CliError):
            tm_cli.crockford_b32_decode("1234-!@#$")
        with self.assertRaises(tm_cli.CliError):
            tm_cli.crockford_b32_decode("A")
        with self.assertRaises(tm_cli.CliError):
            tm_cli.crockford_b32_decode("01")

    def test_recording_struct_sizes_match_format_h(self):
        fmt_h = read_text(os.path.join(ROOT, "src", "main", "storage", "format.h"))
        self.assertIn("sizeof(FileHeader) == 32", fmt_h)
        self.assertIn("sizeof(AreaEntry) == 8", fmt_h)
        self.assertIn("sizeof(SettingsHead) == 8", fmt_h)
        self.assertIn("sizeof(RecordingInfo) == 64", fmt_h)
        self.assertIn("sizeof(RecordingHead) == 8", fmt_h)
        self.assertIn("sizeof(Placement) == 32", fmt_h)
        self.assertIn("sizeof(SlotHead) == 20", fmt_h)
        self.assertIn("sizeof(RleFrameRun) == 10", fmt_h)
        self.assertEqual(32, tm_cli.FILE_HEADER_STRUCT.size)
        self.assertEqual(8, tm_cli.AREA_ENTRY_STRUCT.size)
        self.assertEqual(8, tm_cli.SETTINGS_HEAD_STRUCT.size)
        self.assertEqual(64, tm_cli.RECORDING_INFO_STRUCT.size)
        self.assertEqual(8, tm_cli.RECORDING_HEAD_STRUCT.size)
        self.assertEqual(32, tm_cli.PLACEMENT_STRUCT.size)
        self.assertEqual(20, tm_cli.SLOT_HEAD_STRUCT.size)
        self.assertEqual(8, tm_cli.PACKED_FRAME_STRUCT.size)
        self.assertEqual(10, tm_cli.RLE_RUN_STRUCT.size)


class TestShareSubcommand(unittest.TestCase):
    """End-to-end tests for `tm_cli.py share`."""

    def test_roundtrip_encode_inspect_decode_patch_diff_merge(self):
        with tempfile.TemporaryDirectory() as td:
            set_path = os.path.join(td, "settings-a.bin")
            json_path = os.path.join(td, "decoded.json")
            svg_path = os.path.join(td, "share.svg")
            write_bytes(set_path, make_sample_settings_bytes(sequence=7))

            rc, out, err = run_cli(
                "share", "encode", "--from", set_path, "--areas", "general,cpu,combo_trainer",
                "--qr-ascii", "--qr-svg", svg_path, "--json"
            )
            self.assertEqual(0, rc, err)
            enc_doc = json.loads(out)
            code1 = enc_doc["code"]
            self.assertEqual(3, enc_doc["areaCount"])
            self.assertIn("##", enc_doc["qrAscii"])
            self.assertTrue(os.path.isfile(svg_path))
            self.assertIn("<svg", read_text(svg_path))

            rc, out, err = run_cli("--json", "share", "inspect", code1)
            self.assertEqual(0, rc, err)
            insp = json.loads(out)
            self.assertEqual(3, insp["areaCount"])
            self.assertEqual(291, insp["areas"][0]["fields"]["playerPercent"])
            self.assertEqual(75, insp["areas"][1]["fields"]["percent"])
            self.assertEqual(42, insp["areas"][2]["fields"]["fixedDamage"])
            self.assertEqual(-12, insp["areas"][2]["fields"]["comboTimerAdjustment"])

            rc, out, err = run_cli("share", "encode", "--from", set_path, "--areas", "lab", "--discord")
            self.assertEqual(0, rc, err)
            self.assertIn("**P+ Training Mode Share Code**", out)
            self.assertIn("```", out)

            rc, out, err = run_cli("share", "decode", code1, "--to", json_path)
            self.assertEqual(0, rc, err)
            rc, out, err = run_cli("share", "encode", "--from", json_path, "--areas", "all")
            self.assertEqual(0, rc, err)
            self.assertEqual(code1, out.strip())

            target_path = os.path.join(td, "target-a.bin")
            zero_areas = [(d["id"], d["gen"], bytes(d["used"])) for d in tm_cli.AREA_DEFS]
            write_bytes(target_path, tm_cli.build_settings_file(zero_areas, sequence=0xFFFFFFFF))
            rc, out, err = run_cli(
                "share", "decode", code1, "--patch-settings", target_path, "--areas", "general,cpu", "--json"
            )
            self.assertEqual(0, rc, err)
            pdoc = json.loads(out)
            self.assertEqual(0xFFFFFFFF, pdoc["patchedSettings"]["oldSequence"])
            self.assertEqual(1, pdoc["patchedSettings"]["newSequence"])
            self.assertEqual(["general", "cpu"], pdoc["patchedSettings"]["applied"])
            self.assertEqual(["combo_trainer"], pdoc["patchedSettings"]["skipped"])

            patched = tm_cli.parse_settings_file(read_bytes(target_path))
            by_name = {a["name"]: a for a in patched["areas"]}
            self.assertEqual(291, by_name["general"]["fields"]["playerPercent"])
            self.assertEqual(75, by_name["cpu"]["fields"]["percent"])
            self.assertEqual(0, by_name["combo_trainer"]["fields"]["fixedDamage"])

            code_a = tm_cli.encode_share_code_areas([
                (1, 1, tm_cli.encode_area_fields(1, {"playerPercent": 100})),
                (13, 1, tm_cli.encode_area_fields(13, {"peachTurnip": 8})),
            ])["code"]
            code_b = tm_cli.encode_share_code_areas([
                (1, 1, tm_cli.encode_area_fields(1, {"playerPercent": 250})),
                (14, 1, tm_cli.encode_area_fields(14, {"hazards": 2})),
            ])["code"]

            rc, out, err = run_cli("share", "diff", code_a, code_b, "--json")
            self.assertEqual(0, rc, err)
            ddoc = json.loads(out)
            self.assertFalse(ddoc["equal"])
            statuses = {d["name"]: d["status"] for d in ddoc["differences"]}
            self.assertEqual({"general": "changed", "character_rng": "only_in_a", "stage_options": "only_in_b"}, statuses)

            rc, out, err = run_cli("share", "merge", code_a, code_b, "--prefer", "b")
            self.assertEqual(0, rc, err)
            merged_b = tm_cli.decode_share_code(out.strip())
            self.assertEqual(3, merged_b["areaCount"])
            self.assertEqual(250, merged_b["areas"][0]["fields"]["playerPercent"])

            rc, out, err = run_cli("share", "merge", code_a, code_b, "--prefer", "a")
            self.assertEqual(0, rc, err)
            merged_a = tm_cli.decode_share_code(out.strip())
            self.assertEqual(100, merged_a["areas"][0]["fields"]["playerPercent"])

    def test_every_bit_flip_and_truncation_rejected(self):
        enc = tm_cli.encode_share_code_areas([
            (1, 1, tm_cli.encode_area_fields(1, {"playerPercent": 55, "diDisplay": 1})),
            (14, 1, tm_cli.encode_area_fields(14, {"hazards": 2, "fodLeft": 4})),
        ])
        wire = enc["wire"]
        for byte_idx in range(len(wire)):
            for bit in range(8):
                mut = bytearray(wire)
                mut[byte_idx] ^= (1 << bit)
                bad = tm_cli.crockford_b32_encode(bytes(mut), hyphen_groups=False)
                with self.assertRaises(tm_cli.CliError):
                    tm_cli.decode_share_code(bad)
        code = enc["code"]
        for cut in range(len(code)):
            rc, _, _ = run_cli("share", "inspect", code[:cut])
            self.assertNotEqual(0, rc)


class TestQrCodeGenerator(unittest.TestCase):
    """Mathematically verify ISO/IEC 18004 QR codes across versions 1-10 and ECC L/M."""

    def test_independent_decode_and_rs_syndromes_across_versions(self):
        samples = [
            ("V1-short", "P+TMM", "M", 1),
            ("V1-L", "T012-3456-789A", "L", 1),
            ("V2-M", "T012-3456-789A-BCDE-FGHI", "M", 2),
            ("V5-M", "ABCD-" * 14 + "WXYZ", "M", 5),
            ("V7-M-verinfo", "SHARE-" * 20, "M", 7),
            ("V7-L-verinfo", "SHARE-" * 25, "L", 7),
            ("V10-M-2group", "0123456789ABCDEF" * 12, "M", 10),
            ("V10-L-2group", "0123456789ABCDEF" * 16, "L", 10),
        ]
        for label, text, ecc, expect_min_v in samples:
            with self.subTest(label=label):
                qr = tm_cli.qr_encode(text, ecc=ecc)
                self.assertGreaterEqual(qr["version"], expect_min_v)
                v, dec_ecc, mask, payload = independent_decode_qr_matrix(qr["matrix"])
                self.assertEqual(qr["version"], v)
                self.assertEqual(ecc, dec_ecc)
                self.assertEqual(qr["mask"], mask)
                self.assertEqual(text.encode("utf-8"), payload)

    def test_ascii_and_svg_rendering(self):
        qr = tm_cli.qr_encode("TEST-SHARE-CODE-1234", ecc="M")
        art = tm_cli.qr_render_ascii(qr)
        self.assertTrue(all(ord(ch) < 128 for ch in art))
        lines = art.splitlines()
        self.assertEqual(qr["size"] + 8, len(lines))
        self.assertEqual((qr["size"] + 8) * 2, len(lines[0]))

        svg = tm_cli.qr_render_svg(qr)
        self.assertIn('xmlns="http://www.w3.org/2000/svg"', svg)
        self.assertIn('<path d="M', svg)
        self.assertIn("</svg>", svg)


class TestTmrSubcommand(unittest.TestCase):
    """Tests for `tm_cli.py tmr` (v1/v2, RLE padding, validate, trim, mirror, remap, merge, compile, import-dtm)."""

    def test_v1_inspect_validate_and_corruption_rejection(self):
        blob, expected_frames = make_sample_tmr_v1_bytes()
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "v1.tmr")
            write_bytes(p, blob)
            rc, out, err = run_cli("tmr", "inspect", p, "--json")
            self.assertEqual(0, rc, err)
            doc = json.loads(out)
            self.assertEqual(1, doc["header"]["format"])
            self.assertEqual("Mario", doc["info"]["hmnName"])
            self.assertEqual("Fox", doc["info"]["cpuName"])
            self.assertEqual("Battlefield", doc["info"]["stageName"])
            self.assertEqual(1, doc["slotCount"])
            self.assertFalse(doc["slots"][0]["rle"])

            rc, out, err = run_cli("tmr", "validate", p)
            self.assertEqual(0, rc, err)
            self.assertIn("VALID", out)

            parsed = tm_cli.parse_tmr(blob)
            self.assertEqual(expected_frames, parsed["slots"][0]["frames"])

            bad = bytearray(blob)
            bad[40] ^= 0x55
            bad_p = os.path.join(td, "bad.tmr")
            write_bytes(bad_p, bad)
            rc, out, _ = run_cli("tmr", "validate", bad_p, "--json")
            self.assertEqual(1, rc)
            self.assertFalse(json.loads(out)["valid"])

            rec_v2 = tm_cli.compile_tas_script("60f: LSTICK(1.0, 0.0) + X", slot=10, side="cpu")
            v2_blob = bytearray(tm_cli.encode_tmr_v2(rec_v2))
            struct.pack_into(">H", v2_blob, 4, 1)
            lsize = struct.unpack_from(">I", v2_blob, 8)[0]
            struct.pack_into(">I", v2_blob, 12, tm_cli.fnv1a_32(v2_blob[16:lsize]))
            self.assertFalse(tm_cli.validate_tmr(bytes(v2_blob))["valid"])

    def test_v2_rle_odd_even_padding_and_incompressible_fallback(self):
        # 1. Odd run count (3 runs) -> 4 + 30 + 2 pad = 36 B stored; corrupting pad must fail!
        rec_odd = tm_cli.compile_tas_script("10f: A\n10f: B\n10f: X\n")
        blob_odd = bytearray(tm_cli.encode_tmr_v2(rec_odd))
        p_odd = tm_cli.parse_tmr(bytes(blob_odd))
        self.assertTrue(p_odd["slots"][0]["rle"])
        self.assertEqual(3, p_odd["slots"][0]["runCount"])
        self.assertEqual(36, p_odd["slots"][0]["storedPayloadBytes"])
        # Flip last alignment pad byte inside logical size and reseal FNV-1a -> must reject!
        lsize = p_odd["header"]["size"]
        blob_odd[lsize - 1] = 0xFF
        struct.pack_into(">I", blob_odd, 12, tm_cli.fnv1a_32(blob_odd[16:lsize]))
        self.assertFalse(tm_cli.validate_tmr(bytes(blob_odd))["valid"])

        # 2. Even run count (2 runs) -> 4 + 20 = 24 B stored (0 pad bytes)
        rec_even = tm_cli.compile_tas_script("15f: A\n15f: B\n")
        p_even = tm_cli.parse_tmr(tm_cli.encode_tmr_v2(rec_even))
        self.assertTrue(p_even["slots"][0]["rle"])
        self.assertEqual(2, p_even["slots"][0]["runCount"])
        self.assertEqual(24, p_even["slots"][0]["storedPayloadBytes"])

        # 3. Incompressible alternating frames (10 runs for 10 frames -> RLE 104 B >= RAW 80 B -> raw)
        rec_raw = tm_cli.compile_tas_script("repeat 5 { 1f: A; 1f: B }")
        p_raw = tm_cli.parse_tmr(tm_cli.encode_tmr_v2(rec_raw))
        self.assertFalse(p_raw["slots"][0]["rle"])
        self.assertEqual(80, p_raw["slots"][0]["storedPayloadBytes"])

    def test_compile_tas_script_rle_and_press_state(self):
        script = """
        # Dash jump shine combo script
        @hmn Fox
        @cpu Marth
        @stage Final Destination
        10f: LSTICK(1.0, 0.0) + X
        1f: A
        wait 5
        2f: L(0.5) + CSTICK(0.0, -1.0)
        repeat 3 {
            1f: B
            wait 2
        }
        """
        with tempfile.TemporaryDirectory() as td:
            sp = os.path.join(td, "combo.txt")
            tp = os.path.join(td, "combo.tmr")
            write_text(sp, script)
            rc, out, err = run_cli("tmr", "compile", sp, tp, "--slot", "10", "--side", "hmn", "--json")
            self.assertEqual(0, rc, err)
            res = json.loads(out)
            self.assertEqual(2, res["format"])
            self.assertEqual(27, res["frames"])

            blob = read_bytes(tp)
            vr = tm_cli.validate_tmr(blob)
            self.assertTrue(vr["valid"], vr["errors"])
            rec = vr["recording"]
            self.assertEqual(0x07, rec["info"]["hmnKind"])
            self.assertEqual(0x13, rec["info"]["cpuKind"])
            self.assertEqual(0x02, rec["info"]["stage"])
            self.assertEqual(0x02, rec["info"]["hmnSlotsHi"])
            self.assertEqual(0, rec["info"]["flags"])
            self.assertFalse(rec["info"]["fromMatchReplay"])
            sl = rec["slots"][0]
            self.assertTrue(sl["rle"])
            self.assertLess(sl["storedPayloadBytes"], sl["rawPayloadBytes"])
            self.assertEqual(0x0004, sl["frames"][0][0])
            self.assertAlmostEqual(1.0, sl["frames"][0][1], places=5)
            self.assertEqual(0x0001, sl["frames"][10][0])
            self.assertEqual(1, sl["frames"][16][7])
            self.assertEqual(2, sl["frames"][17][7])
            self.assertAlmostEqual(-1.0, sl["frames"][16][4], places=5)
            self.assertEqual(0x0108, sl["frames"][16][0])
            self.assertEqual(0x0002, sl["frames"][18][0])
            self.assertEqual(0, sl["frames"][18][7])

    def test_trim_mirror_remap_merge(self):
        with tempfile.TemporaryDirectory() as td:
            sp1 = os.path.join(td, "a.txt")
            sp2 = os.path.join(td, "b.txt")
            tmr_a = os.path.join(td, "a.tmr")
            tmr_b = os.path.join(td, "b.tmr")
            tmr_trim = os.path.join(td, "trim.tmr")
            tmr_mir = os.path.join(td, "mir.tmr")
            tmr_mir2 = os.path.join(td, "mir2.tmr")
            tmr_rem = os.path.join(td, "rem.tmr")
            tmr_mrg = os.path.join(td, "mrg.tmr")

            write_text(sp1, "20f: LSTICK(0.75, -0.25) + CSTICK(-0.5, 0.0) + A\n20f: B\n")
            write_text(sp2, "15f: LSTICK(-1.0, 0.0) + X\n")
            self.assertEqual(0, run_cli("tmr", "compile", sp1, tmr_a, "--side", "hmn", "--slot", "1")[0])
            self.assertEqual(0, run_cli("tmr", "compile", sp2, tmr_b, "--side", "cpu", "--slot", "2")[0])

            rc, _, err = run_cli("tmr", "merge", tmr_a, tmr_b, tmr_mrg)
            self.assertEqual(0, rc, err)
            merged = tm_cli.parse_tmr(read_bytes(tmr_mrg))
            self.assertEqual(2, merged["slotCount"])

            rc, _, err = run_cli(
                "tmr", "trim", tmr_mrg, tmr_trim, "--start", "15", "--end", "25", "--side", "hmn", "--slot", "1"
            )
            self.assertEqual(0, rc, err)
            tr = tm_cli.parse_tmr(read_bytes(tmr_trim))
            hmn_sl = [s for s in tr["slots"] if s["side"] == 0][0]
            cpu_sl = [s for s in tr["slots"] if s["side"] == 1][0]
            self.assertEqual(10, hmn_sl["frameCount"])
            self.assertEqual(0x0101, hmn_sl["frames"][0][0])
            self.assertEqual(0x0002, hmn_sl["frames"][5][0])
            self.assertEqual(15, cpu_sl["frameCount"])

            self.assertEqual(0, run_cli("tmr", "mirror", tmr_trim, tmr_mir)[0])
            mir = tm_cli.parse_tmr(read_bytes(tmr_mir))
            self.assertAlmostEqual(20.0, mir["placements"][0]["x"], places=4)
            self.assertAlmostEqual(-1.0, mir["placements"][0]["lr"], places=4)
            mhmn = [s for s in mir["slots"] if s["side"] == 0][0]
            self.assertAlmostEqual(-0.75, mhmn["frames"][0][1], places=5)
            self.assertAlmostEqual(0.5, mhmn["frames"][0][3], places=5)
            self.assertEqual(0, tm_cli._f32_bits(mhmn["frames"][5][1]))

            self.assertEqual(0, run_cli("tmr", "mirror", tmr_mir, tmr_mir2)[0])
            mir2 = tm_cli.parse_tmr(read_bytes(tmr_mir2))
            self.assertEqual(tr["slots"][0]["frames"], mir2["slots"][0]["frames"])

            rc, _, err = run_cli("tmr", "remap", tmr_mrg, tmr_rem, "--swap-sides", "--move-slot", "hmn:2", "cpu:12")
            self.assertEqual(0, rc, err)
            rem_blob = read_bytes(tmr_rem)
            rem = tm_cli.parse_tmr(rem_blob)
            keys = sorted((s["sideName"], s["slot"]) for s in rem["slots"])
            self.assertEqual([("cpu", 1), ("cpu", 12)], keys)
            self.assertTrue(tm_cli.validate_tmr(rem_blob)["valid"])

    def test_import_dtm_2port_slice(self):
        hdr = bytearray(256)
        hdr[0:4] = b"DTM\x1a"
        hdr[4:10] = b"RSBE01"
        hdr[10] = 1
        hdr[11] = 0x03
        stream = bytearray()
        for f in range(40):
            if 10 <= f < 20:
                b0 = 0x02
                b1 = 0x00
                tl = 75 if f >= 12 else 0
                ax = 208
                cx = 128
            else:
                b0, b1, tl, ax, cx = 0, 0, 0, 128, 128
            stream.extend(struct.pack("<8B", b0, b1, tl, 0, ax, 128, cx, 128))
            if f == 15:
                stream.extend(struct.pack("<8B", 0x20, 0, 0, 0, 128, 128, 48, 128))
            else:
                stream.extend(struct.pack("<8B", 0, 0, 0, 0, 128, 128, 128, 128))

        with tempfile.TemporaryDirectory() as td:
            dtm_path = os.path.join(td, "movie.dtm")
            out_tmr = os.path.join(td, "slice.tmr")
            write_bytes(dtm_path, bytes(hdr) + bytes(stream))

            rc, out, err = run_cli(
                "tmr", "import-dtm", dtm_path, out_tmr,
                "--start-frame", "10", "--frames", "12", "--p1-port", "0", "--p2-port", "1", "--json"
            )
            self.assertEqual(0, rc, err)
            res = json.loads(out)
            self.assertEqual("RSBE01", res["dtm"]["gameId"])
            self.assertEqual(2, res["slots"])
            self.assertEqual(12, res["frames"])

            blob = read_bytes(out_tmr)
            vr = tm_cli.validate_tmr(blob)
            self.assertTrue(vr["valid"], vr["errors"])
            rec = vr["recording"]
            self.assertEqual(0, rec["info"]["flags"])
            self.assertFalse(rec["info"]["fromMatchReplay"])
            hmn = [s for s in rec["slots"] if s["side"] == 0][0]
            cpu = [s for s in rec["slots"] if s["side"] == 1][0]
            self.assertEqual(0x0001, hmn["frames"][0][0])
            self.assertAlmostEqual(1.0, hmn["frames"][0][1], places=5)
            self.assertEqual(0, hmn["frames"][0][7])
            self.assertEqual(1, hmn["frames"][2][7])
            self.assertEqual(2, hmn["frames"][3][7])
            self.assertEqual(0x0129, cpu["frames"][5][0])
            self.assertAlmostEqual(-1.0, cpu["frames"][5][3], places=5)

            bad_dtm = os.path.join(td, "bad.dtm")
            write_bytes(bad_dtm, b"NOPE" + b"\x00" * 300)
            self.assertNotEqual(0, run_cli("tmr", "import-dtm", bad_dtm, out_tmr)[0])

            # Wiimote bits (0xF0) must be rejected cleanly (variable-stride packets).
            wii_hdr = bytearray(hdr)
            wii_hdr[11] = 0x13
            wii_dtm = os.path.join(td, "wiimote.dtm")
            write_bytes(wii_dtm, bytes(wii_hdr) + bytes(stream))
            rc_w, _, err_w = run_cli("tmr", "import-dtm", wii_dtm, out_tmr)
            self.assertNotEqual(0, rc_w)
            self.assertIn("Wiimote", err_w)

            # Corrupt FAT32 cluster loop must raise CliError instead of OOM.
            loop_img = bytearray(make_synthetic_fat32_image({"Project+/tm/bests-a.bin": b"1234"}))
            fat_off = 32 * 512
            struct.pack_into("<I", loop_img, fat_off + 2 * 4, 2)  # self-loop on root cluster 2
            loop_path = os.path.join(td, "loop.raw")
            write_bytes(loop_path, bytes(loop_img))
            with self.assertRaises(tm_cli.CliError):
                with tm_cli.FatImage(loop_path) as fi:
                    list(fi.listdir(0))


class TestSdSubcommand(unittest.TestCase):
    """Tests for `tm_cli.py sd` (files, v1/v2 bests, dual-slot directories, and FAT32 sd.raw)."""

    def test_bests_v1_v2_file_dir_fallback_and_formats(self):
        bests_a = tm_cli.build_bests_v2_file(
            {2: 14, 18: 8}, {(2, 0x07): 14, (2, 0x16): 6, (18, 0x07): 8}, sequence=4
        )
        bests_b = tm_cli.build_bests_v2_file(
            {2: 25, 17: 12, 25: 6, 27: 11, 28: 9},
            {(2, 0x07): 25, (17, 0x00): 12, (25, 0x07): 6, (27, 0x1C): 11, (28, 0x13): 9},
            sequence=5,
        )
        bests_v1 = make_sample_bests_v1_bytes({1: 9, 3: 21}, sequence=2)
        with tempfile.TemporaryDirectory() as td:
            pa = os.path.join(td, "bests-a.bin")
            pb = os.path.join(td, "bests-b.bin")
            pv1 = os.path.join(td, "legacy-v1.bin")
            write_bytes(pa, bests_a)
            write_bytes(pb, bests_b)
            write_bytes(pv1, bests_v1)

            rc, out, err = run_cli("sd", "bests", pv1, "--format", "json")
            self.assertEqual(0, rc, err)
            v1_doc = json.loads(out)
            self.assertEqual(1, v1_doc["data"]["header"]["format"])
            self.assertEqual(9, v1_doc["data"]["overall"][1])
            self.assertEqual(21, v1_doc["data"]["overall"][3])

            rc, out, err = run_cli("sd", "bests", td, "--format", "json")
            self.assertEqual(0, rc, err)
            doc = json.loads(out)
            self.assertEqual("bests-b.bin", doc["selected"])
            self.assertEqual(5, doc["data"]["header"]["sequence"])
            medals = {(e["slot"], e["scope"], e["fighter"]): (e["score"], e["medal"]) for e in doc["data"]["entries"]}
            self.assertEqual((25, "Gold"), medals[(2, "fighter", "Fox")])
            self.assertEqual((1200, "Gold"), medals[(17, "fighter", "Mario")])
            self.assertEqual((600, "Silver"), medals[(25, "fighter", "Fox")])
            self.assertEqual((11, "Silver"), medals[(27, "fighter", "Diddy Kong")])
            self.assertEqual((9, "Bronze"), medals[(28, "fighter", "Marth")])

            rc, csv_out, err = run_cli("sd", "bests", pa, "--format", "csv")
            self.assertEqual(0, rc, err)
            self.assertIn("slot,mode,scope,fighter_id,fighter,score,medal", csv_out)
            self.assertIn("2,Wavedash / Waveland,fighter,7,Fox,14,Silver", csv_out)

            rc, tbl_out, err = run_cli("sd", "bests", pa, "--format", "table")
            self.assertEqual(0, rc, err)
            self.assertIn("Ganondorf", tbl_out)

            corrupt_b = bytearray(bests_b)
            corrupt_b[50] ^= 0xFF
            write_bytes(pb, corrupt_b)
            rc, out, err = run_cli("sd", "bests", td, "--json")
            self.assertEqual(0, rc, err)
            doc2 = json.loads(out)
            self.assertEqual("bests-a.bin", doc2["selected"])
            self.assertEqual("corrupt", doc2["slots"]["bests-b.bin"]["status"])

    def test_sd_raw_fat32_image_bests_and_settings(self):
        bests_a = tm_cli.build_bests_v2_file({3: 11}, {(3, 0x13): 11}, sequence=0xFFFFFFFF)
        bests_b = tm_cli.build_bests_v2_file({3: 22}, {(3, 0x13): 22}, sequence=1)
        settings_a = make_sample_settings_bytes(sequence=9)
        fat_img = make_synthetic_fat32_image({
            "Project+/tm/bests-a.bin": bests_a,
            "Project+/tm/bests-b.bin": bests_b,
            "Project+/tm/settings-a.bin": settings_a,
        })
        with tempfile.TemporaryDirectory() as td:
            img_path = os.path.join(td, "sd.raw")
            write_bytes(img_path, fat_img)

            rc, out, err = run_cli("sd", "bests", img_path, "--json")
            self.assertEqual(0, rc, err)
            bdoc = json.loads(out)
            self.assertEqual("fat_image", bdoc["mode"])
            self.assertEqual("bests-b.bin", bdoc["selected"])
            self.assertEqual(22, bdoc["data"]["overall"][3])

            rc, out, err = run_cli("sd", "settings", img_path, "--json")
            self.assertEqual(0, rc, err)
            sdoc = json.loads(out)
            self.assertEqual("fat_image", sdoc["mode"])
            self.assertEqual("settings-a.bin", sdoc["selected"])
            self.assertEqual(22, sdoc["data"]["areaCount"])
            self.assertEqual(9, sdoc["data"]["header"]["sequence"])


class TestPackSubcommand(unittest.TestCase):
    """Tests for `tm_cli.py pack` (create, inspect, extract, Zip-Slip defense)."""

    def test_pack_create_inspect_extract_and_corruption(self):
        code = tm_cli.encode_share_code_areas([
            (1, 1, tm_cli.encode_area_fields(1, {"playerPercent": 45})),
            (7, 2, tm_cli.encode_area_fields(7, {"percent": 80, "tdi": 3})),
        ])["code"]
        tmr_blob = tm_cli.encode_tmr_v2(tm_cli.compile_tas_script("12f: LSTICK(1.0, 0.0) + X"))

        with tempfile.TemporaryDirectory() as td:
            tmr_path = os.path.join(td, "drill.tmr")
            pack_path = os.path.join(td, "fox-lab.tmpack")
            out_dir = os.path.join(td, "extracted")
            write_bytes(tmr_path, tmr_blob)

            rc, out, err = run_cli(
                "pack", "create", pack_path, "--name", "Fox Lab Pack", "--author", "PPlus",
                "--share", code, "--tmr", tmr_path, "--notes", "Practice wavedash OoS", "--json"
            )
            self.assertEqual(0, rc, err)
            rc, out, err = run_cli("pack", "inspect", pack_path, "--json")
            self.assertEqual(0, rc, err)
            idoc = json.loads(out)
            self.assertTrue(idoc["valid"])
            self.assertEqual(1, len(idoc["shareChecks"]))
            self.assertEqual(1, len(idoc["recordingChecks"]))

            rc, out, err = run_cli("pack", "extract", pack_path, out_dir, "--json")
            self.assertEqual(0, rc, err)
            edoc = json.loads(out)
            self.assertEqual(3, edoc["count"])
            self.assertEqual(tmr_blob, read_bytes(os.path.join(out_dir, "recordings", "drill.tmr")))

            tampered = os.path.join(td, "tampered.tmpack")
            with zipfile.ZipFile(pack_path, "r") as zin, zipfile.ZipFile(tampered, "w") as zout:
                for info in zin.infolist():
                    data = zin.read(info.filename)
                    if info.filename.endswith(".tmr"):
                        b = bytearray(data)
                        b[20] ^= 0xFF
                        data = bytes(b)
                    zout.writestr(info, data)
            rc, out, _ = run_cli("pack", "inspect", tampered, "--json")
            self.assertEqual(1, rc)
            self.assertFalse(json.loads(out)["valid"])

    def test_pack_rejects_path_traversal_and_symlinks_atomically(self):
        malicious_cases = [
            ("dotdot", [("safe.txt", b"ok"), ("../../evil.txt", b"pwn")]),
            ("nested_dotdot", [("a/b/../../../evil.txt", b"pwn")]),
            ("abs_unix", [("/etc/passwd", b"pwn")]),
            ("drive_win", [("C:\\evil.txt", b"pwn")]),
        ]
        with tempfile.TemporaryDirectory() as td:
            for label, entries in malicious_cases:
                with self.subTest(label=label):
                    zp = os.path.join(td, label + ".tmpack")
                    dest = os.path.join(td, "out_" + label)
                    with zipfile.ZipFile(zp, "w") as zf:
                        zf.writestr("manifest.json", json.dumps({"format": "tmpack", "version": 1}))
                        for name, data in entries:
                            zf.writestr(name, data)
                    rc, _, _ = run_cli("pack", "extract", zp, dest)
                    self.assertNotEqual(0, rc)
                    self.assertFalse(os.path.exists(os.path.join(dest, "safe.txt")))
                    self.assertFalse(os.path.exists(os.path.join(td, "evil.txt")))

            sym_zp = os.path.join(td, "symlink.tmpack")
            with zipfile.ZipFile(sym_zp, "w") as zf:
                zi = zipfile.ZipInfo("link.txt")
                zi.external_attr = (0o120777 << 16)
                zf.writestr(zi, b"../outside")
            rc, _, _ = run_cli("pack", "extract", sym_zp, os.path.join(td, "out_sym"))
            self.assertNotEqual(0, rc)


class TestAtkSubcommand(unittest.TestCase):
    """Tests for `tm_cli.py atk format`."""

    def test_atkdiff_parsing_markdown_brawlcrate_and_json(self):
        log_text = "\n".join([
            "00:12.345 OSReport: starting attack editor dump",
            "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 dmg: 12 -> 15",
            "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 size: 4.5 -> 5.25",
            "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 bkb: 30 -> 45, shld: 0 -> 4",
            "[ATKDIFF] Captain Falcon sub=0x057(AttackS4S) hb=0 dmg: VAR(LA-Int[65]) -> 18",
            "[ATKDIFF] Mr. Game & Watch sub=0x063 hb=1 flags: 0x10000123 -> 0x00000123",
            "[ATKDIFF] Fox sub=0x064(AttackAirHi) hb=2 rehit: 0 -> 3",
            "[ATKDIFF] Fox sub=0x064(AttackAirHi) hb=2 sflags: 0x00200011 -> 0x00000011",
        ])
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "atk.log")
            write_text(p, log_text)

            rc, md_out, err = run_cli("atk", "format", p, "--format", "md")
            self.assertEqual(0, rc, err)
            self.assertIn("| Mario | `0x062 (AttackAirN)` | #0 | Damage (`dmg`) | `12` | `15` | +3 |", md_out)
            self.assertIn("Captain Falcon", md_out)
            self.assertIn("Mr. Game & Watch", md_out)
            self.assertIn("Rebound=OFF", md_out)
            self.assertIn("Front-Only=OFF", md_out)

            rc, bc_out, err = run_cli("atk", "format", p, "--format", "brawlcrate")
            self.assertEqual(0, rc, err)
            self.assertIn("# BrawlCrate PSA Edit Checklist", bc_out)
            self.assertIn("WARNING: overrides VAR(LA-Int[65])", bc_out)
            self.assertIn("#### Special Offensive Collision #2", bc_out)

            rc, js_out, err = run_cli("atk", "format", p, "--format", "json")
            self.assertEqual(0, rc, err)
            jdoc = json.loads(js_out)
            self.assertEqual(7, jdoc["count"])
            self.assertEqual(2, len(jdoc["entries"][2]["changes"]))


class TestTmsSubcommand(unittest.TestCase):
    """Tests for `tm_cli.py tms` (128-byte big-endian TMSV v1 savestate)."""

    def test_tms_inspect_validate_and_crc_checks(self):
        payload = b"RLE_SAVESTATE_PAYLOAD_DATA" * 64
        blob = tm_cli.build_tms_v1(
            payload,
            stage_id=0x2E,
            fighter_kinds=(0x07, 0x15, 0, 0),
            costumes=(1, 3, 0, 0),
            fighter_count=2,
            slot_encoding=2,
            flags=0x00000003,
            layout_hash=0x11223344,
            archives_hash=0x55667788,
            snd_arcs_hash=0x99AABBCC,
            codeset_sig=0xDDEEFF00,
            setup=list(range(1, 15)),
            segment_count=12,
            raw_bytes=len(payload) * 4,
            chunk_count=3,
            max_chunk_bytes=65536,
            frame_number=1234,
            pad32=True,
        )
        self.assertEqual(b"TMSV", blob[0x00:0x04])
        self.assertEqual((1, 128), struct.unpack_from(">HH", blob, 0x04))
        self.assertEqual(0x11223344, struct.unpack_from(">I", blob, 0x0C)[0])
        self.assertEqual(1, struct.unpack_from(">I", blob, 0x1C)[0])
        self.assertEqual(14, struct.unpack_from(">I", blob, 0x1C + 13 * 4)[0])
        self.assertEqual((0x2E, 2, 2), struct.unpack_from(">HBB", blob, 0x54))
        self.assertEqual((0x07, 0x15, 0, 0), struct.unpack_from(">4B", blob, 0x58))
        self.assertEqual((1, 3, 0, 0), struct.unpack_from(">4B", blob, 0x5C))
        self.assertEqual((12, len(payload) * 4, len(payload), 3, 65536, 1234), struct.unpack_from(">6I", blob, 0x60))
        self.assertEqual(zlib.crc32(payload) & 0xFFFFFFFF, struct.unpack_from(">I", blob, 0x78)[0])
        self.assertEqual(zlib.crc32(blob[:124]) & 0xFFFFFFFF, struct.unpack_from(">I", blob, 0x7C)[0])

        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "state.tms")
            write_bytes(p, blob)

            rc, out, err = run_cli("tms", "inspect", p, "--json")
            self.assertEqual(0, rc, err)
            doc = json.loads(out)
            self.assertTrue(doc["valid"])
            self.assertEqual("Pokemon Stadium 2", doc["header"]["stageName"])
            self.assertEqual("Fox", doc["header"]["fighters"][0]["name"])
            self.assertEqual("Falco", doc["header"]["fighters"][1]["name"])
            self.assertEqual("DataDiffRLE", doc["header"]["slotEncodingName"])
            self.assertEqual(["RLE", "DataDiff"], doc["header"]["flagNames"])
            self.assertTrue(doc["header"]["headerCrcOk"])
            self.assertTrue(doc["header"]["payloadCrcOk"])

            # Structural bounds matching src/main/savestate/tms_format.h
            unaligned = tm_cli.build_tms_v1(b"12345", raw_bytes=16)
            self.assertFalse(tm_cli.parse_tms(unaligned)["valid"])
            bad_fc = tm_cli.build_tms_v1(b"12345678", fighter_count=1)
            self.assertFalse(tm_cli.parse_tms(bad_fc)["valid"])
            bad_cc = tm_cli.build_tms_v1(b"12345678", chunk_count=9)
            self.assertFalse(tm_cli.parse_tms(bad_cc)["valid"])

            rc, out, err = run_cli("tms", "validate", p)
            self.assertEqual(0, rc, err)
            self.assertIn("VALID", out)

            bad_hdr = bytearray(blob)
            bad_hdr[0x54] ^= 0x01
            p_bh = os.path.join(td, "bad_hdr.tms")
            write_bytes(p_bh, bad_hdr)
            rc, out, _ = run_cli("tms", "validate", p_bh, "--json")
            self.assertEqual(1, rc)
            self.assertFalse(json.loads(out)["header"]["headerCrcOk"])

            bad_pay = bytearray(blob)
            bad_pay[135] ^= 0x80
            p_bp = os.path.join(td, "bad_pay.tms")
            write_bytes(p_bp, bad_pay)
            rc, out, _ = run_cli("tms", "validate", p_bp, "--json")
            self.assertEqual(1, rc)
            bp_doc = json.loads(out)
            self.assertTrue(bp_doc["header"]["headerCrcOk"])
            self.assertFalse(bp_doc["header"]["payloadCrcOk"])

            p_tr = os.path.join(td, "trunc.tms")
            write_bytes(p_tr, blob[:200])
            self.assertEqual(1, run_cli("tms", "validate", p_tr)[0])


class TestBrepSubcommand(unittest.TestCase):
    """End-to-end tests for `tm_cli.py brep` (.brep inspect & .tmr v2 moment extraction)."""

    @staticmethod
    def _encode_chunk(ctype, raw, deflate=True, flags_extra=0):
        flags = (tm_cli.BREP_FLAG_DEFLATE if deflate else 0) | flags_extra
        stored = zlib.compress(raw) if deflate else raw
        crc = zlib.crc32(stored) & 0xFFFFFFFF
        return struct.pack("<4sIIII", ctype, flags, len(stored), len(raw), crc) + stored

    def _make_sample_brep(self, frame_count=12):
        hdr = bytearray(tm_cli.BREP_MAGIC)
        hdr.extend(struct.pack("<HHI", 1, 0, 32))
        hdr.extend(b"\x11" * 16)

        info = json.dumps({
            "mode": "unranked",
            "build": {"game": "RSBE01", "pplus": "v3.2.1"},
            "players": [
                {"port": 1, "displayName": "P1", "character": "Fox", "characterId": 7, "costume": 1},
                {"port": 2, "displayName": "P2", "character": "Falco", "characterId": 21, "costume": 2},
            ],
        }).encode("utf-8")
        setup = json.dumps({"match_setup": {"stage": 46}, "ports": 3}).encode("utf-8")
        ftsp = json.dumps({
            "blocks": [
                {"name": "owner", "offset": 0, "size": 64},
                {"name": "posture", "offset": 64, "size": 80},
                {"name": "status", "offset": 144, "size": 64},
            ],
            "bytes": 208,
        }).encode("utf-8")

        # Build 2-port FRMS chunk (XOR delta per port).
        frms = bytearray(struct.pack("<IHBB", 100, frame_count, 0x03, 0))
        for p in range(2):
            prev = bytearray(64)
            for fi in range(frame_count):
                pad = bytearray(64)
                btn = 0x0100 if (fi % 3 == p) else 0x0000
                struct.pack_into(">I", pad, 0, btn)
                struct.pack_into("4b", pad, 0x30, 80 if p == 0 else -80, 0, 0, 0)
                if fi == 0:
                    frms.extend(pad)
                else:
                    frms.extend(bytes(a ^ b for a, b in zip(pad, prev)))
                prev = pad
        frms.extend(b"\x00" * (frame_count * 4))  # checksums
        frms.extend(struct.pack("<H", 0))         # parts count

        # Build 2-port FTRM chunk (208 B per frame/port; P2 takes +18% at fi=5 and dies at fi=9).
        blk = 208
        ftrm = bytearray(struct.pack("<IIBBBBI", 100, frame_count, 0x03, 0, 0, 0, blk))
        for p in range(2):
            raw_frames = []
            for fi in range(frame_count):
                b = bytearray(blk)
                dmg = 42.5 if p == 0 else (30.0 if fi < 5 else 48.0)
                st = 0xBD if (p == 1 and fi >= 9) else 0
                struct.pack_into(">f", b, 0x24, dmg)
                struct.pack_into(">3f", b, 64 + 0x0C, -18.5 if p == 0 else 22.25, 5.0, 0.0)
                struct.pack_into(">f", b, 64 + 0x40, 1.0 if p == 0 else -1.0)
                struct.pack_into(">i", b, 144 + 0x34, st)
                raw_frames.append(b)
            for fi in range(frame_count):
                if fi == 0:
                    ftrm.extend(raw_frames[0])
                else:
                    ftrm.extend(bytes(a ^ b for a, b in zip(raw_frames[fi], raw_frames[fi - 1])))

        endg = json.dumps({"complete": True, "lastFrame": 100 + frame_count - 1}).encode("utf-8")

        out = bytearray(hdr)
        out.extend(self._encode_chunk(b"INFO", info))
        out.extend(self._encode_chunk(b"SETP", setup))
        out.extend(self._encode_chunk(b"FTSP", ftsp))
        out.extend(self._encode_chunk(b"FRMS", bytes(frms)))
        out.extend(self._encode_chunk(b"FTRM", bytes(ftrm)))
        endg_off = len(out)
        out.extend(self._encode_chunk(b"ENDG", endg))
        tr_body = struct.pack("<4sII", b"BRPT", endg_off, 100 + frame_count - 1)
        out.extend(tr_body)
        out.extend(struct.pack("<I", zlib.crc32(tr_body) & 0xFFFFFFFF))
        return bytes(out)

    def test_brep_inspect_and_extract_moment_with_ftrm_placements(self):
        blob = self._make_sample_brep(12)
        with tempfile.TemporaryDirectory() as td:
            brep_p = os.path.join(td, "match.brep")
            tmr_p = os.path.join(td, "moment.tmr")
            write_bytes(brep_p, blob)

            rc, out, err = run_cli("brep", "inspect", brep_p, "--json")
            self.assertEqual(0, rc, err)
            doc = json.loads(out)
            self.assertTrue(doc["trailerValid"])
            self.assertEqual("Pokemon Stadium 2", doc["stageName"])
            self.assertEqual(12, doc["totalFrames"])
            kinds = [m["kind"] for m in doc["moments"]]
            self.assertIn("heavy_hit", kinds)
            self.assertIn("stock", kinds)

            rc, out, err = run_cli(
                "brep", "extract", brep_p, tmr_p, "--start-frame", "105", "--frames", "6", "--json"
            )
            self.assertEqual(0, rc, err)
            ext = json.loads(out)
            self.assertEqual("Fox", ext["hmn"])
            self.assertEqual("Falco", ext["cpu"])
            self.assertEqual("Pokemon Stadium 2", ext["stage"])
            self.assertEqual(6, ext["frames"])
            self.assertTrue(ext["usedFighterMemory"])
            self.assertAlmostEqual(-18.5, ext["placements"][0]["x"], places=2)
            self.assertAlmostEqual(42.5, ext["placements"][0]["damage"], places=1)
            self.assertAlmostEqual(22.25, ext["placements"][1]["x"], places=2)
            self.assertAlmostEqual(48.0, ext["placements"][1]["damage"], places=1)

            # Output .tmr v2 must strictly validate and preserve ReplayMoment flag!
            rc, out, err = run_cli("tmr", "validate", tmr_p)
            self.assertEqual(0, rc, err)
            self.assertIn("VALID", out)
            rc, out, err = run_cli("tmr", "inspect", tmr_p)
            self.assertEqual(0, rc, err)
            self.assertIn("Source: From Match Replay", out)
            self.assertIn("Record on First Input=On", out)
            self.assertIn("Fox-Falco-Poke-", out)

            # Corrupt critical INFO CRC must fail cleanly.
            bad = bytearray(blob)
            bad[55] ^= 0xFF
            bad_p = os.path.join(td, "corrupt.brep")
            write_bytes(bad_p, bad)
            self.assertEqual(1, run_cli("brep", "inspect", bad_p)[0])


if __name__ == "__main__":
    unittest.main(verbosity=2)
