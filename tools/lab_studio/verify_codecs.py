#!/usr/bin/env python3
"""Cross-validates tools/lab_studio/index.html JavaScript codecs bit-for-bit
against the canonical Python reference in tools/tm_cli.py using Node.js.
"""
import json
import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
sys.path.insert(0, TOOLS)

import tm_cli  # noqa: E402

HTML_PATH = os.path.join(HERE, "index.html")


def extract_js_codecs():
    with open(HTML_PATH, encoding="utf-8") as f:
        html = f.read()
    m = re.search(r"// BEGIN_LAB_STUDIO_CODECS(.*?)// END_LAB_STUDIO_CODECS", html, re.S)
    if not m:
        raise RuntimeError("Missing BEGIN_LAB_STUDIO_CODECS / END_LAB_STUDIO_CODECS markers")
    return m.group(1)


def run_node(js_codecs, test_script):
    node = shutil.which("node")
    if not node:
        raise RuntimeError("node executable not found on PATH")
    full = js_codecs + "\n" + test_script
    proc = subprocess.run([node], input=full, capture_output=True, text=True, timeout=30)
    if proc.returncode != 0:
        raise RuntimeError(f"node failed ({proc.returncode}):\n{proc.stderr}\n{proc.stdout}")
    return json.loads(proc.stdout)


def main():
    js = extract_js_codecs()

    # 1. Share Code vectors (raw + zero-RLE + multi-area)
    gen_bytes = bytes([0, 45, 1, 0, 1, 10, 1, 1, 0, 0, 0, 1, 0, 0, 1, 1])
    cpu_bytes = bytes([0, 75, 1, 1, 2, 3, 2, 1] + [0] * 56)
    sc_py_1 = tm_cli.encode_share_code_areas([(1, 1, gen_bytes)])
    sc_py_2 = tm_cli.encode_share_code_areas([(1, 1, gen_bytes), (7, 2, cpu_bytes)])
    sc_py_dec = tm_cli.decode_share_code(sc_py_2["code"])

    # 2. .tmr v2 RLE vector (compiled via tm_cli TAS compiler)
    tas_src = "1: A\n10: A + LSTICK(1.0, 0.0)\n5: B + CSTICK(0.0, -1.0)\n"
    rec_py = tm_cli.compile_tas_script(tas_src, hmn=0x07, cpu=0x13, stage=0x02, slot=1, side="hmn", name="studio-test")
    tmr_bytes = tm_cli.encode_tmr_v2(rec_py)
    tmr_py = tm_cli.parse_tmr(tmr_bytes)

    # 3. .tms v1 vector
    tms_payload = b"\xDE\xAD\xBE\xEF" * 16  # 64 B (8-byte aligned)
    tms_bytes = tm_cli.build_tms_v1(
        payload=tms_payload,
        stage_id=0x02,
        fighter_kinds=(0x07, 0x13, 0, 0),
        costumes=(0, 2, 0, 0),
        fighter_count=2,
        frame_number=1234,
        raw_bytes=256,
        slot_encoding=1,
        segment_count=4,
        chunk_count=1,
    )
    tms_py = tm_cli.parse_tms(tms_bytes)

    # 4. [ATKDIFF] vector
    atk_text = (
        "[ATKDIFF] Fox sub=0x06B(AttackAirN) hb=0 dmg:12->14, ang:361->45, flags:0x10000000->0x00000000\n"
        "[ATKDIFF] Fox sub=0x06B(AttackAirN) hb=1 rehit:0->4, sflags:0x00000000->0x00200000\n"
    )
    atk_py_md = tm_cli.format_atkdiff_markdown(tm_cli.parse_atkdiff_text(atk_text))
    atk_py_bc = tm_cli.format_atkdiff_brawlcrate(tm_cli.parse_atkdiff_text(atk_text))

    payload = {
        "genHex": gen_bytes.hex(),
        "cpuHex": cpu_bytes.hex(),
        "sc2Code": sc_py_2["code"],
        "tmrHex": tmr_bytes.hex(),
        "tmsHex": tms_bytes.hex(),
        "atkText": atk_text,
    }
    test_js = f"""
    const inp = {json.dumps(payload)};
    function fromHex(h) {{
      const u = new Uint8Array(h.length / 2);
      for (let i = 0; i < u.length; i++) u[i] = parseInt(h.slice(i*2, i*2+2), 16);
      return u;
    }}
    const gen = fromHex(inp.genHex), cpu = fromHex(inp.cpuHex);
    const enc1 = PPLUS_CODECS.encodeShareCodeAreas([[1, 1, gen]]);
    const enc2 = PPLUS_CODECS.encodeShareCodeAreas([[1, 1, gen], [7, 2, cpu]]);
    const dec2 = PPLUS_CODECS.decodeShareCode(inp.sc2Code);
    const tmr = PPLUS_CODECS.parseTmr(fromHex(inp.tmrHex));
    const tms = PPLUS_CODECS.parseTms(fromHex(inp.tmsHex));
    const atkEntries = PPLUS_CODECS.parseAtkdiffText(inp.atkText);
    const atkMd = PPLUS_CODECS.formatAtkdiffMarkdown(atkEntries);
    const atkBc = PPLUS_CODECS.formatAtkdiffBrawlCrate(atkEntries);
    console.log(JSON.stringify({{
      enc1Code: enc1.code,
      enc1Crc: enc1.crc16,
      enc2Code: enc2.code,
      enc2Rle: enc2.compressed,
      dec2Areas: dec2.areas.map(a => ({{id: a.id, name: a.name, fields: a.fields}})),
      tmrFormat: tmr.header.format,
      tmrName: tmr.info.name,
      tmrSlots: tmr.slots.map(s => ({{side: s.side, slot: s.slot, frameCount: s.frameCount, rle: s.rle, firstBtn: s.frames[0][0], lastBtn: s.frames[s.frames.length - 1][0]}})),
      tmsValid: tms.valid,
      tmsHeaderCrc: tms.header.headerCrc,
      tmsPayloadCrc: tms.header.payloadCrc,
      tmsStage: tms.header.stageName,
      tmsFighters: tms.header.fighters.map(f => f.name),
      atkMd,
      atkBc,
    }}));
    """
    res = run_node(js, test_js)

    checks = [
        ("share_single_code_bit_exact", res["enc1Code"] == sc_py_1["code"] and res["enc1Crc"] == sc_py_1["crc16"]),
        ("share_multi_rle_code_bit_exact", res["enc2Code"] == sc_py_2["code"] and res["enc2Rle"] == sc_py_2["compressed"]),
        ("share_decode_fields_match", res["dec2Areas"][0]["fields"]["playerPercent"] == sc_py_dec["areas"][0]["fields"]["playerPercent"]
         and res["dec2Areas"][1]["fields"]["percent"] == sc_py_dec["areas"][1]["fields"]["percent"]),
        ("tmr_v2_rle_decode_match", res["tmrFormat"] == tmr_py["header"]["format"]
         and res["tmrName"] == tmr_py["info"]["name"]
         and res["tmrSlots"][0]["frameCount"] == tmr_py["slots"][0]["frameCount"]
         and res["tmrSlots"][0]["firstBtn"] == tmr_py["slots"][0]["frames"][0][0]
         and res["tmrSlots"][0]["lastBtn"] == tmr_py["slots"][0]["frames"][-1][0]),
        ("tms_v1_crc32_and_fields_match", res["tmsValid"] == tms_py["valid"]
         and res["tmsHeaderCrc"] == tms_py["header"]["headerCrc"]
         and res["tmsPayloadCrc"] == tms_py["header"]["payloadCrc"]
         and res["tmsStage"] == tms_py["header"]["stageName"]
         and res["tmsFighters"] == [f["name"] for f in tms_py["header"]["fighters"]]),
        ("atkdiff_markdown_bit_exact", res["atkMd"] == atk_py_md),
        ("atkdiff_brawlcrate_bit_exact", res["atkBc"] == atk_py_bc),
    ]
    failed = [name for name, ok in checks if not ok]
    for name, ok in checks:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}")
    if failed:
        print("JS result:", json.dumps(res, indent=2))
        return 1
    print(f"lab_studio verify_codecs: {len(checks)} passed, 0 failed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
