"""Static CI guardrails run automatically on `make check-host`:

  1. Python/C++ ABI & menu-test sync: checks scripts/storage_tests.py AREA_AT,
     SET offsets, and OSD_* rows, scripts/test_common.py SET_* offsets,
     scripts/drill_tests.py Boot Menu / Quick Setup row constants,
     scripts/lab_tests.py GEN_*_ROWS, scripts/pplus_features_tests.py S_*
     offsets, and scripts/record_tests.py SLOT_SIZE against C++ sources.
  2. PowerPC ELF stack-frame ceilings: scans stwu r1, -N(r1) across built
     stub/main/menu/extra ELFs (when present) and fails if any function
     exceeds its real-Wii main-thread stack ceiling.
  3. #pragma force_active balance across src/ and zero external R_PPC_REL24
     relocations in built extra REL (when present).
  4. kVsReadOnlyHooks safety: every training-only mutating hook must stay NULL.
  5. Zero STB_WEAK @LOCAL@ header constant/table symbols in built ELFs.
  6. Zero Starlet MEM2 ceiling (0x93800000) regressions in src/.
  7. Broadway PowerPC ELF hygiene: zero trapping/privileged opcodes (dcbz,
     lwarx/stwcx., lsw/stsw, sc, rfi, mtmsr, tlbie, eciwx/ecowx, stwux r1,
     unaligned-8 stwu r1, un-allowlisted raw cache ops), zero .sdata/.sbss,
     REL relocation type allowlist ({1,4,5,6,10}), and tight .ctors ceilings.
  8. Wii source hygiene: ICInvalidateRange paired with DCFlushRange, unsigned
     OSGetTick() wraparound discipline, and GX_TEXMAP0 cache invalidation.
"""
import ast
import json
import os
import re
import struct
import subprocess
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
        1: "general",
        2: "controls",
        3: "display",
        4: "info",
        6: "osd",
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
        20: "fighterKits",
        21: "replayControls",
    }
    for aid, field in area_field_by_id.items():
        if field in offset_map and aid in area_at and area_at[aid] != offset_map[field]:
            errors.append(
                f"abi-sync: AREA_AT[{aid}] = {area_at[aid]}, but settings.h offsetof(Settings, {field}) = {offset_map[field]}"
            )
    # Info CPU (area 5) = info + 16, Recording (area 8) = recording.randomPercent, Overlay CPU (area 10) = overlay + 20.
    derived_areas = [
        (5, "info", 16),
        (8, "recording.randomPercent", 0),
        (10, "overlay", 20),
    ]
    for aid, field, delta in derived_areas:
        if field in offset_map and aid in area_at and area_at[aid] != offset_map[field] + delta:
            errors.append(
                f"abi-sync: AREA_AT[{aid}] = {area_at[aid]}, expected {offset_map[field] + delta} (Settings.{field} + {delta})"
            )

    # Check ALL scripts/test_common.py SET_* constants against settings.h
    tc_py = read_text("scripts/test_common.py")
    tc_checks = [
        ("SET_PLAYER_PERCENT", "general", 0),
        ("SET_LOCK_PLAYER", "general", 2),
        ("SET_FRAME_ADVANCE", "general", 3),
        ("SET_HMN_INFO_ROWS", "info", 2),
        ("SET_CPU_PERCENT", "cpu", 0),
        ("SET_LOCK_CPU", "cpu", 2),
        ("SET_CPU_OPTIONS", "cpu", 3),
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

    # Check scripts/storage_tests.py SET dict against settings.h offsets.
    m_set = re.search(r"^SET\s*=\s*(\{[^}]+\})", st_py, re.M | re.S)
    if not m_set:
        errors.append("abi-sync: could not find SET dict in scripts/storage_tests.py")
    else:
        st_set = ast.literal_eval(m_set.group(1))
        st_expected = {
            "playerPercent": ("general", 0),
            "lockPlayerPercent": ("general", 2),
            "frameAdvance": ("general", 3),
            "ledgeHud": ("general", 4),
            "cameraMode": ("general", 8),
            "gameSpeed": ("general", 9),
            "moveStaling": ("general", 10),
            "diDisplay": ("general", 11),
            "advanceButton": ("controls", 0),
            "advanceDelay": ("controls", 1),
            "decrementButton": ("controls.rewindButton", 0),
            "hitboxes": ("display", 2),
            "wavedash": ("osd", 4),
            "lCancel": ("osd", 5),
            "actOos": ("osd", 6),
            "cpuPercent": ("cpu", 0),
            "cpuLock": ("cpu", 2),
            "cpuControl": ("cpu", 3),
            "shieldHealth": ("cpu", 13),
            "hmnMode": ("recording.hmnMode", 0),
        }
        for key, (field, delta) in st_expected.items():
            if key not in st_set:
                errors.append(f"abi-sync: storage_tests.py SET missing key {key!r}")
            elif field in offset_map:
                want = offset_map[field] + delta
                if st_set[key] != want:
                    errors.append(
                        f"abi-sync: storage_tests.py SET[{key!r}]={st_set[key]}, expected {want} (Settings.{field}+{delta})"
                    )

    # Check scripts/pplus_features_tests.py settings offsets against settings.h & cpu_settings.h.
    pf_py = read_text("scripts/pplus_features_tests.py")
    pf_checks = [
        ("S_HEATMAP", "display.heatmap", 0),
        ("S_HEATMAP_BOUNDS", "display.heatmap", 1),
        ("S_HEATMAP_OPACITY", "display.heatmap", 2),
        ("S_HEATMAP_COLOR_FRAMES", "display.heatmapColorFrames", 0),
        ("S_LEDGE_HUD", "general", 4),
        ("S_LEDGE_GALINT", "general", 6),
        ("S_LEDGE_PANEL", "general", 7),
        ("S_OSD_LEDGEDASH", "osd", 12),
        ("S_NANA_THROW", "fighterMechanics.nanaThrow", 0),
    ]
    for const_name, field, delta in pf_checks:
        m = re.search(rf"^{const_name}\s*=\s*(\d+)", pf_py, re.M)
        if not m:
            errors.append(f"abi-sync: pplus_features_tests.py missing {const_name}")
        elif field in offset_map:
            got = int(m.group(1))
            want = offset_map[field] + delta
            if got != want:
                errors.append(f"abi-sync: pplus_features_tests.py {const_name}={got}, expected {want}")
    m_cpu_osd = re.search(r"^CPU_TECH_TRACKER_OSD_OFFSET\s*=\s*(\d+)", pf_py, re.M)
    cpu_h = read_text("src/main/cpu/cpu_settings.h")
    m_cpu_sz = re.search(r"sizeof\(CpuOptions\)\s*==\s*(\d+)", cpu_h)
    if m_cpu_osd and m_cpu_sz:
        # techTrackerOsd is the penultimate byte of CpuOptions (followed only by shieldTiming).
        want_off = int(m_cpu_sz.group(1)) - 2
        if int(m_cpu_osd.group(1)) != want_off:
            errors.append(
                f"abi-sync: pplus_features_tests.py CPU_TECH_TRACKER_OSD_OFFSET={m_cpu_osd.group(1)}, expected {want_off}"
            )


def _strip_cpp_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _eval_nightly_ifdefs(text, nightly):
    """Evaluate `#if defined(TM_NIGHTLY) && TM_NIGHTLY` (and `#if TM_NIGHTLY`) blocks."""
    re_nightly_if = re.compile(r"^\s*#\s*if\s+(?:defined\s*\(\s*TM_NIGHTLY\s*\)\s*&&\s*)?TM_NIGHTLY\s*$")
    re_any_if = re.compile(r"^\s*#\s*if(?:def|ndef)?\b")
    re_else = re.compile(r"^\s*#\s*else\b")
    re_endif = re.compile(r"^\s*#\s*endif\b")
    out = []
    stack = []  # list of [is_nightly_guard, active_branch]
    for line in text.splitlines(True):
        if re_nightly_if.match(line):
            stack.append([True, bool(nightly)])
            continue
        if re_any_if.match(line):
            stack.append([False, True])
            if all(active for is_ng, active in stack if is_ng):
                out.append(line)
            continue
        if re_else.match(line) and stack:
            if stack[-1][0]:
                stack[-1][1] = not stack[-1][1]
                continue
            if all(active for is_ng, active in stack if is_ng):
                out.append(line)
            continue
        if re_endif.match(line) and stack:
            top = stack.pop()
            if top[0]:
                continue
            if all(active for is_ng, active in stack if is_ng):
                out.append(line)
            continue
        if all(active for is_ng, active in stack if is_ng):
            out.append(line)
    return "".join(out)


def _extract_brace_body(text, decl_pattern):
    m = re.search(decl_pattern, text)
    if not m:
        return None
    start = text.find("{", m.end() - 1)
    if start < 0:
        return None
    depth = 0
    for i in range(start, len(text)):
        c = text[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1:i]
    return None


def _extract_row_macro_labels(body):
    """Return the first quoted label string for each top-level TM_* row macro call in an Option[] body."""
    labels = []
    pos = 0
    for m in re.finditer(r"\bTM_(?:TOGGLE|INT|CHOICE_P|MENU|ROW)\s*\(", body):
        if m.start() < pos:
            continue
        depth = 0
        end = len(body)
        for i in range(m.end() - 1, len(body)):
            c = body[i]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        call_text = body[m.end():end - 1]
        sm = re.search(r'"([^"]+)"', call_text)
        labels.append(sm.group(1) if sm else "")
        pos = end
    return labels


def _parse_py_ints(text):
    """Parse top-level `NAME = INT` and `A, B = 1, 2` integer assignments from a Python script."""
    out = {}
    tree = ast.parse(text)
    for node in tree.body:
        if not isinstance(node, ast.Assign):
            continue
        if len(node.targets) != 1:
            continue
        tgt = node.targets[0]
        if isinstance(tgt, ast.Name) and isinstance(node.value, ast.Constant) and isinstance(node.value.value, int):
            out[tgt.id] = node.value.value
        elif isinstance(tgt, ast.Tuple) and isinstance(node.value, ast.Tuple) and len(tgt.elts) == len(node.value.elts):
            for t_el, v_el in zip(tgt.elts, node.value.elts):
                if isinstance(t_el, ast.Name) and isinstance(v_el, ast.Constant) and isinstance(v_el.value, int):
                    out[t_el.id] = v_el.value
    return out


def check_menu_test_sync(errors, root_dir=None):
    """Verify Python Dolphin test menu-row constants match live C++ menu tables."""
    base = root_dir if root_dir is not None else ROOT

    def rtxt(rel):
        with open(os.path.join(base, rel), encoding="utf-8") as f:
            return f.read()

    # 1. Boot Menu tabs (src/menu/mode_select.cpp) vs scripts/drill_tests.py.
    ms_cpp = _strip_cpp_comments(rtxt("src/menu/mode_select.cpp"))
    dt_ints = _parse_py_ints(rtxt("scripts/drill_tests.py"))

    def parse_idx_list(src_text, name):
        body = _extract_brace_body(src_text, rf"\b{name}\s*\[\s*\]\s*=\s*\{{")
        return re.findall(r"\bkIdx[A-Za-z0-9_]+\b", body) if body is not None else None

    def verify_boot_table(const_name, table, sym, variant_label):
        if sym not in table:
            errors.append(f"menu-sync: {sym} missing from mode_select.cpp ({variant_label}) for {const_name}")
        elif const_name not in dt_ints:
            errors.append(f"menu-sync: scripts/drill_tests.py missing {const_name}")
        elif dt_ints[const_name] != table.index(sym):
            errors.append(
                f"menu-sync: scripts/drill_tests.py {const_name}={dt_ints[const_name]}, "
                f"expected {table.index(sym)} ({sym} in mode_select.cpp {variant_label})"
            )

    def verify_last_row(const_name, table, variant_label):
        want = len(table) - 1
        if dt_ints.get(const_name) != want:
            errors.append(
                f"menu-sync: scripts/drill_tests.py {const_name}={dt_ints.get(const_name)}, "
                f"expected {want} ({variant_label})"
            )

    if "TM_NIGHTLY" in ms_cpp:
        ms_stable = _eval_nightly_ifdefs(ms_cpp, False)
        ms_nightly = _eval_nightly_ifdefs(ms_cpp, True)
        all_stable = parse_idx_list(ms_stable, "kAllModesIndices")
        scen_stable = parse_idx_list(ms_stable, "kScenariosIndices")
        tech_stable = parse_idx_list(ms_stable, "kTechArcadeIndices")
        all_nightly = parse_idx_list(ms_nightly, "kAllModesIndices")
        scen_nightly = parse_idx_list(ms_nightly, "kScenariosIndices")
        tech_nightly = parse_idx_list(ms_nightly, "kTechArcadeIndices")
        if not (all_stable and scen_stable and tech_stable and all_nightly and scen_nightly and tech_nightly):
            errors.append("menu-sync: could not parse stable/nightly Boot Menu index tables in src/menu/mode_select.cpp")
        else:
            if "kIdxCharTraining" in all_stable or "kIdxCharTraining" in tech_stable:
                errors.append("menu-sync: kIdxCharTraining must stay hidden when TM_NIGHTLY=0")
            if "kIdxCharTraining" not in all_nightly or "kIdxCharTraining" not in tech_nightly:
                errors.append("menu-sync: kIdxCharTraining must be exposed in All Modes and Tech & Arcade when TM_NIGHTLY=1")
            shared_checks = [
                ("ALL_MODES_REPLAYS", all_stable, all_nightly, "kIdxReplays"),
                ("ALL_MODES_LEDGEDASH", all_stable, all_nightly, "kIdxLedgedash"),
                ("SCENARIOS_TECHCHASE", scen_stable, scen_nightly, "kIdxTechchase"),
                ("TECH_ARCADE_LCANCEL", tech_stable, tech_nightly, "kIdxLCancel"),
                ("TECH_ARCADE_WAVEDASH", tech_stable, tech_nightly, "kIdxWavedash"),
                ("TECH_ARCADE_LEDGEDASH", tech_stable, tech_nightly, "kIdxLedgedash"),
                ("TECH_ARCADE_POWERSHIELD", tech_stable, tech_nightly, "kIdxPowershield"),
                ("TECH_ARCADE_FLOAT_DJC", tech_stable, tech_nightly, "kIdxFloatDjc"),
                ("TECH_ARCADE_FOOTSTOOL", tech_stable, tech_nightly, "kIdxFootstool"),
                ("TECH_ARCADE_ITEM_TRAINING", tech_stable, tech_nightly, "kIdxItemTraining"),
            ]
            for const_name, tbl_s, tbl_n, sym in shared_checks:
                verify_boot_table(const_name, tbl_s, sym, "NIGHTLY=0")
                verify_boot_table(const_name, tbl_n, sym, "NIGHTLY=1")
            for const_name, tbl, sym in (
                ("ALL_MODES_QUICK_SETUP_STABLE", all_stable, "kIdxQuickSetup"),
                ("ALL_MODES_SAVED_SETUPS_STABLE", all_stable, "kIdxSavedSetups"),
                ("ALL_MODES_CREDITS_STABLE", all_stable, "kIdxCredits"),
                ("TECH_ARCADE_BTT_STABLE", tech_stable, "kIdxBreakTargets"),
            ):
                verify_boot_table(const_name, tbl, sym, "NIGHTLY=0")
            for const_name, tbl, sym in (
                ("ALL_MODES_CHAR_TRAINING", all_nightly, "kIdxCharTraining"),
                ("ALL_MODES_QUICK_SETUP_NIGHTLY", all_nightly, "kIdxQuickSetup"),
                ("ALL_MODES_SAVED_SETUPS_NIGHTLY", all_nightly, "kIdxSavedSetups"),
                ("ALL_MODES_CREDITS_NIGHTLY", all_nightly, "kIdxCredits"),
                ("TECH_ARCADE_CHAR_TRAINING", tech_nightly, "kIdxCharTraining"),
                ("TECH_ARCADE_BTT_NIGHTLY", tech_nightly, "kIdxBreakTargets"),
            ):
                verify_boot_table(const_name, tbl, sym, "NIGHTLY=1")
            verify_last_row("ALL_MODES_LAST_ROW_STABLE", all_stable, "NIGHTLY=0")
            verify_last_row("ALL_MODES_LAST_ROW_NIGHTLY", all_nightly, "NIGHTLY=1")
            verify_last_row("SCENARIOS_LAST_ROW", scen_stable, "NIGHTLY=0")
            verify_last_row("SCENARIOS_LAST_ROW", scen_nightly, "NIGHTLY=1")
            verify_last_row("TECH_ARCADE_LAST_ROW_STABLE", tech_stable, "NIGHTLY=0")
            verify_last_row("TECH_ARCADE_LAST_ROW_NIGHTLY", tech_nightly, "NIGHTLY=1")
    else:
        all_modes = parse_idx_list(ms_cpp, "kAllModesIndices")
        scenarios = parse_idx_list(ms_cpp, "kScenariosIndices")
        tech_arcade = parse_idx_list(ms_cpp, "kTechArcadeIndices")
        if not all_modes or not scenarios or not tech_arcade:
            errors.append("menu-sync: could not parse Boot Menu index tables in src/menu/mode_select.cpp")
        else:
            boot_checks = [
                ("ALL_MODES_REPLAYS", all_modes, "kIdxReplays"),
                ("ALL_MODES_LEDGEDASH", all_modes, "kIdxLedgedash"),
                ("ALL_MODES_QUICK_SETUP", all_modes, "kIdxQuickSetup"),
                ("ALL_MODES_SAVED_SETUPS", all_modes, "kIdxSavedSetups"),
                ("ALL_MODES_CREDITS", all_modes, "kIdxCredits"),
                ("SCENARIOS_TECHCHASE", scenarios, "kIdxTechchase"),
                ("TECH_ARCADE_LCANCEL", tech_arcade, "kIdxLCancel"),
                ("TECH_ARCADE_WAVEDASH", tech_arcade, "kIdxWavedash"),
                ("TECH_ARCADE_LEDGEDASH", tech_arcade, "kIdxLedgedash"),
                ("TECH_ARCADE_POWERSHIELD", tech_arcade, "kIdxPowershield"),
                ("TECH_ARCADE_FLOAT_DJC", tech_arcade, "kIdxFloatDjc"),
                ("TECH_ARCADE_FOOTSTOOL", tech_arcade, "kIdxFootstool"),
                ("TECH_ARCADE_ITEM_TRAINING", tech_arcade, "kIdxItemTraining"),
                ("TECH_ARCADE_BTT", tech_arcade, "kIdxBreakTargets"),
            ]
            for const_name, table, sym in boot_checks:
                verify_boot_table(const_name, table, sym, "default")
            verify_last_row("ALL_MODES_LAST_ROW", all_modes, "default")
            verify_last_row("SCENARIOS_LAST_ROW", scenarios, "default")
            verify_last_row("TECH_ARCADE_LAST_ROW", tech_arcade, "default")

    # 2. Quick Setup main view (src/menu/quick_setup.cpp) vs scripts/drill_tests.py.
    qs_cpp = _strip_cpp_comments(rtxt("src/menu/quick_setup.cpp"))
    qs_body = _extract_brace_body(qs_cpp, r"\bkMainRows\s*\[\s*\]\s*=\s*\{")
    qs_labels = re.findall(r'TM_QROW\s*\(\s*"([^"]+)"', qs_body) if qs_body else []
    if "All OSDs" not in qs_labels:
        errors.append("menu-sync: could not find 'All OSDs' in src/menu/quick_setup.cpp kMainRows")
    elif dt_ints.get("QUICK_SETUP_ALL_OSDS") != qs_labels.index("All OSDs"):
        errors.append(
            f"menu-sync: scripts/drill_tests.py QUICK_SETUP_ALL_OSDS={dt_ints.get('QUICK_SETUP_ALL_OSDS')}, "
            f"expected {qs_labels.index('All OSDs')} (quick_setup.cpp kMainRows)"
        )

    # 3. General Lab page row counts (src/main/ui/pages/general.cpp) vs scripts/lab_tests.py.
    gen_cpp = _strip_cpp_comments(rtxt("src/main/ui/pages/general.cpp"))
    gen_body = _extract_brace_body(gen_cpp, r"\bstatic\s+const\s+Option\s+kRows\s*\[\s*\]\s*=\s*\{")
    if gen_body is None:
        errors.append("menu-sync: could not find kRows[] in src/main/ui/pages/general.cpp")
    else:
        gen_entries = re.findall(r"\bTM_(?:INT|TOGGLE|MENU|CHOICE_P|ROW)\s*\(", gen_body)
        tabs_only = len(re.findall(r"\bkFlagTabsOnly\b", gen_body))
        want_tabs = len(gen_entries)
        want_rail = want_tabs - tabs_only
        lt_ints = _parse_py_ints(rtxt("scripts/lab_tests.py"))
        if lt_ints.get("GEN_RAIL_ROWS") != want_rail:
            errors.append(
                f"menu-sync: scripts/lab_tests.py GEN_RAIL_ROWS={lt_ints.get('GEN_RAIL_ROWS')}, expected {want_rail}"
            )
        if lt_ints.get("GEN_TABS_ROWS") != want_tabs:
            errors.append(
                f"menu-sync: scripts/lab_tests.py GEN_TABS_ROWS={lt_ints.get('GEN_TABS_ROWS')}, expected {want_tabs}"
            )

    # 4. Individual OSDs rows (src/main/ui/pages/osd_menu.cpp) vs scripts/storage_tests.py.
    osd_cpp = _strip_cpp_comments(rtxt("src/main/ui/pages/osd_menu.cpp"))
    indiv_body = _extract_brace_body(osd_cpp, r"\bstatic\s+Option\s+kIndivRows\s*\[\s*\]\s*=\s*\{")
    if indiv_body is None:
        errors.append("menu-sync: could not find kIndivRows[] in src/main/ui/pages/osd_menu.cpp")
    else:
        indiv_labels = _extract_row_macro_labels(indiv_body)
        st_ints = _parse_py_ints(rtxt("scripts/storage_tests.py"))
        for const_name, label in (
            ("OSD_WAVEDASH", "Wavedash"),
            ("OSD_LCANCEL", "L-Cancel"),
            ("OSD_ACT_OOS", "Act OoS"),
        ):
            if label not in indiv_labels:
                errors.append(f"menu-sync: {label!r} missing from osd_menu.cpp kIndivRows")
            elif st_ints.get(const_name) != indiv_labels.index(label):
                errors.append(
                    f"menu-sync: scripts/storage_tests.py {const_name}={st_ints.get(const_name)}, "
                    f"expected {indiv_labels.index(label)} ({label!r} in osd_menu.cpp)"
                )


def check_elf_stacks(errors, build_dir="build", require_elfs=False):
    # Real-Wii per-function stack frame ceilings (bytes).
    specs = [
        ("stub", f"{build_dir}/stub/TrainingModeStub.elf", 512),
        ("menu", f"{build_dir}/menu/TrainingModeMenu.elf", 768),
        ("main", f"{build_dir}/main/TrainingModeMain.elf", 1024),
        ("extra", f"{build_dir}/extra/TrainingModeExtra.elf", 1024),
        ("extra_replay", f"{build_dir}/extra_replay/TrainingModeExtraReplay.elf", 1024),
        ("extra_lab", f"{build_dir}/extra_lab/TrainingModeExtraLab.elf", 1024),
        ("extra_scen", f"{build_dir}/extra_scen/TrainingModeExtraScen.elf", 1024),
        ("extra_drills", f"{build_dir}/extra_drills/TrainingModeExtraDrills.elf", 1024),
        ("extra_char", f"{build_dir}/extra_char/TrainingModeExtraChar.elf", 1024),
    ]
    checked = 0
    for mod, rel_elf, limit in specs:
        path = os.path.join(ROOT, rel_elf)
        if not os.path.isfile(path):
            if require_elfs:
                errors.append(f"stack-ceiling: missing required ELF {rel_elf}")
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
    if checked > 0:
        analyzer = os.path.join(ROOT, "scripts", "analyze_ppc_stack.py")
        if os.path.isfile(analyzer):
            res = subprocess.run(
                [sys.executable, analyzer, "--build-dir", build_dir, "--check", "--json"],
                cwd=ROOT, capture_output=True, text=True,
            )
            if res.returncode != 0:
                try:
                    payload = json.loads(res.stdout)
                    for v in payload.get("check", {}).get("violations", []):
                        errors.append(f"ppc-stack: {v}")
                except ValueError:
                    errors.append(f"ppc-stack: analyze_ppc_stack.py --check failed ({res.stderr.strip() or res.stdout.strip()})")
    return checked


def check_pragmas_and_rel24(errors, build_dir="build", require_elfs=False):
    src_root = os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(src_root):
        for fn in filenames:
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT)
            with open(full, encoding="utf-8", errors="ignore") as f:
                text = f.read()
            ons = len(re.findall(r"#pragma\s+force_active\s+on\b", text))
            resets = len(re.findall(r"#pragma\s+force_active\s+reset\b", text))
            if ons != resets:
                errors.append(f"pragma-balance: {rel} has {ons} 'force_active on' vs {resets} 'reset'")
            di_ons = len(re.findall(r"#pragma\s+dont_inline\s+on\b", text))
            di_resets = len(re.findall(r"#pragma\s+dont_inline\s+reset\b", text))
            if di_ons != di_resets:
                errors.append(f"pragma-balance: {rel} has {di_ons} 'dont_inline on' vs {di_resets} 'reset'")

    # Check packed extra REL inside <build_dir>/TrainingMode.rel has zero external
    # R_PPC_REL24 relocations (type 10, imp module != self; MEM2 cannot branch
    # via REL24 to either MEM1 DOL (0) or MEM1 modules).
    packed_rel = os.path.join(ROOT, build_dir, "TrainingMode.rel")
    if not os.path.isfile(packed_rel):
        if require_elfs:
            errors.append(f"rel24: missing required packed REL {build_dir}/TrainingMode.rel")
    else:
        with open(packed_rel, "rb") as f:
            pkg = f.read()
        if len(pkg) >= 0x20:
            magic, ver, n_entries, table_off = struct.unpack_from(">4I", pkg, len(pkg) - 0x20)
            if magic != 0x544D504B or ver != 2:
                errors.append(f"rel24: {build_dir}/TrainingMode.rel trailer invalid (magic=0x{magic:08x}, ver={ver})")
                return
            mem2_kinds = {
                0x58545241: "XTRA",
                0x52504C59: "RPLY",
                0x584C4142: "XLAB",
                0x5853434E: "XSCN",
                0x5844524C: "XDRL",
                0x58434852: "XCHR",
            }
            found_slices = {}
            for i in range(n_entries):
                _mid, kind, off, sz = struct.unpack_from(">4I", pkg, table_off + i * 32)
                if kind in mem2_kinds:
                    found_slices[mem2_kinds[kind]] = pkg[off:off + sz]
            for tag in ("XTRA", "RPLY", "XLAB", "XSCN", "XDRL", "XCHR"):
                mod_slice = found_slices.get(tag)
                if mod_slice is None or len(mod_slice) < 0x4C:
                    errors.append(f"rel24: {build_dir}/TrainingMode.rel missing valid {tag} module")
                    continue
                self_id = struct.unpack_from(">I", mod_slice, 0)[0]
                imp_off, imp_size = struct.unpack_from(">II", mod_slice, 0x28)
                ext_rel24 = 0
                for pos in range(imp_off, imp_off + imp_size, 8):
                    mod_id, r_off = struct.unpack_from(">II", mod_slice, pos)
                    if mod_id == self_id:
                        continue
                    p = r_off
                    while p + 8 <= len(mod_slice):
                        _delta, r_type, _sec, _addend = struct.unpack_from(">HBBI", mod_slice, p)
                        p += 8
                        if r_type == 203:  # R_DOLPHIN_END
                            break
                        if r_type == 10:   # R_PPC_REL24
                            ext_rel24 += 1
                if ext_rel24 != 0:
                    errors.append(
                        f"rel24: packed {tag} in {build_dir}/TrainingMode.rel has {ext_rel24} external R_PPC_REL24 relocs"
                    )


def check_fighter_table_parity(errors):
    """Verify #ifdef __MWERKS__ shadow fighter tables match their PC-host counterparts."""
    # 1. fighter_swap_core.h kRoster[45] vs fighter_swap.cpp kRosterNames/kRosterKinds/kRosterIcons.
    swap_h = read_text("src/extra/fighter_swap_core.h")
    swap_cpp = read_text("src/extra/fighter_swap.cpp")
    m_h = re.search(r"kRoster\[kFighterSwapCount\]\s*=\s*\{(.*?)\};", swap_h, re.S)
    host_swap = re.findall(r'\{\s*"([^"]+)"\s*,\s*(0x[0-9A-Fa-f]+)\s*,\s*(0x[0-9A-Fa-f]+)\s*,', m_h.group(1)) if m_h else []
    host_swap = [(n, int(g, 16), int(ic, 16)) for n, g, ic in host_swap]

    m_names = re.search(r"kRosterNames\[\]\s*=\s*(.*?);", swap_cpp, re.S)
    m_kinds = re.search(r"kRosterKinds\[kFighterSwapCount\]\s*=\s*\{(.*?)\};", swap_cpp, re.S)
    m_icons = re.search(r"kRosterIcons\[kFighterSwapCount\]\s*=\s*\{(.*?)\};", swap_cpp, re.S)
    mw_names = []
    if m_names:
        joined = "".join(re.findall(r'"([^"]*)"', m_names.group(1)))
        mw_names = [s for s in joined.split("\\0") if s]
    mw_kinds = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", m_kinds.group(1))] if m_kinds else []
    mw_icons = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", m_icons.group(1))] if m_icons else []

    if len(host_swap) != 45 or len(mw_names) != 45 or len(mw_kinds) != 45 or len(mw_icons) != 45:
        errors.append(
            f"fighter-parity: fighter_swap counts host={len(host_swap)} "
            f"mw=(names={len(mw_names)}, kinds={len(mw_kinds)}, icons={len(mw_icons)})"
        )
    else:
        for i, (hn, hg, hic) in enumerate(host_swap):
            if (mw_names[i], mw_kinds[i], mw_icons[i]) != (hn, hg, hic):
                errors.append(
                    f"fighter-parity: fighter_swap[{i}] host=({hn!r},0x{hg:02x},0x{hic:02x}) "
                    f"!= mw=({mw_names[i]!r},0x{mw_kinds[i]:02x},0x{mw_icons[i]:02x})"
                )

    # 2. pplus_tech_tracker_core.h #ifdef __MWERKS__ kRows+kLabels vs #else kTable.
    tt_h = read_text("src/extra/pplus_tech_tracker_core.h")
    m_rows = re.search(r"kRows\[kTechTrackerRosterCount\]\s*=\s*\{(.*?)\};", tt_h, re.S)
    m_lbls = re.search(r"kLabels\[\]\s*=\s*(.*?);", tt_h, re.S)
    m_tbl = re.search(r"kTable\[kTechTrackerRosterCount\]\s*=\s*\{(.*?)\};", tt_h, re.S)
    mw_rows = re.findall(r"\{\s*(0x[0-9A-Fa-f]+)\s*,\s*(\w+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}", m_rows.group(1)) if m_rows else []
    mw_lbls = []
    if m_lbls:
        joined = "".join(re.findall(r'"([^"]*)"', m_lbls.group(1)))
        mw_lbls = joined.split("\\0")
    host_rows = re.findall(
        r'\{\s*(0x[0-9A-Fa-f]+)\s*,\s*(\w+)\s*,\s*([^,]+?)\s*,\s*([^,]+?)\s*,\s*(\d+)\s*,\s*\d+\s*,\s*"([^"]+)"\s*\}',
        m_tbl.group(1),
    ) if m_tbl else []

    kind_defaults = {
        "kTechSpecialJc": ("game::kStatusSpecialLw", "game::kStatusJumpSquat"),
        "kTechFloatCancel": ("kTtStPeachFloat", "game::kStatusLanding"),
        "kTechFloatAerial": ("game::kStatusSpecialN", "game::kStatusAttackAir"),
        "kTechDjc": ("game::kStatusJumpAerial", "game::kStatusAttackAir"),
        "kTechRar": ("game::kStatusTurnRun", "game::kStatusAttackAir"),
        "kTechDacus": ("game::kStatusAttackDash", "game::kStatusAttackHi4Start"),
        "kTechBReverse": ("game::kStatusSpecialN", "game::kStatusSpecialLw"),
        "kTechWaveland": ("game::kStatusEscapeAir", "game::kStatusLandingFallSpecial"),
        "kTechAgt": ("game::kStatusEscapeAir", "game::kStatusItemThrow"),
        "kTechGlideCancel": ("game::kStatusGlideStart", "game::kStatusAttackAir"),
        "kTechTetherZair": ("game::kStatusAirLasso", "game::kStatusAirLassoHang"),
        "kTechWallClimb": ("game::kStatusAttachWall", "game::kStatusWallJump"),
    }
    if len(mw_rows) != 44 or len(host_rows) != 44:
        errors.append(f"fighter-parity: pplus_tech_tracker counts mw={len(mw_rows)} host={len(host_rows)}")
    else:
        for i in range(44):
            m_ft, m_kind, m_var, m_lidx = mw_rows[i]
            m_var_i, m_lidx_i = int(m_var), int(m_lidx)
            pa, pb = kind_defaults.get(m_kind, ("?", "?"))
            la = 0
            if m_kind == "kTechSpecialJc":
                if m_var_i == 1:
                    pa = "game::kStatusSpecialS"
                elif m_var_i == 2:
                    pa, pb = "kTtStLucarioCharge", "kTtStLucarioAscCancel"
            elif m_kind == "kTechFloatCancel":
                pa = "kTtStMewtwoHover" if m_var_i != 0 else "kTtStPeachFloat"
                la = 97 if m_var_i != 0 else 62
            mlbl = mw_lbls[m_lidx_i] if m_lidx_i < len(mw_lbls) else "<oob>"
            h_ft, h_kind, h_pa, h_pb, h_la, h_lbl = host_rows[i]
            if (int(m_ft, 16), m_kind, pa, pb, la, mlbl) != (
                int(h_ft, 16), h_kind, h_pa.strip(), h_pb.strip(), int(h_la), h_lbl
            ):
                errors.append(
                    f"fighter-parity: tech_tracker[{i}] mw=({m_ft},{m_kind},{pa},{pb},{la},{mlbl!r}) "
                    f"!= host=({h_ft},{h_kind},{h_pa.strip()},{h_pb.strip()},{h_la},{h_lbl!r})"
                )

    # 3. character_lab.cpp kKinds[] vs main/extra.h CharacterLabCall & fighter_mechanics_logic.h.
    rng_cpp = read_text("src/extra/character_lab.cpp")
    extra_h = read_text("src/main/extra.h")
    mech_h = read_text("src/extra/fighter_mechanics_logic.h")
    m_ck = re.search(r"static const u8 kKinds\[\]\s*=\s*\{(.*?)\};", rng_cpp, re.S)
    m_rc = re.search(r"enum CharacterLabCall\s*\{(.*?)\};", extra_h, re.S)
    ck_items = [s.strip() for s in m_ck.group(1).split(",") if s.strip()] if m_ck else []
    rc_names = re.findall(r"\b(kCharLab[A-Za-z0-9_]+)\b", m_rc.group(1)) if m_rc else []
    if "kCharLabPeach" in rc_names and "kCharLabCharizard" in rc_names:
        rc_tail = rc_names[rc_names.index("kCharLabPeach"):rc_names.index("kCharLabCharizard") + 1]
    else:
        rc_tail = []
    if len(ck_items) != len(rc_tail) or len(ck_items) != 26:
        errors.append(f"fighter-parity: character_lab kKinds ({len(ck_items)}) vs CharacterLabCall tail ({len(rc_tail)})")
    else:
        ft_vals = {n: int(v, 16) for n, v in re.findall(r"\b(kFt[A-Za-z0-9_]+)\s*=\s*(0x[0-9A-Fa-f]+)", mech_h)}
        m_lo = re.search(r"kLo\s*=\s*(.*?);", mech_h, re.S)
        m_hi = re.search(r"kHi\s*=\s*(.*?);", mech_h, re.S)
        mech_fts = set(re.findall(r"\b(kFt[A-Za-z0-9_]+)\b", (m_lo.group(1) if m_lo else "") + " " + (m_hi.group(1) if m_hi else "")))
        rng_fts = {x for x in ck_items if x != "0xFF"}
        if mech_fts != rng_fts or len(rng_fts) != 25:
            errors.append(
                f"fighter-parity: fighterHasMechanicsRow set ({sorted(mech_fts)}) "
                f"!= character_lab kKinds set ({sorted(rng_fts)})"
            )
        for name in rng_fts:
            if name not in ft_vals:
                errors.append(f"fighter-parity: unknown ftKind constant {name} in character_lab.cpp")


def check_vs_readonly_hooks(errors):
    """Verify kVsReadOnlyHooks in src/extra/module.cpp keeps every mutating
    training-only ExtraHooks slot strictly NULL."""
    extra_h = read_text("src/main/extra.h")
    mod_cpp = read_text("src/extra/module.cpp")
    m_st = re.search(r"struct\s+ExtraHooks\s*\{(.*?)\};", extra_h, re.S)
    if not m_st:
        errors.append("vs-readonly-hooks: could not parse struct ExtraHooks in src/main/extra.h")
        return
    # Extract ordered field names from struct ExtraHooks (function pointers + ABI fields).
    fields = []
    for raw in m_st.group(1).splitlines():
        line = raw.split("//", 1)[0].strip()
        if not line or not line.endswith(";"):
            continue
        m_fn = re.search(r"\(\*\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)", line)
        if m_fn:
            fields.append(m_fn.group(1))
            continue
        m_var = re.search(r"\b([A-Za-z_][A-Za-z0-9_]*)\s*;$", line)
        if m_var:
            fields.append(m_var.group(1))

    m_ro = re.search(r"kVsReadOnlyHooks\s*=\s*\{(.*?)\};", mod_cpp, re.S)
    if not m_ro:
        errors.append("vs-readonly-hooks: could not find kVsReadOnlyHooks in src/extra/module.cpp")
        return
    # Strip comments and split initializer tokens.
    ro_body = "\n".join(line.split("//", 1)[0] for line in m_ro.group(1).splitlines())
    vals = [tok.strip() for tok in ro_body.split(",") if tok.strip()]
    if len(vals) != len(fields):
        errors.append(
            f"vs-readonly-hooks: kVsReadOnlyHooks has {len(vals)} initializers, "
            f"expected {len(fields)} matching struct ExtraHooks"
        )
        return
    by_field = dict(zip(fields, vals))
    # Explicit read-only allowlist: every ExtraHooks slot NOT listed here MUST be NULL
    # in kVsReadOnlyHooks so newly added training/mutating hooks fail closed by default.
    allowed_non_null = {
        "abiMagic", "abiVersion", "abiSize",
        "render", "diDraw", "diReset", "diHideDrawDi", "actIn", "frameData",
        "advantageMeasured", "shieldHoldFullMove", "comboReset",
        "heatmapDraw", "heatmapReset", "grabVizDraw",
        "infoWanted", "infoStep", "infoDraw", "infoReset", "infoApplyPreset",
        "inputViewerDraw", "debugDraw", "diCompassDraw", "psaInspectorDraw",
        "timingBarDraw",
        "osdTopStartY", "debugOverlay", "recordHudDraw",
        "backendHook", "replayStepPads",
        "recordStorageAlloc", "recordStorageFree", "recordStorageBase", "recordSlotWrite",
        "recordSlotRead", "recordSlotDropFront",
    }
    for name, val in by_field.items():
        if name not in allowed_non_null and val != "NULL":
            errors.append(
                f"vs-readonly-hooks: kVsReadOnlyHooks.{name} is '{val}' (must be NULL in VS/sqReplay; "
                f"update allowlist only if strictly read-only)"
            )
    if by_field.get("backendHook") != "onVsReadOnlyBackendHook":
        errors.append(
            f"vs-readonly-hooks: kVsReadOnlyHooks.backendHook is '{by_field.get('backendHook')}', "
            f"expected 'onVsReadOnlyBackendHook'"
        )
    if by_field.get("timingBarDraw") != "onVsReadOnly3dDraw":
        errors.append(
            f"vs-readonly-hooks: kVsReadOnlyHooks.timingBarDraw is '{by_field.get('timingBarDraw')}', "
            f"expected 'onVsReadOnly3dDraw'"
        )


def check_elf_weak_locals(errors, build_dir="build", require_elfs=False):
    """Fail if any built ELF contains STB_WEAK @LOCAL@ symbols (from function-local
    statics or floats inside non-static inline header functions)."""
    specs = (
        ("stub", f"{build_dir}/stub/TrainingModeStub.elf"),
        ("main", f"{build_dir}/main/TrainingModeMain.elf"),
        ("menu", f"{build_dir}/menu/TrainingModeMenu.elf"),
        ("extra", f"{build_dir}/extra/TrainingModeExtra.elf"),
        ("extra_replay", f"{build_dir}/extra_replay/TrainingModeExtraReplay.elf"),
        ("extra_lab", f"{build_dir}/extra_lab/TrainingModeExtraLab.elf"),
        ("extra_scen", f"{build_dir}/extra_scen/TrainingModeExtraScen.elf"),
        ("extra_drills", f"{build_dir}/extra_drills/TrainingModeExtraDrills.elf"),
        ("extra_char", f"{build_dir}/extra_char/TrainingModeExtraChar.elf"),
    )
    for mod, rel_elf in specs:
        path = os.path.join(ROOT, rel_elf)
        if not os.path.isfile(path):
            if require_elfs:
                errors.append(f"weak-local: missing required ELF {rel_elf}")
            continue
        with open(path, "rb") as f:
            data = f.read()
        e_shoff = struct.unpack_from(">I", data, 32)[0]
        e_shentsize, e_shnum, _e_shstrndx = struct.unpack_from(">HHH", data, 46)
        secs = [struct.unpack_from(">10I", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
        leaks = []
        for s in secs:
            if s[1] != 2:  # SHT_SYMTAB
                continue
            strtab = secs[s[6]]
            st = data[strtab[4]:strtab[4] + strtab[5]]
            off, sz, entsz = s[4], s[5], s[9]
            for pos in range(off, off + sz, entsz):
                nm_i, _val, _ssz, info, _oth, shndx = struct.unpack_from(">3I2BH", data, pos)
                bind = info >> 4
                if bind != 2 or shndx == 0:
                    continue
                end = st.index(b"\x00", nm_i)
                nm = st[nm_i:end].decode("ascii", "replace")
                if "@LOCAL@" in nm:
                    leaks.append(nm)
        if leaks:
            sample = ", ".join(leaks[:3])
            more = f" (+{len(leaks) - 3} more)" if len(leaks) > 3 else ""
            errors.append(f"weak-local: {mod} ELF has {len(leaks)} STB_WEAK @LOCAL@ symbol(s): {sample}{more}")


def check_mem2_ceiling_regressions(errors):
    """Fail if any file under src/ uses Starlet MEM2 ceiling 0x93800000 instead
    of Broadway MEM2 ceiling 0x93600000."""
    src_root = os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(src_root):
        for fn in filenames:
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT).replace("\\", "/")
            with open(full, encoding="utf-8", errors="ignore") as f:
                for lineno, line in enumerate(f, 1):
                    code = line.split("//", 1)[0]
                    if re.search(r"\b0x93800000[uUlL]*\b", code, re.I):
                        errors.append(
                            f"mem2-ceiling: {rel}:{lineno} references Starlet MEM2 ceiling 0x93800000 (use game::isRam / game::isRamSpan)"
                        )


def check_ppc_broadway_elf_hygiene(errors, build_dir="build", require_elfs=False):
    """Scan built stub/main/menu/extra PowerPC ELFs for real-Wii Broadway
    trapping/privileged opcodes, EABI 8-byte stack alignment violations,
    un-allowlisted raw cache instructions, non-empty .sdata/.sbss sections,
    unsupported REL relocation types, and excessive .ctors entries."""
    specs = (
        ("stub", f"{build_dir}/stub/TrainingModeStub.elf", 4),
        ("main", f"{build_dir}/main/TrainingModeMain.elf", 32),
        ("menu", f"{build_dir}/menu/TrainingModeMenu.elf", 20),
        ("extra", f"{build_dir}/extra/TrainingModeExtra.elf", 16),
        ("extra_replay", f"{build_dir}/extra_replay/TrainingModeExtraReplay.elf", 16),
        ("extra_lab", f"{build_dir}/extra_lab/TrainingModeExtraLab.elf", 16),
        ("extra_scen", f"{build_dir}/extra_scen/TrainingModeExtraScen.elf", 16),
        ("extra_drills", f"{build_dir}/extra_drills/TrainingModeExtraDrills.elf", 16),
        ("extra_char", f"{build_dir}/extra_char/TrainingModeExtraChar.elf", 16),
    )
    allowed_relocs = {1, 4, 5, 6, 10}
    kept_reloc_secs = {".init", ".text", ".ctors", ".dtors", ".rodata", ".data"}
    forbidden_sdata = {".sdata", ".sdata2", ".sbss", ".sbss2"}
    checked = 0

    for mod, rel_elf, max_ctors_bytes in specs:
        path = os.path.join(ROOT, rel_elf)
        if not os.path.isfile(path):
            if require_elfs:
                errors.append(f"ppc-broadway: missing required ELF {rel_elf}")
            continue
        checked += 1
        with open(path, "rb") as f:
            data = f.read()
        e_shoff = struct.unpack_from(">I", data, 32)[0]
        e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 46)
        secs = [struct.unpack_from(">10I", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
        shstr = data[secs[e_shstrndx][4]:secs[e_shstrndx][4] + secs[e_shstrndx][5]]

        def sec_name(idx):
            o = secs[idx][0]
            return shstr[o:shstr.index(b"\x00", o)].decode("ascii", "replace")

        sec_names = [sec_name(i) for i in range(e_shnum)]

        # Build per-section symbol tables to attribute instructions cleanly.
        syms_by_sec = {}
        for s in secs:
            if s[1] != 2:  # SHT_SYMTAB
                continue
            strtab = secs[s[6]]
            st = data[strtab[4]:strtab[4] + strtab[5]]
            off, sz, entsz = s[4], s[5], s[9]
            for pos in range(off, off + sz, entsz):
                nm_i, val, ssz, _info, _oth, shndx = struct.unpack_from(">3I2BH", data, pos)
                if shndx == 0 or shndx >= e_shnum:
                    continue
                nm = st[nm_i:st.index(b"\x00", nm_i)].decode("ascii", "replace")
                if nm:
                    syms_by_sec.setdefault(shndx, []).append((val, ssz, nm))
        for lst in syms_by_sec.values():
            lst.sort(key=lambda x: x[0])

        def sym_at(shndx, pc):
            lst = syms_by_sec.get(shndx, ())
            best = f"offset+0x{pc:x}"
            for val, ssz, nm in lst:
                if val <= pc and (ssz == 0 or pc < val + ssz):
                    best = nm
                elif val > pc:
                    break
            return best

        ctors_bytes = 0
        for idx, s in enumerate(secs):
            nm = sec_names[idx]
            sh_type, sh_off, sh_size, sh_info = s[1], s[4], s[5], s[7]
            if nm in forbidden_sdata and sh_size > 0:
                errors.append(f"elf-sdata: {mod} ELF has non-empty {nm} ({sh_size} B); RELs must compile with -sdata 0 -sdata2 0")
            if nm == ".ctors":
                ctors_bytes += sh_size
            if sh_type in (4, 9) and sh_info < e_shnum and sec_names[sh_info] in kept_reloc_secs:
                step = 12 if sh_type == 4 else 8
                bad_types = set()
                for pos in range(sh_off, sh_off + sh_size, step):
                    rtype = struct.unpack_from(">I", data, pos + 4)[0] & 0xFF
                    if rtype not in allowed_relocs:
                        bad_types.add(rtype)
                if bad_types:
                    errors.append(
                        f"elf-reloc: {mod} ELF {nm} -> {sec_names[sh_info]} has unsupported reloc type(s) {sorted(bad_types)}"
                    )
            if nm not in (".text", ".init") or sh_size == 0:
                continue
            bad_ops = []
            for pc in range(0, sh_size, 4):
                w = struct.unpack_from(">I", data, sh_off + pc)[0]
                op = w >> 26
                xo = (w >> 1) & 0x3FF
                reason = None
                if op == 31 and xo == 1014:
                    reason = "dcbz"
                elif op == 4 and xo == 1014:
                    reason = "dcbz_l"
                elif op == 31 and xo == 20:
                    reason = "lwarx"
                elif op == 31 and xo == 150 and (w & 1) == 1:
                    reason = "stwcx."
                elif op == 31 and xo in (533, 597, 661, 725):
                    reason = f"string-mem(xo={xo})"
                elif op == 17:
                    reason = "sc"
                elif w == 0x4C000064:
                    reason = "rfi"
                elif op == 31 and xo == 146:
                    reason = "mtmsr"
                elif op == 31 and xo == 306:
                    reason = "tlbie"
                elif op == 31 and xo in (310, 438):
                    reason = f"external-ctrl(xo={xo})"
                elif op == 31 and xo == 183 and (((w >> 16) & 31) == 1 or ((w >> 21) & 31) == 1):
                    reason = "stwux r1"
                elif (w & 0xFFFF0000) == 0x94210000:
                    imm = struct.unpack(">h", struct.pack(">H", w & 0xFFFF))[0]
                    if imm < 0 and ((-imm) & 7) != 0:
                        reason = f"unaligned-8 stwu r1,{imm}(r1)"
                elif op == 31 and xo in (54, 86, 982):
                    who = sym_at(idx, pc)
                    if not (xo == 54 and "storeCacheRangeNoSync" in who):
                        op_lbl = {54: "dcbst", 86: "dcbf", 982: "icbi"}[xo]
                        reason = f"raw {op_lbl}"
                if reason is not None:
                    bad_ops.append(f"{reason} @ {sym_at(idx, pc)}+0x{pc:x} (0x{w:08x})")
                    if len(bad_ops) >= 5:
                        break
            if bad_ops:
                errors.append(f"ppc-broadway: {mod} ELF {nm} forbidden PPC opcode(s): {', '.join(bad_ops)}")
        if ctors_bytes > max_ctors_bytes:
            errors.append(f"elf-ctors: {mod} ELF .ctors is {ctors_bytes} B > ceiling {max_ctors_bytes} B")
    return checked


def check_wii_source_hygiene(errors):
    """Static source-level Wii hardware guardrails:
      - ICInvalidateRange must be preceded by DCFlushRange (or storeCacheRangeNoSync)
        in the same function so Broadway's split L1 D-cache/I-cache never fetches stale instructions.
      - OSGetTick() must never be stored in signed int/s32 or compared directly with < / >
        without wrap-safe unsigned subtraction.
      - GXLoadTexObj(..., GX_TEXMAP0) must update/invalidate kCharWriterTexCache nearby.
    """
    src_root = os.path.join(ROOT, "src")
    re_ic = re.compile(r"\bICInvalidateRange\s*\(")
    re_dc = re.compile(r"\b(?:DCFlushRange|storeCacheRangeNoSync)\s*\(")
    re_tick_signed = re.compile(r"\b(?:int|s32|long)\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*OSGetTick\s*\(")
    re_tick_cmp_rhs = re.compile(r"\bOSGetTick\s*\(\s*\)\s*(?:<=|>=|<|>)\s*(?!0[uUlL]*\b)")
    re_tick_cmp_lhs = re.compile(r"(?:<=|>=|<|>)\s*OSGetTick\s*\(\s*\)")
    re_tex0 = re.compile(r"\bGXLoadTexObj\s*\([^;]*\bGX_TEXMAP0\b")

    for dirpath, _, filenames in os.walk(src_root):
        for fn in sorted(filenames):
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT).replace("\\", "/")
            with open(full, encoding="utf-8", errors="ignore") as f:
                lines = [line.split("//", 1)[0] for line in f]
            for i, code in enumerate(lines):
                lineno = i + 1
                if re_ic.search(code):
                    window = "\n".join(lines[max(0, i - 16):i + 1])
                    if not re_dc.search(window):
                        errors.append(
                            f"wii-source: {rel}:{lineno} calls ICInvalidateRange without a preceding DCFlushRange"
                        )
                if re_tick_signed.search(code):
                    errors.append(
                        f"wii-source: {rel}:{lineno} stores OSGetTick() in a signed type (use u32 for 70.7s wraparound)"
                    )
                if re_tick_cmp_rhs.search(code) or re_tick_cmp_lhs.search(code):
                    errors.append(
                        f"wii-source: {rel}:{lineno} compares OSGetTick() directly instead of unsigned (now - start)"
                    )
                if re_tex0.search(code):
                    window = "\n".join(lines[max(0, i - 10):min(len(lines), i + 11)])
                    if "kCharWriterTexCache" not in window:
                        errors.append(
                            f"wii-source: {rel}:{lineno} calls GXLoadTexObj(..., GX_TEXMAP0) without invalidating kCharWriterTexCache"
                        )


GUARDRAIL_HINTS = {
    "abi-sync": "Update matching offsets/counts in scripts/storage_tests.py, scripts/test_common.py, scripts/pplus_features_tests.py, or scripts/record_tests.py to match C++ headers.",
    "menu-sync": "Update matching Boot Menu / Quick Setup / Lab page row constants in scripts/drill_tests.py, scripts/lab_tests.py, or scripts/storage_tests.py to match live C++ menu tables.",
    "stack-ceiling": "Move large locals off the stack or mark cold helpers #pragma dont_inline on (see scripts/analyze_ppc_stack.py).",
    "ppc-stack": "Run `py -3.10 scripts/analyze_ppc_stack.py --top 15` to inspect the offending call chain and reduce stack usage.",
    "pragma-balance": "Pair every #pragma force_active on / #pragma dont_inline on with a matching reset in the same file.",
    "rel24": "Rebuild with `make` so scripts/pack-rel.py --far-calls extra rewrites external calls into 16 B far-call trampolines.",
    "fighter-parity": "Sync the #ifdef __MWERKS__ shadow table with its host counterpart in fighter_swap / tech_tracker / character_lab.",
    "vs-readonly-hooks": "Keep mutating training-only slots NULL in kVsReadOnlyHooks (src/extra/module.cpp) so VS and sqReplay stay read-only.",
    "weak-local": "Mark header helper functions `static inline` or hoist static/float constants inside member functions to namespace-scope `static const`.",
    "mem2-ceiling": "Broadway MEM2 ends at 0x93600000 (0x93600000..0x93FFFFFF is Starlet IOP); use game::isRam / game::isRamSpan.",
    "pplus-addrs": "Reference the existing canonical constant in src/shared/pplus_addrs.h instead of duplicating raw RAM hex literals.",
    "ppc-broadway": "Avoid trapping/privileged Broadway opcodes, dynamic stack allocs, unaligned-8 stack frames, and unbarriered raw cache instructions.",
    "elf-sdata": "Keep -sdata 0 -sdata2 0 on all REL compilation units so relocatable modules never reference DOL SDA anchors.",
    "elf-reloc": "Use only standard PPC REL relocation types {1, 4, 5, 6, 10} supported by elf2rel and OSLinkFixed.",
    "elf-ctors": "Avoid non-trivial global C++ constructors in REL modules; initialize lazily inside attach().",
    "wii-source": "Pair ICInvalidateRange with DCFlushRange, use unsigned (u32)(now - start) for OSGetTick(), and invalidate kCharWriterTexCache after GX_TEXMAP0 loads.",
    "network-heap": "Route all Heaps::Network buffers through game::allocNetworkZero/allocNetworkReserve or extra::allocNet* so kCostumeReserve is preserved.",
    "slot2-exhaust": "Handle all four Slot-2 module families (LAB, SCEN, DRILLS, CHAR) explicitly in src/extra2/module.cpp and drill_practice_driver.h.",
    "speed-mask": "Pass a non-zero soKineticEnergy::AttributeMask bitmask (e.g. ATTRIBUTE_MASK_ALL or ATTRIBUTE_MASK_GROUND) to getSumSpeed(); 0 returns (0, 0).",
}


def check_pplus_addrs_hygiene(errors):
    """Fail if any source file outside src/shared/pplus_addrs.h introduces a raw
    Wii RAM address literal or duplicates a canonical constant."""
    addrs_path = os.path.join(ROOT, "src", "shared", "pplus_addrs.h")
    if not os.path.isfile(addrs_path):
        return 0, 0
    canonical = {}
    with open(addrs_path, encoding="utf-8", errors="ignore") as f:
        for line in f:
            m = re.search(r"\b(k[A-Za-z0-9_]+)\s*=\s*(0x(?:80|81|90|91|92|93)[0-9A-Fa-f]{6})[uUlL]*", line.split("//", 1)[0])
            if m:
                canonical[int(m.group(2), 16)] = m.group(1)

    pat = re.compile(r"\b(0x(?:80|81|90|91|92|93)[0-9A-Fa-f]{6})[uUlL]*\b")
    skip_files = {
        "src/shared/pplus_addrs.h",
        "src/shared/game/mem.h",
        "src/shared/game/code_probe.h",
        "src/shared/game/code_probe.cpp",
    }
    skip_tokens = (
        "Words", "Body", "Pattern", "kPat", "kFnvOffset", "Rgba", "Color", "kCol",
        "kOpenAll", "kOsdCustomSavedBit", "kLwz", "kLoadSaved",
        "kLockedCode", "kAttackHead", "kIfCloseWord0", "kAddrs[4]",
    )
    # Valid RAM range boundary constants and FNV-1a 32-bit offset basis (0x811C9DC5).
    bounds_vals = {0x80000000, 0x81000000, 0x817FFFFF, 0x81800000, 0x90000000, 0x93600000, 0x811C9DC5}

    raw_count = 0
    dup_count = 0
    src_root = os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(src_root):
        for fn in sorted(filenames):
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT).replace("\\", "/")
            if rel in skip_files:
                continue
            with open(full, encoding="utf-8", errors="ignore") as f:
                lines = list(f)
            idx = 0
            while idx < len(lines):
                lineno = idx + 1
                line = lines[idx]
                code, _, comment = line.partition("//")
                # Join multi-line `static Patch ... = { ... };` initializers so opcode columns stay masked.
                if "static Patch " in code and ";" not in code and idx + 1 < len(lines):
                    nxt_code, _, nxt_comment = lines[idx + 1].partition("//")
                    code = code.rstrip() + " " + nxt_code.strip()
                    comment = comment + " " + nxt_comment
                    idx += 1
                idx += 1
                if any(tok in code for tok in skip_tokens) or re.match(r"^\s*0x[0-9A-Fa-f]{8},", code):
                    continue
                # Skip standalone PPC instruction opcode words annotated with lwz/stw disassembly.
                if re.match(r"^\s*0x[0-9A-Fa-f]{8}[uUlL]*\s*$", code) and re.search(r"\b(?:lwz|stw)\b", comment):
                    continue
                # In Patch / Word tables, strip PPC opcode literals (non-address columns).
                scan_code = code
                if "static Patch " in scan_code:
                    m_p = re.search(r'\{\s*"[^"]*"\s*,\s*([^,]+)\s*,[^,]+,[^,]+,\s*([^,]+)', scan_code)
                    if m_p:
                        scan_code = m_p.group(1) + " " + m_p.group(2)
                elif re.match(r"^\s*\{\s*[^,]+\s*,\s*0x[0-9A-Fa-f]+\s*,\s*false\s*\}", scan_code):
                    m_s = re.match(r"^\s*\{\s*([^,]+)\s*,", scan_code)
                    if m_s:
                        scan_code = m_s.group(1)
                for m in pat.finditer(scan_code):
                    val = int(m.group(1), 16)
                    if val in bounds_vals:
                        continue
                    raw_count += 1
                    if val in canonical:
                        dup_count += 1
                        errors.append(f"pplus-addrs: {rel}:{lineno} duplicates {canonical[val]} ({m.group(1)})")
                    else:
                        errors.append(
                            f"pplus-addrs: {rel}:{lineno} uses raw Wii RAM literal {m.group(1)} "
                            f"(add a canonical constant in src/shared/pplus_addrs.h)"
                        )
    return raw_count, dup_count


def check_network_heap_guard(errors, src_root=None):
    """Ban raw unguarded Heaps::Network allocations outside centralized allocators
    and verify kCostumeReserve (0x110000) is enforced in both MAIN/MENU and EXTRA."""
    allowlist = {
        "src/shared/game/heap.cpp",
        "src/extra/net_alloc.cpp",
    }
    raw_alloc_re = re.compile(r"\b(?:gfMemoryPool|gfHeapManager)::alloc\s*\(([^;]+)\)")
    raw_get_re = re.compile(r"\bgfHeapManager::getHeap\s*\(\s*Heaps::Network\s*\)")
    temp_net_re = re.compile(r"\bkTempHeap\s*=\s*Heaps::Network\b")
    root_dir = src_root if src_root is not None else os.path.join(ROOT, "src")
    for dirpath, _, filenames in os.walk(root_dir):
        for fn in filenames:
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT if src_root is None else root_dir).replace("\\", "/")
            if src_root is None and rel in allowlist:
                continue
            with open(full, encoding="utf-8", errors="replace") as f:
                text = f.read()
            has_temp_net = bool(temp_net_re.search(text))
            for m in raw_alloc_re.finditer(text):
                arg = m.group(1)
                if "Heaps::Network" in arg or (has_temp_net and "kTempHeap" in arg):
                    lineno = text[:m.start()].count("\n") + 1
                    errors.append(
                        f"network-heap: {rel}:{lineno} performs raw Heaps::Network alloc outside "
                        f"game::allocNetworkZero/allocNetworkReserve/extra::allocNet*"
                    )
            for m in raw_get_re.finditer(text):
                line_start = text.rfind("\n", 0, m.start()) + 1
                line_end = text.find("\n", m.end())
                line = text[line_start:(len(text) if line_end < 0 else line_end)]
                if "==" in line and "alloc" not in line:
                    continue
                lineno = text[:m.start()].count("\n") + 1
                errors.append(
                    f"network-heap: {rel}:{lineno} fetches raw Heaps::Network pool outside "
                    f"game::allocNetworkZero/allocNetworkReserve/extra::allocNet*"
                )
            if fn.endswith(".cpp") and re.search(r"\b(?:allocNetworkZero|allocStockOrNetworkZero)\s*\(", text):
                if not re.search(r"\bfreeNetworkSlot\s*\(", text):
                    errors.append(
                        f"network-heap: {rel} calls allocNetworkZero/allocStockOrNetworkZero without "
                        f"freeNetworkSlot (slab pointers cannot be passed to raw free/gfHeapManager::free)"
                    )
    if src_root is not None:
        return
    heap_h = read_text("src/shared/game/heap.h")
    m_res = re.search(r"kCostumeReserve\s*=\s*(0x[0-9A-Fa-f]+|\d+)", heap_h)
    if not m_res or int(m_res.group(1), 0) < 0x110000:
        errors.append("network-heap: src/shared/game/heap.h missing kCostumeReserve >= 0x110000")
    heap_cpp = read_text("src/shared/game/heap.cpp")
    if "allocNetworkReserve" not in heap_cpp or "kCostumeReserve" not in heap_cpp:
        errors.append("network-heap: src/shared/game/heap.cpp must enforce kCostumeReserve via allocNetworkReserve")
    net_alloc = read_text("src/extra/net_alloc.cpp")
    if "kCostumeReserve" not in net_alloc:
        errors.append("network-heap: src/extra/net_alloc.cpp must enforce kCostumeReserve")


def check_slot2_ifdef_exhaustiveness(errors):
    """Verify all four Slot-2 module families (LAB, SCEN, DRILLS, CHAR) are handled
    in src/extra2/module.cpp dispatch chains and src/extra/drill_practice_driver.h."""
    mod_cpp = read_text("src/extra2/module.cpp")
    for macro in ("TM_MODULE_EXTRA_LAB", "TM_MODULE_EXTRA_SCEN", "TM_MODULE_EXTRA_DRILLS", "TM_MODULE_EXTRA_CHAR"):
        if macro not in mod_cpp:
            errors.append(f"slot2-exhaust: src/extra2/module.cpp missing {macro} configuration")
    m_cur = re.search(r"#define\s+TM_E2_HAS_CURATED\s+([^\n]+)", mod_cpp)
    if not m_cur or not all(tok in m_cur.group(1) for tok in ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR")):
        errors.append("slot2-exhaust: TM_E2_HAS_CURATED in src/extra2/module.cpp must include SCEN, DRILLS, and CHAR")

    # Multi-family dispatchers that must explicitly cover each active Slot-2 family.
    required_dispatch = (
        ("onPreRender", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR")),
        ("wantsRender2d", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("onRender2d", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("onFrame", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("onComboReset", ("TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("onDrillHook", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR")),
        ("onCpuStep", ("TM_E2_HAS_LAB", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "scenarioPresetsCpuStep")),
        ("onSwapOp", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("onQuery", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR")),
        ("attach", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
        ("detach", ("TM_E2_HAS_SCEN", "TM_E2_HAS_DRILLS", "TM_E2_HAS_CHAR", "TM_E2_HAS_LAB")),
    )
    for fn_name, required_tokens in required_dispatch:
        m_fn = re.search(rf"\b{fn_name}\s*\([^)]*\)\s*\{{", mod_cpp)
        if not m_fn:
            errors.append(f"slot2-exhaust: could not locate {fn_name}() in src/extra2/module.cpp")
            continue
        # Walk balanced braces to isolate function body.
        depth = 0
        pos = m_fn.end() - 1
        end = pos
        while pos < len(mod_cpp):
            ch = mod_cpp[pos]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    end = pos
                    break
            pos += 1
        body = mod_cpp[m_fn.start():end + 1]
        for flag in required_tokens:
            if flag not in body:
                errors.append(f"slot2-exhaust: src/extra2/module.cpp {fn_name}() does not handle {flag}")

    dp_h = read_text("src/extra/drill_practice_driver.h")
    m_standby = re.search(r"#if[^\n]*drillPracticeCpuInStandby|drillPracticeCpuInStandby\(\)", dp_h)
    if not m_standby or "TM_MODULE_EXTRA_CHAR" not in dp_h:
        errors.append("slot2-exhaust: src/extra/drill_practice_driver.h must explicitly handle TM_MODULE_EXTRA_CHAR")


def check_get_sum_speed_mask(errors, src_root=None):
    """Fail if any call passes an empty 0 / ATTRIBUTE_MASK_NONE mask to getSumSpeed()/getSumSpeed3f()."""
    root_dir = src_root if src_root is not None else os.path.join(ROOT, "src")
    re_bad = re.compile(
        r"\bgetSumSpeed(?:3f)?\s*\(\s*(?:"
        r"(?:[A-Za-z0-9_]+::)*AttributeFlag\s*\(\s*(?:0(?:[xX]0+)?[uUlL]*|(?:[A-Za-z0-9_]+::)*ATTRIBUTE_MASK_NONE)?\s*\)|"
        r"0(?:[xX]0+)?[uUlL]*|"
        r"(?:[A-Za-z0-9_]+::)*ATTRIBUTE_MASK_NONE"
        r")\s*\)"
    )
    re_block_comment = re.compile(r"/\*.*?\*/", re.S)
    for dirpath, _, filenames in os.walk(root_dir):
        for fn in sorted(filenames):
            if not fn.endswith((".h", ".hpp", ".cpp", ".inl")):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, ROOT if src_root is None else root_dir).replace("\\", "/")
            with open(full, encoding="utf-8", errors="ignore") as f:
                text = f.read()
            # Preserve line numbers when stripping block and line comments.
            stripped = re_block_comment.sub(lambda m: "\n" * m.group(0).count("\n"), text)
            stripped = re.sub(r"//[^\n]*", "", stripped)
            for m in re_bad.finditer(stripped):
                lineno = stripped[:m.start()].count("\n") + 1
                errors.append(f"speed-mask: {rel}:{lineno} passes empty mask to getSumSpeed()")


def check_no_synthetic_counter_intangibility(errors):
    """Fail if CPU post-hitstun counter/escape dispatch injects synthetic intangibility."""
    path = os.path.join(ROOT, "src", "main", "cpu", "options_counters.hpp")
    if not os.path.isfile(path):
        return
    with open(path, encoding="utf-8", errors="ignore") as f:
        text = f.read()
    stripped = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    stripped = re.sub(r"//[^\n]*", "", stripped)
    for m in re.finditer(r"\b(?:setIntangibleBoth|setXluFrameGlobal)\s*\(", stripped):
        lineno = stripped[:m.start()].count("\n") + 1
        errors.append(
            f"counter-intang: src/main/cpu/options_counters.hpp:{lineno} injects synthetic intangibility on CPU escape/counter"
        )


def main():
    args = sys.argv[1:]
    report_addrs = "--report-addrs" in args
    require_elfs = "--require-elfs" in args
    build_dir = "build"
    for i, a in enumerate(args):
        if a == "--build-dir" and i + 1 < len(args):
            build_dir = args[i + 1]
    errors = []
    check_abi_sync(errors)
    check_menu_test_sync(errors)
    elfs = check_elf_stacks(errors, build_dir=build_dir, require_elfs=require_elfs)
    check_pragmas_and_rel24(errors, build_dir=build_dir, require_elfs=require_elfs)
    check_fighter_table_parity(errors)
    check_vs_readonly_hooks(errors)
    check_elf_weak_locals(errors, build_dir=build_dir, require_elfs=require_elfs)
    check_mem2_ceiling_regressions(errors)
    check_network_heap_guard(errors)
    check_slot2_ifdef_exhaustiveness(errors)
    check_get_sum_speed_mask(errors)
    check_no_synthetic_counter_intangibility(errors)
    broadway_elfs = check_ppc_broadway_elf_hygiene(errors, build_dir=build_dir, require_elfs=require_elfs)
    check_wii_source_hygiene(errors)
    raw_addrs, dup_addrs = check_pplus_addrs_hygiene(errors)
    if report_addrs:
        print(f"guardrails: INFO: {raw_addrs} raw RAM literal(s) outside pplus_addrs.h ({dup_addrs} duplicate canonical)")
    if errors:
        shown_hints = set()
        for e in errors:
            print(f"guardrails: FAIL: {e}")
            cat = e.split(":", 1)[0]
            if cat in GUARDRAIL_HINTS and cat not in shown_hints:
                shown_hints.add(cat)
                print(f"  hint ({cat}): {GUARDRAIL_HINTS[cat]}")
        return 1
    print(
        f"guardrails: PASS (ABI + menu-test sync ok, {elfs} ELF(s) <= stack ceiling, {broadway_elfs} Broadway PPC ELF(s) clean, "
        f"pragmas balanced, 0 ext REL24, fighter parity ok, VS hooks read-only, 0 weak-locals, "
        f"MEM2 ceiling ok, Slot-2 4-family ok, speed-mask ok, Wii source hygiene ok, 0 raw / 0 dup pplus_addrs)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
