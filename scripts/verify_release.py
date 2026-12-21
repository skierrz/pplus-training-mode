#!/usr/bin/env python3
"""Release readiness gate for Project+ Training Mode Mod (P+TMM).

Runs and validates:
  1. All 3 build configurations (Normal, PERF=1, TELEMETRY=0):
     - zero MWCC/MWLD compiler or linker warnings
     - stub, match, menu, extra, and load temp buffer footprints within budget
     - PERF=1 match headroom >= --min-perf-main-headroom (default 512 B)
     - PowerPC stack depth ceilings on every built configuration
     - packed build/TrainingMode.rel size and SHA-256
     - TELEMETRY=0 compiled-binary string, ELF symtab, and PPC lis/ori scrub
  2. Host unit tests (make check-host), passing HOST_DUMP when provided.
  3. All generator freshness checks (scripts/gen_*.py --check).
"""

import argparse
import glob
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, SCRIPTS_DIR)
import write_version_mark  # noqa: E402


def default_version_mark():
    ver_h = os.path.join(REPO_ROOT, "src", "shared", "version.h")
    with open(ver_h, "r", encoding="utf-8") as f:
        text = f.read()
    m = re.search(r'#define\s+TM_VERSION_MARK\s+"([^"]+)"', text)
    if not m:
        raise RuntimeError(f"could not parse default TM_VERSION_MARK from {ver_h}")
    return m.group(1)

CONFIGS = [
    ("Normal", [], os.path.join("build", "TrainingMode.rel"), "build"),
    ("PERF=1", ["PERF=1"], os.path.join("build", "perf", "TrainingMode.rel"), os.path.join("build", "perf")),
    ("TELEMETRY=0", ["TELEMETRY=0"], os.path.join("build", "release", "TrainingMode.rel"), os.path.join("build", "release")),
]

RE_STUB = re.compile(
    r"^size\s+stub\s+\d+\s+bytes,\s+fixSize\s+0x[0-9a-fA-F]+\s+\+\s+\.bss\s+0x[0-9a-fA-F]+:\s+"
    r"(\d+)\s+bytes loaded(?:,\s+budget\s+(\d+))?",
    re.M,
)
RE_MOD = re.compile(
    r"^size\s+(match|menu|extra_replay|extra_lab|extra_scen|extra_drills|extra_char|extra)\s+module\s+\d+\s+bytes,\s+fixSize\s+0x[0-9a-fA-F]+\s+\+\s+\.bss\s+0x[0-9a-fA-F]+:\s+"
    r"(\d+)\s+bytes loaded(?:,\s+budget\s+(\d+))?",
    re.M,
)
RE_TEMP = re.compile(
    r"^size\s+load temp buffer\s+(\d+)\s+bytes\s+\([^)]+\)(?:,\s+budget\s+(\d+))?",
    re.M,
)
RE_WARNING = re.compile(
    r"(?:^|\s)(?:###\s*(?:mwcc|mwld)\S*\s+.*warning|warning\s*:|Warning\s*:|\bWarning\b\s*:)",
    re.I,
)

RELEASE_PROBE_MAGICS = {
    0x544D3443: "TM4C",
    0x544D3450: "TM4P",
    0x544D3454: "TM4T",
    0x544D3458: "TM4X",
    0x544D4143: "TMAC",
    0x544D4146: "TMAF",
    0x544D414C: "TMAL",
    0x544D4252: "TMBR",
    0x544D4344: "TMCD",
    0x544D4354: "TMCT",
    0x544D4355: "TMCU",
    0x544D4358: "TMCX",
    0x544D4448: "TMDH",
    0x544D4450: "TMDP",
    0x544D4653: "TMFS",
    0x544D4756: "TMGV",
    0x544D4843: "TMHC",
    0x544D484D: "TMHM",
    0x544D4954: "TMIT",
    0x544D4956: "TMIV",
    0x544D4D4E: "TMMN",
    0x544D5044: "TMPD",
    0x544D5053: "TMPS",
    0x544D5243: "TMRC",
    0x544D5343: "TMSC",
    0x544D534D: "TMSM",
    0x544D5350: "TMSP",
    0x544D544D: "TMTM",
    0x544D5453: "TMTS",
    0x544D5454: "TMTT",
    0x544D5742: "TMWB",
    0x544D5746: "TMWF",
}

RELEASE_BINARY_FORBIDDEN = [
    ("test_debug_block", re.compile(rb"debug block")),
    ("test_block", re.compile(rb"test block")),
    ("test_control_block", re.compile(rb"(?:test|control|script: control) block")),
    ("lab_menu_ptrs", re.compile(rb"lab: menu pointers")),
    ("probe_magic", re.compile(b"|".join(v.encode("ascii") for v in RELEASE_PROBE_MAGICS.values()))),
    ("trace_byte", re.compile(rb"trace byte at %08x")),
    ("test_match_start", re.compile(rb"starting test match")),
    ("cpu_script_source", re.compile(rb"cpu::ScriptSource|cpu script:")),
    ("fd_trace", re.compile(rb"fd walk %u|fd window %u")),
    ("sst_trace", re.compile(rb"sst %c f=%u")),
]

RELEASE_FORBIDDEN_SYMBOLS = re.compile(
    r"(?:^|[^A-Za-z0-9_])(?:g_probe|s_debug|scriptAttach|scriptClaim|scriptDetach|g_diTrace|g_trackerTrace|cueTest|traceTop)(?:$|__|[^A-Za-z0-9_])"
)


def build_env():
    env = os.environ.copy()
    env["MSYS2_ARG_CONV_EXCL"] = "*"
    if os.name == "nt":
        extra_paths = []
        for p in ("C:\\devkitPro\\msys2\\usr\\bin", "C:\\devkitPro\\devkitPPC\\bin"):
            if os.path.isdir(p) and p.lower() not in env.get("PATH", "").lower():
                extra_paths.append(p)
        if extra_paths:
            env["PATH"] = os.pathsep.join(extra_paths) + os.pathsep + env.get("PATH", "")
    return env


def resolve_make(requested, env):
    if requested:
        return requested
    found = shutil.which("make", path=env.get("PATH"))
    if found:
        return found
    win_make = "C:\\devkitPro\\msys2\\usr\\bin\\make.exe"
    if os.name == "nt" and os.path.exists(win_make):
        return win_make
    return "make"


def run_cmd(cmd, env, cwd=REPO_ROOT):
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode, proc.stdout


def parse_pack_sizes(output):
    sizes = {}
    m = RE_STUB.search(output)
    if m:
        sizes["stub"] = (int(m.group(1)), int(m.group(2) or 0))
    for m in RE_MOD.finditer(output):
        sizes[m.group(1)] = (int(m.group(2)), int(m.group(3) or 0))
    m = RE_TEMP.search(output)
    if m:
        sizes["temp"] = (int(m.group(1)), int(m.group(2) or 0))
    return sizes


def find_warnings(output):
    hits = []
    for line in output.splitlines():
        s = line.strip()
        if not s:
            continue
        if RE_WARNING.search(s):
            hits.append(s)
    return hits


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def check_builds(make_cmd, env, args, expected_mark):
    results = []
    size_rows = []
    rel_info = None
    all_ok = True

    if args.clean:
        rc, out = run_cmd([make_cmd, "clean"], env)
        if rc != 0:
            return False, [("make clean", "FAIL", f"exit {rc}")], [], None, out

    mark_bytes = expected_mark.encode("ascii") + b"\x00"
    for label, extra_vars, rel_relpath, build_rel in CONFIGS:
        rel_abs = os.path.join(REPO_ROOT, rel_relpath)
        # Remove packed .rel so pack-rel.py always runs and reports fresh footprints.
        if os.path.exists(rel_abs):
            try:
                os.remove(rel_abs)
            except OSError:
                pass
        cmd = [
            make_cmd,
            "--no-print-directory",
            f"-j{args.jobs}",
            "SLOT2=all",
            f"VERSION_MARK={args.version_mark}",
            f"NIGHTLY={'1' if args.nightly else '0'}",
        ] + extra_vars + ["all"]
        rc, out = run_cmd(cmd, env)
        warnings = find_warnings(out)
        sizes = parse_pack_sizes(out)

        errors = []
        if rc != 0:
            errors.append(f"make exit {rc}")
        if warnings:
            errors.append(f"{len(warnings)} warning(s)")
        for mod in ("stub", "match", "menu", "extra", "extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char", "temp"):
            if mod not in sizes:
                errors.append(f"missing {mod} size")
                continue
            used, budget = sizes[mod]
            headroom = budget - used if budget else 0
            size_rows.append((label, mod, used, budget, headroom))
            if budget and used > budget:
                errors.append(f"{mod} over budget by {used - budget} B")
        if "extra" in sizes and "extra_replay" in sizes:
            # Primary replay placement separates extra (Fighter4Resource2 / PokemonResource /
            # AssistFigureResource) from extra_replay (ItemExtraResource, 204.8 KiB). Even on
            # the worst-case fallback where ItemExtraResource is occupied and both co-locate in
            # AssistFigureResource (419,424 B usable), keep the pair <= 418,816 B (409 KiB).
            if sizes["extra"][0] > 409600:
                errors.append(f"extra {sizes['extra'][0]} B > 409600 B AssistFigureResource ceiling")
            if sizes["extra_replay"][0] > 204800:
                errors.append(f"extra_replay {sizes['extra_replay'][0]} B > 204800 B ItemExtraResource ceiling")
            replay_pair = sizes["extra"][0] + sizes["extra_replay"][0]
            if replay_pair > 418816:
                errors.append(
                    f"extra + extra_replay {replay_pair} B > 418816 B AssistFigureResource co-location ceiling"
                )
        if label == "PERF=1" and "match" in sizes:
            used, budget = sizes["match"]
            headroom = budget - used
            if headroom < args.min_perf_main_headroom:
                errors.append(
                    f"PERF=1 match headroom +{headroom} B < required +{args.min_perf_main_headroom} B"
                )
        if not os.path.exists(rel_abs):
            errors.append(f"missing {rel_relpath}")
        else:
            hdr_abs = os.path.join(REPO_ROOT, build_rel, "version_mark.h")
            want_nightly_line = f"#define TM_NIGHTLY {1 if args.nightly else 0}"
            if not os.path.isfile(hdr_abs):
                errors.append(f"missing {build_rel}/version_mark.h")
            else:
                with open(hdr_abs, "r", encoding="utf-8") as hf:
                    if want_nightly_line not in hf.read():
                        errors.append(f"{build_rel}/version_mark.h missing {want_nightly_line!r}")
            with open(rel_abs, "rb") as f:
                raw_rel = f.read()
            if mark_bytes not in raw_rel:
                errors.append(f"missing version mark {expected_mark!r} in {rel_relpath}")
            if b"pre4-dev" in raw_rel:
                errors.append(f"stale 'pre4-dev' string found in {rel_relpath}")
            if label == "Normal":
                rel_info = (rel_relpath, len(raw_rel), sha256_file(rel_abs))

        # Run PowerPC stack-ceiling verification on every built configuration.
        analyzer = os.path.join(REPO_ROOT, "scripts", "analyze_ppc_stack.py")
        if rc == 0 and os.path.isfile(analyzer):
            src_rc, src_out = run_cmd([sys.executable, analyzer, "--build-dir", build_rel, "--check"], env)
            if src_rc != 0:
                tail = [ln.strip() for ln in src_out.splitlines() if ln.strip()][-2:]
                errors.append("stack check failed: " + " / ".join(tail))

        ok = len(errors) == 0
        all_ok = all_ok and ok
        if ok:
            m_used, m_bud = sizes["match"]
            menu_used, menu_bud = sizes["menu"]
            detail = f"0 warnings | match +{m_bud - m_used} B | menu +{menu_bud - menu_used} B"
        else:
            detail = "; ".join(errors)
            if warnings:
                detail += f" (first: {warnings[0][:90]})"
            elif rc != 0:
                tail = [ln.strip() for ln in out.splitlines() if ln.strip()][-3:]
                if tail:
                    detail += " | " + " / ".join(tail)[:140]
        results.append((f"build ({label})", "PASS" if ok else "FAIL", detail))

    return all_ok, results, size_rows, rel_info, ""


def check_host_tests(make_cmd, env, host_dump, nightly=False, only_cpp=False):
    host_args = ["--require-compiler"]
    if only_cpp:
        host_args.append("--only-cpp")
    host_args.append("--nightly" if nightly else "--no-nightly")
    sub_env = dict(env)
    sub_env["NIGHTLY"] = "1" if nightly else "0"
    cmd = [
        make_cmd,
        "--no-print-directory",
        "check-host",
        f"NIGHTLY={'1' if nightly else '0'}",
        "HOST_ARGS=" + " ".join(host_args),
    ]
    if host_dump:
        cmd.append(f"HOST_DUMP={host_dump}")
    rc, out = run_cmd(cmd, sub_env)
    summary_line = ""
    for line in reversed(out.splitlines()):
        s = line.strip()
        if s.startswith("host tests:"):
            summary_line = s
            break
    if not summary_line:
        for line in reversed(out.splitlines()):
            s = line.strip()
            if s and not s.startswith("make["):
                summary_line = s
                break
    ok = rc == 0
    if not ok:
        tail = [ln.strip() for ln in out.splitlines() if ln.strip() and not ln.strip().startswith("make[")][-4:]
        summary_line = " | ".join(tail)[:160]
    label = f"host tests (NIGHTLY={'1' if nightly else '0'})"
    return ok, (label, "PASS" if ok else "FAIL", summary_line or f"exit {rc}")


def check_generators(env):
    scripts = sorted(
        sp for sp in glob.glob(os.path.join(REPO_ROOT, "scripts", "gen_*.py"))
        if os.path.basename(sp) != "gen_codec.py"
    )
    if not scripts:
        return False, [("generators", "FAIL", "no scripts/gen_*.py found")]
    all_ok = True
    rows = []
    for sp in scripts:
        name = os.path.relpath(sp, REPO_ROOT).replace(os.sep, "/")
        rc, out = run_cmd([sys.executable, sp, "--check"], env)
        ok = rc == 0
        all_ok = all_ok and ok
        msg = "up to date" if ok else (out.strip().splitlines()[-1][:120] if out.strip() else f"exit {rc}")
        rows.append((f"gen ({os.path.basename(sp)})", "PASS" if ok else "FAIL", msg))
    return all_ok, rows


def _scan_elf_telemetry_leaks(elf_path):
    """Scan a built big-endian PowerPC ELF for forbidden test symbols and split
    32-bit PPC lis+ori probe magic immediates (which ASCII regex misses)."""
    leaks = []
    with open(elf_path, "rb") as f:
        data = f.read()
    if len(data) < 52 or data[:4] != b"\x7fELF":
        return leaks
    e_shoff = struct.unpack_from(">I", data, 32)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 46)
    shstr_off = struct.unpack_from(">I", data, e_shoff + e_shstrndx * e_shentsize + 16)[0]
    sections = []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shentsize
        nm_i, sh_type, _flags, _addr, sh_off, sh_size, sh_link, _info, _align, sh_entsize = struct.unpack_from(
            ">IIIIIIIIII", data, sh
        )
        end = data.index(b"\x00", shstr_off + nm_i)
        name = data[shstr_off + nm_i:end].decode("ascii", errors="replace")
        sections.append((name, sh_type, sh_off, sh_size, sh_link, sh_entsize))

    mod_label = os.path.basename(elf_path)
    for name, sh_type, sh_off, sh_size, sh_link, sh_entsize in sections:
        if sh_type == 2 and sh_entsize >= 16 and 0 <= sh_link < len(sections):
            str_off = sections[sh_link][2]
            str_sz = sections[sh_link][3]
            for pos in range(sh_off, sh_off + sh_size, sh_entsize):
                st_name, _val, _sz, _info, _other, st_shndx = struct.unpack_from(">IIIBBH", data, pos)
                if st_shndx == 0 or st_name >= str_sz:
                    continue
                s_end = data.find(b"\x00", str_off + st_name, str_off + str_sz)
                if s_end < 0:
                    continue
                sym = data[str_off + st_name:s_end].decode("ascii", errors="replace")
                if RELEASE_FORBIDDEN_SYMBOLS.search(sym):
                    leaks.append(f"{mod_label}:sym({sym[:48]})")
        elif name == ".text":
            # Scan lis rD, hi16 paired with ori rA, rD, lo16 (opcode 24) OR
            # addi rD2, rD, lo16 (opcode 14, emitted by MWCC when lo16 < 0x8000).
            words = [struct.unpack_from(">I", data, sh_off + p)[0] for p in range(0, sh_size - 3, 4)]
            for idx, w in enumerate(words):
                # lis rD, imm  ==  addis rD, 0, imm  (opcode 15, rA=0)
                if (w & 0xFC1F0000) == 0x3C000000:
                    rd = (w >> 21) & 0x1F
                    hi = w & 0xFFFF
                    if hi not in (0x544D, 0x544E):
                        continue
                    for j in range(idx + 1, min(idx + 17, len(words))):
                        w2 = words[j]
                        op2 = w2 >> 26
                        val = None
                        kind = None
                        if op2 == 24 and ((w2 >> 21) & 0x1F) == rd:
                            # ori rA, rS, uimm
                            val = (hi << 16) | (w2 & 0xFFFF)
                            kind = "lis/ori"
                        elif op2 == 14 and rd != 0 and ((w2 >> 16) & 0x1F) == rd:
                            # addi rD2, rA, simm (rA=0 is li, ignoring r0)
                            lo = w2 & 0xFFFF
                            lo_s = lo - 0x10000 if lo >= 0x8000 else lo
                            val = ((hi << 16) + lo_s) & 0xFFFFFFFF
                            kind = "lis/addi"
                        if val is not None and val in RELEASE_PROBE_MAGICS:
                            leaks.append(f"{mod_label}:{kind}({RELEASE_PROBE_MAGICS[val]})")
                            break
                        if w2 == 0x60000000:
                            # Canonical PPC nop (ori r0, r0, 0) does not clobber r0.
                            continue
                        # Stop tracking once rd is overwritten or control transfers away,
                        # so a later unrelated lis+addi (e.g. TMRB followed by SDBR on r3)
                        # cannot synthesize a ghost magic across a clobbered register.
                        # Preserve callee-saved r14..r31 across bl (LK=1) calls.
                        if op2 in (14, 15, 32, 33, 34, 35, 40, 41, 42, 43) and ((w2 >> 21) & 0x1F) == rd:
                            break
                        if op2 in (24, 25, 26, 27, 28, 29) and ((w2 >> 16) & 0x1F) == rd:
                            break
                        if op2 == 18 and ((w2 & 1) == 0 or rd < 14):
                            break
        elif name in (".rodata", ".data", ".sdata", ".sdata2"):
            for p in range(0, sh_size - 3, 4):
                val = struct.unpack_from(">I", data, sh_off + p)[0]
                if val in RELEASE_PROBE_MAGICS:
                    leaks.append(f"{mod_label}:{name}({RELEASE_PROBE_MAGICS[val]})")
    return leaks


def check_telemetry_scrub_selftest():
    """Positive control: verify TELEMETRY=1 build/ ELFs trigger real detections
    across main, menu, and extra before trusting a 0-hit TELEMETRY=0 scrub."""
    expected = (
        ("main", os.path.join(REPO_ROOT, "build", "main", "TrainingModeMain.elf")),
        ("menu", os.path.join(REPO_ROOT, "build", "menu", "TrainingModeMenu.elf")),
        ("extra", os.path.join(REPO_ROOT, "build", "extra", "TrainingModeExtra.elf")),
        ("extra_lab", os.path.join(REPO_ROOT, "build", "extra_lab", "TrainingModeExtraLab.elf")),
        ("extra_scen", os.path.join(REPO_ROOT, "build", "extra_scen", "TrainingModeExtraScen.elf")),
        ("extra_drills", os.path.join(REPO_ROOT, "build", "extra_drills", "TrainingModeExtraDrills.elf")),
        ("extra_char", os.path.join(REPO_ROOT, "build", "extra_char", "TrainingModeExtraChar.elf")),
    )
    counts = {}
    missing = []
    for mod, path in expected:
        if not os.path.isfile(path):
            missing.append(mod)
            continue
        counts[mod] = len(_scan_elf_telemetry_leaks(path))
    if missing:
        return False, ("telemetry scrub selftest", "FAIL", f"missing TELEMETRY=1 ELF(s): {', '.join(missing)}")
    zero = [m for m, n in counts.items() if n == 0]
    detail = "TELEMETRY=1 hits: " + ", ".join(f"{m}={counts[m]}" for m, _ in expected)
    if zero:
        return False, ("telemetry scrub selftest", "FAIL", f"0 hits in {', '.join(zero)} ({detail})")
    return True, ("telemetry scrub selftest", "PASS", detail)


def check_release_binary():
    rel_relpath = os.path.join("build", "release", "TrainingMode.rel")
    rel_abs = os.path.join(REPO_ROOT, rel_relpath)
    if not os.path.isfile(rel_abs):
        return False, ("release binary scrub", "FAIL", f"missing {rel_relpath}"), None
    raw = open(rel_abs, "rb").read()
    hits = []
    for label, pat in RELEASE_BINARY_FORBIDDEN:
        m = pat.search(raw)
        if m:
            hits.append(f"{label} ({m.group(0).decode('ascii', errors='replace')[:48]})")
    elf_globs = [
        os.path.join(REPO_ROOT, "build", "release", sub, "*.elf")
        for sub in ("stub", "main", "menu", "extra", "extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char")
    ]
    scanned_elfs = 0
    for g in elf_globs:
        for elf_p in sorted(glob.glob(g)):
            scanned_elfs += 1
            hits.extend(_scan_elf_telemetry_leaks(elf_p))
    info = (rel_relpath, len(raw), sha256_file(rel_abs))
    if scanned_elfs != 9:
        return False, ("release binary scrub", "FAIL", f"expected 9 release ELFs, scanned {scanned_elfs}"), info
    if hits:
        return False, ("release binary scrub", "FAIL", f"{len(hits)} leak(s): " + "; ".join(hits[:4])), info
    return (
        True,
        (
            "release binary scrub",
            "PASS",
            f"{len(raw):,} B clean ({scanned_elfs} ELFs symtab + PPC lis/addi/ori + {len(RELEASE_PROBE_MAGICS)} magics scrubbed)",
        ),
        info,
    )


def print_table(title, headers, rows):
    widths = [len(h) for h in headers]
    for r in rows:
        for i, v in enumerate(r):
            widths[i] = max(widths[i], len(str(v)))
    sep = "+-" + "-+-".join("-" * w for w in widths) + "-+"
    print(f"\n{title}")
    print(sep)
    print("| " + " | ".join(str(headers[i]).ljust(widths[i]) for i in range(len(headers))) + " |")
    print(sep)
    for r in rows:
        print("| " + " | ".join(str(r[i]).ljust(widths[i]) for i in range(len(headers))) + " |")
    print(sep)


def main():
    ap = argparse.ArgumentParser(description="Verify release readiness for P+TMM.")
    ap.add_argument("--clean", action="store_true", help="Run make clean before building all 3 configs.")
    ap.add_argument("--jobs", type=int, default=4, help="Parallel make jobs (default: 4).")
    ap.add_argument("--make", dest="make_cmd", default="", help="Override make executable path.")
    ap.add_argument(
        "--min-perf-main-headroom",
        type=int,
        default=512,
        help="Minimum required PERF=1 match headroom in bytes (default: 512).",
    )
    ap.add_argument(
        "--host-dump",
        default=os.environ.get("TM_HOST_DUMP") or os.environ.get("HOST_DUMP") or "",
        help="Optional MEM1 dump path forwarded as HOST_DUMP to make check-host.",
    )
    ap.add_argument(
        "--version-mark",
        default=os.environ.get("VERSION_MARK", ""),
        help="Override TM_VERSION_MARK across all 3 build configs and host tests.",
    )
    ap.add_argument(
        "--nightly",
        action="store_true",
        help="Build all 3 configs with NIGHTLY=1 (re-exposing experimental nightly features).",
    )
    ap.add_argument("--skip-host", action="store_true", help="Skip make check-host.")
    args = ap.parse_args()

    try:
        args.version_mark = write_version_mark.validate_mark(args.version_mark)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    expected_mark = args.version_mark or default_version_mark()

    env = build_env()
    env["VERSION_MARK"] = args.version_mark
    env["NIGHTLY"] = "1" if args.nightly else "0"
    make_cmd = resolve_make(args.make_cmd, env)

    summary_rows = []
    overall_ok = True

    builds_ok, build_rows, size_rows, rel_info, clean_err = check_builds(make_cmd, env, args, expected_mark)
    overall_ok = overall_ok and builds_ok
    summary_rows.extend(build_rows)

    self_ok, self_row = check_telemetry_scrub_selftest()
    overall_ok = overall_ok and self_ok
    summary_rows.append(self_row)

    scrub_ok, scrub_row, release_rel_info = check_release_binary()
    overall_ok = overall_ok and scrub_ok
    summary_rows.append(scrub_row)

    # Verify REL24, weak-local symbols, and stack ceilings across ALL 3 built configs
    # (Normal, PERF=1, and the actual shipping TELEMETRY=0 release binary).
    guard_script = os.path.join(REPO_ROOT, "tests", "host", "check_guardrails.py")
    for cfg_label, bdir in (("normal", "build"), ("perf", "build/perf"), ("release", "build/release")):
        rc, out = run_cmd([sys.executable, guard_script, "--build-dir", bdir, "--require-elfs"], env)
        g_ok = rc == 0
        overall_ok = overall_ok and g_ok
        detail = out.strip().splitlines()[-1][:140] if out.strip() else f"exit {rc}"
        summary_rows.append((f"guardrails ({cfg_label})", "PASS" if g_ok else "FAIL", detail))

    if not args.skip_host:
        host0_ok, host0_row = check_host_tests(make_cmd, env, args.host_dump, nightly=False, only_cpp=False)
        overall_ok = overall_ok and host0_ok
        summary_rows.append(host0_row)
        host1_ok, host1_row = check_host_tests(make_cmd, env, args.host_dump, nightly=True, only_cpp=True)
        overall_ok = overall_ok and host1_ok
        summary_rows.append(host1_row)

    gen_ok, gen_rows = check_generators(env)
    overall_ok = overall_ok and gen_ok
    summary_rows.extend(gen_rows)

    if size_rows:
        fmt_sizes = [
            (cfg, mod, f"{used:,} B", f"{bud:,} B", f"{'+' if hr >= 0 else ''}{hr:,} B")
            for cfg, mod, used, bud, hr in size_rows
        ]
        print_table("Module Footprints", ["Config", "Module", "Loaded", "Budget", "Headroom"], fmt_sizes)

    print(f"\nVersion Mark: {expected_mark}")
    print(f"Build Channel: {'Nightly (NIGHTLY=1)' if args.nightly else 'Stable (NIGHTLY=0)'}")
    if rel_info:
        rel_path, rel_size, rel_sha = rel_info
        print(f"\nArtifact: {rel_path}")
        print(f"  Size  : {rel_size:,} bytes")
        print(f"  SHA256: {rel_sha}")
    if release_rel_info:
        rel_path, rel_size, rel_sha = release_rel_info
        print(f"\nArtifact: {rel_path} (TELEMETRY=0)")
        print(f"  Size  : {rel_size:,} bytes")
        print(f"  SHA256: {rel_sha}")

    print_table("Release Gate Summary", ["Check", "Status", "Detail"], summary_rows)
    if clean_err:
        print(clean_err)

    print(f"\nVERIFY-RELEASE: {'PASS' if overall_ok else 'FAIL'}")
    return 0 if overall_ok else 1


if __name__ == "__main__":
    sys.exit(main())
