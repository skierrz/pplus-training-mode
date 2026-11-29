#!/usr/bin/env python3
"""Generates Canonical Huffman + LZSS compressed Wii menu strings.

Single source of truth: parses canonical host-side string tables directly from:
  - src/menu/drill_list.cpp (kAllRows, kSections, kScenTags, kDrillTags)
  - src/menu/osd_quick.cpp  (choice labels, row names, help strings, status notes)
  - src/menu/names.cpp      (kCharacters, kStages)
so Wii compressed strings and host tables can never drift. Run with --check in check-host.
"""
import pathlib
import re
import sys

_SCRIPT_DIR = str(pathlib.Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from gen_codec import check_or_write, decode_huff_lzss, encode_huff_lzss, format_u8_array

ROOT = pathlib.Path(__file__).resolve().parent.parent
MENU_DIR = ROOT / "src" / "menu"
CREDITS_H = ROOT / "src" / "common" / "credits_modal.h"
OUT_H = MENU_DIR / "menu_strings.h"
OUT_CPP = MENU_DIR / "menu_strings.cpp"


def _unescape_c_str(raw: str) -> str:
    out = []
    i = 0
    n = len(raw)
    while i < n:
        if raw[i] == "\\" and i + 1 < n:
            nxt = raw[i + 1]
            if nxt == '"':
                out.append('"')
            elif nxt == "\\":
                out.append("\\")
            elif nxt == "n":
                out.append("\n")
            elif nxt == "t":
                out.append("\t")
            else:
                raise ValueError(f"Unsupported escape \\{nxt} in {raw!r}")
            i += 2
        else:
            out.append(raw[i])
            i += 1
    return "".join(out)


def _strip_disabled_boot_blocks(src: str) -> str:
    """Drop #if TM_BOOT_CANCEL_ENDURANCE / #if TM_BOOT_EXTRA_CHALLENGES blocks (default 0)."""
    out = []
    skip_depth = 0
    for line in src.splitlines(keepends=True):
        s = line.strip()
        if skip_depth > 0:
            if s.startswith("#if"):
                skip_depth += 1
            elif s.startswith("#endif"):
                skip_depth -= 1
            continue
        if re.match(r"^#if\s+(?:TM_BOOT_CANCEL_ENDURANCE|TM_BOOT_EXTRA_CHALLENGES)\b", s):
            skip_depth = 1
            continue
        out.append(line)
    if skip_depth != 0:
        raise ValueError("Unbalanced #if block while stripping disabled boot drills")
    return "".join(out)


def _strip_line_comments(text: str) -> str:
    out = []
    i = 0
    n = len(text)
    in_str = False
    while i < n:
        ch = text[i]
        if in_str:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                i += 1
                out.append(text[i])
            elif ch == '"':
                in_str = False
            i += 1
            continue
        if ch == '"':
            in_str = True
            out.append(ch)
            i += 1
        elif ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def _find_macro_calls(body: str, macro_name: str) -> list[str]:
    """Return raw argument text inside every macro_name(...) invocation."""
    calls = []
    pat = re.compile(r"\b" + re.escape(macro_name) + r"\s*\(")
    pos = 0
    n = len(body)
    while True:
        m = pat.search(body, pos)
        if not m:
            break
        i = m.end()
        depth = 1
        in_str = False
        start = i
        while i < n and depth > 0:
            ch = body[i]
            if in_str:
                if ch == "\\" and i + 1 < n:
                    i += 2
                    continue
                if ch == '"':
                    in_str = False
            else:
                if ch == '"':
                    in_str = True
                elif ch == "(":
                    depth += 1
                elif ch == ")":
                    depth -= 1
                    if depth == 0:
                        break
            i += 1
        if depth != 0:
            raise ValueError(f"Unclosed {macro_name}(...)")
        calls.append(body[start:i])
        pos = i + 1
    return calls


def _extract_string_literals(text: str) -> list[str]:
    lits = []
    i = 0
    n = len(text)
    while i < n:
        if text[i] == '"':
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\\" and j + 1 < n:
                    j += 2
                else:
                    j += 1
            if j >= n:
                raise ValueError("Unterminated string literal")
            lits.append(_unescape_c_str(text[i + 1 : j]))
            i = j + 1
        else:
            i += 1
    return lits


def _pack_strings(items: list[str]) -> bytes:
    return b"".join(s.encode("ascii") + b"\x00" for s in items)


def _parse_c_string_array(src: str, array_name: str) -> list[str]:
    pat = (
        r"static\s+const\s+char\s*\*(?:\s*const)?\s+"
        + re.escape(array_name)
        + r"\s*\[[^\]]*\]\s*=\s*\{(.*?)\};"
    )
    m = re.search(pat, src, re.S)
    if not m:
        raise ValueError(f"Could not find string array {array_name}")
    body = _strip_line_comments(m.group(1))
    lits = _extract_string_literals(body)
    if not lits:
        raise ValueError(f"Empty string array {array_name}")
    return lits


def _parse_single_c_string(src: str, var_name: str) -> str:
    pat = r"static\s+const\s+char\s+" + re.escape(var_name) + r'\s*\[\s*\]\s*=\s*"((?:[^"\\]|\\.)*)"\s*;'
    m = re.search(pat, src, re.S)
    if not m:
        raise ValueError(f"Could not find string {var_name}")
    return _unescape_c_str(m.group(1))


def _parse_drill_list(path: pathlib.Path) -> list[tuple[str, bytes]]:
    src = _strip_disabled_boot_blocks(path.read_text(encoding="utf-8"))
    entries: list[tuple[str, bytes]] = []

    m_rows = re.search(r"static\s+const\s+LauncherRow\s+kAllRows\s*\[\s*\]\s*=\s*\{(.*?)\n    \};", src, re.S)
    if not m_rows:
        raise ValueError(f"Could not find kAllRows in {path}")
    row_calls = _find_macro_calls(_strip_line_comments(m_rows.group(1)), "TM_LROW")
    if not row_calls:
        raise ValueError(f"No TM_LROW entries in {path}")
    for call in row_calls:
        m_sym = re.match(r"\s*([A-Za-z_][A-Za-z0-9_]*)\s*,", call)
        if not m_sym:
            raise ValueError(f"Missing row symbol in TM_LROW({call!r})")
        sym = m_sym.group(1)
        lits = _extract_string_literals(call)
        if len(lits) != 7:
            raise ValueError(f"Expected 7 string literals in TM_LROW({sym}, ...), got {len(lits)}")
        entries.append((f"row_{sym}", _pack_strings(lits)))

    m_sec = re.search(r"static\s+const\s+LauncherSection\s+kSections\s*\[\s*\]\s*=\s*\{(.*?)\n    \};", src, re.S)
    if not m_sec:
        raise ValueError(f"Could not find kSections in {path}")
    sec_calls = _find_macro_calls(_strip_line_comments(m_sec.group(1)), "TM_LSEC")
    sec_names = []
    for call in sec_calls:
        lits = _extract_string_literals(call)
        if len(lits) != 1:
            raise ValueError(f"Expected 1 string literal in TM_LSEC({call!r})")
        sec_names.append(lits[0])
    entries.append(("sections", _pack_strings(sec_names)))

    entries.append(("scenTags", _pack_strings(_parse_c_string_array(src, "kScenTags"))))
    entries.append(("drillTags", _pack_strings(_parse_c_string_array(src, "kDrillTags"))))
    return entries


def _parse_osd_quick(path: pathlib.Path) -> list[tuple[str, bytes]]:
    src = path.read_text(encoding="utf-8")
    entries: list[tuple[str, bytes]] = []

    for sym, arr in (
        ("oq_presets", "kPresets"),
        ("oq_positions", "kPositions"),
        ("oq_who", "kWho"),
        ("oq_frameMeter", "kFrameMeter"),
        ("oq_timing", "kTiming"),
        ("oq_sparkle", "kSparkle"),
        ("oq_statusNotes", "kStatusNotes"),
        ("oq_mainHelp", "kMainHelp"),
        ("oq_resetHelp", "kResetHelp"),
    ):
        entries.append((sym, _pack_strings(_parse_c_string_array(src, arr))))

    entries.append(("oq_subHelp", _pack_strings([_parse_single_c_string(src, "kSubHelp")])))

    for sym, arr in (
        ("oq_mainNames", "kMainRows"),
        ("oq_subNames", "kSubRows"),
        ("oq_resetNames", "kResetRows"),
    ):
        pat = r"static\s+const\s+QuickRow\s+" + re.escape(arr) + r"\s*\[\s*\]\s*=\s*\{(.*?)\n    \};"
        m = re.search(pat, src, re.S)
        if not m:
            raise ValueError(f"Could not find QuickRow {arr} in {path}")
        calls = _find_macro_calls(_strip_line_comments(m.group(1)), "TM_QROW")
        names = []
        for call in calls:
            lits = _extract_string_literals(call)
            if len(lits) != 1:
                raise ValueError(f"Expected 1 string literal in TM_QROW({call!r})")
            names.append(lits[0])
        if not names:
            raise ValueError(f"No TM_QROW entries in {arr}")
        entries.append((sym, _pack_strings(names)))

    return entries


def _parse_names(path: pathlib.Path) -> tuple[list[tuple[str, bytes]], int, list[int]]:
    src = path.read_text(encoding="utf-8")

    m_chars = re.search(
        r"static\s+const\s+char\s*\*\s*const\s+kCharacters\s*\[\s*\]\s*=\s*\{(.*?)\n    \};",
        src,
        re.S,
    )
    if not m_chars:
        raise ValueError(f"Could not find kCharacters in {path}")
    body = _strip_line_comments(m_chars.group(1))
    chars = []
    for tok in re.finditer(r'"((?:[^"\\]|\\.)*)"|\bNULL\b', body):
        if tok.group(1) is not None:
            chars.append(_unescape_c_str(tok.group(1)))
        else:
            chars.append("")
    if not chars:
        raise ValueError(f"No entries parsed from kCharacters in {path}")

    m_stages = re.search(
        r"static\s+const\s+StageName\s+kStages\s*\[\s*\]\s*=\s*\{(.*?)\n    \};",
        src,
        re.S,
    )
    if not m_stages:
        raise ValueError(f"Could not find kStages in {path}")
    sbody = _strip_line_comments(m_stages.group(1))
    stage_kinds = []
    stage_names = []
    for m_st in re.finditer(r"\{\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*\"((?:[^\"\\]|\\.)*)\"\s*\}", sbody):
        stage_kinds.append(int(m_st.group(1), 0))
        stage_names.append(_unescape_c_str(m_st.group(2)))
    if not stage_names:
        raise ValueError(f"No entries parsed from kStages in {path}")

    entries = [
        ("characters", _pack_strings(chars)),
        ("stages", _pack_strings(stage_names)),
    ]
    return entries, len(chars), stage_kinds


def _parse_credits(path: pathlib.Path) -> tuple[str, bytes]:
    src = path.read_text(encoding="utf-8")
    defines: dict[str, str] = {}
    for m in re.finditer(r'^#define\s+(TM_CREDITS_[A-Z0-9_]+)\s+"((?:[^"\\]|\\.)*)"\s*$', src, re.M):
        defines[m.group(1)] = _unescape_c_str(m.group(2))
    items = [
        defines["TM_CREDITS_TITLE"],
        defines["TM_CREDITS_SUBTITLE"],
        defines["TM_CREDITS_LICENSE"],
    ]
    for i in range(9):
        items.append(defines[f"TM_CREDITS_N{i}"])
        items.append(defines[f"TM_CREDITS_R{i}A"])
        items.append(defines.get(f"TM_CREDITS_R{i}B", ""))
    return ("credits", _pack_strings(items))


def generate() -> tuple[str, str, int, int]:
    entries: list[tuple[str, bytes]] = []
    entries += _parse_drill_list(MENU_DIR / "drill_list.cpp")
    entries += _parse_osd_quick(MENU_DIR / "osd_quick.cpp")
    name_entries, char_count, stage_kinds = _parse_names(MENU_DIR / "names.cpp")
    entries += name_entries
    entries.append(_parse_credits(CREDITS_H))
    entries.append(("browser", _pack_strings(_parse_c_string_array((MENU_DIR / "browser.cpp").read_text(encoding="utf-8"), "kBrowserText"))))

    blob = bytearray()
    offsets: list[tuple[str, int]] = []
    for sym, data in entries:
        offsets.append((sym, len(blob)))
        blob.extend(data)
    raw = bytes(blob)
    if len(raw) > 65535:
        raise RuntimeError(f"menu_strings raw blob {len(raw)} B exceeds u16 offset limit (65535)")
    comp = encode_huff_lzss(raw)
    if decode_huff_lzss(comp, len(raw)) != raw:
        raise RuntimeError("Huff+LZSS round-trip verification failed")

    h_lines = [
        "// Generated by scripts/gen_menu_strings.py - do not edit by hand.",
        "#pragma once",
        "",
        "#include <types.h>",
        "",
        "namespace tm {",
        "namespace menu {",
        "    enum {",
        f"        kMenuStringsRawBytes = {len(raw)},",
        f"        kMenuStringsCompBytes = {len(comp)},",
        f"        kMenuCharCount = {char_count},",
        f"        kMenuStageCount = {len(stage_kinds)}",
        "    };",
        "",
        "    enum MenuStrOff {",
    ]
    for i, (sym, off) in enumerate(offsets):
        comma = "," if i + 1 < len(offsets) else ""
        h_lines.append(f"        kMs_{sym} = {off}{comma}")
    h_lines += [
        "    };",
        "",
        "    extern const u8 kMenuStageKinds[kMenuStageCount];",
        "",
        "    void menuStringsAttach();",
        "    void menuStringsDetach();",
        "    bool menuStringsReady();",
        "    const char* menuStrNth(u16 baseOff, u32 index);",
        "    inline const char* menuStr(u16 offset)",
        "    {",
        "        return menuStrNth(offset, 0u);",
        "    }",
        "}",
        "}",
        "",
    ]

    cpp_lines = [
        "// Generated by scripts/gen_menu_strings.py - do not edit by hand.",
        '#include "menu/menu_strings.h"',
        "",
        '#include "extra/lz77_ascii.h"',
        '#include "main/storage/file_io.h"',
        "",
        "namespace tm {",
        "namespace menu {",
        f"    // Compressed menu strings ({len(comp)} B vs {len(raw)} B raw).",
        "    static const u8 kMenuStringsComp[kMenuStringsCompBytes] = {",
        format_u8_array(comp),
        "    };",
        "",
        "    const u8 kMenuStageKinds[kMenuStageCount] = {",
        format_u8_array(stage_kinds),
        "    };",
        "",
        "    static u8* s_menuStrBuf = NULL;",
        "",
        "    void menuStringsAttach()",
        "    {",
        "        if (s_menuStrBuf != NULL)",
        "        {",
        "            return;",
        "        }",
        "        s_menuStrBuf = storage::allocWriteBuffer(kMenuStringsRawBytes);",
        "        if (s_menuStrBuf == NULL)",
        "        {",
        "            return;",
        "        }",
        "        if (!extra::decompressHuffLzssImpl(kMenuStringsComp, reinterpret_cast<char*>(s_menuStrBuf),",
        "                                           kMenuStringsRawBytes))",
        "        {",
        "            menuStringsDetach();",
        "        }",
        "    }",
        "",
        "    void menuStringsDetach()",
        "    {",
        "        storage::freeWriteBuffer(s_menuStrBuf, storage::kOk);",
        "    }",
        "",
        "    bool menuStringsReady()",
        "    {",
        "        return s_menuStrBuf != NULL;",
        "    }",
        "",
        "    const char* menuStrNth(u16 baseOff, u32 index)",
        "    {",
        "        static const char kEmpty[1] = {0};",
        "        if (s_menuStrBuf == NULL || baseOff >= kMenuStringsRawBytes)",
        "        {",
        "            return kEmpty;",
        "        }",
        "        const char* p = reinterpret_cast<const char*>(s_menuStrBuf) + baseOff;",
        "        const char* end = reinterpret_cast<const char*>(s_menuStrBuf) + kMenuStringsRawBytes;",
        "        while (index > 0u)",
        "        {",
        "            while (p < end && *p != '\\0')",
        "            {",
        "                p++;",
        "            }",
        "            if (p >= end)",
        "            {",
        "                return kEmpty;",
        "            }",
        "            p++;",
        "            index--;",
        "        }",
        "        return p < end ? p : kEmpty;",
        "    }",
        "}",
        "}",
        "",
    ]
    return "\n".join(h_lines), "\n".join(cpp_lines), len(raw), len(comp)


def main() -> int:
    h_text, cpp_text, raw_n, comp_n = generate()
    return check_or_write(
        [(OUT_H, h_text), (OUT_CPP, cpp_text)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_menu_strings.py",
        ok_msg=f"menu_strings: up to date ({comp_n} B compressed / {raw_n} B raw)",
        wrote_msg=(
            f"menu_strings: wrote {OUT_H.name} & {OUT_CPP.name} "
            f"({comp_n} B compressed / {raw_n} B raw, saves {raw_n - comp_n} B)"
        ),
        encoding="utf-8",
    )


if __name__ == "__main__":
    raise SystemExit(main())
