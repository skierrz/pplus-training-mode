#!/usr/bin/env python3
"""Fast incremental build, install, and Dolphin launch helper for P+TMM.

Detects which REL module(s) changed in the working tree (respecting Makefile
INFO_EXTRA_SRCS routing and main -> extra export linkage), builds only what
changed with parallel MWCC + pack-rel.py, installs to SD_FOLDER (or patches a
writable sandbox FAT32 SD image via scripts/fatimage.py), and optionally boots
Dolphin or runs a targeted emu.py test suite.

Usage:
  py -3.10 tools/hotreload.py [--jobs N] [--since REF] [--perf | --release]
                              [--dry-run] [--no-install] [--patch-image PATH]
                              [--launch | --suite NAME [-- SUITE_ARGS...]]
                              [--self-test]
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
SCRIPTS = os.path.join(REPO, "scripts")

# Sources under src/main/ that Makefile compiles into EXTRA_SRCS (not MAIN_SRCS).
DEFAULT_INFO_EXTRA_SRCS = {
    "src/main/ui/info_display.cpp",
    "src/main/game/status_names.cpp",
    "src/main/ui/ledgedash_hud.cpp",
    "src/main/ui/settings_modal.cpp",
    "src/main/ui/debug_overlay.cpp",
    "src/main/record/hud.cpp",
    "src/main/ui/match_hud.cpp",
    "src/main/game/code_menu.cpp",
    "src/main/game/overlays.cpp",
    "src/main/storage/recording_file.cpp",
    "src/main/cpu/script_source.cpp",
    "src/main/game/training_damage.cpp",
    "src/main/game/training_controller.cpp",
    "src/main/game/replay_takeover.cpp",
    "src/main/game/ready_go_skip.cpp",
    "src/main/record/start_state.cpp",
    "src/main/record/slots.cpp",
}

ALL_MODULES = ("stub", "main", "menu", "extra")


def parse_info_extra_srcs(makefile_path):
    """Extract INFO_EXTRA_SRCS from Makefile, falling back to DEFAULT_INFO_EXTRA_SRCS."""
    if not os.path.isfile(makefile_path):
        return set(DEFAULT_INFO_EXTRA_SRCS)
    with open(makefile_path, encoding="utf-8", errors="ignore") as f:
        text = f.read()
    m = re.search(r"^INFO_EXTRA_SRCS\s*:=\s*(.*?)(?:\n(?!\s))", text + "\n", re.M | re.S)
    if not m:
        return set(DEFAULT_INFO_EXTRA_SRCS)
    raw = m.group(1).replace("\\\n", " ")
    srcs = {tok.strip() for tok in raw.split() if tok.strip().startswith("src/")}
    return srcs or set(DEFAULT_INFO_EXTRA_SRCS)


def parse_local_mk(path):
    """Parse simple KEY := VALUE or KEY = VALUE lines from local.mk."""
    env = {}
    if not os.path.isfile(path):
        return env
    with open(path, encoding="utf-8", errors="ignore") as f:
        for line in f:
            s = line.split("#", 1)[0].strip()
            if not s or "=" not in s:
                continue
            m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s*(?::|\?)?=\s*(.*)$", s)
            if m:
                k, v = m.group(1), m.group(2).strip()
                if len(v) >= 2 and v[0] == v[-1] and v[0] in ("'", '"'):
                    v = v[1:-1]
                env[k] = v
    return env


def classify_changed_paths(paths, info_extra_srcs=None):
    """Map repo-relative changed paths to (modules_set, need_gen, reasons)."""
    extra_from_main = DEFAULT_INFO_EXTRA_SRCS if info_extra_srcs is None else info_extra_srcs
    modules = set()
    need_gen = False
    reasons = []
    for raw in paths:
        p = raw.replace("\\", "/").lstrip("./")
        if not p:
            continue
        if p.startswith("scripts/gen_") and p.endswith(".py"):
            need_gen = True
            modules.update(("main", "menu", "extra"))
            reasons.append(f"{p} -> gen + main/menu/extra")
            continue
        if p in ("Makefile", "link/rel.lcf", "link/EXTRA.lst", "scripts/pack-rel.py"):
            modules.update(ALL_MODULES)
            reasons.append(f"{p} -> all modules")
            continue
        if p == "src/shared/game/build_profile.cpp" or p == "src/shared/per_char_bests.cpp":
            modules.add("extra")
            reasons.append(f"{p} -> extra")
            continue
        if p.startswith("src/shared/"):
            modules.update(ALL_MODULES)
            reasons.append(f"{p} -> shared (all modules)")
            continue
        if p.startswith("src/stub/"):
            modules.add("stub")
            reasons.append(f"{p} -> stub")
            continue
        if p.startswith("src/menu/"):
            modules.add("menu")
            reasons.append(f"{p} -> menu")
            continue
        if p.startswith("src/extra/"):
            modules.add("extra")
            reasons.append(f"{p} -> extra")
            continue
        if p in extra_from_main:
            modules.add("extra")
            reasons.append(f"{p} -> extra (INFO_EXTRA_SRCS)")
            continue
        if p in (
            "src/main/gfx/draw.cpp",
            "src/main/gfx/text.cpp",
            "src/main/ui/style.cpp",
            "src/main/storage/file_io.cpp",
        ):
            modules.update(("main", "menu", "extra"))
            reasons.append(f"{p} -> main + menu + extra")
            continue
        if p.startswith("src/main/"):
            # Extra links against main/exports.lst, so main edits repack extra too.
            modules.update(("main", "extra"))
            reasons.append(f"{p} -> main + extra")
            continue
    return modules, need_gen, reasons


def git_changed_paths(repo_root, since_ref=None):
    """Return changed & untracked repo-relative paths from git."""
    paths = []
    if since_ref:
        out = subprocess.check_output(
            ["git", "-C", repo_root, "diff", "--name-only", since_ref],
            text=True,
        )
        paths.extend(line.strip() for line in out.splitlines() if line.strip())
    out = subprocess.check_output(
        ["git", "-C", repo_root, "status", "--porcelain"],
        text=True,
    )
    for line in out.splitlines():
        if len(line) < 4:
            continue
        entry = line[3:].strip()
        if " -> " in entry:
            entry = entry.split(" -> ", 1)[1].strip()
        if entry:
            paths.append(entry)
    return sorted(set(paths))


def is_protected_sd_image(path, local_env):
    """Refuse patching clean SD_SOURCE or primary sandbox/sd.raw in-place."""
    norm = os.path.normcase(os.path.abspath(path))
    sd_source = local_env.get("SD_SOURCE") or os.environ.get("SD_SOURCE", "")
    if sd_source and norm == os.path.normcase(os.path.abspath(sd_source)):
        return True
    parts = norm.replace("\\", "/").split("/")
    if len(parts) >= 2 and parts[-2] == "sandbox" and parts[-1] == "sd.raw":
        return True
    return False


def rel_output_path(repo_root, perf=False, release=False):
    if perf:
        return os.path.join(repo_root, "build", "perf", "TrainingMode.rel")
    if release:
        return os.path.join(repo_root, "build", "release", "TrainingMode.rel")
    return os.path.join(repo_root, "build", "TrainingMode.rel")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def patch_fat32_image(image_path, rel_path, local_env):
    """Patch Project+/pf/plugins/TrainingMode.rel directly into a writable FAT32 image."""
    if is_protected_sd_image(image_path, local_env):
        raise ValueError(f"refusing to patch protected SD image: {image_path}")
    if SCRIPTS not in sys.path:
        sys.path.insert(0, SCRIPTS)
    import fatimage  # noqa: E402

    with open(rel_path, "rb") as f:
        payload = f.read()
    with fatimage.FatWriter(image_path) as fw:
        fw.write_file("Project+/pf/plugins/TrainingMode.rel", payload)
        fw.flush()
    return len(payload)


def install_to_sd_folder(sd_folder, rel_path):
    """Copy TrainingMode.rel into <sd_folder>/Project+/pf/plugins/."""
    dst_dir = sd_folder
    for part in ("Project+", "pf", "plugins"):
        names = {n.lower(): n for n in os.listdir(dst_dir)} if os.path.isdir(dst_dir) else {}
        if part.lower() not in names:
            raise FileNotFoundError(f"missing {os.path.join(dst_dir, part)}")
        dst_dir = os.path.join(dst_dir, names[part.lower()])
    dst = os.path.join(dst_dir, "TrainingMode.rel")
    shutil.copy2(rel_path, dst)
    return dst


def run_self_test():
    """Verify module routing, local.mk parsing, and protected-image refusal."""
    extra_srcs = parse_info_extra_srcs(os.path.join(REPO, "Makefile"))
    checks = []

    def check(name, cond, detail=""):
        checks.append((name, bool(cond), detail))

    m, g, _ = classify_changed_paths(["src/extra/di_display.cpp"], extra_srcs)
    check("extra_only_edit", m == {"extra"} and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["src/main/game/overlays.cpp"], extra_srcs)
    check("info_extra_src_routes_to_extra", m == {"extra"} and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["src/menu/mode_select.cpp"], extra_srcs)
    check("menu_only_edit", m == {"menu"} and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["src/main/lab_osd.cpp"], extra_srcs)
    check("main_edit_cascades_extra", m == {"main", "extra"} and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["src/shared/game/code_probe.cpp"], extra_srcs)
    check("shared_edit_rebuilds_all", m == set(ALL_MODULES) and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["src/shared/game/build_profile.cpp"], extra_srcs)
    check("build_profile_routes_to_extra", m == {"extra"} and not g, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["scripts/gen_page_strings.py"], extra_srcs)
    check("gen_script_triggers_gen", g and m == {"main", "menu", "extra"}, f"m={m} g={g}")

    m, g, _ = classify_changed_paths(["docs/testing.md", "README.md"], extra_srcs)
    check("docs_only_triggers_no_modules", not m and not g, f"m={m} g={g}")

    with tempfile.TemporaryDirectory(prefix="tm_hotreload_") as tmp:
        mk = os.path.join(tmp, "local.mk")
        clean_sd = os.path.join(tmp, "clean", "sd.raw")
        work_sd_dir = os.path.join(tmp, "work", "sd")
        with open(mk, "w", encoding="utf-8") as f:
            f.write(f"SD_SOURCE := {clean_sd} # comment\nSD_FOLDER ?= {work_sd_dir}\n")
        parsed = parse_local_mk(mk)
        check("parse_local_mk", parsed.get("SD_SOURCE") == clean_sd and parsed.get("SD_FOLDER") == work_sd_dir, repr(parsed))
        check("refuses_sd_source", is_protected_sd_image(clean_sd, parsed))
        check("refuses_primary_sandbox_sd_raw", is_protected_sd_image(os.path.join(tmp, "sandbox", "sd.raw"), parsed))
        check("allows_work_copy_sd_raw", not is_protected_sd_image(os.path.join(tmp, "work", "sd.raw"), parsed))

    failed = [c for c in checks if not c[1]]
    for name, ok, detail in checks:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}" + (f" ({detail})" if detail and not ok else ""))
    print(f"hotreload.py self-test: {len(checks) - len(failed)} passed, {len(failed)} failed")
    return 1 if failed else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="Incremental P+TMM Wii build + install + launch helper")
    ap.add_argument("--jobs", "-j", type=int, default=max(1, min(os.cpu_count() or 4, 8)))
    ap.add_argument("--since", default="", help="also include git diff paths since REF")
    ap.add_argument("--perf", action="store_true", help="build PERF=1 into build/perf")
    ap.add_argument("--release", action="store_true", help="build TELEMETRY=0 into build/release")
    ap.add_argument("--dry-run", action="store_true", help="print planned commands without executing")
    ap.add_argument("--no-install", action="store_true", help="skip installing TrainingMode.rel")
    ap.add_argument("--patch-image", default="", help="patch a writable FAT32 sd.raw copy instead of SD_FOLDER")
    ap.add_argument("--launch", action="store_true", help="launch Dolphin via `make run` after build/install")
    ap.add_argument("--suite", default="", help="run a single emu.py test suite after build/install")
    ap.add_argument("--self-test", action="store_true", help="run unit self-tests and exit")
    ap.add_argument("suite_args", nargs="*", help="extra arguments forwarded to --suite after `--`")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()
    if args.perf and args.release:
        print("error: --perf and --release are mutually exclusive", file=sys.stderr)
        return 2

    t0 = time.monotonic()
    local_env = parse_local_mk(os.path.join(REPO, "local.mk"))
    extra_srcs = parse_info_extra_srcs(os.path.join(REPO, "Makefile"))
    changed = git_changed_paths(REPO, args.since or None)
    modules, need_gen, reasons = classify_changed_paths(changed, extra_srcs)

    print("hotreload: changed modules:", ", ".join(sorted(modules)) if modules else "(none; verifying up-to-date)")
    for r in reasons[:12]:
        print(f"  {r}")
    if len(reasons) > 12:
        print(f"  ... (+{len(reasons) - 12} more)")

    make_flags = [f"-j{args.jobs}"]
    if args.perf:
        make_flags.append("PERF=1")
    elif args.release:
        make_flags.append("TELEMETRY=0")

    cmds = []
    if need_gen:
        cmds.append(["make", "gen"])
    cmds.append(["make"] + make_flags)

    for cmd in cmds:
        print("hotreload: $", " ".join(cmd))
        if not args.dry_run:
            rc = subprocess.call(cmd, cwd=REPO)
            if rc != 0:
                return rc

    rel_path = rel_output_path(REPO, perf=args.perf, release=args.release)
    if not args.dry_run and os.path.isfile(rel_path):
        print(f"hotreload: built {os.path.relpath(rel_path, REPO)} ({os.path.getsize(rel_path):,} B, sha256={sha256_file(rel_path)[:16]}...)")

    if not args.no_install:
        if args.patch_image:
            print(f"hotreload: patching FAT32 image {args.patch_image}")
            if not args.dry_run:
                n = patch_fat32_image(args.patch_image, rel_path, local_env)
                print(f"hotreload: patched {n:,} B into {args.patch_image}")
        else:
            sd_folder = os.environ.get("SD_FOLDER") or local_env.get("SD_FOLDER", "")
            if sd_folder:
                print(f"hotreload: installing to SD_FOLDER={sd_folder}")
                if not args.dry_run:
                    dst = install_to_sd_folder(sd_folder, rel_path)
                    print(f"hotreload: installed -> {dst}")
            else:
                print("hotreload: SD_FOLDER not set in env or local.mk; skipping install")

    if args.launch:
        cmd = ["make", "run"] + ([f"REL={rel_path}"] if (args.perf or args.release) else [])
        print("hotreload: $", " ".join(cmd))
        if not args.dry_run:
            return subprocess.call(cmd, cwd=REPO)
    elif args.suite:
        env = dict(os.environ)
        for k, v in local_env.items():
            env.setdefault(k, v)
        env.setdefault("EMU_CSS_STATE", "1")
        cmd = [sys.executable, os.path.join(SCRIPTS, "emu.py"), args.suite, rel_path] + list(args.suite_args)
        print("hotreload: $", " ".join(cmd))
        if not args.dry_run:
            return subprocess.call(cmd, cwd=REPO, env=env)

    print(f"hotreload: done in {time.monotonic() - t0:.2f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
