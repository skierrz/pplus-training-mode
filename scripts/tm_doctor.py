#!/usr/bin/env python3
"""Environment, toolchain, and emulator sandbox diagnostic for Project+ Training Mode Mod.

Usage:
    py -3.10 scripts/tm_doctor.py [--json] [--quiet] [--host-only]
"""
import argparse
import ctypes
import json
import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def parse_local_mk(path):
    vals = {}
    if not os.path.isfile(path):
        return vals
    with open(path, encoding="utf-8", errors="ignore") as f:
        for line in f:
            s = line.strip()
            if not s or s.startswith("#") or "=" not in s:
                continue
            k, v = s.split("=", 1)
            k = k.strip(" :?")
            if k.startswith("export "):
                k = k[7:].strip(" :?")
            v = v.split("#", 1)[0].strip()
            vals[k] = v
    return vals


def find_vs_cl():
    if os.name != "nt":
        return shutil.which("g++") or shutil.which("clang++")
    vswhere = os.path.join(
        os.environ.get("ProgramFiles(x86)", "C:\\Program Files (x86)"),
        "Microsoft Visual Studio", "Installer", "vswhere.exe",
    )
    if os.path.isfile(vswhere):
        try:
            out = subprocess.check_output(
                [vswhere, "-latest", "-products", "*", "-requires",
                 "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                 "-property", "installationPath"],
                text=True, stderr=subprocess.DEVNULL,
            ).strip()
            if out:
                vc_root = os.path.join(out, "VC", "Tools", "MSVC")
                if os.path.isdir(vc_root):
                    vers = sorted(
                        os.listdir(vc_root),
                        key=lambda v: tuple(int(p) for p in v.split(".") if p.isdigit()),
                        reverse=True,
                    )
                    for ver in vers:
                        cand = os.path.join(vc_root, ver, "bin", "Hostx64", "x86", "cl.exe")
                        if os.path.isfile(cand):
                            return cand
                        cand2 = os.path.join(vc_root, ver, "bin", "Hostx86", "x86", "cl.exe")
                        if os.path.isfile(cand2):
                            return cand2
        except (OSError, subprocess.SubprocessError):
            pass
    return shutil.which("cl")


def free_ram_mb():
    if os.name == "nt":
        class MEMORYSTATUSEX(ctypes.Structure):
            _fields_ = [
                ("dwLength", ctypes.c_ulong),
                ("dwMemoryLoad", ctypes.c_ulong),
                ("ullTotalPhys", ctypes.c_ulonglong),
                ("ullAvailPhys", ctypes.c_ulonglong),
                ("ullTotalPageFile", ctypes.c_ulonglong),
                ("ullAvailPageFile", ctypes.c_ulonglong),
                ("ullTotalVirtual", ctypes.c_ulonglong),
                ("ullAvailVirtual", ctypes.c_ulonglong),
                ("ullAvailExtendedVirtual", ctypes.c_ulonglong),
            ]
        st = MEMORYSTATUSEX()
        st.dwLength = ctypes.sizeof(st)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(st)):
            return int(st.ullAvailPhys // (1024 * 1024))
    else:
        try:
            with open("/proc/meminfo", encoding="utf-8") as f:
                for line in f:
                    if line.startswith("MemAvailable:"):
                        return int(line.split()[1]) // 1024
        except OSError:
            pass
    return None


def run_doctor(host_only=False):
    checks = []

    def add(name, status, detail, hint=""):
        checks.append({"name": name, "status": status, "detail": detail, "hint": hint})

    # 1. Python runtime
    pv = sys.version_info
    add("python", "PASS" if pv >= (3, 8) else "FAIL",
        f"{pv.major}.{pv.minor}.{pv.micro} ({sys.executable})",
        "" if pv >= (3, 8) else "Install Python 3.8+.")

    # 2. Submodules
    bh_ok = os.path.isfile(os.path.join(ROOT, "lib", "BrawlHeaders", "RSBE01.lst"))
    sy_ok = os.path.isdir(os.path.join(ROOT, "lib", "sy_core", "include"))
    add("submodules", "PASS" if (bh_ok and sy_ok) else "FAIL",
        f"BrawlHeaders={'ok' if bh_ok else 'missing'}, sy_core={'ok' if sy_ok else 'missing'}",
        "" if (bh_ok and sy_ok) else "Run: git submodule update --init --recursive")

    # 3. Make / MSYS2
    make_bin = shutil.which("make")
    if not make_bin and os.name == "nt" and os.path.isfile("C:\\devkitPro\\msys2\\usr\\bin\\make.exe"):
        make_bin = "C:\\devkitPro\\msys2\\usr\\bin\\make.exe"
    add("make", "PASS" if make_bin else ("INFO" if host_only else "FAIL"),
        make_bin or "not found",
        "" if make_bin else "Install devkitPro MSYS2 or put make on PATH.")

    # 4. CodeWarrior 4.2 + elf2rel (Wii target toolchain)
    mwcc = os.path.join(ROOT, "tools", "MWCC4_2", "mwcceppc.exe")
    mwld = os.path.join(ROOT, "tools", "MWCC4_2", "mwldeppc.exe")
    e2r = os.path.join(ROOT, "tools", "elf2rel.exe")
    missing_cw = [os.path.basename(p) for p in (mwcc, mwld, e2r) if not os.path.isfile(p)]
    add("wii_toolchain", "PASS" if not missing_cw else ("INFO" if host_only else "WARN"),
        "CodeWarrior 4.2 + elf2rel present" if not missing_cw else f"missing: {', '.join(missing_cw)}",
        "" if not missing_cw else "Run `make tools` to download CodeWarrior 4.2 and elf2rel.")

    # 5. Host C++ compiler
    host_cc = find_vs_cl()
    add("host_compiler", "PASS" if host_cc else ("FAIL" if host_only else "WARN"),
        host_cc or "not found",
        "" if host_cc else "Install Visual Studio C++ Build Tools (x86) on Windows or g++ -m32 on Linux.")

    # 6. Built artifact
    rel_path = os.path.join(ROOT, "build", "TrainingMode.rel")
    if os.path.isfile(rel_path):
        add("built_rel", "PASS", f"build/TrainingMode.rel ({os.path.getsize(rel_path):,} B)")
    else:
        add("built_rel", "INFO", "not built yet", "Run `make -j4`.")

    # 7. Host RAM & Disk
    ram = free_ram_mb()
    if ram is not None:
        add("free_ram", "PASS" if ram >= 1500 else "WARN", f"{ram:,} MB free",
            "" if ram >= 1500 else "Close memory-heavy apps before launching Dolphin tests.")
    try:
        du = shutil.disk_usage(ROOT)
        free_gb = du.free / (1024 ** 3)
        add("free_disk", "PASS" if free_gb >= 6.0 else "WARN", f"{free_gb:.1f} GB free on workspace drive",
            "" if free_gb >= 6.0 else "Keep >= 6 GB free for SD image copies.")
    except OSError:
        pass

    # 8. local.mk & Emulator Sandbox (optional for host-only dev)
    lmk_path = os.path.join(ROOT, "local.mk")
    lmk = parse_local_mk(lmk_path)
    if not lmk:
        add("local_mk", "INFO", "local.mk absent (host builds work; Dolphin tests disabled)",
            "Copy local.mk.example to local.mk to run `make test-*`.")
    else:
        missing_paths = []
        for key in ("DOLPHIN", "LAUNCHER_DOL", "BRAWL_ISO", "SD_SOURCE"):
            val = lmk.get(key)
            if not val or not os.path.exists(val):
                missing_paths.append(key)
        add("local_mk", "PASS" if not missing_paths else "WARN",
            "all core Dolphin paths valid" if not missing_paths else f"missing/invalid: {', '.join(missing_paths)}",
            "" if not missing_paths else "Update paths in local.mk.")

        hold = lmk.get("EMU_HOLD_FILE")
        if hold and os.path.exists(hold):
            add("emu_hold", "WARN", f"HOLD file present: {hold}",
                "Remove hold file when ready to run Dolphin tests.")
        else:
            add("emu_hold", "PASS", "clear")

        sd_img = lmk.get("SD_IMAGE")
        if sd_img:
            sb_dir = os.path.dirname(os.path.abspath(sd_img))
            if os.path.isdir(sb_dir):
                orphans = [fn for fn in os.listdir(sb_dir)
                           if re.match(r"^sd-(?:storage|card)-\d+\.raw$", fn)]
                add("sandbox_orphans", "PASS" if not orphans else "WARN",
                    f"0 orphan card copies in {sb_dir}" if not orphans else f"{len(orphans)} card copy file(s): {', '.join(orphans[:3])}",
                    "" if not orphans else "Old PID-scoped card copies are auto-swept on next emu.py run.")

    return checks


def main():
    ap = argparse.ArgumentParser(description="Diagnose P+TMM build, host test, and Dolphin environment.")
    ap.add_argument("--json", action="store_true", help="Print JSON output.")
    ap.add_argument("--quiet", action="store_true", help="Only print failures and warnings.")
    ap.add_argument("--host-only", action="store_true", help="Only require Python, submodules, and host C++ compiler (for CI).")
    args = ap.parse_args()

    checks = run_doctor(host_only=args.host_only)
    has_fail = any(c["status"] == "FAIL" for c in checks)

    if args.json:
        print(json.dumps({"ok": not has_fail, "checks": checks}, indent=2))
        return 1 if has_fail else 0

    for c in checks:
        if args.quiet and c["status"] in ("PASS", "INFO"):
            continue
        print(f"[{c['status']:4s}] {c['name']:16s} {c['detail']}")
        if c["hint"]:
            print(f"       hint: {c['hint']}")
    print("tm_doctor: " + ("FAIL" if has_fail else "OK"))
    return 1 if has_fail else 0


if __name__ == "__main__":
    sys.exit(main())
