#!/usr/bin/env python3
"""Hostile codec & archive fuzzer for tools/tm_cli.py.

Fuzzes every binary/text/zip parser in tm_cli.py with random, truncated,
bit-flipped, integer-boundary, and path-traversal payloads to ensure every
parser rejects malformed input cleanly via CliError (never unhandled exceptions
or unsafe filesystem writes). Scales via TM_FUZZ_ITERS and TM_FUZZ_SEED.
"""
import io
import os
import random
import struct
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import tm_cli


def fuzz_iters(default=250):
    raw = os.environ.get("TM_FUZZ_ITERS", "")
    try:
        v = int(raw)
        if v > 0:
            return max(default, min(v, 5000))
    except ValueError:
        pass
    return default


def fuzz_seed():
    raw = os.environ.get("TM_FUZZ_SEED", "")
    try:
        return int(raw, 0)
    except ValueError:
        return 0x544D434C


def main():
    iters = fuzz_iters(250)
    rng = random.Random(fuzz_seed())

    # 1. Hostile share codes (arbitrary ASCII/unicode/long/corrupt strings).
    for _ in range(iters):
        length = rng.choice([0, 1, 2, 7, 16, 64, 256, 1400, 2200])
        s = "".join(chr(rng.randint(32, 126)) for _ in range(length))
        try:
            tm_cli.decode_share_code(s)
        except tm_cli.CliError:
            pass

    # 2. Hostile .tmr (v1 & v2 RLE), .tms, settings.bin, bests.bin, and .brep blobs.
    parsers = [
        ("tmr", tm_cli.parse_tmr),
        ("tms", tm_cli.parse_tms),
        ("settings", tm_cli.parse_settings_file),
        ("bests", tm_cli.parse_bests_file),
        ("brep", tm_cli.parse_brep),
    ]
    for name, fn in parsers:
        for i in range(iters):
            n = rng.choice([0, 1, 4, 15, 32, 64, 128, 256, 512, rng.randint(0, 1024)])
            blob = bytearray(rng.getrandbits(8) for _ in range(n))
            # Occasionally inject valid magic + valid FNV checksum so deeper body parsers get fuzzed.
            if n >= 32 and (i & 3) == 0:
                if name == "tmr":
                    struct.pack_into(">IHHII", blob, 0, tm_cli.RECORDING_MAGIC, rng.choice([1, 2, 3]), 32, n, 0)
                    chk = tm_cli.fnv1a_32(bytes(blob[16:]))
                    struct.pack_into(">I", blob, 12, chk)
                elif name == "tms" and n >= 128:
                    struct.pack_into(">IHH", blob, 0, tm_cli.TMS_MAGIC, 1, 128)
                    crc = tm_cli.crc32_ieee(bytes(blob[:124]))
                    struct.pack_into(">I", blob, 124, crc)
                elif name == "settings":
                    struct.pack_into(">IHHII", blob, 0, tm_cli.SETTINGS_MAGIC, 1, 32, n, 0)
                    chk = tm_cli.fnv1a_32(bytes(blob[16:]))
                    struct.pack_into(">I", blob, 12, chk)
                elif name == "bests":
                    struct.pack_into(">IHHII", blob, 0, tm_cli.BESTS_MAGIC, rng.choice([1, 2, 3]), 32, n, 0)
                    chk = tm_cli.fnv1a_32(bytes(blob[16:]))
                    struct.pack_into(">I", blob, 12, chk)
            try:
                fn(bytes(blob))
            except tm_cli.CliError:
                pass

    # 2b. Hostile [ATKDIFF] text lines.
    for _ in range(iters):
        line = "[ATKDIFF] " + "".join(chr(rng.randint(32, 126)) for _ in range(rng.randint(0, 160)))
        tm_cli.parse_atkdiff_text(line)

    # 3. Path-traversal & zip-slip defense on .tmpack validator/extractor.
    with tempfile.TemporaryDirectory() as td:
        bad_zip = os.path.join(td, "evil.tmpack")
        manifest = {"schema": 1, "name": "evil", "files": [{"path": "../escape.txt", "sha256": "0" * 64}]}
        with zipfile.ZipFile(bad_zip, "w") as zf:
            import json
            zf.writestr("manifest.json", json.dumps(manifest))
            zf.writestr("../escape.txt", b"pwned")
        out_dir = os.path.join(td, "out")
        os.makedirs(out_dir, exist_ok=True)
        try:
            tm_cli.pack_extract(bad_zip, out_dir)
            raise AssertionError("pack_extract MUST reject '../escape.txt' zip-slip path!")
        except tm_cli.CliError:
            pass
        assert not os.path.exists(os.path.join(td, "escape.txt")), "zip-slip escaped output directory!"

    print(f"test_tm_cli_fuzz: PASS ({iters} iterations x 7 hostile codecs + zip-slip)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
