"""Builds the PC tests of the mod's logic and runs them (`make check-host`).

usage: build.py [--dump PREFIX-OR-FILE] [--only TEXT] [--log] [--list]
                [--no-run] [--verbose] [--asan] [--rtc] [--ubsan]
                [--asan-ubsan] [--only-cpp] [--require-compiler]
                [--force-rebuild] [--force-gen] [--fuzz-iters N] [--seed S]
                [--nightly | --no-nightly] [--version-mark STR]

Selected sources of the mod (MOD_SOURCES below) are compiled as they are with
the PC's own C++ compiler, against the stand-in headers in tests/host/include
and the test layer in tests/host/host, together with the tests in
tests/host/tests, into build/host/host_tests[.exe], which is then run. See
docs/testing.md ("Tests on the PC").

On Windows, the compiler is Visual Studio's 32-bit one (cl.exe, found via
vswhere or a Visual Studio x86 prompt). On Linux/POSIX, it uses 32-bit g++ or
clang++ (`-m32`, requiring g++-multilib on 64-bit Linux). The mod keeps game
addresses in pointers, so the test program must be 32-bit like the console.
Without a compiler this says so and exits with status 0 unless
--require-compiler is passed: the mod's own build does not depend on it.

--dump, --only, --log and --list go to the test program. TM_HOST_DUMP in the
environment does what --dump does.
"""
import concurrent.futures
import glob
import hashlib
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True  # no __pycache__ in the repo

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # text_scan.py and text_rules.py
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(ROOT, "build", "host")

# The mod's sources in the PC build, by path under src/. The module a source
# belongs to (its TM_MODULE_* define) follows from its folder. A source is
# added here once the stand-in headers cover what it includes; what it calls
# in sources that are not here is answered by tests/host/host/fakes.cpp.
# src/extra/frame_data.cpp is not in this list because its test includes it
# (tests/host/tests/test_frame_data.cpp), to reach its file-local functions;
# src/main/ui/osd.cpp, src/menu/mode_select.cpp and src/menu/setup_browser.cpp are
# included by tests/host/tests/test_text_fit.cpp for the same reason.
MOD_SOURCES = [
    "extra/attack_editor.cpp",
    "extra/curated_menu.cpp",
    "extra/fighter_kits.cpp",
    "extra/fighter_mechanics.cpp",
    "extra/hud_draw_curated.cpp",
    "extra/lab_tools.cpp",
    "extra/menu_descriptions.cpp",
    "extra/menu_summaries.cpp",
    "extra/olimar_lab.cpp",
    "extra/pplus_recovery_core.cpp",
    "extra/psa_opcodes.cpp",
    "extra/scenario_presets_core.cpp",
    "extra/theme_ini.cpp",
    "main/cpu/actions.cpp",
    "main/cpu/lab_data.cpp",
    "main/extra.cpp",
    "main/game/code_menu.cpp",
    "main/game/pad_inmatch.cpp",
    "main/game/ready_go_skip.cpp",
    "main/game/replay_takeover.cpp",
    "main/game/status_names.cpp",
    "main/game/tech_frames.cpp",
    "main/game/training_controller.cpp",
    "main/game/training_damage.cpp",
    "main/gfx/text.cpp",
    "main/settings.cpp",
    "main/storage/areas.cpp",
    "main/storage/file_io.cpp",
    "main/storage/notice.cpp",
    "main/storage/recording_file.cpp",
    "main/storage/settings_file.cpp",
    "main/storage/storage.cpp",
    "main/record/hud.cpp",
    "main/record/slots.cpp",
    "main/ui/debug_overlay.cpp",
    "main/ui/hud_layout.cpp",
    "main/ui/info_display.cpp",
    "main/ui/lab_menu.cpp",
    "main/ui/ledgedash_hud.cpp",
    "main/ui/match_hud.cpp",
    "main/ui/menu.cpp",
    "main/ui/menu_draw.cpp",
    "main/ui/pages/*.cpp",  # every page of the lab menu
    "main/ui/settings_modal.cpp",
    "main/ui/style.cpp",
    "main/ui/suggested_osds.cpp",
    "main/ui/watermark.cpp",
    "menu/game/training.cpp",
    "menu/menu_strings.cpp",
    "menu/menu_ui.cpp",
    "menu/names.cpp",
    "menu/bests_file.cpp",
    "menu/quick_setup.cpp",
    "menu/session.cpp",
    "shared/game/build_profile.cpp",
    "shared/game/code_probe.cpp",
    "shared/per_char_bests.cpp",
    "stub/hook.cpp",
    "stub/inline_stub.cpp",
    "stub/packed_file.cpp",
]

MODULE_DEFINES = {"main": "TM_MODULE_MAIN", "extra": "TM_MODULE_EXTRA", "menu": "TM_MODULE_MENU",
                  "stub": "TM_MODULE_STUB", "shared": "TM_MODULE_MAIN"}

# The longest the test program may run (it needs well under a second).
RUN_SECONDS = 120

NO_COMPILER = """check-host: SKIPPED: no 32-bit PC C++ compiler was found.
  On Windows: install Visual Studio 2022 (or Build Tools) with the
  "Desktop development with C++" workload (32-bit x86 compiler).
  On Linux: install g++-multilib (or clang++ with 32-bit multilib libs).
  The mod itself builds and runs without it."""


def vcvars_path():
    """Visual Studio's 32-bit environment script, or None."""
    # vswhere lives in the 32-bit program folder. The shell make starts does
    # not pass the program folders' variables on, so Windows is asked too.
    folders = [os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")]
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Windows\CurrentVersion") as key:
            for value in ("ProgramFilesDir (x86)", "ProgramFilesDir"):
                try:
                    folders.append(winreg.QueryValueEx(key, value)[0])
                except OSError:
                    pass
    except (ImportError, OSError):
        pass
    candidates = [os.path.join(f, "Microsoft Visual Studio", "Installer", "vswhere.exe") for f in folders if f]
    candidates.append(shutil.which("vswhere") or "")
    for vswhere in candidates:
        if not os.path.isfile(vswhere):
            continue
        try:
            found = subprocess.run(
                [vswhere, "-latest", "-products", "*", "-requires",
                 "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                capture_output=True, text=True, timeout=60).stdout.strip().splitlines()
        except (OSError, subprocess.SubprocessError):
            continue
        for install in found:
            script = os.path.join(install.strip(), "VC", "Auxiliary", "Build", "vcvars32.bat")
            if os.path.isfile(script):
                return script
    return None


def _posix_can_build_m32(cxx):
    """True if `cxx -m32` can compile and link a minimal 32-bit C++ program."""
    try:
        with tempfile.TemporaryDirectory(prefix="tm_m32_") as tmp:
            src = os.path.join(tmp, "probe.cpp")
            out = os.path.join(tmp, "probe")
            with open(src, "w", encoding="utf-8") as f:
                f.write("#include <cstdio>\nint main() { return sizeof(void*) == 4 ? 0 : 1; }\n")
            done = subprocess.run([cxx, "-m32", src, "-o", out], capture_output=True, text=True, timeout=30)
            return done.returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def compiler_environment():
    """(kind, compiler_path, env), or None without a 32-bit compiler.

    kind is 'msvc' on Windows and 'posix' on Linux/macOS.
    """
    if sys.platform != "win32":
        cands = []
        env_cxx = os.environ.get("CXX")
        if env_cxx:
            cands.append(env_cxx)
        for name in ("g++", "clang++"):
            p = shutil.which(name)
            if p and p not in cands:
                cands.append(p)
        for cxx in cands:
            resolved = shutil.which(cxx) or (cxx if os.path.isfile(cxx) else None)
            if resolved and _posix_can_build_m32(resolved):
                return "posix", resolved, dict(os.environ)
        return None
    env = dict(os.environ)
    here = shutil.which("cl")
    if here and env.get("VSCMD_ARG_TGT_ARCH", "").lower() == "x86":
        return "msvc", here, env  # a Visual Studio x86 command prompt
    script = vcvars_path()
    if script is None:
        return None
    # The script takes a second or two; its result is kept until it changes.
    cache = os.path.join(OUT, "compiler-env.json")
    stamp = "%s|%d" % (script, os.path.getmtime(script))
    try:
        with open(cache, "r", encoding="utf-8") as f:
            kept = json.load(f)
        if kept.get("stamp") == stamp and os.path.isfile(kept.get("cl", "")):
            return "msvc", kept["cl"], kept["env"]
    except (OSError, ValueError):
        pass
    # Our own PATH may hold other tools named link.exe or cl: start from the
    # system's.
    base = dict(os.environ)
    system = os.environ.get("SystemRoot")
    if system:
        base["PATH"] = os.pathsep.join([os.path.join(system, "System32"), system])
    try:
        shown = subprocess.run('"%s" >nul 2>&1 && set' % script, shell=True, capture_output=True, text=True,
                               env=base, timeout=120).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    env = {}
    for line in shown.splitlines():
        name, sep, value = line.partition("=")
        if sep and name:
            env[name] = value
    path = env.get("PATH") or env.get("Path") or ""
    cl = shutil.which("cl", path=path)
    if not cl:
        return None
    os.makedirs(OUT, exist_ok=True)
    with open(cache, "w", encoding="utf-8") as f:
        json.dump({"stamp": stamp, "cl": cl, "env": env}, f)
    return "msvc", cl, env


def sources(folder):
    return sorted(os.path.join(folder, n) for n in os.listdir(folder) if n.endswith(".cpp"))


def write_if_changed(path, text):
    try:
        with open(path, "r", encoding="utf-8") as f:
            if f.read() == text:
                return
    except OSError:
        pass
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def _stat_sig(path):
    try:
        st = os.stat(path)
        return [st.st_mtime_ns, st.st_size]
    except OSError:
        return None


def _text_items_fingerprint():
    entries = []
    src_root = os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(src_root):
        for fn in filenames:
            if fn.endswith((".c", ".cpp", ".h", ".hpp", ".inc")):
                full = os.path.join(dirpath, fn)
                sig = _stat_sig(full)
                if sig is not None:
                    entries.append([os.path.relpath(full, ROOT).replace("\\", "/"), sig[0], sig[1]])
    for extra in (
        os.path.join(HERE, "text_rules.py"),
        os.path.join(HERE, "text_scan.py"),
        os.path.join(HERE, "data", "font_advances.h"),
    ):
        sig = _stat_sig(extra)
        if sig is not None:
            entries.append([os.path.relpath(extra, ROOT).replace("\\", "/"), sig[0], sig[1]])
    entries.sort()
    h = hashlib.sha256(json.dumps(entries, separators=(",", ":")).encode("utf-8")).hexdigest()
    return h


def wrappers():
    """One small file per mod source: its module's define, then the source.

    The mod has sources of the same name in different folders; the wrappers'
    names are unique, so their objects can share a folder.
    """
    gen = os.path.join(OUT, "gen")
    os.makedirs(gen, exist_ok=True)
    wanted = {}
    listed = []
    for entry in MOD_SOURCES:
        found = sorted(glob.glob(os.path.join(ROOT, "src", *entry.split("/"))))
        if not found:
            sys.exit("check-host: %s is listed in tests/host/build.py but nothing in src/ matches it" % entry)
        listed += [os.path.relpath(f, os.path.join(ROOT, "src")).replace(os.sep, "/") for f in found]
    for rel in listed:
        define = MODULE_DEFINES[rel.split("/")[0]]
        name = "src_" + rel[:-len(".cpp")].replace("/", "_") + ".cpp"
        wanted[name] = '#define %s 1\n#include "%s"\n' % (define, rel)
    # The texts the sources draw, for test_text_fit.cpp (host/text_items.h).
    text_items_path = os.path.join(gen, "text_items.cpp")
    text_cache_path = os.path.join(OUT, "text_items.cache.json")
    fp = _text_items_fingerprint()
    text_cached = False
    if os.path.isfile(text_items_path) and os.path.isfile(text_cache_path):
        try:
            with open(text_cache_path, "r", encoding="utf-8") as f:
                if json.load(f).get("fp") == fp:
                    text_cached = True
        except (OSError, ValueError):
            pass
    if text_cached:
        wanted["text_items.cpp"] = None
    else:
        import text_rules
        wanted["text_items.cpp"] = text_rules.table(os.path.join(ROOT, "src"))[0]
    for name in os.listdir(gen):
        if name not in wanted:
            os.remove(os.path.join(gen, name))
    for name, text in wanted.items():
        if text is not None:
            write_if_changed(os.path.join(gen, name), text)
    if not text_cached:
        with open(text_cache_path, "w", encoding="utf-8") as f:
            json.dump({"fp": fp}, f)
    return [os.path.join(gen, name) for name in sorted(wanted)]


def _obj_name_for(path, ext=".obj"):
    return os.path.splitext(os.path.basename(path))[0] + ext


def _collect_posix_dep_entry(src_path, dep_file_path):
    if not os.path.isfile(dep_file_path):
        return None
    try:
        with open(dep_file_path, "r", encoding="utf-8", errors="replace") as f:
            raw = f.read()
    except OSError:
        return None
    # Collapse Makefile line continuations (`\<newline>`) and drop target before `:`.
    joined = raw.replace("\\\r\n", " ").replace("\\\n", " ")
    _, sep, rhs = joined.partition(":")
    if not sep:
        return None
    try:
        tokens = shlex.split(rhs, posix=True)
    except ValueError:
        tokens = rhs.split()
    paths = [os.path.abspath(src_path)]
    for tok in tokens:
        if tok:
            p = tok if os.path.isabs(tok) else os.path.abspath(os.path.join(ROOT, tok))
            paths.append(p)
    seen = set()
    deps = []
    for p in paths:
        k = os.path.normcase(p)
        if k in seen:
            continue
        seen.add(k)
        sig = _stat_sig(p)
        if sig is None:
            return None
        deps.append([p, sig[0], sig[1]])
    return {"deps": deps}


def _write_version_mark_header(out_dir, version_mark, nightly=False):
    scripts_dir = os.path.join(ROOT, "scripts")
    if scripts_dir not in sys.path:
        sys.path.insert(0, scripts_dir)
    import write_version_mark
    os.makedirs(out_dir, exist_ok=True)
    write_if_changed(
        os.path.join(out_dir, "version_mark.h"),
        write_version_mark.render_header(version_mark, nightly=nightly),
    )


def _host_out_dir(mode, nightly):
    if mode == "normal":
        return os.path.join(ROOT, "build", "host-nightly") if nightly else OUT
    suffix = mode + "-nightly" if nightly else mode
    return os.path.join(ROOT, "build", "host-" + suffix)


def build_posix(cxx, env, verbose, mode="normal", force_rebuild=False, version_mark="", nightly=False):
    out_dir = _host_out_dir(mode, nightly)
    obj = os.path.join(out_dir, "obj")
    deps_dir = os.path.join(out_dir, "deps")
    deps_index_path = os.path.join(out_dir, "deps_index.json")
    os.makedirs(obj, exist_ok=True)
    os.makedirs(deps_dir, exist_ok=True)
    _write_version_mark_header(out_dir, version_mark, nightly=nightly)
    exe_name = "host_tests" if mode == "normal" else "host_tests_%s" % mode
    exe = os.path.join(out_dir, exe_name)
    files = wrappers() + sources(os.path.join(HERE, "host")) + sources(os.path.join(HERE, "tests"))

    extra_flags = []
    extra_link = []
    if mode == "asan":
        extra_flags = ["-fsanitize=address", "-fno-omit-frame-pointer"]
        extra_link = ["-fsanitize=address"]
    elif mode == "ubsan":
        extra_flags = ["-fsanitize=undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        extra_link = ["-fsanitize=undefined", "-fno-sanitize-recover=all"]
    elif mode == "asan-ubsan":
        extra_flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        extra_link = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]

    compile_flags = [
        "-m32", "-std=c++11", "-O0", "-g", "-fno-strict-aliasing",
        "-Wall", "-Wno-unknown-pragmas", "-Wno-unused-function",
        "-Wno-sign-compare", "-Wno-format", "-Wno-invalid-offsetof",
        "-Wno-char-subscripts", "-DTM_VERSION_MARK_HEADER=1",
        "-DTM_NIGHTLY=%d" % (1 if nightly else 0),
    ] + extra_flags + [
        "-include", "host_prefix.h",
        "-I" + out_dir,
        "-I" + os.path.join(HERE, "include"),
        "-I" + HERE,
        "-I" + os.path.join(ROOT, "src"),
        "-I" + os.path.join(ROOT, "build", "gen"),
    ]
    flags_sig = hashlib.sha256(json.dumps([cxx, compile_flags, extra_link]).encode("utf-8")).hexdigest()

    deps_index = {}
    if not force_rebuild and os.path.isfile(deps_index_path):
        try:
            with open(deps_index_path, "r", encoding="utf-8") as f:
                loaded = json.load(f)
            if loaded.get("flags_sig") == flags_sig:
                deps_index = loaded.get("tus", {})
            else:
                force_rebuild = True
        except (OSError, ValueError):
            force_rebuild = True
    elif not os.path.isfile(deps_index_path):
        force_rebuild = True

    if force_rebuild:
        shutil.rmtree(obj, ignore_errors=True)
        shutil.rmtree(deps_dir, ignore_errors=True)
        os.makedirs(obj, exist_ok=True)
        os.makedirs(deps_dir, exist_ok=True)
        deps_index = {}

    wanted_objs = {_obj_name_for(f, ".o"): f for f in files}
    orphans_removed = False
    for fn in os.listdir(obj):
        if fn.endswith(".o") and fn not in wanted_objs:
            os.remove(os.path.join(obj, fn))
            orphans_removed = True

    stat_cache = {}
    dirty = []
    for f in files:
        key = os.path.relpath(f, ROOT).replace("\\", "/")
        obj_path = os.path.join(obj, _obj_name_for(f, ".o"))
        if force_rebuild or not _tu_is_clean(f, obj_path, deps_index.get(key), stat_cache):
            dirty.append(f)

    if dirty:
        workers = max(1, min(len(dirty), os.cpu_count() or 4))

        def _compile_one(src_path):
            obj_path = os.path.join(obj, _obj_name_for(src_path, ".o"))
            dep_path = os.path.join(deps_dir, os.path.basename(src_path) + ".d")
            cmd = [cxx, "-c"] + compile_flags + ["-MMD", "-MF", dep_path, src_path, "-o", obj_path]
            done = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
            return src_path, dep_path, cmd, done

        failed_cnt = 0
        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
            for src_path, dep_path, cmd, done in ex.map(_compile_one, dirty):
                if verbose:
                    print(" ".join(cmd))
                out = (done.stdout + done.stderr).strip()
                if done.returncode != 0:
                    failed_cnt += 1
                    if out:
                        print(out)
                elif out and (verbose or "warning:" in out):
                    print(out)
                if done.returncode == 0:
                    key = os.path.relpath(src_path, ROOT).replace("\\", "/")
                    entry = _collect_posix_dep_entry(src_path, dep_path)
                    if entry is not None:
                        deps_index[key] = entry
                    else:
                        deps_index.pop(key, None)
        if failed_cnt:
            print("check-host: the PC compile FAILED [%s] (%d/%d dirty files failed)" % (mode, failed_cnt, len(dirty)))
            return None
        with open(deps_index_path, "w", encoding="utf-8") as f:
            json.dump({"flags_sig": flags_sig, "tus": deps_index}, f)

    need_link = bool(dirty) or orphans_removed or not os.path.isfile(exe)
    if need_link:
        objs = [os.path.join(obj, _obj_name_for(s, ".o")) for s in files]
        link_cmd = [cxx, "-m32", "-no-pie"] + extra_link + ["-o", exe] + objs + ["-lm"]
        if verbose:
            print(" ".join(link_cmd))
        done = subprocess.run(link_cmd, cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
        out = (done.stdout + done.stderr).strip()
        if done.returncode != 0 or (out and verbose):
            print(out)
        if done.returncode != 0:
            print("check-host: the PC link FAILED [%s] (%d files)" % (mode, len(files)))
            return None
    return exe


def _dep_json_for(deps_dir, src_path):
    return os.path.join(deps_dir, os.path.basename(src_path) + ".json")


def _tu_is_clean(src_path, obj_path, dep_entry, stat_cache):
    if not os.path.isfile(obj_path) or dep_entry is None:
        return False
    deps = dep_entry.get("deps")
    if not deps:
        return False
    for p, mtime_ns, size in deps:
        sig = stat_cache.get(p)
        if sig is None:
            sig = _stat_sig(p)
            stat_cache[p] = sig
        if sig is None or sig[0] != mtime_ns or sig[1] != size:
            return False
    return True


def _collect_dep_entry(src_path, dep_json_path):
    if not os.path.isfile(dep_json_path):
        return None
    try:
        with open(dep_json_path, "r", encoding="utf-8") as f:
            data = json.load(f).get("Data", {})
    except (OSError, ValueError):
        return None
    paths = [os.path.abspath(src_path)]
    for inc in data.get("Includes", ()):
        if inc:
            paths.append(os.path.abspath(inc))
    seen = set()
    deps = []
    for p in paths:
        k = os.path.normcase(p)
        if k in seen:
            continue
        seen.add(k)
        sig = _stat_sig(p)
        if sig is None:
            return None
        deps.append([p, sig[0], sig[1]])
    return {"deps": deps}


def build(cl, env, verbose, mode="normal", force_rebuild=False, version_mark="", nightly=False):
    out_dir = _host_out_dir(mode, nightly)
    obj = os.path.join(out_dir, "obj")
    deps_dir = os.path.join(out_dir, "deps")
    deps_index_path = os.path.join(out_dir, "deps_index.json")
    os.makedirs(obj, exist_ok=True)
    os.makedirs(deps_dir, exist_ok=True)
    _write_version_mark_header(out_dir, version_mark, nightly=nightly)
    exe_name = "host_tests.exe" if mode == "normal" else "host_tests_%s.exe" % mode
    exe = os.path.join(out_dir, exe_name)
    files = wrappers() + sources(os.path.join(HERE, "host")) + sources(os.path.join(HERE, "tests"))
    extra_flags = []
    extra_link = []
    if mode == "asan":
        extra_flags = ["/fsanitize=address", "/Zi"]
        extra_link = ["/DEBUG"]
    elif mode == "rtc":
        extra_flags = ["/RTCsu", "/Zi"]
        extra_link = ["/DEBUG"]
    compile_flags = [
        "/nologo", "/c", "/MP", "/Od", "/W3", "/EHsc", "/fp:precise", "/arch:SSE2",
        "/wd4068",  # unknown pragma: the console compiler's (force_active)
        "/D_CRT_SECURE_NO_WARNINGS",
        "/DTM_VERSION_MARK_HEADER=1",
        "/DTM_NIGHTLY=%d" % (1 if nightly else 0),
    ] + extra_flags + [
        "/FIhost_prefix.h",
        "/I" + out_dir,
        "/I" + os.path.join(HERE, "include"), "/I" + HERE, "/I" + os.path.join(ROOT, "src"),
        "/I" + os.path.join(ROOT, "build", "gen"),
    ]
    flags_sig = hashlib.sha256(json.dumps([cl, compile_flags, extra_link]).encode("utf-8")).hexdigest()

    deps_index = {}
    if not force_rebuild and os.path.isfile(deps_index_path):
        try:
            with open(deps_index_path, "r", encoding="utf-8") as f:
                loaded = json.load(f)
            if loaded.get("flags_sig") == flags_sig:
                deps_index = loaded.get("tus", {})
            else:
                force_rebuild = True
        except (OSError, ValueError):
            force_rebuild = True
    elif not os.path.isfile(deps_index_path):
        force_rebuild = True

    if force_rebuild:
        shutil.rmtree(obj, ignore_errors=True)
        shutil.rmtree(deps_dir, ignore_errors=True)
        os.makedirs(obj, exist_ok=True)
        os.makedirs(deps_dir, exist_ok=True)
        deps_index = {}

    wanted_objs = {_obj_name_for(f): f for f in files}
    orphans_removed = False
    for fn in os.listdir(obj):
        if fn.endswith(".obj") and fn not in wanted_objs:
            os.remove(os.path.join(obj, fn))
            orphans_removed = True

    stat_cache = {}
    dirty = []
    for f in files:
        key = os.path.relpath(f, ROOT).replace("\\", "/")
        obj_path = os.path.join(obj, _obj_name_for(f))
        if force_rebuild or not _tu_is_clean(f, obj_path, deps_index.get(key), stat_cache):
            dirty.append(f)

    # The linker's temporary files: a folder of ours, whatever the shell
    # this was started from has (or does not have) in TMP.
    env = dict(env)
    env["TMP"] = env["TEMP"] = os.path.join(out_dir, "tmp")
    os.makedirs(env["TMP"], exist_ok=True)

    if dirty:
        rsp_compile = os.path.join(out_dir, "compile.rsp")
        with open(rsp_compile, "w", encoding="utf-8") as f:
            for s in dirty:
                f.write('"%s"\n' % s)
        compile_cmd = [cl] + compile_flags + [
            "/Fo" + obj + os.sep,
            "/Fd" + os.path.join(out_dir, "host_tests.pdb"),
            "/sourceDependencies", deps_dir + os.sep,
            "@" + rsp_compile,
        ]
        if verbose:
            print(" ".join(compile_cmd))
        done = subprocess.run(compile_cmd, cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
        text = done.stdout + done.stderr
        names = {os.path.basename(f) for f in dirty}
        lines = [l for l in text.splitlines() if l.strip() and l.strip() not in names and l.strip() != "Generating Code..."]
        if done.returncode != 0 or verbose:
            print("\n".join(lines))
        elif lines:
            print("\n".join(l for l in lines if "warning" in l))
        if done.returncode != 0:
            print("check-host: the PC compile FAILED [%s] (%d/%d dirty files)" % (mode, len(dirty), len(files)))
            return None
        for f in dirty:
            key = os.path.relpath(f, ROOT).replace("\\", "/")
            entry = _collect_dep_entry(f, _dep_json_for(deps_dir, f))
            if entry is not None:
                deps_index[key] = entry
            else:
                deps_index.pop(key, None)
        with open(deps_index_path, "w", encoding="utf-8") as f:
            json.dump({"flags_sig": flags_sig, "tus": deps_index}, f)

    need_link = bool(dirty) or orphans_removed or not os.path.isfile(exe)
    if need_link:
        link_exe = os.path.join(os.path.dirname(cl), "link.exe")
        if not os.path.isfile(link_exe):
            link_exe = shutil.which("link.exe", path=env.get("PATH", "")) or "link.exe"
        rsp_link = os.path.join(out_dir, "link.rsp")
        with open(rsp_link, "w", encoding="utf-8") as f:
            for s in files:
                f.write('"%s"\n' % os.path.join(obj, _obj_name_for(s)))
        link_cmd = [
            link_exe, "/nologo", "/LARGEADDRESSAWARE",
            "/INCREMENTAL:NO" if mode != "normal" else "/INCREMENTAL",
            "/OUT:" + exe,
        ] + extra_link + ["@" + rsp_link]
        if mode == "asan":
            link_cmd.insert(2, "/wholearchive:clang_rt.asan_dynamic-i386.lib")
            link_cmd.insert(3, "/wholearchive:clang_rt.asan_dynamic_runtime_thunk-i386.lib")
        if verbose:
            print(" ".join(link_cmd))
        done = subprocess.run(link_cmd, cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
        # Fallback to cl-driven link if ASan runtime libs differ across VS versions.
        if done.returncode != 0 and mode == "asan":
            cl_link = [
                cl, "/nologo", "/fsanitize=address", "/Zi", "/Fe" + exe,
                "@" + rsp_link, "/link", "/LARGEADDRESSAWARE", "/INCREMENTAL:NO", "/DEBUG",
            ]
            done = subprocess.run(cl_link, cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
        text = done.stdout + done.stderr
        lines = [l for l in text.splitlines() if l.strip()]
        if done.returncode != 0 or verbose:
            print("\n".join(lines))
        elif lines:
            print("\n".join(l for l in lines if "warning" in l))
        if done.returncode != 0:
            print("check-host: the PC link FAILED [%s] (%d files)" % (mode, len(files)))
            return None
    return exe


def _newest_mtime(paths):
    newest = 0
    for p in paths:
        sig = _stat_sig(p)
        if sig is not None and sig[0] > newest:
            newest = sig[0]
    return newest


def _run_generators(force_gen=False):
    gen_specs = [
        ("gen_psa_opcodes.py", ["scripts/gen_psa_opcodes.py"], ["build/gen/psa_opcodes_data.inc"]),
        (
            "gen_page_strings.py",
            ["scripts/gen_page_strings.py", "scripts/gen_codec.py", "src/main/ui/menu.cpp"]
            + [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, "src/main/ui/pages/*.cpp"))]
            + [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, "src/main/ui/pages/*.h"))],
            ["build/gen/page_strings_offs.h", "build/gen/page_strings_data.inc", "build/gen/page_specs_gen.h"],
        ),
        (
            "gen_menu_descriptions.py",
            ["scripts/gen_menu_descriptions.py", "scripts/gen_codec.py"],
            ["build/gen/menu_descriptions_data.inc", "build/gen/menu_descriptions_size.inc"],
        ),
        (
            "gen_status_names.py",
            ["scripts/gen_status_names.py", "src/main/game/fighters.cpp"],
            ["build/gen/status_names_data.inc"],
        ),
        (
            "gen_menu_strings.py",
            ["scripts/gen_menu_strings.py", "scripts/gen_codec.py"]
            + [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, "src/menu/*.cpp"))]
            + [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, "src/menu/*.h"))],
            ["build/gen/menu_strings_offs.h", "build/gen/menu_strings_data.inc"],
        ),
    ]
    to_run = []
    for gen_name, inputs, outputs in gen_specs:
        gen_path = os.path.join(ROOT, "scripts", gen_name)
        if not os.path.isfile(gen_path):
            continue
        if force_gen:
            to_run.append(gen_path)
            continue
        out_fulls = [os.path.join(ROOT, o) for o in outputs]
        if any(not os.path.isfile(o) for o in out_fulls):
            to_run.append(gen_path)
            continue
        oldest_out = min(_stat_sig(o)[0] for o in out_fulls)
        in_newest = _newest_mtime([os.path.join(ROOT, p) for p in inputs])
        if in_newest > oldest_out:
            to_run.append(gen_path)
    if not to_run:
        return 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=len(to_run)) as ex:
        futs = [ex.submit(subprocess.run, [sys.executable, gp], cwd=ROOT, capture_output=True, text=True) for gp in to_run]
        for fut in futs:
            chk = fut.result()
            if chk.stdout:
                sys.stdout.write(chk.stdout)
            if chk.stderr:
                sys.stderr.write(chk.stderr)
            if chk.returncode != 0:
                return chk.returncode
    return 0


def _run_python_checks():
    scripts = [
        "test_pack_rel.py",
        "test_package_nightly.py",
        "test_perf_budget.py",
        "test_ppc_stack_and_profile.py",
        "test_tm_cli.py",
        "check_guardrails.py",
    ]
    paths = [os.path.join(HERE, s) for s in scripts if os.path.isfile(os.path.join(HERE, s))]
    if not paths:
        return 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=len(paths)) as ex:
        futs = [
            (os.path.basename(p), ex.submit(subprocess.run, [sys.executable, p], cwd=ROOT, capture_output=True, text=True))
            for p in paths
        ]
        rc = 0
        for _name, fut in futs:
            chk = fut.result()
            if chk.stdout:
                sys.stdout.write(chk.stdout)
            if chk.stderr:
                sys.stderr.write(chk.stderr)
            if chk.returncode != 0 and rc == 0:
                rc = chk.returncode
        return rc


def run_mode(kind, compiler, env, verbose, mode, run, passed, fuzz_iters, fuzz_seed, force_rebuild=False,
             version_mark="", nightly=False):
    tag = (mode + "+nightly") if nightly else mode
    if kind == "msvc" and mode in ("ubsan", "asan-ubsan"):
        print("check-host [%s]: skipped (GCC/Clang-only)" % tag)
        return 0
    if kind == "posix" and mode == "rtc":
        print("check-host [%s]: skipped (MSVC-only)" % tag)
        return 0
    start = time.time()
    if kind == "posix":
        exe = build_posix(compiler, env, verbose, mode=mode, force_rebuild=force_rebuild,
                          version_mark=version_mark, nightly=nightly)
    else:
        exe = build(compiler, env, verbose, mode=mode, force_rebuild=force_rebuild,
                    version_mark=version_mark, nightly=nightly)
    if exe is None:
        return 1
    built = time.time()
    if not run:
        print("check-host [%s]: built %s in %.1f s" % (tag, os.path.relpath(exe, ROOT), built - start))
        return 0
    run_env = dict(os.environ)
    if kind == "msvc":
        cl_dir = os.path.dirname(compiler)
        if cl_dir:
            run_env["PATH"] = cl_dir + os.pathsep + run_env.get("PATH", "")
        if mode == "asan":
            run_env.setdefault("ASAN_OPTIONS", "halt_on_error=1:abort_on_error=1:windows_hook_legacy_allocators=0")
    else:
        if mode in ("asan", "asan-ubsan"):
            run_env.setdefault(
                "ASAN_OPTIONS",
                "halt_on_error=1:abort_on_error=1:detect_leaks=0:allow_user_segv_handler=1",
            )
        if mode in ("ubsan", "asan-ubsan"):
            run_env.setdefault("UBSAN_OPTIONS", "print_stacktrace=1:halt_on_error=1")
    if fuzz_iters is not None:
        run_env["TM_FUZZ_ITERS"] = str(fuzz_iters)
    if fuzz_seed is not None:
        run_env["TM_FUZZ_SEED"] = str(fuzz_seed)
    sys.stdout.flush()
    timeout_s = RUN_SECONDS * 2 if mode != "normal" else RUN_SECONDS
    if fuzz_iters is not None and fuzz_iters >= 5000:
        timeout_s = max(timeout_s, 600)
    try:
        status = subprocess.run([exe] + passed, cwd=ROOT, env=run_env, timeout=timeout_s).returncode
    except subprocess.TimeoutExpired:
        print("check-host [%s]: the test program did not end within %d s and was stopped." % (tag, timeout_s))
        return 1
    if status not in (0, 1, 2):
        print("check-host [%s]: the test program stopped without finishing (status %#x)" % (tag, status & 0xFFFFFFFF))
        status = 1
    print("check-host [%s]: build %.1f s, tests %.1f s" % (tag, built - start, time.time() - built))
    return status


def main(argv):
    passed = []
    run = True
    verbose = False
    use_asan = False
    use_rtc = False
    use_ubsan = False
    use_asan_ubsan = False
    only_cpp = False
    require_compiler = False
    force_rebuild = False
    force_gen = False
    fuzz_iters = None
    fuzz_seed = None
    version_mark = os.environ.get("VERSION_MARK", "")
    nightly_env = os.environ.get("NIGHTLY", "0")
    if nightly_env not in ("", "0", "1"):
        print("check-host: NIGHTLY must be 0 or 1 (got %r)" % (nightly_env,))
        return 2
    nightly = nightly_env == "1"
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--no-run":
            run = False
        elif a == "--verbose":
            verbose = True
        elif a == "--asan":
            use_asan = True
        elif a == "--rtc":
            use_rtc = True
        elif a == "--ubsan":
            use_ubsan = True
        elif a == "--asan-ubsan":
            use_asan_ubsan = True
        elif a == "--only-cpp":
            only_cpp = True
        elif a == "--require-compiler":
            require_compiler = True
        elif a == "--force-rebuild":
            force_rebuild = True
        elif a == "--force-gen":
            force_gen = True
        elif a == "--nightly":
            nightly = True
        elif a == "--no-nightly":
            nightly = False
        elif a == "--fuzz-iters" and i + 1 < len(argv):
            fuzz_iters = int(argv[i + 1])
            i += 1
        elif a == "--seed" and i + 1 < len(argv):
            fuzz_seed = int(argv[i + 1], 0)
            i += 1
        elif a == "--version-mark" and i + 1 < len(argv):
            version_mark = argv[i + 1]
            i += 1
        elif a in ("--dump", "--only") and i + 1 < len(argv):
            passed += [a, argv[i + 1]]
            i += 1
        elif a in ("--fuzz", "--log", "--list"):
            passed.append(a)
        else:
            print(__doc__)
            return 2
        i += 1
    rc = _run_generators(force_gen=force_gen)
    if rc != 0:
        return rc
    if not only_cpp:
        rc = _run_python_checks()
        if rc != 0:
            return rc
    found = compiler_environment()
    if found is None:
        print(NO_COMPILER)
        return 1 if require_compiler else 0
    kind, compiler, env = found
    modes = []
    if use_asan:
        modes.append("asan")
    if use_rtc:
        modes.append("rtc")
    if use_ubsan:
        modes.append("ubsan")
    if use_asan_ubsan:
        modes.append("asan-ubsan")
    if not modes:
        modes.append("normal")
    for mode in modes:
        rc = run_mode(kind, compiler, env, verbose, mode, run, passed, fuzz_iters, fuzz_seed,
                      force_rebuild=force_rebuild, version_mark=version_mark, nightly=nightly)
        if rc != 0:
            return rc
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
