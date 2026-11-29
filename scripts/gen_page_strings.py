#!/usr/bin/env python3
"""Generates compressed Wii page strings AND Wii RowSpec/page builders.

Single source of truth: parses the canonical host-side TM_LABELS_* tables,
Option row arrays, and TM_PAGE(...) definitions directly from
src/main/ui/pages/*.cpp (and page ordering from registry.cpp), then emits:
  - src/main/ui/pages/page_strings.h    (row counts + kPs_* string offsets)
  - src/main/ui/pages/page_strings.cpp  (Huff+LZSS compressed string blob)
  - src/main/ui/pages/page_specs_gen.h  (zero-string-literal Wii page specs)

Run with --check in check-gen and check-host.
"""
from dataclasses import dataclass
import pathlib
import re
import sys

_SCRIPT_DIR = str(pathlib.Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from gen_codec import check_or_write, decode_huff_lzss, encode_huff_lzss, format_u8_array

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGES_DIR = ROOT / "src" / "main" / "ui" / "pages"
OUT_H = PAGES_DIR / "page_strings.h"
OUT_CPP = PAGES_DIR / "page_strings.cpp"
OUT_SPECS = PAGES_DIR / "page_specs_gen.h"

# Macro substitutions used inside TM_L(...) on Wii (__MWERKS__).
WII_MACROS = {
    "NA": "\x01",
    "TM_UNAVAILABLE_LABEL": "\x01",
    "DROPPED": "\x02",
    "TM_DROPPED_LABEL": "\x02",
    "DJC_M": "\x03",
    "TM_DJC_LABEL": "\x03",
    "FLT_M": "\x04",
    "TM_FLOAT_LABEL": "\x04",
}

CPU_EXPANSIONS = {
    "TM_PLAY_SLOT_LABELS_P": (
        'TM_L("Slot 1") TM_L("Slot 2") TM_L("Slot 3") TM_L("Slot 4") '
        'TM_L("Slot 5") TM_L("Slot 6") TM_L("Random Slot")'
    ),
    "TM_DJC_LABELS_P": (
        'TM_L(DJC_M "DJC Nair") TM_L(DJC_M "DJC Fair") TM_L(DJC_M "DJC Bair") '
        'TM_L(DJC_M "DJC Uair") TM_L(DJC_M "DJC Dair")'
    ),
    "TM_FLOAT_LABELS_P": (
        'TM_L(FLT_M "Float Nair") TM_L(FLT_M "Float Fair") TM_L(FLT_M "Float Bair") '
        'TM_L(FLT_M "Float Uair") TM_L(FLT_M "Float Dair")'
    ),
    "TM_SHFFL_LABELS_P": (
        'TM_L("SHFFL Nair") TM_L("SHFFL Fair") TM_L("SHFFL Bair") '
        'TM_L("SHFFL Uair") TM_L("SHFFL Dair")'
    ),
    "TM_FFL_LABELS_P": (
        'TM_L("FFL Nair") TM_L("FFL Fair") TM_L("FFL Bair") '
        'TM_L("FFL Uair") TM_L("FFL Dair")'
    ),
}

# Target leaf macros that stay unexpanded in C++ expressions emitted to Wii.
KEEP_MACROS = {
    "TM_ROW",
    "TM_FIELD",
    "TM_HALF",
    "TM_SIGNED",
    "TM_COUNT",
    "TM_CHOICE_LO",
    "TM_PAGE",
    "TM_L",
    "TM_LABELS_BEGIN",
    "TM_LABELS_EXTERN_BEGIN",
    "TM_LABELS_EXTERN_DECL",
    "TM_LABELS_END",
    "TM_LABELS_ASSERT",
    "TM_STATIC_ASSERT",
}

# Friendly kPs_* names for common format and inline literal data strings.
KNOWN_LIT_NAMES = {
    "%d": "fmt_d",
    "%+d": "fmt_pd",
    "%df": "fmt_df",
    "%+df": "fmt_pdf",
    "%d%%": "fmt_pct",
    "Reset": "pool_reset",
    "Clear": "pool_clear",
}


# ---- Preprocessor host-branch extraction and C comment/macro helpers --------


def _join_continuations(text: str) -> str:
    return re.sub(r"\\\r?\n", " ", text)


def _strip_comments(text: str) -> str:
    """Strip C/C++ comments while preserving string and char literals."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch in ('"', "'"):
            quote = ch
            out.append(ch)
            i += 1
            while i < n:
                c = text[i]
                out.append(c)
                if c == "\\" and i + 1 < n:
                    i += 1
                    out.append(text[i])
                elif c == quote:
                    i += 1
                    break
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            i += 2
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _extract_host_branch(text: str) -> str:
    """Return source lines active when __MWERKS__ is NOT defined (host view)."""
    lines = text.splitlines()
    out = []
    # Stack items: (is_mwerks_cond, parent_active, branch_active)
    stack: list[tuple[bool, bool, bool]] = []
    active = True
    for line in lines:
        s = line.strip()
        if s.startswith("#"):
            m_if = re.match(r"#\s*(ifdef|ifndef|if)\b(.*)", s)
            if m_if:
                kind = m_if.group(1)
                expr = m_if.group(2).strip()
                if kind == "ifdef" and expr == "__MWERKS__":
                    stack.append((True, active, False))
                    active = False
                elif kind == "ifndef" and expr == "__MWERKS__":
                    stack.append((True, active, active))
                else:
                    stack.append((False, active, active))
                if not stack[-1][0] and active:
                    out.append(line)
                continue
            if re.match(r"#\s*else\b", s):
                if stack:
                    is_mw, parent, cur = stack.pop()
                    if is_mw:
                        new_cur = parent and not cur
                        stack.append((True, parent, new_cur))
                        active = new_cur
                    else:
                        stack.append((False, parent, parent))
                        if parent:
                            out.append(line)
                continue
            if re.match(r"#\s*endif\b", s):
                if stack:
                    is_mw, parent, _ = stack.pop()
                    active = parent
                    if not is_mw and active:
                        out.append(line)
                continue
        if active:
            out.append(line)
    return "\n".join(out)


def _parse_func_macros(text: str) -> dict[str, tuple[list[str], str]]:
    """Extract function-like #define NAME(p1, p2) body from preprocessed text."""
    joined = _strip_comments(_join_continuations(text))
    macros: dict[str, tuple[list[str], str]] = {}
    for line in joined.splitlines():
        m = re.match(r"^\s*#\s*define\s+([A-Za-z_]\w*)\(([^)]*)\)\s*(.*)$", line)
        if not m:
            continue
        name = m.group(1)
        if name in KEEP_MACROS:
            continue
        params = [p.strip() for p in m.group(2).split(",") if p.strip()]
        body = m.group(3).strip()
        macros[name] = (params, body)
    return macros


def _split_top_level(text: str, sep: str = ",") -> list[str]:
    """Split text on sep at paren/brace/bracket depth 0, respecting strings."""
    parts = []
    cur = []
    depth = 0
    in_str = None
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if in_str is not None:
            cur.append(ch)
            if ch == "\\" and i + 1 < n:
                i += 1
                cur.append(text[i])
            elif ch == in_str:
                in_str = None
        else:
            if ch in ('"', "'"):
                in_str = ch
                cur.append(ch)
            elif ch in "([{":
                depth += 1
                cur.append(ch)
            elif ch in ")]}":
                depth -= 1
                cur.append(ch)
            elif ch == sep and depth == 0:
                parts.append("".join(cur).strip())
                cur = []
            else:
                cur.append(ch)
        i += 1
    tail = "".join(cur).strip()
    if tail or parts:
        parts.append(tail)
    return parts


def _find_matching(text: str, start: int, open_ch: str, close_ch: str) -> int:
    """Find index of matching close_ch for open_ch at start, respecting strings."""
    assert text[start] == open_ch
    depth = 1
    in_str = None
    i = start + 1
    n = len(text)
    while i < n:
        ch = text[i]
        if in_str is not None:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == in_str:
                in_str = None
        else:
            if ch in ('"', "'"):
                in_str = ch
            elif ch == open_ch:
                depth += 1
            elif ch == close_ch:
                depth -= 1
                if depth == 0:
                    return i
        i += 1
    raise ValueError(f"Unclosed {open_ch!r} in expression")


def _subst_macro_body(body: str, param_map: dict[str, str]) -> str:
    """Substitute macro parameters into body (not inside string literals) and apply ##."""
    out = []
    i = 0
    n = len(body)
    while i < n:
        ch = body[i]
        if ch in ('"', "'"):
            quote = ch
            out.append(ch)
            i += 1
            while i < n:
                c = body[i]
                out.append(c)
                if c == "\\" and i + 1 < n:
                    i += 1
                    out.append(body[i])
                elif c == quote:
                    i += 1
                    break
                i += 1
            continue
        if ch.isalpha() or ch == "_":
            j = i + 1
            while j < n and (body[j].isalnum() or body[j] == "_"):
                j += 1
            tok = body[i:j]
            out.append(param_map.get(tok, tok))
            i = j
            continue
        out.append(ch)
        i += 1
    res = "".join(out)
    # Apply C preprocessor ## token pasting outside strings.
    if "##" in res:
        res = re.sub(r"\s*##\s*", "", res)
    return res


def _expand_macros(expr: str, macros: dict[str, tuple[list[str], str]]) -> str:
    """Iteratively expand known function-like macros in expr."""
    for _ in range(32):
        out = []
        changed = False
        i = 0
        n = len(expr)
        while i < n:
            ch = expr[i]
            if ch in ('"', "'"):
                quote = ch
                out.append(ch)
                i += 1
                while i < n:
                    c = expr[i]
                    out.append(c)
                    if c == "\\" and i + 1 < n:
                        i += 1
                        out.append(expr[i])
                    elif c == quote:
                        i += 1
                        break
                    i += 1
                continue
            if ch.isalpha() or ch == "_":
                j = i + 1
                while j < n and (expr[j].isalnum() or expr[j] == "_"):
                    j += 1
                tok = expr[i:j]
                if tok in macros:
                    k = j
                    while k < n and expr[k].isspace():
                        k += 1
                    if k < n and expr[k] == "(":
                        end = _find_matching(expr, k, "(", ")")
                        raw_args = _split_top_level(expr[k + 1 : end], ",")
                        params, body = macros[tok]
                        if len(raw_args) != len(params):
                            raise ValueError(
                                f"Macro {tok} expected {len(params)} args, got {len(raw_args)}: {expr[i:end+1]}"
                            )
                        pmap = dict(zip(params, raw_args))
                        out.append(_subst_macro_body(body, pmap))
                        i = end + 1
                        changed = True
                        continue
                out.append(tok)
                i = j
                continue
            out.append(ch)
            i += 1
        expr = "".join(out)
        if not changed:
            break
    return expr


# ---- String literal & label table parsing ----------------------------------


def _eval_tm_l_arg(expr: str) -> str:
    """Evaluate a C string-concat expression inside TM_L(...) or string literal."""
    out = []
    pos = 0
    n = len(expr)
    while pos < n:
        if expr[pos].isspace():
            pos += 1
            continue
        if expr[pos] == '"':
            end = pos + 1
            while end < n and expr[end] != '"':
                if expr[end] == "\\" and end + 1 < n:
                    end += 2
                else:
                    end += 1
            raw = expr[pos + 1 : end]
            raw = raw.replace(r"\"", '"').replace(r"\\", "\\")
            out.append(raw)
            pos = end + 1
            continue
        m = re.match(r"[A-Za-z_][A-Za-z0-9_]*", expr[pos:])
        if m:
            tok = m.group(0)
            if tok not in WII_MACROS:
                raise ValueError(f"Unknown macro token {tok!r} in TM_L({expr!r})")
            out.append(WII_MACROS[tok])
            pos += len(tok)
            continue
        raise ValueError(f"Unexpected char {expr[pos]!r} in TM_L({expr!r})")
    return "".join(out)


def _extract_tm_l_items(body: str) -> list[str]:
    for k, v in CPU_EXPANSIONS.items():
        body = body.replace(k, v)
    parts = [_eval_tm_l_arg(m.group(1)) for m in re.finditer(r"TM_L\(([^)]+)\)", body)]
    if not parts:
        raise ValueError("Empty TM_L block")
    return parts


def _extract_c_string_items(body: str) -> list[str]:
    items = []
    for chunk in _split_top_level(body, ","):
        c = chunk.strip()
        if not c:
            continue
        items.append(_eval_tm_l_arg(c))
    if not items:
        raise ValueError("Empty C string array")
    return items


def _pack_strings(items: list[str]) -> bytes:
    return b"".join(p.encode("ascii") + b"\x00" for p in items)


@dataclass
class LabelTable:
    name: str
    ps_sym: str
    items: list[str]
    is_extern: bool


def _parse_all_labels(path: pathlib.Path, prefix: str) -> list[LabelTable]:
    """Discover all namespace-scope label tables inside host view of path."""
    raw = path.read_text(encoding="utf-8")
    host = _strip_comments(_extract_host_branch(raw))
    found: list[tuple[int, LabelTable]] = []

    # 1. TM_LABELS_BEGIN(name) ... TM_LABELS_END and TM_LABELS_EXTERN_BEGIN(name, n) ... TM_LABELS_END
    pat1 = re.compile(
        r"TM_LABELS_(EXTERN_)?BEGIN\s*\(\s*([A-Za-z_]\w*)(?:\s*,[^)]+)?\s*\)(.*?)TM_LABELS_END",
        re.S,
    )
    for m in pat1.finditer(host):
        is_ext = bool(m.group(1))
        name = m.group(2)
        items = _extract_tm_l_items(m.group(3))
        found.append((m.start(), LabelTable(name, f"{prefix}_{name}", items, is_ext)))

    # 2. Namespace-scope (4-space indented) extern/static const char* [const] name[...] = { ... };
    pat2 = re.compile(
        r"^    (extern|static)\s+const\s+char\s*\*(?:\s*const)?\s+([A-Za-z_]\w*)\s*\[[^\]]*\]\s*=\s*\{(.*?)\};",
        re.M | re.S,
    )
    for m in pat2.finditer(host):
        is_ext = m.group(1) == "extern"
        name = m.group(2)
        body = m.group(3)
        # Skip non-string pointer arrays like s_poolCatPtrs.
        if '"' not in body and "TM_L(" not in body:
            continue
        items = _extract_tm_l_items(body) if "TM_L(" in body else _extract_c_string_items(body)
        found.append((m.start(), LabelTable(name, f"{prefix}_{name}", items, is_ext)))

    found.sort(key=lambda x: x[0])
    return [t for _, t in found]


# ---- Option row parsing and expression normalization ------------------------


@dataclass
class ParsedRow:
    kind: str
    flags: str
    offset: str
    lo: str
    hi: str
    default: str
    name: str
    data: str
    on_change: str
    enabled: str


def _simplify_expr(expr: str) -> str:
    """Clean up whitespace, redundant namespaces, and trivial integer parens/ternaries."""
    e = " ".join(expr.split())
    e = e.replace("::tm::ui::pages::", "")
    e = e.replace("::tm::ui::", "")
    e = re.sub(r"\bui::(kKind\w+|kFlag\w+)\b", r"\1", e)

    # Simplify TM_SIGNED(int_lit)
    def _rep_signed(m: re.Match) -> str:
        val = int(m.group(1), 0)
        return "kFlagSigned" if val < 0 else "0"

    e = re.sub(r"\bTM_SIGNED\s*\(\s*(-?(?:0x[0-9A-Fa-f]+|\d+))\s*\)", _rep_signed, e)

    # Simplify constant integer ternary: (0) < 4 ? 80 : 150
    def _rep_tern_lt(m: re.Match) -> str:
        lhs, rhs, tval, fval = int(m.group(1), 0), int(m.group(2), 0), m.group(3), m.group(4)
        return tval if lhs < rhs else fval

    e = re.sub(
        r"\(\s*(-?\d+)\s*\)\s*<\s*(-?\d+)\s*\?\s*(-?\d+)\s*:\s*(-?\d+)",
        _rep_tern_lt,
        e,
    )

    # Simplify 2 * (N)
    e = re.sub(r"\b(\d+)\s*\*\s*\(\s*(\d+)\s*\)", lambda m: str(int(m.group(1)) * int(m.group(2))), e)

    # Simplify (N) - 1 -> N-1
    e = re.sub(r"^\(\s*(-?\d+)\s*\)\s*-\s*1$", lambda m: str(int(m.group(1)) - 1), e)
    # Simplify (X + 1) - 1 -> X
    e = re.sub(r"^\(\s*([A-Za-z0-9_:]+)\s*\+\s*1\s*\)\s*-\s*1$", r"\1", e)
    # Simplify (IDENT) - 1 -> IDENT - 1
    e = re.sub(r"^\(\s*([A-Za-z0-9_:]+)\s*\)\s*-\s*1$", r"\1 - 1", e)
    # Strip outer parens around single token
    e = re.sub(r"^\(\s*([A-Za-z0-9_:+-]+)\s*\)$", r"\1", e)

    # Clean up bitmask "| 0" and "0 |"
    parts = [p.strip() for p in e.split("|")]
    if len(parts) > 1:
        nonzero = [p for p in parts if p != "0"]
        e = " | ".join(nonzero) if nonzero else "0"
    return e


def _parse_host_arrays_and_pages(
    path: pathlib.Path, shared_macros: dict[str, tuple[list[str], str]]
) -> tuple[dict[str, list[ParsedRow]], list[tuple[str, str, str]]]:
    """Parse all Option arrays and TM_PAGE(...) definitions from path's host branch."""
    raw = path.read_text(encoding="utf-8")
    host_raw = _extract_host_branch(raw)
    macros = dict(shared_macros)
    macros.update(_parse_func_macros(host_raw))
    # Also pick up file-level helper macros outside #ifndef (e.g. TM_SCRATCH, TM_OLI_SCR).
    macros.update(_parse_func_macros(raw))

    host = _strip_comments(host_raw)

    # Parse static [const] Option NAME[] = INIT;
    arrays: dict[str, list[ParsedRow]] = {}
    arr_pat = re.compile(r"static\s+(?:const\s+)?Option\s+([A-Za-z_]\w*)\s*\[\s*\]\s*=\s*")
    pos = 0
    while True:
        m = arr_pat.search(host, pos)
        if not m:
            break
        arr_name = m.group(1)
        init_start = m.end()
        # Scan until terminating ';' at depth 0 outside strings.
        depth = 0
        in_str = None
        i = init_start
        n = len(host)
        while i < n:
            ch = host[i]
            if in_str is not None:
                if ch == "\\" and i + 1 < n:
                    i += 2
                    continue
                if ch == in_str:
                    in_str = None
            else:
                if ch in ('"', "'"):
                    in_str = ch
                elif ch in "([{":
                    depth += 1
                elif ch in ")]}":
                    depth -= 1
                elif ch == ";" and depth == 0:
                    break
            i += 1
        init_expr = host[init_start:i].strip()
        pos = i + 1

        expanded = _expand_macros(init_expr, macros).strip()
        if not (expanded.startswith("{") and expanded.endswith("}")):
            raise ValueError(f"Expected brace initializer for Option {arr_name}[] in {path}, got: {expanded[:80]}")
        inner = expanded[1:-1].strip()
        raw_entries = [e for e in _split_top_level(inner, ",") if e]
        rows: list[ParsedRow] = []
        for entry in raw_entries:
            em = re.match(r"^TM_ROW\s*\(", entry)
            if not em:
                raise ValueError(f"Unexpanded Option entry in {path} ({arr_name}): {entry[:100]}")
            end_p = _find_matching(entry, em.end() - 1, "(", ")")
            if entry[end_p + 1 :].strip():
                raise ValueError(f"Trailing tokens after TM_ROW(...) in {path}: {entry}")
            args = _split_top_level(entry[em.end() : end_p], ",")
            if len(args) != 10:
                raise ValueError(f"Expected 10 args to TM_ROW in {path}, got {len(args)}: {entry}")
            kind, flags, offset, lo, hi, default, name_lit, data, on_change, enabled = args
            name_val = _eval_tm_l_arg(name_lit)
            rows.append(
                ParsedRow(
                    kind=_simplify_expr(kind),
                    flags=_simplify_expr(flags),
                    offset=_simplify_expr(offset),
                    lo=_simplify_expr(lo),
                    hi=_simplify_expr(hi),
                    default=_simplify_expr(default),
                    name=name_val,
                    data=" ".join(data.split()),
                    on_change=_simplify_expr(on_change),
                    enabled=_simplify_expr(enabled),
                )
            )
        arrays[arr_name] = rows

    # Parse extern const Page kVar = TM_PAGE("Title", kArr);
    pages: list[tuple[str, str, str]] = []
    page_pat = re.compile(
        r'extern\s+const\s+Page\s+([A-Za-z_]\w*)\s*=\s*TM_PAGE\s*\(\s*("[^"]*")\s*,\s*([A-Za-z_]\w*)\s*\)\s*;'
    )
    for m in page_pat.finditer(host):
        pages.append((m.group(1), _eval_tm_l_arg(m.group(2)), m.group(3)))

    return arrays, pages


# ---- Page registry & string pool --------------------------------------------


class StringPool:
    """Ordered string pool with automatic byte-content deduplication."""

    def __init__(self) -> None:
        self.entries: list[tuple[str, bytes]] = []
        self._by_sym: dict[str, bytes] = {}
        self._lit_map: dict[str, str] = {}
        self._lit_counter = 0

    def add(self, sym: str, data: bytes) -> str:
        if sym in self._by_sym:
            if self._by_sym[sym] != data:
                raise ValueError(f"Conflicting string pool entry for {sym}")
            return sym
        self._by_sym[sym] = data
        self.entries.append((sym, data))
        return sym

    def intern_literal(self, text: str) -> str:
        if text in self._lit_map:
            return self._lit_map[text]
        if text in KNOWN_LIT_NAMES:
            sym = KNOWN_LIT_NAMES[text]
        else:
            self._lit_counter += 1
            sym = f"lit_{self._lit_counter}"
        self.add(sym, text.encode("ascii") + b"\x00")
        self._lit_map[text] = sym
        return sym

    def build(self) -> tuple[bytes, list[tuple[str, int]]]:
        blob = bytearray()
        seen: dict[bytes, int] = {}
        offsets: list[tuple[str, int]] = []
        for sym, data in self.entries:
            if data in seen:
                offsets.append((sym, seen[data]))
            else:
                off = len(blob)
                seen[data] = off
                offsets.append((sym, off))
                blob.extend(data)
        return bytes(blob), offsets


# ---- RowSpec emitter --------------------------------------------------------


def _is_string_literal(expr: str) -> bool:
    s = expr.strip()
    return len(s) >= 2 and s[0] == '"' and s[-1] == '"'


def _resolve_row_fields(
    row: ParsedRow,
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
    strs: list[str],
    extra: list[str],
    cbs: list[str],
    gates: list[str],
) -> tuple[str, str, str, str, str, str, str, int, int]:
    """Resolve one ParsedRow into RowSpec initializer tuple."""
    lo = row.lo
    hi = row.hi
    data_expr = row.data

    # Resolve TM_COUNT(tbl) in hi using parsed label counts.
    def _rep_count(m: re.Match) -> str:
        tname = m.group(1)
        tbl = local_labels.get(tname) or extern_labels.get(tname)
        if tbl is None:
            raise ValueError(f"Unknown table {tname} in TM_COUNT({tname}) for row {row.name!r}")
        return str(len(tbl.items))

    if "TM_COUNT(" in hi:
        hi = re.sub(r"TM_COUNT\s*\(\s*([A-Za-z_]\w*)\s*\)", _rep_count, hi)
        hi = re.sub(r"^(\d+)\s*-\s*1$", lambda m: str(int(m.group(1)) - 1), hi.strip())

    # Resolve dataIdx
    if data_expr == "NULL":
        data_idx = "0xFF"
    elif _is_string_literal(data_expr):
        lit_val = _eval_tm_l_arg(data_expr)
        ps_sym = f"kPs_{pool.intern_literal(lit_val)}"
        if ps_sym not in strs:
            strs.append(ps_sym)
        data_idx = str(strs.index(ps_sym))
    else:
        tbl = local_labels.get(data_expr) or extern_labels.get(data_expr)
        if tbl is not None:
            ps_sym = f"kPs_{tbl.ps_sym}"
            if ps_sym not in strs:
                strs.append(ps_sym)
            data_idx = str(strs.index(ps_sym))
            if row.kind == "kKindChoice":
                lo = "TM_CHOICE_LO"
        else:
            if data_expr not in extra:
                extra.append(data_expr)
            idx = extra.index(data_expr)
            if idx >= 15:
                raise ValueError(f"Too many extra pointers ({len(extra)}) for row {row.name!r}")
            data_idx = f"0x{0xF0 + idx:02X}"

    if len(strs) > 240:
        raise ValueError(f"Too many string table entries ({len(strs)})")

    if row.on_change == "NULL":
        cb_idx = 0
    else:
        if row.on_change not in cbs:
            cbs.append(row.on_change)
        cb_idx = cbs.index(row.on_change)

    if row.enabled == "NULL":
        gate_idx = 0
    else:
        if row.enabled not in gates:
            gates.append(row.enabled)
        gate_idx = gates.index(row.enabled)

    # Ensure clean cast on offset if it has arithmetic outside static_cast<u16>(...).
    off = row.offset
    if "+" in off and not off.startswith("TM_FIELD("):
        already_wrapped = False
        if off.startswith("static_cast<u16>(") and off.endswith(")"):
            already_wrapped = _find_matching(off, len("static_cast<u16>"), "(", ")") == len(off) - 1
        if not already_wrapped:
            off = f"static_cast<u16>({off})"

    flags = row.flags
    if flags != "0" and ("TM_HALF(" in flags or "|" in flags):
        flags = f"static_cast<u8>({flags})"

    lo_c = lo if lo in ("0", "1", "TM_CHOICE_LO") else f"static_cast<s8>({lo})"
    def_c = row.default if row.default in ("0", "1") else f"static_cast<s8>({row.default})"
    hi_c = hi if re.match(r"^-?\d+$", hi) else f"static_cast<s16>({hi})"

    return (row.kind, flags, off, lo_c, def_c, hi_c, data_idx, cb_idx, gate_idx)


def _format_specs_block(
    rows: list[ParsedRow],
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
    prefix: str = "",
) -> tuple[list[str], str, str, str, str]:
    """Emit static const kStrs/kExtra/kCbs/kGates/kSpecs arrays and return arg names."""
    strs: list[str] = []
    extra: list[str] = []
    cbs: list[str] = ["NULL"]
    gates: list[str] = ["NULL"]
    spec_rows = [
        _resolve_row_fields(r, local_labels, extern_labels, pool, strs, extra, cbs, gates)
        for r in rows
    ]

    lines: list[str] = []
    strs_name = f"k{prefix}Strs"
    extra_name = f"k{prefix}Extra"
    cbs_name = f"k{prefix}Cbs"
    gates_name = f"k{prefix}Gates"
    specs_name = f"k{prefix}Specs"

    if strs:
        lines.append(f"        static const u16 {strs_name}[{len(strs)}] = {{")
        for i in range(0, len(strs), 4):
            chunk = ", ".join(strs[i : i + 4])
            comma = "," if i + 4 < len(strs) else ""
            lines.append(f"            {chunk}{comma}")
        lines.append("        };")
    if extra:
        lines.append(f"        static const void* const {extra_name}[{len(extra)}] = {{")
        lines.append("            " + ", ".join(extra))
        lines.append("        };")
    if len(cbs) > 1:
        lines.append(f"        static void (*const {cbs_name}[{len(cbs)}])() = {{")
        for i in range(0, len(cbs), 4):
            chunk = ", ".join(cbs[i : i + 4])
            comma = "," if i + 4 < len(cbs) else ""
            lines.append(f"            {chunk}{comma}")
        lines.append("        };")
    if len(gates) > 1:
        lines.append(f"        static bool (*const {gates_name}[{len(gates)}])() = {{")
        for i in range(0, len(gates), 4):
            chunk = ", ".join(gates[i : i + 4])
            comma = "," if i + 4 < len(gates) else ""
            lines.append(f"            {chunk}{comma}")
        lines.append("        };")

    lines.append(f"        static const RowSpec {specs_name}[{len(spec_rows)}] = {{")
    for idx, (kind, flags, off, lo, df, hi, didx, cb, gt) in enumerate(spec_rows):
        comma = "," if idx + 1 < len(spec_rows) else ""
        lines.append(f"            {{{kind}, {flags}, {off}, {lo}, {df}, {hi}, {didx}, {cb}, {gt}, 0}}{comma}")
    lines.append("        };")

    return (
        lines,
        strs_name if strs else "NULL",
        extra_name if extra else "NULL",
        cbs_name if len(cbs) > 1 else "NULL",
        gates_name if len(gates) > 1 else "NULL",
    )


# ---- Special compact-loop page emitters ------------------------------------


def _emit_standard_tu(
    guard: str,
    init_fn: str,
    count_const: str,
    names_sym: str,
    page_specs: list[tuple[str, list[ParsedRow]]],
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
    pre_lines: list[str] | None = None,
    post_lines: list[str] | None = None,
) -> list[str]:
    all_rows = [r for _, rows in page_specs for r in rows]
    pool.add(names_sym, _pack_strings([r.name for r in all_rows]))

    lines = [f"#ifdef {guard}"]
    for pvar, _ in page_specs:
        lines.append(f"    extern Page {pvar} = {{NULL, NULL, 0, {{0, 0, 0}}}};")
    lines.append("")
    lines.append(f"    Option* {init_fn}(Option* buf)")
    lines.append("    {")
    for ln in pre_lines or []:
        lines.append(f"        {ln}")

    spec_lines, s_arg, e_arg, c_arg, g_arg = _format_specs_block(
        all_rows, local_labels, extern_labels, pool
    )
    lines.extend(spec_lines)

    first_var = page_specs[0][0]
    if len(page_specs) == 1 and not post_lines:
        lines.append(
            f"        return fillPageRows({first_var}, buf, {count_const}, kSpecs, kPs_{names_sym}, "
            f"{s_arg}, {e_arg}, {c_arg}, {g_arg});"
        )
    else:
        lines.append(
            f"        Option* end = fillPageRows({first_var}, buf, {count_const}, kSpecs, kPs_{names_sym}, "
            f"{s_arg}, {e_arg}, {c_arg}, {g_arg});"
        )
        if len(page_specs) > 1:
            off = len(page_specs[0][1])
            lines.append(f"        {first_var}.count = {off};")
            for pvar, rows in page_specs[1:]:
                lines.append(f"        {pvar}.options = buf + {off};")
                lines.append(f"        {pvar}.count = {len(rows)};")
                off += len(rows)
        for ln in post_lines or []:
            lines.append(f"        {ln}")
        lines.append("        return end;")
    lines.append("    }")
    lines.append("#endif")
    return lines


def _emit_osd_menu(
    arrays: dict[str, list[ParsedRow]],
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
) -> tuple[list[str], int]:
    head_rows = arrays["kRows"]
    indiv_rows = arrays["kIndivRows"]
    total = len(head_rows) + len(indiv_rows)

    pool.add("osd_names", _pack_strings([r.name for r in head_rows]))
    pool.add("osd_indiv_names", _pack_strings([r.name for r in indiv_rows]))

    # Separate standard osdRowEdited toggles from any inserted special rows.
    toggle_offsets: list[str] = []
    gated_toggles: list[tuple[int, str]] = []
    special_rows: list[tuple[int, ParsedRow]] = []
    for r in indiv_rows:
        if r.kind == "kKindToggle" and r.default == "0" and r.data == "NULL" and r.on_change == "osdRowEdited":
            t_idx = len(toggle_offsets)
            toggle_offsets.append(r.offset)
            if r.enabled != "NULL":
                gated_toggles.append((t_idx, r.enabled))
        else:
            special_rows.append((len(toggle_offsets), r))

    spec_lines, s_arg, e_arg, c_arg, g_arg = _format_specs_block(
        head_rows, local_labels, extern_labels, pool
    )

    lines = [
        "#ifdef TM_PAGE_GEN_OSD_MENU",
        "    extern Page kOsdMenu = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kOsdIndividual = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    Option* initOsdMenuPage(Option* buf)",
        "    {",
    ]
    lines.extend(spec_lines)
    lines.append(f"        static const u16 kToggleOffsets[{len(toggle_offsets)}] = {{")
    for i in range(0, len(toggle_offsets), 3):
        chunk = ", ".join(toggle_offsets[i : i + 3])
        comma = "," if i + 3 < len(toggle_offsets) else ""
        lines.append(f"            {chunk}{comma}")
    lines.append("        };")
    lines.append(
        f"        Option* ibuf = fillPageRows(kOsdMenu, buf, {len(head_rows)}, kSpecs, kPs_osd_names, "
        f"{s_arg}, {e_arg}, {c_arg}, {g_arg});"
    )
    lines.append("        const char* nm = pageStr(kPs_osd_indiv_names);")
    lines.append("        int dst = 0;")
    lines.append(f"        for (int i = 0; i < {len(toggle_offsets)}; i++)")
    lines.append("        {")
    for before_idx, sp in special_rows:
        sp_data = "NULL"
        if _is_string_literal(sp.data):
            sp_data = f"pageStr(kPs_{pool.intern_literal(_eval_tm_l_arg(sp.data))})"
        elif sp.data != "NULL":
            sp_data = sp.data
        lines += [
            f"            if (i == {before_idx})",
            "            {",
            "                Option& sp = ibuf[dst++];",
            f"                sp.kind = {sp.kind};",
            f"                sp.flags = static_cast<u8>({sp.flags});",
            f"                sp.offset = {sp.offset};",
            f"                sp.min = static_cast<u8>({sp.lo});",
            f"                sp.def = static_cast<s8>({sp.default});",
            f"                sp.max = static_cast<s16>({sp.hi});",
            "                sp.name = nm;",
            f"                sp.data = {sp_data};",
            f"                sp.onChange = {sp.on_change};",
            f"                sp.enabled = {sp.enabled};",
            "                while (*nm++ != '\\0') {}",
            "            }",
        ]
    lines += [
        "            Option& o = ibuf[dst++];",
        "            o.kind = kKindToggle;",
        "            o.offset = kToggleOffsets[i];",
        "            o.def = 0;",
        "            o.max = 1;",
        "            o.name = nm;",
        "            o.onChange = osdRowEdited;",
    ]
    for g_idx, g_fn in gated_toggles:
        lines += [
            f"            if (i == {g_idx})",
            "            {",
            f"                o.enabled = {g_fn};",
            "            }",
        ]
    lines += [
        "            while (*nm++ != '\\0') {}",
        "        }",
        "        kOsdIndividual.options = ibuf;",
        f"        kOsdIndividual.count = {len(indiv_rows)};",
        "        osdSyncSaveLabel();",
        f"        return ibuf + {len(indiv_rows)};",
        "    }",
        "#endif",
    ]
    return lines, total


def _emit_stage_cast(
    arrays: dict[str, list[ParsedRow]],
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
) -> tuple[list[str], int]:
    rows = arrays["kRows"]
    total = len(rows)

    # Split into head (non-cast), cast choice rows, and tail (e.g. Olimar menu).
    cast_start = 0
    while cast_start < total and not (
        rows[cast_start].kind == "kKindChoice"
        and rows[cast_start].flags == "kFlagHideWhenDisabled"
        and rows[cast_start].on_change in ("main::extraStageOptionsChanged", "main::extraCharacterRng")
    ):
        cast_start += 1
    cast_end = cast_start
    while cast_end < total and (
        rows[cast_end].kind == "kKindChoice"
        and rows[cast_end].flags == "kFlagHideWhenDisabled"
        and rows[cast_end].on_change in ("main::extraStageOptionsChanged", "main::extraCharacterRng")
        and rows[cast_end].default == "0"
    ):
        cast_end += 1

    head_rows = rows[:cast_start]
    cast_rows = rows[cast_start:cast_end]
    tail_rows = rows[cast_end:]
    if not cast_rows:
        raise ValueError("stage_cast.cpp: expected compact CastRowSpec choice rows")

    pool.add("cast_head_names", _pack_strings([r.name for r in head_rows]))
    pool.add("cast_names", _pack_strings([r.name for r in cast_rows + tail_rows]))

    head_spec_lines, hs_arg, he_arg, hc_arg, hg_arg = _format_specs_block(
        head_rows, local_labels, extern_labels, pool, prefix="Head"
    )

    cast_lbls: list[str] = []
    cast_gates: list[str] = []
    cast_specs: list[tuple[str, str, int, int, int]] = []
    for r in cast_rows:
        tbl = local_labels.get(r.data)
        if tbl is None:
            raise ValueError(f"stage_cast.cpp: unknown label table {r.data!r} on row {r.name!r}")
        ps = f"kPs_{tbl.ps_sym}"
        if ps not in cast_lbls:
            cast_lbls.append(ps)
        if r.enabled not in cast_gates:
            cast_gates.append(r.enabled)
        # r.hi is "COUNT - 1"
        m_cnt = re.match(r"^(.+?)\s*-\s*1$", r.hi)
        count_expr = m_cnt.group(1).strip() if m_cnt else f"({r.hi}) + 1"
        is_stage = 1 if r.on_change == "main::extraStageOptionsChanged" else 0
        cast_specs.append((r.offset, count_expr, cast_lbls.index(ps), cast_gates.index(r.enabled), is_stage))

    lines = [
        "#ifdef TM_PAGE_GEN_STAGE_CAST",
        "    struct CastRowSpec {",
        "        u16 offset;",
        "        u8 count;",
        "        u8 labelIdx;",
        "        u8 gateIdx;",
        "        u8 isStage;",
        "    };",
        "",
        "    extern Page kStageCast = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    Option* initStageCastPage(Option* buf)",
        "    {",
        "        s_stageCastRows = buf;",
        f"        static const u16 kCastLblOffs[{len(cast_lbls)}] = {{",
    ]
    for i in range(0, len(cast_lbls), 4):
        chunk = ", ".join(cast_lbls[i : i + 4])
        comma = "," if i + 4 < len(cast_lbls) else ""
        lines.append(f"            {chunk}{comma}")
    lines.append("        };")
    lines.append(f"        static bool (*const kCastGates[{len(cast_gates)}])() = {{")
    for i in range(0, len(cast_gates), 4):
        chunk = ", ".join(cast_gates[i : i + 4])
        comma = "," if i + 4 < len(cast_gates) else ""
        lines.append(f"            {chunk}{comma}")
    lines.append("        };")
    lines.append(f"        static const CastRowSpec kCastSpecs[{len(cast_specs)}] = {{")
    for idx, (off, cnt, lidx, gidx, is_st) in enumerate(cast_specs):
        comma = "," if idx + 1 < len(cast_specs) else ""
        lines.append(f"            {{{off}, {cnt}, {lidx}, {gidx}, {is_st}}}{comma}")
    lines.append("        };")
    lines.extend(head_spec_lines)
    lines += [
        f"        fillPageRows(kStageCast, buf, {len(head_rows)}, kHeadSpecs, kPs_cast_head_names, "
        f"{hs_arg}, {he_arg}, {hc_arg}, {hg_arg});",
        "        const char* nm = pageStr(kPs_cast_names);",
        f"        for (int i = 0; i < {len(cast_specs)}; i++)",
        "        {",
        "            const CastRowSpec& sp = kCastSpecs[i];",
        f"            Option& o = buf[{len(head_rows)} + i];",
        "            o.kind = kKindChoice;",
        "            o.flags = kFlagHideWhenDisabled;",
        "            o.offset = sp.offset;",
        "            o.min = TM_CHOICE_LO;",
        "            o.def = 0;",
        "            o.max = static_cast<s16>(sp.count - 1);",
        "            o.name = nm;",
        "            o.data = pageStr(kCastLblOffs[sp.labelIdx]);",
        "            o.onChange = sp.isStage ? main::extraStageOptionsChanged : main::extraCharacterRng;",
        "            o.enabled = kCastGates[sp.gateIdx];",
        "            while (*nm++ != '\\0') {}",
        "        }",
    ]
    for tidx, tr in enumerate(tail_rows):
        row_pos = len(head_rows) + len(cast_specs) + tidx
        lines += [
            f"        {{",
            f"            Option& o = buf[{row_pos}];",
            f"            o.kind = {tr.kind};",
            f"            o.flags = static_cast<u8>({tr.flags});",
            f"            o.offset = {tr.offset};",
            f"            o.min = static_cast<u8>({tr.lo});",
            f"            o.def = static_cast<s8>({tr.default});",
            f"            o.max = static_cast<s16>({tr.hi});",
            "            o.name = nm;",
            f"            o.data = {tr.data};",
            f"            o.onChange = {tr.on_change};",
            f"            o.enabled = {tr.enabled};",
            "            while (*nm++ != '\\0') {}",
            "        }",
        ]
    lines += [
        "        kStageCast.count = kStageCastRowCount;",
        "        return buf + kStageCastRowCount;",
        "    }",
        "#endif",
    ]
    return lines, total


def _assert_mirror_pair(file_label: str, hmn: list[ParsedRow], cpu: list[ParsedRow]) -> None:
    if len(hmn) != len(cpu):
        raise ValueError(f"{file_label}: P1/CPU row count mismatch ({len(hmn)} vs {len(cpu)})")
    for i, (h, c) in enumerate(zip(hmn, cpu)):
        h_flags = h.flags.replace("[0]", "[SIDE]", 1).replace("hmnChance", "SIDEChance")
        c_flags = c.flags.replace("[1]", "[SIDE]", 1).replace("cpuChance", "SIDEChance")
        if h_flags != c_flags:
            raise ValueError(f"{file_label}: P1/CPU row {i} ({h.name!r}) differs in flags: {h.flags!r} vs {c.flags!r}")
        for attr in ("kind", "lo", "hi", "default", "name", "data"):
            if getattr(h, attr) != getattr(c, attr):
                raise ValueError(
                    f"{file_label}: P1/CPU row {i} ({h.name!r}) differs in {attr}: "
                    f"{getattr(h, attr)!r} vs {getattr(c, attr)!r}"
                )


def _emit_color_overlays(
    arrays: dict[str, list[ParsedRow]],
    local_labels: dict[str, LabelTable],
    pool: StringPool,
) -> tuple[list[str], int]:
    hmn = arrays["kHmnRows"]
    cpu = arrays["kCpuRows"]
    _assert_mirror_pair("color_overlays.cpp", hmn, cpu)
    n = len(hmn)
    if hmn[0].offset != "TM_FIELD(overlay[0].preset)" or cpu[0].offset != "TM_FIELD(overlay[1].preset)":
        raise ValueError("color_overlays.cpp: row 0 must be overlay[side].preset")
    groups: list[int] = []
    for i in range(1, n):
        mh = re.match(r"^TM_FIELD\(overlay\[0\]\.groups\[(\d+)\]\)$", hmn[i].offset)
        mc = re.match(r"^TM_FIELD\(overlay\[1\]\.groups\[(\d+)\]\)$", cpu[i].offset)
        if not mh or not mc or mh.group(1) != mc.group(1):
            raise ValueError(f"color_overlays.cpp: row {i} field mismatch ({hmn[i].offset} vs {cpu[i].offset})")
        if hmn[i].on_change != hmn[1].on_change or cpu[i].on_change != cpu[1].on_change:
            raise ValueError(f"color_overlays.cpp: row {i} callback drift")
        groups.append(int(mh.group(1)))

    pool.add("ov_names", _pack_strings([r.name for r in hmn]))
    preset_ps = f"kPs_{local_labels[hmn[0].data].ps_sym}"
    color_ps = f"kPs_{local_labels[hmn[1].data].ps_sym}"
    grp_list = ", ".join(str(g) for g in groups)

    lines = [
        "#ifdef TM_PAGE_GEN_COLOR_OVERLAYS",
        "    extern Page kHmnOverlays = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuOverlays = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    Option* initOverlayPages(Option* buf)",
        "    {",
        f"        static const u8 kGroups[{len(groups)}] = {{{grp_list}}};",
        "        const char* nm = pageStr(kPs_ov_names);",
        f"        const char* preset = pageStr({preset_ps});",
        f"        const char* col = pageStr({color_ps});",
        "        const u16 base0 = TM_FIELD(overlay[0]);",
        "        const u16 delta = static_cast<u16>(TM_FIELD(overlay[1]) - base0);",
        f"        for (int i = 0; i < {n}; i++)",
        "        {",
        "            Option& h = buf[i];",
        "            h.kind = kKindChoice;",
        "            h.flags = 0;",
        "            h.offset = i == 0 ? TM_FIELD(overlay[0].preset) : static_cast<u16>(TM_FIELD(overlay[0].groups[0]) + kGroups[i - 1]);",
        "            h.min = TM_CHOICE_LO;",
        "            h.def = 0;",
        f"            h.max = static_cast<s16>(i == 0 ? ({hmn[0].hi}) : ({hmn[1].hi}));",
        "            h.name = nm;",
        "            h.data = i == 0 ? preset : col;",
        f"            h.onChange = i == 0 ? {hmn[0].on_change} : {hmn[1].on_change};",
        "            h.enabled = NULL;",
        f"            Option& c = buf[{n} + i];",
        "            c = h;",
        "            c.offset = static_cast<u16>(h.offset + delta);",
        f"            c.onChange = i == 0 ? {cpu[0].on_change} : {cpu[1].on_change};",
        "            while (*nm++ != '\\0') {}",
        "        }",
        "        kHmnOverlays.options = buf;",
        f"        kHmnOverlays.count = {n};",
        f"        kCpuOverlays.options = buf + {n};",
        f"        kCpuOverlays.count = {n};",
        "        return buf + kOverlayRowCount;",
        "    }",
        "#endif",
    ]
    return lines, 2 * n


def _emit_info_display(
    arrays: dict[str, list[ParsedRow]],
    local_labels: dict[str, LabelTable],
    pool: StringPool,
) -> tuple[list[str], int]:
    hmn = arrays["kHmnRows"]
    cpu = arrays["kCpuRows"]
    _assert_mirror_pair("info_display.cpp", hmn, cpu)
    n = len(hmn)
    if hmn[0].offset != "TM_FIELD(info[0].preset)" or cpu[0].offset != "TM_FIELD(info[1].preset)":
        raise ValueError("info_display.cpp: row 0 must be info[side].preset")
    if hmn[1].offset != "TM_FIELD(info[0].size)" or cpu[1].offset != "TM_FIELD(info[1].size)":
        raise ValueError("info_display.cpp: row 1 must be info[side].size")
    for i in range(2, n):
        expected_h = f"TM_FIELD(info[0].rows[{i - 2}])"
        expected_c = f"TM_FIELD(info[1].rows[{i - 2}])"
        if hmn[i].offset != expected_h or cpu[i].offset != expected_c:
            raise ValueError(f"info_display.cpp: row {i} field mismatch ({hmn[i].offset} vs {cpu[i].offset})")
        if hmn[i].on_change != hmn[2].on_change or cpu[i].on_change != cpu[2].on_change:
            raise ValueError(f"info_display.cpp: row {i} callback drift")

    pool.add("info_names", _pack_strings([r.name for r in hmn]))
    preset_ps = f"kPs_{local_labels[hmn[0].data].ps_sym}"
    size_ps = f"kPs_{local_labels[hmn[1].data].ps_sym}"
    vals_ps = f"kPs_{local_labels[hmn[2].data].ps_sym}"

    lines = [
        "#ifdef TM_PAGE_GEN_INFO_DISPLAY",
        "    extern Page kHmnInfo = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuInfo = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    Option* initInfoPages(Option* buf)",
        "    {",
        "        const char* nm = pageStr(kPs_info_names);",
        f"        const char* presets = pageStr({preset_ps});",
        f"        const char* sizes = pageStr({size_ps});",
        f"        const char* vals = pageStr({vals_ps});",
        "        const u16 delta = static_cast<u16>(TM_FIELD(info[1]) - TM_FIELD(info[0]));",
        f"        for (int i = 0; i < {n}; i++)",
        "        {",
        "            Option& h = buf[i];",
        "            h.kind = kKindChoice;",
        "            h.flags = 0;",
        "            h.offset = i == 0 ? TM_FIELD(info[0].preset)",
        "                              : (i == 1 ? TM_FIELD(info[0].size) : static_cast<u16>(TM_FIELD(info[0].rows[0]) + (i - 2)));",
        "            h.min = TM_CHOICE_LO;",
        f"            h.def = static_cast<s8>(i == 0 ? ({hmn[0].default}) : (i == 1 ? ({hmn[1].default}) : ({hmn[2].default})));",
        f"            h.max = static_cast<s16>(i == 0 ? ({hmn[0].hi}) : (i == 1 ? ({hmn[1].hi}) : ({hmn[2].hi})));",
        "            h.name = nm;",
        "            h.data = i == 0 ? presets : (i == 1 ? sizes : vals);",
        f"            h.onChange = i == 0 ? {hmn[0].on_change} : (i >= 2 ? {hmn[2].on_change} : NULL);",
        f"            h.enabled = i == 1 ? {hmn[1].enabled} : NULL;",
        f"            Option& c = buf[{n} + i];",
        "            c = h;",
        "            c.offset = static_cast<u16>(h.offset + delta);",
        f"            c.onChange = i == 0 ? {cpu[0].on_change} : (i >= 2 ? {cpu[2].on_change} : NULL);",
        f"            c.enabled = i == 1 ? {cpu[1].enabled} : NULL;",
        "            while (*nm++ != '\\0') {}",
        "        }",
        "        kHmnInfo.options = buf;",
        f"        kHmnInfo.count = {n};",
        f"        kCpuInfo.options = buf + {n};",
        f"        kCpuInfo.count = {n};",
        "        return buf + kInfoRowCount;",
        "    }",
        "#endif",
    ]
    return lines, 2 * n


def _emit_slot_chances(
    arrays: dict[str, list[ParsedRow]],
    pool: StringPool,
) -> tuple[list[str], int]:
    hmn = arrays["kHmnRows"]
    cpu = arrays["kCpuRows"]
    _assert_mirror_pair("slot_chances.cpp", hmn, cpu)
    n = len(hmn)
    slot_n = n - 1
    for i in range(slot_n):
        if hmn[i].offset != f"TM_FIELD(recording.hmnChance[{i}])" or cpu[i].offset != f"TM_FIELD(recording.cpuChance[{i}])":
            raise ValueError(f"slot_chances.cpp: slot {i} offset mismatch")
    if hmn[slot_n].offset != "TM_FIELD(recording.randomPercent[0])" or cpu[slot_n].offset != "TM_FIELD(recording.randomPercent[1])":
        raise ValueError("slot_chances.cpp: last row must be recording.randomPercent[side]")

    pool.add("sc_names", _pack_strings([r.name for r in hmn]))
    fmt_sym = pool.intern_literal(_eval_tm_l_arg(hmn[0].data))

    hmn_cbs = ", ".join(r.on_change for r in hmn[:slot_n])
    hmn_gates = ", ".join(r.enabled for r in hmn[:slot_n])
    cpu_cbs = ", ".join(r.on_change for r in cpu[:slot_n])
    cpu_gates = ", ".join(r.enabled for r in cpu[:slot_n])

    lines = [
        "#ifdef TM_PAGE_GEN_SLOT_CHANCES",
        "    extern Page kHmnChances = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuChances = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    static void fillChancePage(Page& page, Option* buf, u16 baseOff, u16 rndOff,",
        "                               void (*const* cbs)(), bool (*const* gates)())",
        "    {",
        "        const char* nm = pageStr(kPs_sc_names);",
        f"        const char* pct = pageStr(kPs_{fmt_sym});",
        f"        for (int i = 0; i < {n}; i++)",
        "        {",
        "            Option& o = buf[i];",
        "            o.kind = kKindInt;",
        "            o.flags = 0;",
        f"            o.offset = i < {slot_n} ? static_cast<u16>(baseOff + i) : rndOff;",
        "            o.min = 0;",
        "            o.def = 0;",
        f"            o.max = static_cast<s16>(i < {slot_n} ? ({hmn[0].hi}) : ({hmn[slot_n].hi}));",
        "            o.name = nm;",
        "            o.data = pct;",
        f"            o.onChange = i < {slot_n} ? cbs[i] : NULL;",
        f"            o.enabled = i < {slot_n} ? gates[i] : NULL;",
        "            while (*nm++ != '\\0') {}",
        "        }",
        "        page.options = buf;",
        f"        page.count = {n};",
        "    }",
        "",
        "    Option* initSlotChancesPages(Option* buf)",
        "    {",
        f"        static void (*const kHmnCbs[{slot_n}])() = {{{hmn_cbs}}};",
        f"        static bool (*const kHmnGates[{slot_n}])() = {{{hmn_gates}}};",
        f"        static void (*const kCpuCbs[{slot_n}])() = {{{cpu_cbs}}};",
        f"        static bool (*const kCpuGates[{slot_n}])() = {{{cpu_gates}}};",
        "        fillChancePage(kHmnChances, buf, TM_FIELD(recording.hmnChance[0]),",
        "                       TM_FIELD(recording.randomPercent[0]), kHmnCbs, kHmnGates);",
        f"        fillChancePage(kCpuChances, buf + {n}, TM_FIELD(recording.cpuChance[0]),",
        "                       TM_FIELD(recording.randomPercent[1]), kCpuCbs, kCpuGates);",
        "        return buf + kSlotChancesRowCount;",
        "    }",
        "#endif",
    ]
    return lines, 2 * n


def _emit_cpu_options(
    arrays: dict[str, list[ParsedRow]],
    local_labels: dict[str, LabelTable],
    extern_labels: dict[str, LabelTable],
    pool: StringPool,
) -> tuple[list[str], int]:
    # 1. Core 4 pages: kRows (14), kDiRows (6), kCounterRows (12), kDefenseRows (7)
    core_pages = [
        ("kCpuOptions", arrays["kRows"]),
        ("kCpuDi", arrays["kDiRows"]),
        ("kCpuCounters", arrays["kCounterRows"]),
        ("kCpuDefense", arrays["kDefenseRows"]),
    ]
    core_rows = [r for _, rows in core_pages for r in rows]
    pool.add("cpu_main_names", _pack_strings([r.name for r in core_rows]))

    core_spec_lines, cs_arg, ce_arg, cc_arg, cg_arg = _format_specs_block(
        core_rows, local_labels, extern_labels, pool
    )

    # 2. Reversal Slots (kRevRows): 3 head rows + 4x3 repeating slot2 groups
    rev_rows = arrays["kRevRows"]
    rev_head = rev_rows[:3]
    rev_body = rev_rows[3:]
    if len(rev_body) % 3 != 0 or len(rev_body) == 0:
        raise ValueError(f"cpu_options.cpp: expected 3-row reversal groups, got {len(rev_body)} body rows")
    rev_groups = len(rev_body) // 3
    pool.add("cpu_rev_head_names", _pack_strings([r.name for r in rev_head]))
    rev_head_lines, rhs_arg, rhe_arg, rhc_arg, rhg_arg = _format_specs_block(
        rev_head, local_labels, extern_labels, pool, prefix="RevHead"
    )

    rev_act_name = rev_body[0].name
    rev_dly_name = rev_body[1].name
    rev_wgt_name = rev_body[2].name
    pool.add("rev_act", rev_act_name.encode("ascii") + b"\x00")
    pool.add("rev_dly", rev_dly_name.encode("ascii") + b"\x00")
    pool.add("rev_wgt", rev_wgt_name.encode("ascii") + b"\x00")
    rev_dly_fmt = pool.intern_literal(_eval_tm_l_arg(rev_body[1].data))
    rev_wgt_fmt = pool.intern_literal(_eval_tm_l_arg(rev_body[2].data))

    act_lbl_exprs: list[str] = []
    act_max_exprs: list[str] = []
    rev_gates: list[str] = []
    for g in range(rev_groups):
        r0, r1, r2 = rev_body[g * 3 : g * 3 + 3]
        if (r0.name, r1.name, r2.name) != (rev_act_name, rev_dly_name, rev_wgt_name):
            raise ValueError(f"cpu_options.cpp: reversal group {g} row name mismatch")
        if r0.enabled != r1.enabled or r0.enabled != r2.enabled:
            raise ValueError(f"cpu_options.cpp: reversal group {g} gate mismatch")
        tbl = local_labels.get(r0.data) or extern_labels.get(r0.data)
        if tbl is None:
            raise ValueError(f"cpu_options.cpp: unknown reversal action table {r0.data!r}")
        if r0.data in ("kCounterGround", "kCounterShield", "kCounterAir"):
            act_lbl_exprs.append(r0.data)
        else:
            act_lbl_exprs.append(f"pageStr(kPs_{tbl.ps_sym})")
        act_max_exprs.append(r0.hi)
        rev_gates.append(r0.enabled)

    # 3. Custom Pools (kPoolRows): 4 head rows + 122 compact TM_POOL_BIT rows
    pool_rows = arrays["kPoolRows"]
    pool_head = pool_rows[:4]
    pool_body = pool_rows[4:]
    pool.add("cpu_pool_head_names", _pack_strings([r.name for r in pool_head]))
    pool_head_lines, phs_arg, phe_arg, phc_arg, phg_arg = _format_specs_block(
        pool_head, local_labels, extern_labels, pool, prefix="PoolHead"
    )

    counter_lists = [
        local_labels["kCounterGround"].items,
        local_labels["kCounterAir"].items,
        local_labels["kCounterShield"].items,
    ]
    pool_bytes: list[int] = []
    cat_counts = [0, 0, 0]
    cur_cat = 0
    pool_nothing_name: str | None = None
    for idx_i, r in enumerate(pool_body):
        m_off = re.match(r"^TM_FIELD\(cpuTables\.poolBits\[(\d+)\]\[(\(\s*\d+\s*\)|\d+)\s*>>\s*3\]\)$", r.offset)
        if not m_off:
            raise ValueError(f"cpu_options.cpp: unexpected pool bit offset {r.offset!r} on row {r.name!r}")
        cat = int(m_off.group(1))
        act_idx = int(m_off.group(2).strip("() "))
        if cat < cur_cat or cat > 2:
            raise ValueError(f"cpu_options.cpp: pool bit cat {cat} out of monotonic order at row {idx_i}")
        cur_cat = cat
        if not (0 <= act_idx < 128):
            raise ValueError(f"cpu_options.cpp: pool bit idx {act_idx} out of 7-bit range")
        df = int(r.default, 0)
        if df not in (0, 1):
            raise ValueError(f"cpu_options.cpp: pool bit default {df} must be 0 or 1")

        # Cross-verify pool row name and gate against kCounterGround/Air/Shield!
        if act_idx == 0:
            if pool_nothing_name is None:
                pool_nothing_name = r.name
            elif pool_nothing_name != r.name:
                raise ValueError(
                    f"cpu_options.cpp: pool idx 0 name mismatch ({pool_nothing_name!r} vs {r.name!r})"
                )
            expected_gate = f"poolCat{cat}"
        else:
            raw_lbl = counter_lists[cat][act_idx]
            marker = raw_lbl[0] if raw_lbl and ord(raw_lbl[0]) < 32 else ""
            clean_lbl = raw_lbl[1:] if marker else raw_lbl
            if clean_lbl != r.name:
                raise ValueError(
                    f"cpu_options.cpp: pool cat {cat} idx {act_idx} name {r.name!r} != table label {clean_lbl!r}"
                )
            if marker == "\x03":
                expected_gate = f"poolCat{cat}Djc"
            elif marker == "\x04":
                expected_gate = f"poolCat{cat}Float"
            else:
                expected_gate = f"poolCat{cat}"
        if r.enabled != expected_gate:
            raise ValueError(
                f"cpu_options.cpp: pool cat {cat} idx {act_idx} ({r.name!r}) gate {r.enabled!r} != {expected_gate!r}"
            )

        pool_bytes.append(act_idx | (df << 7))
        cat_counts[cat] += 1

    if pool_nothing_name is None:
        raise ValueError("cpu_options.cpp: missing idx 0 pool row")
    pool.add("pool_nothing", pool_nothing_name.encode("ascii") + b"\x00")
    ends = [cat_counts[0], cat_counts[0] + cat_counts[1], sum(cat_counts)]

    total = len(core_rows) + len(rev_rows) + len(pool_rows)

    lines = [
        "#ifdef TM_PAGE_GEN_CPU_OPTIONS",
        "    extern Page kCpuOptions = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuDi = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuCounters = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCpuDefense = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kReversalSlots = {NULL, NULL, 0, {0, 0, 0}};",
        "    extern Page kCounterPool = {NULL, NULL, 0, {0, 0, 0}};",
        "",
        "    static Option* initReversalPage(Option* buf)",
        "    {",
    ]
    lines.extend(rev_head_lines)
    lines += [
        f"        const char* kActLbls[{rev_groups}] = {{",
        "            " + ", ".join(act_lbl_exprs),
        "        };",
        f"        static const u8 kActMax[{rev_groups}] = {{{', '.join(act_max_exprs)}}};",
        f"        static bool (*const kGates[{rev_groups}])() = {{{', '.join(rev_gates)}}};",
        f"        fillPageRows(kReversalSlots, buf, {len(rev_head)}, kRevHeadSpecs, kPs_cpu_rev_head_names, "
        f"{rhs_arg}, {rhe_arg}, {rhc_arg}, {rhg_arg});",
        f"        for (int i = 0; i < {rev_groups}; i++)",
        "        {",
        f"            Option* g = buf + {len(rev_head)} + i * 3;",
        "            for (int j = 0; j < 3; j++)",
        "            {",
        "                g[j].flags = kFlagHideWhenDisabled;",
        "                g[j].enabled = kGates[i];",
        "            }",
        "            g[0].kind = kKindChoice;",
        "            g[0].offset = static_cast<u16>(TM_FIELD(cpu.options.revSlot2Action) + i);",
        "            g[0].min = TM_CHOICE_LO;",
        "            g[0].max = kActMax[i];",
        "            g[0].name = pageStr(kPs_rev_act);",
        "            g[0].data = kActLbls[i];",
        "",
        "            g[1].kind = kKindInt;",
        "            g[1].offset = static_cast<u16>(TM_FIELD(cpu.options.revSlot2Delay) + i);",
        f"            g[1].max = {rev_body[1].hi};",
        "            g[1].name = pageStr(kPs_rev_dly);",
        f"            g[1].data = pageStr(kPs_{rev_dly_fmt});",
        "",
        "            g[2].kind = kKindInt;",
        "            g[2].offset = static_cast<u16>(TM_FIELD(cpu.options.revSlot2Weight) + i);",
        f"            g[2].def = {rev_body[2].default};",
        f"            g[2].max = {rev_body[2].hi};",
        "            g[2].name = pageStr(kPs_rev_wgt);",
        f"            g[2].data = pageStr(kPs_{rev_wgt_fmt});",
        "        }",
        f"        kReversalSlots.count = {len(rev_rows)};",
        f"        return buf + {len(rev_rows)};",
        "    }",
        "",
        "    static Option* initPoolPage(Option* buf)",
        "    {",
    ]
    lines.extend(pool_head_lines)
    lines += [
        f"        static const u8 kSpec[{len(pool_bytes)}] = {{",
        format_u8_array(pool_bytes, indent="            ", per_line=16),
        "        };",
        f"        static const u8 kEnds[3] = {{{ends[0]}, {ends[1]}, {ends[2]}}};",
        "        const char* kLists[3] = {kCounterGround, kCounterAir, kCounterShield};",
        "        typedef bool (*GateFn)();",
        "        static const GateFn kGates[7] = {",
        "            poolCat0, poolCat1, poolCat2, poolCat0Djc, poolCat0Float, poolCat2Djc, poolCat2Float",
        "        };",
        f"        fillPageRows(kCounterPool, buf, {len(pool_head)}, kPoolHeadSpecs, kPs_cpu_pool_head_names, "
        f"{phs_arg}, {phe_arg}, {phc_arg}, {phg_arg});",
        "        int cat = 0;",
        f"        for (int i = 0; i < {len(pool_bytes)}; i++)",
        "        {",
        "            while (i >= kEnds[cat])",
        "            {",
        "                cat++;",
        "            }",
        "            u8 idx = static_cast<u8>(kSpec[i] & 0x7Fu);",
        "            s8 def = static_cast<s8>(kSpec[i] >> 7);",
        "            const char* raw = idx == 0 ? pageStr(kPs_pool_nothing) : packedLabelAt(kLists[cat], idx);",
        "            u8 gateIdx = static_cast<u8>(cat);",
        "            if (raw[0] == TM_DJC_LABEL[0])",
        "            {",
        "                gateIdx = static_cast<u8>(cat == cpu::kListGround ? 3 : 5);",
        "            }",
        "            else if (raw[0] == TM_FLOAT_LABEL[0])",
        "            {",
        "                gateIdx = static_cast<u8>(cat == cpu::kListGround ? 4 : 6);",
        "            }",
        f"            Option& o = buf[{len(pool_head)} + i];",
        "            o.kind = kKindToggle;",
        "            o.flags = kFlagBit | kFlagHideWhenDisabled;",
        "            o.offset = static_cast<u16>(TM_FIELD(cpuTables.poolBits) + cat * 8 + (idx >> 3));",
        "            o.min = static_cast<u8>(1u << (idx & 7));",
        "            o.def = def;",
        "            o.max = 1;",
        "            o.name = stripMarker(raw);",
        "            o.data = NULL;",
        "            o.onChange = NULL;",
        "            o.enabled = kGates[gateIdx];",
        "        }",
        f"        kCounterPool.count = {len(pool_rows)};",
        f"        return buf + {len(pool_rows)};",
        "    }",
        "",
        "    Option* initCpuPages(Option* buf)",
        "    {",
        "        kTdiLabels = pageStr(kPs_cpu_kTdiLabels);",
        "        kCounterGround = pageStr(kPs_cpu_kCounterGround);",
        "        kCounterAir = pageStr(kPs_cpu_kCounterAir);",
        "        kCounterShield = pageStr(kPs_cpu_kCounterShield);",
    ]
    lines.extend(core_spec_lines)
    lines += [
        f"        Option* core = buf;",
        f"        buf = fillPageRows(kCpuOptions, core, {len(core_rows)}, kSpecs, kPs_cpu_main_names, "
        f"{cs_arg}, {ce_arg}, {cc_arg}, {cg_arg});",
    ]
    off = len(core_pages[0][1])
    lines.append(f"        kCpuOptions.count = {off};")
    for pvar, prows in core_pages[1:]:
        lines.append(f"        {pvar}.options = core + {off};")
        lines.append(f"        {pvar}.count = {len(prows)};")
        off += len(prows)
    lines += [
        "        buf = initReversalPage(buf);",
        "        buf = initPoolPage(buf);",
        "        return buf;",
        "    }",
        "#endif",
    ]
    return lines, total


# ---- Top-level orchestration -----------------------------------------------


def _parse_registry_page_order() -> list[str]:
    """Parse kPages[P_COUNT] = { &kGeneral, ... }; from registry.cpp."""
    src = _strip_comments((PAGES_DIR / "registry.cpp").read_text(encoding="utf-8"))
    m = re.search(r"kPages\s*\[\s*P_COUNT\s*\]\s*=\s*\{(.*?)\};", src, re.S)
    if not m:
        raise ValueError("Could not find kPages[P_COUNT] in registry.cpp")
    order = re.findall(r"&\s*([A-Za-z_]\w*)", m.group(1))
    if not order:
        raise ValueError("Empty kPages[P_COUNT] in registry.cpp")
    return order


def generate() -> tuple[str, str, str, int, int, int]:
    shared_macros: dict[str, tuple[list[str], str]] = {}
    for hdr in ("pages.h", "cpu_rows.h"):
        shared_macros.update(_parse_func_macros(_extract_host_branch((PAGES_DIR / hdr).read_text(encoding="utf-8"))))

    # Page TU descriptors: (filename, label_prefix, row_count_const)
    page_files = [
        ("scenarios.cpp", "scen", "kScenariosRowCount"),
        ("stage_cast.cpp", "cast", "kStageCastRowCount"),
        ("olimar.cpp", "oli", "kOlimarRowCount"),
        ("cpu_options.cpp", "cpu", "kCpuAllRowCount"),
        ("osd_menu.cpp", "osd", "kOsdMenuRowCount"),
        ("display_options.cpp", "disp", "kDisplayRowCount"),
        ("combo_trainer.cpp", "ct", "kComboTrainerRowCount"),
        ("tech_options.cpp", "tech", "kTechOptionsRowCount"),
        ("info_display.cpp", "info", "kInfoRowCount"),
        ("color_overlays.cpp", "ov", "kOverlayRowCount"),
        ("recording.cpp", "rec", "kRecordingRowCount"),
        ("general.cpp", "gen", "kGeneralRowCount"),
        ("controls.cpp", "ctrl", "kControlsRowCount"),
        ("theme.cpp", "thm", "kThemeRowCount"),
        ("alter_inputs.cpp", "alt", "kAlterInputsRowCount"),
        ("slot_management.cpp", "sm", "kSlotManagementRowCount"),
        ("slot_chances.cpp", "sc", "kSlotChancesRowCount"),
        ("advanced_counter.cpp", "ac", "kAdvCounterRowCount"),
        ("ledgedash_hud.cpp", "ld", "kLedgedashHudRowCount"),
    ]

    pool = StringPool()
    local_labels_by_file: dict[str, dict[str, LabelTable]] = {}
    extern_labels: dict[str, LabelTable] = {}
    arrays_by_file: dict[str, dict[str, list[ParsedRow]]] = {}
    pages_by_file: dict[str, list[tuple[str, str, str]]] = {}
    titles_by_var: dict[str, str] = {}

    # Pass 1: parse all label tables, Option arrays, and TM_PAGE titles from all 19 TUs.
    for fname, pfx, _ in page_files:
        path = PAGES_DIR / fname
        tbls = _parse_all_labels(path, pfx)
        lmap: dict[str, LabelTable] = {}
        for t in tbls:
            lmap[t.name] = t
            pool.add(t.ps_sym, _pack_strings(t.items))
            if t.is_extern:
                extern_labels[t.name] = t
        local_labels_by_file[fname] = lmap

        arrs, pgs = _parse_host_arrays_and_pages(path, shared_macros)
        arrays_by_file[fname] = arrs
        pages_by_file[fname] = pgs
        for pvar, title, _ in pgs:
            titles_by_var[pvar] = title

    # Also collect static fighter_swap title (kept as empty placeholder in kPs_page_titles).
    registry_order = _parse_registry_page_order()
    ordered_titles: list[str] = []
    for pvar in registry_order:
        if pvar == "kFighterSwap":
            ordered_titles.append("")
        else:
            if pvar not in titles_by_var:
                raise ValueError(f"Page {pvar} in registry.cpp not found in any parsed pages/*.cpp")
            ordered_titles.append(titles_by_var[pvar])
    pool.add("page_titles", _pack_strings(ordered_titles))

    # Recording dynamic row 0 names ("Save Positions" / "Restore Positions").
    rec_rows = arrays_by_file["recording.cpp"]["kRows"]
    pool.add("rec_save", rec_rows[0].name.encode("ascii") + b"\x00")
    pool.add("rec_restore", b"Restore Positions\x00")

    # Pass 2: generate Wii blocks for all 19 TUs and track exact row counts.
    spec_blocks: list[list[str]] = []
    row_counts: list[tuple[str, int]] = []

    standard_configs = [
        ("general.cpp", "TM_PAGE_GEN_GENERAL", "initGeneralPage", "kGeneralRowCount", "gen_names", None, None),
        ("theme.cpp", "TM_PAGE_GEN_THEME", "initThemePage", "kThemeRowCount", "thm_names", None, None),
        ("advanced_counter.cpp", "TM_PAGE_GEN_ADVANCED_COUNTER", "initAdvancedCounterPage", "kAdvCounterRowCount", "ac_names", None, None),
        ("alter_inputs.cpp", "TM_PAGE_GEN_ALTER_INPUTS", "initAlterInputsPage", "kAlterInputsRowCount", "alt_names", ["s_alterRows = buf;"], None),
        ("ledgedash_hud.cpp", "TM_PAGE_GEN_LEDGEDASH_HUD", "initLedgedashHudPage", "kLedgedashHudRowCount", "ld_names", None, None),
        ("slot_management.cpp", "TM_PAGE_GEN_SLOT_MANAGEMENT", "initSlotManagementPage", "kSlotManagementRowCount", "sm_names", None, None),
        ("olimar.cpp", "TM_PAGE_GEN_OLIMAR", "initOlimarPage", "kOlimarRowCount", "oli_names", None, None),
        ("scenarios.cpp", "TM_PAGE_GEN_SCENARIOS", "initScenariosPage", "kScenariosRowCount", "scen_names", None, None),
        ("combo_trainer.cpp", "TM_PAGE_GEN_COMBO_TRAINER", "initComboTrainerPages", "kComboTrainerRowCount", "ct_names", None, None),
        ("display_options.cpp", "TM_PAGE_GEN_DISPLAY_OPTIONS", "initDisplayPages", "kDisplayRowCount", "disp_names", None, None),
        ("tech_options.cpp", "TM_PAGE_GEN_TECH_OPTIONS", "initTechOptionsPage", "kTechOptionsRowCount", "tech_names", None, None),
        ("recording.cpp", "TM_PAGE_GEN_RECORDING", "initRecordingPage", "kRecordingRowCount", "rec_names", ["s_recRows = buf;"], None),
        ("controls.cpp", "TM_PAGE_GEN_CONTROLS", "initControlsPage", "kControlsRowCount", "ctrl_names", ["clearResetDataConfirm();"], None),
    ]

    for fname, guard, init_fn, cnt_const, names_sym, pre, post in standard_configs:
        arrs = arrays_by_file[fname]
        pgs = pages_by_file[fname]
        pspecs = [(pvar, arrs[arr_name]) for pvar, _, arr_name in pgs]
        cnt = sum(len(rows) for _, rows in pspecs)
        row_counts.append((cnt_const, cnt))
        spec_blocks.append(
            _emit_standard_tu(
                guard,
                init_fn,
                cnt_const,
                names_sym,
                pspecs,
                local_labels_by_file[fname],
                extern_labels,
                pool,
                pre_lines=pre,
                post_lines=post,
            )
        )

    # 6 compact-loop / mirrored TUs
    osd_lines, osd_cnt = _emit_osd_menu(
        arrays_by_file["osd_menu.cpp"], local_labels_by_file["osd_menu.cpp"], extern_labels, pool
    )
    row_counts.append(("kOsdMenuRowCount", osd_cnt))
    spec_blocks.append(osd_lines)

    cast_lines, cast_cnt = _emit_stage_cast(
        arrays_by_file["stage_cast.cpp"], local_labels_by_file["stage_cast.cpp"], extern_labels, pool
    )
    row_counts.append(("kStageCastRowCount", cast_cnt))
    spec_blocks.append(cast_lines)

    ov_lines, ov_cnt = _emit_color_overlays(
        arrays_by_file["color_overlays.cpp"], local_labels_by_file["color_overlays.cpp"], pool
    )
    row_counts.append(("kOverlayRowCount", ov_cnt))
    spec_blocks.append(ov_lines)

    info_lines, info_cnt = _emit_info_display(
        arrays_by_file["info_display.cpp"], local_labels_by_file["info_display.cpp"], pool
    )
    row_counts.append(("kInfoRowCount", info_cnt))
    spec_blocks.append(info_lines)

    sc_lines, sc_cnt = _emit_slot_chances(arrays_by_file["slot_chances.cpp"], pool)
    row_counts.append(("kSlotChancesRowCount", sc_cnt))
    spec_blocks.append(sc_lines)

    cpu_lines, cpu_cnt = _emit_cpu_options(
        arrays_by_file["cpu_options.cpp"], local_labels_by_file["cpu_options.cpp"], extern_labels, pool
    )
    row_counts.append(("kCpuAllRowCount", cpu_cnt))
    spec_blocks.append(cpu_lines)

    dyn_total = sum(cnt for _, cnt in row_counts)

    # Compress string pool.
    raw, offsets = pool.build()
    if len(raw) > 65535:
        raise RuntimeError(f"page_strings raw blob {len(raw)} B exceeds u16 offset limit (65535)")
    comp = encode_huff_lzss(raw)
    if decode_huff_lzss(comp, len(raw)) != raw:
        raise RuntimeError("Huff+LZSS round-trip verification failed")

    # 1. page_strings.h
    h_lines = [
        "// Generated by scripts/gen_page_strings.py - do not edit by hand.",
        "#pragma once",
        "",
        "#include <types.h>",
        "",
        "namespace tm {",
        "namespace ui {",
        "namespace pages {",
        "    enum {",
    ]
    for const_name, cnt in row_counts:
        h_lines.append(f"        {const_name} = {cnt},")
    h_lines += [
        f"        kDynRowTotal = {dyn_total}",
        "    };",
        "",
        "#ifdef __MWERKS__",
        "    enum {",
        f"        kPageStringsRawBytes = {len(raw)},",
        f"        kPageStringsCompBytes = {len(comp)}",
        "    };",
        "",
        "    enum PageStrOff {",
    ]
    for i, (sym, off) in enumerate(offsets):
        comma = "," if i + 1 < len(offsets) else ""
        h_lines.append(f"        kPs_{sym} = {off}{comma}")
    h_lines += [
        "    };",
        "",
        "    void pageStringsAttach();",
        "    void pageStringsDetach();",
        "    bool pageStringsReady();",
        "    const char* pageStr(u16 offset);",
        "#endif",
        "}",
        "}",
        "}",
        "",
    ]

    # 2. page_strings.cpp
    cpp_lines = [
        "// Generated by scripts/gen_page_strings.py - do not edit by hand.",
        '#include "main/ui/pages/page_strings.h"',
        "",
        "#ifdef __MWERKS__",
        '#include "extra/lz77_ascii.h"',
        '#include "shared/game/heap.h"',
        "",
        "namespace tm {",
        "namespace extra {",
        "#pragma force_active on",
        "    bool decompressHuffLzss(const u8* src, char* dst, u32 rawLen)",
        "    {",
        "        return decompressHuffLzssImpl(src, dst, rawLen);",
        "    }",
        "",
        "    bool indexPackedStrings(const char* text, u32 len, u16* offsets, u32 count)",
        "    {",
        "        return indexPackedStringsImpl(text, len, offsets, count);",
        "    }",
        "#pragma force_active reset",
        "}",
        "namespace ui {",
        "namespace pages {",
        f"    // Compressed lab menu page strings ({len(comp)} B vs {len(raw)} B raw).",
        "    static const u8 kPageStringsComp[kPageStringsCompBytes] = {",
        format_u8_array(comp),
        "    };",
        "",
        "    static char* s_pageStrBuf = NULL;",
        "",
        "    void pageStringsAttach()",
        "    {",
        "        if (s_pageStrBuf != NULL)",
        "        {",
        "            return;",
        "        }",
        "        s_pageStrBuf = static_cast<char*>(game::allocNetworkZero(kPageStringsRawBytes));",
        "        if (s_pageStrBuf == NULL)",
        "        {",
        "            return;",
        "        }",
        "        if (!extra::decompressHuffLzss(kPageStringsComp, s_pageStrBuf, kPageStringsRawBytes))",
        "        {",
        "            pageStringsDetach();",
        "        }",
        "    }",
        "",
        "    void pageStringsDetach()",
        "    {",
        "        game::freeNetworkSlot(reinterpret_cast<void**>(&s_pageStrBuf));",
        "    }",
        "",
        "    bool pageStringsReady()",
        "    {",
        "        return s_pageStrBuf != NULL;",
        "    }",
        "",
        "    const char* pageStr(u16 offset)",
        "    {",
        "        static const char kEmpty[1] = {0};",
        "        return s_pageStrBuf != NULL ? (s_pageStrBuf + offset) : kEmpty;",
        "    }",
        "}",
        "}",
        "}",
        "#endif",
        "",
    ]

    # 3. page_specs_gen.h (strictly ZERO string literals!)
    specs_lines = [
        "// Generated by scripts/gen_page_strings.py - do not edit by hand.",
        "// Included inside namespace tm::ui::pages on __MWERKS__ with one TM_PAGE_GEN_* defined.",
        "",
    ]
    for blk in spec_blocks:
        specs_lines.extend(blk)
        specs_lines.append("")
    specs_text = "\n".join(specs_lines)

    # Hard guard: page_specs_gen.h MUST contain zero string literals.
    if '"' in specs_text:
        raise RuntimeError("Internal error: string literal leaked into page_specs_gen.h")

    return "\n".join(h_lines), "\n".join(cpp_lines), specs_text, len(raw), len(comp), dyn_total


def main() -> int:
    h_text, cpp_text, specs_text, raw_n, comp_n, dyn_total = generate()
    return check_or_write(
        [(OUT_H, h_text), (OUT_CPP, cpp_text), (OUT_SPECS, specs_text)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_page_strings.py",
        ok_msg=f"page_strings: up to date ({comp_n} B compressed / {raw_n} B raw, {dyn_total} dyn rows)",
        wrote_msg=(
            f"page_strings: wrote {OUT_H.name}, {OUT_CPP.name}, {OUT_SPECS.name} "
            f"({comp_n} B compressed / {raw_n} B raw, saves {raw_n - comp_n} B, {dyn_total} dyn rows)"
        ),
        encoding="utf-8",
    )


if __name__ == "__main__":
    raise SystemExit(main())
