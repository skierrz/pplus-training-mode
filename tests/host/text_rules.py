"""What each string literal in the mod's sources is: the knowledge behind the
PC test of whether every on-screen text fits (see text_scan.py, and
tests/host/tests/test_text_fit.cpp for what is checked in each place).

collect() goes through every literal text_scan found and gives each one of:

  an item      the text is drawn: where (the kind of place) and, for a
               printf-style text, with its longest values filled in;
  not drawn    a log line, a log line's reason, a file name, a scene name;
  walked       text of a table or drawing source compiled directly on PC
               (the lab menu, info display, ledgedash HUD, debug overlay,
               drill list, browser, recording bar, watermark);
  a problem    nothing here knows the literal, or a printf-style text has an
               argument whose longest value nothing here knows.
"""
import itertools
import os
import re
import sys

_SCRIPTS_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "scripts")
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)

from gen_codec import decode_huff_lzss
from text_scan import conversions, render, widest_number

# ---- the font and the menu's look (src/main/ui/style.h) -----------------------

CAP = 15.0  # style::kCapHeight: capitals at scale 1


def scale_for_cap(cap):
    return cap / CAP


def font_advances():
    """The advance of each character at scale 1 (tests/host/data/font_advances.h)."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "font_advances.h")
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    rows = re.search(r"kAdvance\[[^\]]*\] = \{(.*?)\};", text, re.S).group(1)
    numbers = [int(n) for n in re.findall(r"-?\d+", re.sub(r"//[^\n]*", "", rows))]
    return dict((chr(0x20 + i), n) for i, n in enumerate(numbers))


ADVANCE = font_advances()


def width(text):
    """How wide `text` is at scale 1, to pick the widest of many words."""
    return sum(ADVANCE.get(ch, 19) for ch in text)


def widest(words):
    """Of a long list of names only the widest is drawn by the test."""
    return lambda sources: [max(words(sources), key=width)]


# ---- literals that are never drawn --------------------------------------------

LOG_CALLS = {
    "TM_LOG", "OSReport",
    "section",
    "sameString", "game::sameString", "startsWith",
    "sceneIs", "game::sceneIs",
    "makePath", "start",
    "release", "cpu::release", "unsilence", "unregisterSlot", "cancel", "requestRestore", "restarted",
    "dumpTable", "notLoaded", "unload", "open", "close", "tell",
    "perf::announce",
}
LOG_CALLS_IN = {}

NOT_DRAWN_FILES = [
    (r"stub/", "the stub draws nothing"),
    (r".*/rel\.cpp$", "module entry"),
    (r"main/savestate/snapshot(_(bank|sound))?\.cpp$", "heap names and results for the log"),
    (r"main/savestate/trace\.cpp$", "log lines"),
    (r"main/record/start_state\.cpp$", "reasons for the log"),
    (r"main/cpu/driver\.cpp$", "reasons for the log"),
    (r"main/game/code_menu\.cpp$", "P+ Code Menu option label matched in RAM"),
    (r"main/game/tracker\.cpp$", "reasons for the log"),
    (r"main/game/match\.cpp$", "scene names"),
    (r"main/game/replay_takeover\.cpp$", "log strings only"),
    (r"shared/game/build_profile\.cpp$", "build kind names for the log"),
    (r"main/storage/format\.h$", "file names"),
    (r"menu/game/training\.cpp$", "reasons for the log; browser.cpp shows them, see browser"),
    (r"menu/game/training_validate\.h$", "reasons for the log; browser.cpp shows them, see browser"),
    (r"menu/game/select\.cpp$", "patch names and reasons for the log"),
    (r"extra/frame_data\.cpp$", None),
    (r"extra/move_framedata\.cpp$", "AnimCmd subaction name prefix matching"),
    (r"extra/tms_streamer\.cpp$", "FA file mode strings and log lines"),
    (r"shared/", "names for the log"),
    (r"extra/module\.cpp$", "describe() formats the frame-120 log line only"),
    (r"extra/di_display\.cpp$", "a text of the game it looks for"),
    (r"extra/stage_options\.cpp$", "stage module and bone names matched in RAM"),
    (r"extra/fighter_swap\.cpp$", "swap refusal reasons and Mini-CSS labels"),
    (r"extra/fighter_names\.cpp$", "fallback Fighter label only"),
    (r"extra/ui_assets\.cpp$", "BRRES texture and palette names matched in RAM"),
    (r"extra/theme_ini\.cpp$", "SD theme file paths and log lines"),
    (r"extra/theme_ini_core\.h$", "INI key names for custom SD themes"),
    (r"extra/net_alloc\.cpp$", "logging format wrapper"),
    (r"extra/fighter_tech_overlay\.cpp$", "telemetry log line only; 0 live HUD text drawn"),
    (r"extra/attack_editor(_core\.h|\.cpp)$", "headless [ATKDIFF] formatter and backend"),
    (r"extra/brep_player\.cpp$", "brep chunk tags, FA mode strings, and log lines"),
    (r"menu/autoplay\.h$", "SD file names and FA mode strings"),
    (r"main/module\.cpp$", "logging format wrapper"),
    (r"main/extra\.cpp$", "log strings and fallback refusal reasons"),
]

# Sources compiled directly into host_tests.exe (or tables walked directly by it).
WALKED_FILES = {
    "main/ui/menu.cpp",
    "main/ui/menu_draw.cpp",
    "main/ui/menu_theme_core.h",
    "main/ui/lab_menu.cpp",
    "main/ui/info_display.cpp",
    "main/ui/ledgedash_hud.cpp",
    "main/ui/debug_overlay.cpp",
    "main/ui/settings_modal.cpp",
    "main/ui/watermark.cpp",
    "main/ui/match_hud.cpp",
    "main/record/hud.cpp",
    "main/game/status_names.cpp",
    "main/storage/file_io.cpp",
    "extra/menu_summaries.cpp",
    "extra/pplus_tech_tracker_core.h",
    "extra/psa_opcodes.cpp",
    "extra/input_viewer.cpp",
    "menu/mode_select.cpp",
    "menu/menu_ui.cpp",
    "menu/quick_setup.cpp",
    "menu/names.cpp",
}

# ---- longest values ------------------------------------------------------------

NUMBERS = {
    ("lab_osd.cpp", "L-Cancel (%d%%)\nMissed"): ["100"],
    ("lab_osd.cpp", "L-Cancel (%d%%)\nFrame %d/7"): ["100", "7"],
    ("lab_osd.cpp", "DACUS\nFailed (+%df)"): ["11"],
    ("lab_osd.cpp", "%s\nRate: %d%%"): [None, "100"],
    ("lab_osd.cpp", "Wavedash f%d\nAngle %2.1f"): ["99", "90.0"],
    ("lab.cpp", "CPU Damage: %d%%"): ["999"],
    ("wall_info_core.h", "Can Walljump: CD %df"): ["99"],
    ("psa_inspector_core.h", "PSA P%d"): ["4"],
    ("psa_inspector_core.h", "FSM x%.2f"): ["99.99"],
    ("psa_inspector_core.h", "A:%03X S:%03X f%.1f"): ["FFF", "FFF", "999.9"],
    ("psa_inspector_core.h", "f%.1f"): ["999.9"],
    ("psa_inspector_core.h", "%02X:%02X"): ["FF", "FF"],
    ("char_drill_common_core.h", "%u (Best %u)"): ["99", "99"],
    ("char_drill_pkt2_core.h", "%+d Short"): ["+180"],
    ("char_drill_pkt2_core.h", "%+d Clean"): ["+14"],
    ("char_drill_pkt2_core.h", "%+d High"): ["+180"],
    ("char_drill_pkt2_core.h", "%+d Low"): ["-180"],
    ("char_drill_bomb_recovery_core.h", "%d%% (x%u)"): ["90", "16"],
    ("char_drill_ic_handoff_core.h", "Edge (%du)"): ["30"],
    ("char_drill_ic_handoff_core.h", "Center (%du)"): ["120"],
    ("char_drill_ic_handoff_core.h", "%u (%uf KO!)"): ["99", "48"],
    ("char_drill_ic_handoff_core.h", "%u (%uf Gap)"): ["99", "48"],
    ("char_drill_ic_handoff_core.h", "%u Regrabs"): ["99"],
    ("char_drill_yoshi_armor_core.h", "%s F%d Hit!"): ["Bair", "42"],
    ("char_drill_yoshi_armor_core.h", "%s F%d Miss"): ["Bair", "42"],
    ("char_drill_luigi_misfire_core.h", "%df (%u%%)"): ["99", "27"],
    ("char_drill_luigi_misfire_core.h", "Decoy (%u/7)"): ["6"],
    ("char_drill_luigi_misfire_core.h", "Missed (%u%%)"): ["27"],
    ("char_drill_spacie_shorten_core.h", "%s Hit!"): ["Short"],
    ("char_drill_spacie_shorten_core.h", "%s %d.%du"): ["Short", "87", "7"],
    ("char_drill_spacie_shorten_core.h", "%s %du"): ["Short", "999"],
    ("char_drill_tether_survival_core.h", "Pop (%uf)"): ["30"],
    ("char_drill_tether_survival_core.h", "Tether #%u"): ["2"],
    ("char_drill_bowser_armor_core.h", "%s f%d"): ["Fsmash", "30"],
    ("char_drill_bowser_armor_core.h", "%s %d"): ["Heavy", "200"],
    ("char_drill_bowser_armor_core.h", "Over %d KB"): ["200"],
    ("char_drill_bowser_armor_core.h", "vs %s"): ["Aerial"],
    ("char_drill_ganon_reflect_core.h", "f%d (3-20)"): ["20"],
    ("char_drill_gnw_core.h", "%u%% Cut"): ["60"],
    ("char_drill_gnw_core.h", "%u%% Brake"): ["60"],
    ("char_drill_gnw_core.h", "#%u Confirm"): ["9"],
    ("char_drill_gnw_core.h", "%df (%u Dot)"): ["34", "2"],
    ("char_drill_gnw_core.h", "%u Dot (%s)"): ["2", "Even"],
    ("char_drill_wall_recovery_core.h", "f%d (16-20)"): ["20"],
    ("char_drill_wall_recovery_core.h", "%u/180f"): ["180"],
    ("char_drill_wall_recovery_core.h", "Glide %uf"): ["50"],
    ("char_drill_ic_belay_core.h", "%du (%s)"): ["999", "Far"],
    ("char_drill_lucas_magnet_core.h", "Chain x%u!"): ["99"],
    ("char_drill_lucas_magnet_core.h", "%u Hits"): ["99"],
    ("char_drill_lucas_magnet_core.h", "f%u (DJC)"): ["12"],
    ("char_drill_lucas_magnet_core.h", "JC f%u"): ["12"],
    ("char_drill_pika_qac_core.h", "Cancel f%u / 7"): ["7"],
    ("char_drill_pika_qac_core.h", "%s"): ["Stage Cross-Up"],
    ("char_training.cpp", "x%u (%u/6)"): ["9", "6"],
    ("char_training.cpp", "Decay %u/6"): ["6"],
    ("char_training.cpp", "%u Hit +%d%%"): ["20", "180"],
    ("char_training.cpp", "%s (Full)"): ["Down"],
    ("char_training.cpp", "%s (%u%%)"): ["Down", "99"],
    ("char_training.cpp", "%+df Adv"): ["+30"],
    ("char_training.cpp", "Hold %df"): ["15"],
    ("drill_hud_core.h", "%+df"): ["+31"],
    ("drill_hud_core.h", "Frame %d/7"): ["7"],
    ("drill_hud_core.h", "%d clean"): ["20"],
    ("drill_hud_core.h", "%d"): ["99"],
    ("drill_hud_core.h", "GALINT +%df INVULN"): ["31"],
    ("drill_hud_core.h", "GRAB %d/5 (NO INVULN)"): ["9"],
    ("drill_hud_core.h", "GALINT %df (VULN)"): ["-24"],
    ("drill_hud_core.h", "WAVELAND f%d"): ["99"],
    ("drill_hud_core.h", "WAVEDASH f%d"): ["99"],
    ("drill_hud_core.h", "PERFECT f1 %.1f"): ["90.0"],
    ("drill_hud_core.h", "WAVEDASH f%d %.1f"): ["10", "90.0"],
    ("drill_hud_core.h", "LATE +%df"): ["10"],
    ("drill_hud_core.h", "L-CANCEL f%d/7"): ["7"],
    ("drill_hud_core.h", "EARLY -%df"): ["30"],
    ("drill_hud_core.h", "INSTANT DJC f%d"): ["2"],
    ("drill_hud_core.h", "LOW DJC f%d"): ["6"],
    ("drill_hud_core.h", "LATE DJC f%d"): ["99"],
    ("drill_hud_core.h", "POWERSHIELD f%d"): ["3"],
    ("drill_hud_core.h", "PS REFLECT f%d"): ["3"],
    ("drill_hud_core.h", "EARLY PS %df"): ["-10"],
    ("drill_hud_core.h", "LATE PS +%df"): ["10"],
    ("drill_hud_core.h", "PS-DROP f%d"): ["5"],
    ("drill_hud.cpp", "%u (Best %u)"): ["99", "999"],
    ("drill_hud.cpp", "%u%% (%u/%u)"): ["100", "99", "99"],
    ("drill_hud.cpp", "%df Late"): ["11"],
    ("drill_hud.cpp", "%.1f deg"): ["90.0"],
    ("drill_hud.cpp", "Early -%df"): ["30"],
    ("drill_hud.cpp", "Late +%df"): ["10"],
    ("drill_hud.cpp", "+%df"): ["31"],
    ("drill_hud.cpp", "%df"): ["99"],
    ("drill_hud.cpp", "PS f%d"): ["3"],
    ("drill_hud.cpp", "%s"): ["HITLAG OK"],
    ("drill_hud.cpp", "%uf (+%u HL)"): ["20", "13"],
    ("drill_hud.cpp", "7f (+%u Early)"): ["13"],
    ("drill_hud.cpp", "DJC  f%d"): ["10"],
    ("drill_hud.cpp", "DJC f%d"): ["10"],
    ("drill_hud.cpp", "Act f%d"): ["10"],
    ("drill_hud.cpp", "%s  Act f%d"): [None, "10"],
    ("drill_hud.cpp", "Lockout (-%df)"): ["20"],
    ("drill_hud.cpp", "Locked! (%df)"): ["99"],
    ("drill_hud.cpp", "%u (Streak %u)"): ["99", "99"],
    ("drill_hud_core.h", "Act f%d"): ["30"],
    ("drill_hud_core.h", "%d Instant"): ["20"],
    ("drill_hud_core.h", "LOCKOUT -%df"): ["20"],
    ("frame_meter_core.h", "0x%02X"): ["FFFF"],
    ("frame_meter_core.h", "%s %uf"): [None, "999"],
    ("frame_meter.cpp", "+%df"): ["59"],
    ("frame_meter.cpp", "%df"): ["-59"],
    ("drill_hud.cpp", "%u"): ["999"],
    ("recording_file.cpp", "%s-%d%s"): [None, "99", None],
    ("replay_hud.cpp", "LEAD-IN %u.%us"): ["9", "9"],
    ("replay_hud.cpp", "Playback diverged at frame %u."): ["99999"],
    ("replay_hud.cpp", "%ux"): ["8"],
    ("replay_hud.cpp", "%u:%02u.%02u"): ["9", "59", "59"],
    ("replay_menu.cpp", "%u saved"): ["99"],
    ("replay_menu.cpp", "P%d %s"): ["4", "Zero Suit Samus"],
    ("replay_menu.cpp", "%d Active"): ["21"],
    ("replay_menu.cpp", "%d Rows"): ["8"],
    ("scenario_presets_draw.inl", "%df React"): ["99"],
    ("scenario_presets_draw.inl", "%df Early"): ["99"],
    ("scenario_presets_draw.inl", "%df Late"): ["99"],
    ("scenario_presets_draw.inl", "%u (Best %u)"): ["99", "999"],
    ("scenario_presets_draw.inl", "%u"): ["999"],
    ("scenario_presets.cpp", "Techchase: Platform %u"): ["4"],
    ("scenario_presets.cpp", "Spacing: %+d"): ["+12"],
    ("scenario_presets_core.inl", "%u / %u"): ["999", "999"],
    ("scenario_presets_core.inl", "%u"): ["999"],
    ("scenario_presets_core.inl", "Plat %u"): ["4"],
    ("scenario_presets_core.inl", "%uf Out"): ["999"],
    ("scenario_presets_core.inl", "%uf Held"): ["999"],
    ("scenario_presets_core.inl", "%u Hits"): ["999"],
    ("scenario_presets_core.inl", "%u.%uu"): ["99", "9"],
    ("scenario_presets_core.inl", "%u (Best %u)"): ["99", "999"],
    ("scenario_presets_core.inl", "Hit 1: %u/%u"): ["9", "19"],
    ("scenario_presets_core.inl", "0/%u"): ["19"],
    ("scenario_presets_core.inl", "%u/%u (Need %u)"): ["9", "19", "3"],
    ("scenario_presets_core.inl", "%u/%u  %u.%uu"): ["9", "19", "99", "9"],
    ("scenario_presets_core.inl", "Frame %u/20"): ["20"],
    ("scenario_presets_core.inl", "%u/20 No Wall"): ["20"],
    ("scenario_presets_core.inl", "Lockout: %u"): ["40"],
    ("scenario_presets_core.inl", "%uf Early"): ["40"],
    ("scenario_presets_core.inl", "%uf Late"): ["40"],
    ("scenario_presets_core.inl", "Drop f%u"): ["99"],
    ("scenario_presets_core.inl", "%uf Shield"): ["99"],
    ("scenario_presets_core.inl", "%du  P%u"): ["14", "3"],
    ("scenario_presets_core.inl", "%u / %uf"): ["99", "99"],
    ("scenario_presets_core.inl", "%u%%"): ["100"],
    ("scenario_presets_core.inl", "-%df Hitstun"): ["99"],
    ("scenario_presets_core.inl", "+%uf Late"): ["99"],
    ("scenario_presets_core.inl", "Over %u%%"): ["201"],
    ("scenario_presets_core.inl", "Under %u%%"): ["201"],
    ("scenario_presets_core.inl", "Punish +%uf"): ["45"],
    ("scenario_presets_core.inl", "Saved %uf Lag"): ["45"],
    ("scenario_presets.cpp", "Edge Distance: %d"): ["14"],
    ("char_drill_lucario_asc_core.h", "Late (+%df)"): ["15"],
    ("char_drill_lucario_asc_core.h", "Early (-%df)"): ["15"],
    ("techchase_defense_core.h", "%s +%uf"): ["Spotdodge", "12"],
    ("techchase_defense_core.h", "%u (Best %u)"): ["99", "999"],
    ("techchase_defense_core.h", "%u"): ["99"],
    ("study_tools.cpp", "%d of %d"): ["24", "24"],
    ("study_tools.cpp", "Total: %u %s (%u%% Pass) - %u:%02u"): ["999", "Reps", "100", "9", "59"],
    ("study_tools.cpp", "%u. %s"): ["4", None],
    ("study_tools.cpp", "Active - %u/%u Reps"): ["20", "20"],
    ("study_tools.cpp", "%s - %u/%u (%u%%)"): [None, "20", "20", "100"],
    ("study_tools.cpp", "Goal: %u Reps - %u:%02u"): ["20", "9", "59"],
    ("lab_aids.cpp", "%u/%u Cleared - %u %s (%u%% Pass)"): ["4", "4", "99", "Reps", "100"],
    ("lab_aids.cpp", "%u/%u"): ["20", "20"],
    ("lab_aids.cpp", "%u/%u %s"): ["4", "4", None],
    ("lab_aids.cpp", "%u:%02u"): ["9", "59"],
}


def status_names(sources):
    repo_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    names = None
    for src_path in (
        os.path.join(repo_root, "build", "gen", "status_names_data.inc"),
        os.path.join(repo_root, "src", "main", "game", "status_names.cpp"),
    ):
        if not os.path.isfile(src_path):
            continue
        text = open(src_path, "r", encoding="utf-8").read()
        m_comp = re.search(r"kNamesComp\[[^\]]*\]\s*=\s*\{([^}]+)\}", text)
        m_raw = re.search(r"kRawBytes\s*=\s*(\d+)", text)
        if m_comp and m_raw:
            comp = bytes(int(tok, 0) for tok in re.findall(r"0x[0-9A-Fa-f]+|\d+", m_comp.group(1)))
            raw = decode_huff_lzss(comp, int(m_raw.group(1))).decode("ascii")
            names = [n for n in raw.split("\0") if n]
            break
    if names is None:
        from gen_status_names import COMMON_STATUS_NAMES
        names = list(COMMON_STATUS_NAMES)
    names += [l.text for l in sources["main/game/status_names.cpp"].arrays.get("kSpecialNames", [])]
    return names + ["0xFFF"]


def array(path, name):
    return lambda sources: [l.text for l in sources[path].arrays[name] if l.text]


def file_results(sources):
    return [l.text for l in sources["main/storage/file_io.cpp"].arrays["kTexts"]] + ["?"]


def returned(path, func):
    return lambda sources: [l.text for l in sources[path].literals
                            if l.func == func and not l.calls and l.text]


def import_reasons(sources):
    return file_results(sources) + returned("main/storage/recording_file.cpp", "applyImport")(sources)


def fail_notice_reasons(sources):
    literals = [l.text for l in sources["main/storage/recording_file.cpp"].literals
                if l.name == "failNotice" and l.arg == 1 and l.text]
    return import_reasons(sources) + literals


RECORDING_FILE = "Bowser-Mewtwo-Lyl-1231-2359.tmr"
widest_status = widest(status_names)

WORDS = {
    ("lab_osd.cpp", "kFrom[t.b]"): array("main/lab_osd.cpp", "kFrom"),
    ("lab_osd.cpp", "kText[t.a]"): array("main/lab_osd.cpp", "kText"),
    ("lab_osd.cpp", "title"): lambda sources: [l.text for l in sources["main/lab_osd.cpp"].literals if l.name == "postTechFrame"],
    ("status_names.cpp", "name"): widest_status,
    ("savestate.cpp", "text"): lambda sources: [l.text for l in sources["main/savestate/savestate.cpp"].literals
                                                if l.name == "refusal"],
    ("recording_file.cpp", "storage::resultText(r)"): file_results,
    ("recording_file.cpp", "storage::resultText(s_job.result())"): file_results,
    ("recording_file.cpp", "storage::resultText(result)"): file_results,
    ("recording_file.cpp", "why"): import_reasons,
    ("recording_file.cpp", "msg"): fail_notice_reasons,
    ("snapshot_tms.cpp", "tmsResultMessageText(r)"): lambda sources: [
        l.text for l in sources["main/savestate/snapshot_tms.cpp"].literals if l.func == "tmsResultMessageText"
    ],
    ("study_tools.cpp", "storage::resultText(res)"): file_results,
    ("study_tools.cpp", "storage::resultText(wChk)"): file_results,
    ("study_tools.cpp", "studyShareErrText(ar)"): returned("extra/study_tools_core.h", "studyShareErrText"),
    ("study_tools.cpp", "why"): ["No importable settings", "Unsupported version", "Checksum mismatch"],
    ("study_tools.cpp", "studyShareErrText(r)"): returned("extra/study_tools_core.h", "studyShareErrText"),
    ("study_tools.cpp", "studyShareErrText(ir)"): returned("extra/study_tools_core.h", "studyShareErrText"),
    ("study_tools.cpp", "studyShareScopeName(net.shareScope)"): returned("extra/study_tools_core.h", "studyShareScopeName"),
    ("study_tools.cpp", "studyAtkRowLabel(net.cursor)"): array("extra/study_tools_core.h", "kLabels"),
    ("study_tools.cpp", "nm"): lambda _s: ["Rapid Jab Start"],
    ("study_tools.cpp", "confirmBtnLabel(net.ctrlType)"): ["A", "2"],
    ("study_tools.cpp", "reason"): ["SD buffer busy", "SD folder failed"],
    ("study_tools.cpp", "kPosNames[net.posPreset < 3u ? net.posPreset : 0u]"): array("extra/study_tools.cpp", "kPosNames"),
    ("study_tools.cpp", 'vicName != NULL ? vicName : "Fox"'): lambda _s: ["Zero Suit Samus"],
    ("study_tools.cpp", 'vicName != NULL ? vicName : "CPU"'): lambda _s: ["Zero Suit Samus"],
    ("study_tools.cpp", "net.p1Name"): lambda _s: ["Zero Suit Samus"],
    ("study_tools.cpp", "ac"): lambda _s: ["1-3, 28+"],
    ("study_tools_core.h", "confirmLbl"): ["A: Confirm", "2: Confirm"],
    ("recording_file.cpp", "s_name"): [RECORDING_FILE],
    ("recording_file.cpp", "name"): [RECORDING_FILE],
    ("settings_file.cpp", "storage::resultText(r)"): file_results,
    ("settings_file.cpp", "storage::resultText(s_job.result())"): file_results,
    ("settings_file.cpp", "resultText(r)"): file_results,
    ("settings_file.cpp", "resultText(s_job.result())"): file_results,
    ("pplus_tech_tracker.cpp", "ev.title"): ["Multishine x99", "Roy Sweetspot", "Cypher Cancel"],
    ("pplus_tech_tracker.cpp", "ev.detail"): ["f10 Perfect", "100% Carry", "Edge Cancel"],
    ("pplus_tech_tracker.cpp", "pg.title"): ["Pivot Grab", "Dash Grab"],
    ("pplus_tech_tracker.cpp", "pg.detail"): ["f4/4 Perfect", "Missed Pivot"],
    ("drill_hud.cpp", "lcInfo.token"): ["HITLAG OK", "f7/7", "-12f", "+12f", "MISS"],
    ("fighter_swap.cpp", "refuseNoticeText(code)"): returned("extra/fighter_swap.cpp", "refuseNoticeText"),
    ("adaptive_cpu.cpp", "adaptiveBiasLabel(v.biasAction)"): returned("extra/adaptive_cpu_core.h", "adaptiveBiasLabel"),
    ("adaptive_cpu.cpp", "adaptiveRpsLabel(v.dominantRps)"): returned("extra/adaptive_cpu_core.h", "adaptiveRpsLabel"),
    ("scenario_presets_core.inl", "nulIdxStr(kEgDists, cfg.edgeguardDist)"): ["Mid", "Deep", "High", "Rand"],
    ("scenario_presets_core.inl", "nulIdxStr(kEgDjs, cfg.edgeguardDj)"): ["DJ", "NoDJ", "Rnd"],
    ("scenario_presets_core.inl", "scenarioShortFighterName(st.liveCpuFtKind)"): ["Knuckles", "Squirtle", "Wario-M"],
    ("scenario_presets_core.inl", "plateStr(tokIdx)"): ["F-Sm", "D-Sm", "D-Tilt", "F-Tilt", "D-Air", "B-Air", "Rand"],
    ("scenario_presets.cpp", "pd->label"): ["Fox U-Throw -> U-Air", "Lucas D-Air -> U-Sm", "Fox Drill -> Shine"],
    ("drill_hud.cpp", "fcName"): ["Float Cancel", "Hover Cancel", "Dead Man's Float"],
    ("scenario_presets.cpp", "spStr(9 + nextSlot)"): ["Left", "Right", "Top"],
    ("char_drill_spacie_shorten_core.h", "spacieTierName(st.activeTargetTier)"): ["Short", "Mid", "Long", "Full"],
    ("auto_fade.cpp", "tierLbl"): ["Full Aids", "Reduced Aids", "Blind Flow"],
    ("study_tools.cpp", "scopeTxt"): ["Universal P+ Tech", "Character Tech"],
    ("study_tools.cpp", "techEncCategoryName(cur.category)"): ["Movement", "Defense", "Offense", "Recovery", "Items & Ledge"],
    ("study_tools.cpp", "sd.title"): ["Crouch Cancel Counter", "Out of Shield Counter", "Reverse Aerial Rush", "Ledgedash Invuln"],
    ("study_tools.cpp", "repWord"): ["Rep", "Reps"],
    ("techchase_defense_core.h", "techchaseDefGradeName(grade)"): ["Escaped (Clean)", "Escaped (Tight)", "Re-Grabbed", "Punished"],
    ("techchase_defense_core.h", "techchaseDefToolName(tool)"): ["Spotdodge", "Airdodge", "Shield", "Attack", "Roll", "Jump", "Dash"],
    ("techchase_defense_core.h", "techchaseDefOptionName(st.activeOption)"): ["Neutral Getup", "Getup Roll", "Getup Attack", "In-Place", "Roll Right"],
    ("lab_aids.cpp", "nextTitle"): ["Crouch Cancel Counter", "Out of Shield Counter", "Finish"],
    ("lab_aids.cpp", "repWord"): ["Rep", "Reps"],
    ("lab_aids.cpp", "cur->title != NULL ? cur->title : \"Warm-Up\""): ["Crouch Cancel Counter", "Out of Shield Counter", "Warm-Up"],
    ("item_spawn.cpp", "res.failNotice"): lambda sources: [
        l.text for l in sources["extra/item_spawn.cpp"].literals if l.func == "spawnItemForFighter" and l.text
    ],
    ("item_training.cpp", "res.failNotice"): lambda sources: [
        l.text for l in sources["extra/item_spawn.cpp"].literals if l.func == "spawnItemForFighter" and l.text
    ],
}


# ---- collecting -----------------------------------------------------------------

class Collector(object):
    def __init__(self, sources):
        self.sources = sources
        self.items = []
        self.problems = []
        self.done = set()

    def item(self, kind, lit, text, a=0.0, b=0.0, c=0.0, d=0.0, where=None):
        self.items.append({"kind": kind, "where": where or lit.where, "text": text, "n": (a, b, c, d)})

    def problem(self, where, text):
        self.problems.append((where, text))

    def take(self, lit):
        self.done.add(id(lit))

    def taken(self, lit):
        return id(lit) in self.done

    def words(self, lit, expr):
        src = self.sources[lit.file]
        base = os.path.basename(lit.file)
        index = lit.call.args.index(expr) if expr in lit.call.args else -1
        literal = [l for l in lit.call.literals if l is not lit and l.arg == index]
        for l in literal:
            self.take(l)
        found = [l.text for l in literal]
        known = WORDS.get((base, expr))
        if known is None and "resultText(" in expr and base in ("recording_file.cpp", "settings_file.cpp"):
            known = file_results
        if known is not None:
            return found + list(known(self.sources) if callable(known) else known)
        plain = re.sub(r'"(?:[^"\\]|\\.)*"', '""', expr).replace("::", "\0")
        parts = re.split(r"([?:])", plain)
        for k in range(0, len(parts), 2):
            if k + 1 < len(parts) and parts[k + 1] == "?":
                continue
            value = parts[k].strip().strip("()").strip()
            m = re.match(r"^(k\w+)\[", value)
            if value == '""':
                continue
            if m and m.group(1) in src.arrays:
                for l in src.arrays[m.group(1)]:
                    self.take(l)
                found += [l.text for l in src.arrays[m.group(1)]]
                continue
            self.problem(lit.where, 'no longest value is known for the %%s argument "%s" of "%s": add it to WORDS '
                         "in tests/host/text_rules.py" % (expr, lit.text.replace("\n", "\\n")))
            return None
        return found

    def expand(self, lit, fmt_arg, digits=3):
        base = os.path.basename(lit.file)
        convs = conversions(lit.text)
        if not convs:
            return [render(lit.text, [])]
        fixed = NUMBERS.get((base, lit.text)) or NUMBERS.get(("*", lit.text)) or [None] * len(convs)
        choices = []
        for k, m in enumerate(convs):
            if fixed[k] is not None:
                choices.append([fixed[k]])
            elif m.group("type") == "s":
                if fmt_arg + 1 + k >= len(lit.call.args):
                    self.problem(lit.where, 'the format "%s" has more conversions than arguments' % lit.text)
                    return []
                found = self.words(lit, lit.call.args[fmt_arg + 1 + k])
                if found is None:
                    return []
                choices.append(found or [""])
            else:
                choices.append([widest_number(m, digits)])
        total = 1
        for c in choices:
            total *= len(c)
        if total > 96:
            longest = [max(c, key=len) for c in choices]
            out = []
            for k, c in enumerate(choices):
                for word in c:
                    out.append(render(lit.text, longest[:k] + [word] + longest[k + 1:]))
            return sorted(set(out))
        return sorted(set(render(lit.text, list(v)) for v in itertools.product(*choices)))

    def buffer(self, lit, text, size, where=None):
        if size and len(text) + 1 > size:
            self.item("buffer", lit, text, float(size), where=where)


# ---- declarative rule engine ----------------------------------------------------

class Rule(object):
    """One declarative literal matcher -> emitter for FILE_RULES."""
    def __init__(self, match, kind=None, cap=None, weight=0, w=0.0, d=0.0, buf=0.0,
                 expand=None, emit=None, skip_empty=False):
        self.match = match
        self.kind = kind
        self.cap = cap
        self.weight = weight
        self.w = w
        self.d = d
        self.buf = buf
        self.expand = expand
        self.emit = emit
        self.skip_empty = skip_empty


def _box_rule(match, cap, x, buf=0.0, expand=None):
    return Rule(match, kind="box", cap=cap, w=x, buf=buf, expand=expand)


def _fit_rule(match, cap, w, weight=0, buf=0.0, expand=None):
    return Rule(match, kind="fit", cap=cap, weight=weight, w=w, buf=buf, expand=expand)


def _squeeze_rule(match, cap, w, weight=0, buf=0.0, expand=None):
    return Rule(match, kind="squeeze", cap=cap, weight=weight, w=w, buf=buf, expand=expand)


def _take_rule(match):
    return Rule(match)


def apply_rules(c, src, rules):
    counts = [0] * len(rules)
    for lit in src.literals:
        if c.taken(lit):
            continue
        for idx, r in enumerate(rules):
            if not r.match(lit):
                continue
            counts[idx] += 1
            if r.emit is not None:
                r.emit(c, lit)
            elif r.kind is not None:
                texts = c.expand(lit, r.expand) if r.expand is not None else [lit.text]
                for t in texts:
                    if r.skip_empty and not t:
                        continue
                    if r.kind == "box":
                        c.item("box", lit, t, scale_for_cap(r.cap), r.w, r.d)
                    elif r.cap is not None:
                        c.item(r.kind, lit, t, scale_for_cap(r.cap), r.weight, r.w, r.d)
                    else:
                        c.item(r.kind, lit, t)
                    if r.buf:
                        c.buffer(lit, t, r.buf)
            c.take(lit)
            break
    for idx, cnt in enumerate(counts):
        if cnt == 0:
            c.problem(src.file, "FILE_RULES[%r][%d] matched 0 literals (stale function/variable name or obsolete rule)"
                      % (src.file, idx))


def _emit_cpu_pool(c, lit):
    if lit.text == "%s (%d On)":
        for nm in ("Ground", "Air", "Shield"):
            t = "%s (53 On)" % nm
            c.item("menu-value", lit, t)
            c.buffer(lit, t, 20.0)
    elif lit.text != "%s":
        c.item("menu-value", lit, lit.text)
        c.buffer(lit, lit.text, 20.0)


def _emit_frame_meter_fmt(c, lit):
    if lit.func == "formatMoveFrameCard":
        c.item("squeeze", lit, "F-Tilt  Hit 255-255  XLU 255-255  IASA 255  Tot 255", scale_for_cap(8.0), 0, 260.0, 0.0)
        c.buffer(lit, "F-Tilt  Hit 255-255  XLU 255-255  IASA 255  Tot 255", 56.0)
    elif lit.text == "%s %uf":
        c.item("fit", lit, "JumpSq 999f", scale_for_cap(7.5), 0, 96.0, 0.0)
        c.buffer(lit, "JumpSq 999f", 20.0)
    else:
        for t in c.expand(lit, 2):
            c.item("fit", lit, t, scale_for_cap(7.5), 0, 72.0, 0.0)
            c.buffer(lit, t, 10.0)


FILE_RULES = {
    "extra/menu_descriptions.cpp": [
        Rule(lambda l: True, kind="lab-desc"),
    ],
    "extra/lab_tools.cpp": [
        Rule(lambda l: l.name == "record::showMessage", kind="bar-message"),
    ],
    "extra/fighter_swap_core.h": [
        Rule(lambda l: True, kind="menu-value"),
    ],
    "main/game/pad_inmatch.cpp": [
        _box_rule(lambda l: True, 8.0, 520.0),
    ],
    "shared/game/pad_map.h": [
        Rule(lambda l: "Training Menu" in l.text, kind="list-pending"),
        _take_rule(lambda l: True),
    ],
    "extra/hud_draw_lab.cpp": [
        Rule(lambda l: l.func == "cpuStatusLabel",
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(10.5), 0, 98.0, 0.0)
                                for part in l.text.split("\0") if part]),
    ],
    "extra/hud_draw_curated.cpp": [
        Rule(lambda l: l.func == "shortcutHintLabel",
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(8.5), 0, 420.0, 0.0)
                                for part in l.text.split("\0") if part]),
    ],
    "main/ui/wall_info_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 7.6, (236.0 - 16.0) * 0.86,
                      weight=1, buf=64.0, expand=2),
    ],
    "extra/adaptive_cpu_core.h": [
        _fit_rule(lambda l: l.func in ("adaptiveRpsLabel", "adaptiveBiasLabel"), 6.0, 127.0),
    ],
    "extra/adaptive_cpu.cpp": [
        _squeeze_rule(lambda l: l.func == "adaptiveCpuDraw" and l.name == "snprintf" and l.arg == 2,
                      8.5, 108.0, buf=28.0, expand=2),
    ],
    "extra/psa_inspector_core.h": [
        _fit_rule(lambda l: l.func == "psaThreadName", 6.0, 50.0),
        _fit_rule(lambda l: l.func == "psaFormatTitle" and l.name == "snprintf" and l.arg == 2, 6.5, 84.0, buf=16.0, expand=2),
        _fit_rule(lambda l: l.func == "psaFormatFsm" and l.name == "snprintf" and l.arg == 2, 6.5, 84.0, buf=20.0, expand=2),
        _fit_rule(lambda l: l.func == "psaFormatSubHeader" and l.name == "snprintf" and l.arg == 2, 5.5, 170.0, buf=40.0, expand=2),
        _fit_rule(lambda l: l.func in ("psaFormatFrame", "psaFormatWait") and l.name == "snprintf" and l.arg == 2,
                  6.0, 42.0, buf=12.0, expand=2),
        _fit_rule(lambda l: l.func == "psaFormatOpcode" and l.name == "snprintf" and l.arg == 2, 6.0, 36.0, buf=12.0, expand=2),
    ],
    "extra/psa_inspector.cpp": [
        _fit_rule(lambda l: l.name in ("drawShadowText", "drawShadowCapText"), 6.0, 170.0),
        _take_rule(lambda l: l.name == "snprintf" and l.arg == 2 and l.text == "%s:%s"),
    ],
    "extra/scenario_presets_core.inl": [
        _take_rule(lambda l: l.func in ("scenarioSetRow", "setRowS") and l.name == "snprintf" and l.arg == 2 and l.text == "%s"),
        _take_rule(lambda l: l.func in ("scenarioCanonicalCpuName", "scenarioShortFighterName", "sdiRoutineLabel", "sdiMatchupPresetAt")),
        Rule(lambda l: l.func == "scenarioRepeatTipText",
             emit=lambda c, l: [c.item("fit", l, part, scale_for_cap(8.5), 0, 420.0, 0.0)
                                for part in l.text.split("\0") if part]),
        Rule(lambda l: "kPlateStr" in l.stmt,
             emit=lambda c, l: [
                 c.item("squeeze", l,
                        render(part, [
                            (NUMBERS.get(("scenario_presets_core.inl", part)) or [None] * len(conversions(part)))[k]
                            or ("Mid" if m.group("type") == "s" else widest_number(m, 3))
                            for k, m in enumerate(conversions(part))
                        ]) if conversions(part) else part,
                        scale_for_cap(13.0), 0, 108.0, 24.0)
                 for part in l.text.split("\0") if part]),
        _squeeze_rule(lambda l: l.func in ("formatScenarioStatPlate", "formatStreakRow", "formatLtFailTiming")
                      and l.name == "snprintf" and l.arg == 2,
                      13.0, 108.0, buf=24.0, expand=2),
    ],
    "extra/scenario_presets_frame.inl": [
        _take_rule(lambda l: l.var in ("kPrimarySub", "kAltSub")),
    ],
    "extra/scenario_presets_draw.inl": [
        Rule(lambda l: l.func in ("spStr", "scen_detail::spStr") and "\0" in l.text,
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(13.0), 0, 108.0, 0.0)
                                for part in l.text.split("\0") if part]),
        _fit_rule(lambda l: l.func == "drawSlideOffTimingCue" and l.text == "NOW!", 15.0, 360.0),
        _fit_rule(lambda l: l.func == "drawSlideOffTimingCue" and l.text == "Ready...", 11.0, 360.0),
        _fit_rule(lambda l: l.func == "drawSlideOffTimingCue", 8.5, 360.0),
        _fit_rule(lambda l: l.func == "scenarioPresetsDraw" and ("pTxt" in l.stmt or "MOVE CPU:" in l.text or "MOVE PLAYER:" in l.text),
                  8.5, 420.0),
        _squeeze_rule(lambda l: l.func == "scenarioPresetsDraw" and l.name == "snprintf" and l.arg == 2,
                      13.0, 108.0, buf=24.0, expand=2),
        _squeeze_rule(lambda l: l.func == "scenarioPresetsDraw" and (not l.calls or l.name == "drawTimingBar"),
                      13.0, 108.0),
    ],
    "extra/techchase_defense_core.h": [
        _take_rule(lambda l: l.var == "kNames" and l.func in ("techchaseDefStyleName", "techchaseDefOptionName")),
        _squeeze_rule(lambda l: l.var == "kNames", 12.0, 108.0, buf=24.0),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 108.0, buf=24.0, expand=2),
        _squeeze_rule(lambda l: True, 8.5, 108.0, buf=20.0),
    ],
    "extra/threat_range_core.h": [
        Rule(lambda l: l.var == "kNames", kind="menu-value"),
    ],
    "extra/warmup_playlist_core.h": [
        _squeeze_rule(lambda l: l.var == "kNames", 10.5, 220.0, buf=24.0),
        _squeeze_rule(lambda l: l.var == "kPresets", 10.5, 222.0, buf=36.0),
        _squeeze_rule(lambda l: True, 10.5, 222.0, buf=36.0),
    ],
    "extra/tech_encyclopedia_core.h": [
        Rule(lambda l: "kCategoryNames" in l.stmt,
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(8.5), 0, 116.0, 0.0)
                                for part in l.text.split("\0") if part]),
        Rule(lambda l: "kStrings" in l.stmt,
             emit=lambda c, l: [
                 c.item("squeeze", l, part, scale_for_cap(10.5 if (idx % 4) == 0 else 11.5), 0,
                        202.0 if (idx % 4) == 0 else 268.0, 0.0)
                 if (idx % 4) in (0, 1)
                 else c.item("fit", l, part, scale_for_cap(9.5), 0, 268.0 * (3.0 if (idx % 4) == 2 else 4.0), 0.0)
                 for idx, part in enumerate(l.text.split("\0")) if part]),
    ],
    "extra/lab_aids.cpp": [
        _squeeze_rule(lambda l: l.func == "labAidsDraw2d" and l.name == "drawOutlinedCapCenter",
                      16.0, 360.0),
        _squeeze_rule(lambda l: l.func == "labAidsDraw2d" and l.name == "snprintf" and l.arg == 2
                      and "Cleared -" in l.text,
                      9.0, 340.0, buf=48.0, expand=2),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 8.5, 240.0, buf=48.0, expand=2),
        _squeeze_rule(lambda l: True, 8.5, 200.0),
    ],
    "extra/frame_meter_core.h": [
        _take_rule(lambda l: l.func == "frameMeterShortLabel" and l.text == "AttackAir"),
        Rule(lambda l: l.name == "snprintf" and l.arg == 2, emit=_emit_frame_meter_fmt),
        _fit_rule(lambda l: True, 7.5, 72.0),
    ],
    "extra/frame_meter.cpp": [
        _fit_rule(lambda l: True, 7.5, 120.0),
    ],
    "extra/replay_hud.cpp": [
        Rule(lambda l: "kReplayHudStr" in l.stmt or "\0" in l.text,
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(8.5), 0, 356.0, 0.0)
                                for part in l.text.split("\0") if part]),
        _squeeze_rule(lambda l: l.func == "drawDesyncDialog" and l.name == "snprintf" and l.arg == 2,
                      8.5, 284.0, buf=44.0, expand=2),
        _fit_rule(lambda l: l.func == "drawDesyncDialog", 10.0, 240.0),
        _fit_rule(lambda l: True, 8.0, 180.0),
    ],
    "extra/replay_menu.cpp": [
        Rule(lambda l: "kReplayDescs" in l.stmt or "\0" in l.text or l.func == "replayOptionDesc",
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(8.5), 0, 536.0, 0.0)
                                for part in l.text.split("\0") if part]),
        Rule(lambda l: l.var == "kReplayTabLabels",
             emit=lambda c, l: c.item("fit", l, l.text, scale_for_cap(11.0), 0, 120.0, 0.0)),
        Rule(lambda l: l.name == "TM_L", kind="menu-value"),
        Rule(lambda l: l.name in ("TM_ROW_CHOICE_P", "TM_FUNC", "TM_ROW") or l.func == "buildPages", kind="menu-row"),
        Rule(lambda l: l.func == "syncTakeOverTargets" and l.name == "snprintf" and l.arg == 2,
             kind="menu-value", buf=20.0, expand=2),
        Rule(lambda l: l.func == "syncScratchFromCore" and l.name == "snprintf" and l.arg == 2,
             kind="menu-value", buf=16.0, expand=2),
        _take_rule(lambda l: l.func == "replayMenuSubmenuSummary" and l.name == "snprintf" and l.arg == 2 and l.text == "%s"),
        Rule(lambda l: l.func == "replayMenuSubmenuSummary",
             kind="menu-value", buf=24.0, expand=2),
        _fit_rule(lambda l: True, 9.0, 140.0),
    ],
    "extra/curated_menu.cpp": [
        Rule(lambda l: l.name == "strcpy" and ("s_resetLabel" in l.first or "s_swapCpuLabel" in l.first),
             kind="menu-value", buf=12.0),
        _take_rule(lambda l: l.func == "syncSwapCpuLabel" and l.name == "snprintf" and l.arg == 2 and l.text == "%s"),
        Rule(lambda l: "kCurDescs" in l.stmt or "kCurStrings" in l.stmt or "\0" in l.text or l.func == "descForRowRef",
             emit=lambda c, l: [c.item("squeeze", l, part, scale_for_cap(8.5), 0, 536.0, 0.0)
                                for part in l.text.split("\0") if part]),
        Rule(lambda l: l.name == "TM_L", kind="menu-value"),
        Rule(lambda l: l.name in ("TM_ROW_CHOICE_P", "TM_FUNC", "TM_ROW") or l.var == "kRailUtils"
             or l.func == "buildSynthOption", kind="menu-row"),
    ],
    "extra/break_targets.cpp": [
        _take_rule(lambda l: l.text.startswith("/stage/")),
        _fit_rule(lambda l: l.func == "drawBttResultsOverlay" and l.name == "snprintf" and l.arg == 2, 9.0, 180.0,
                  buf=32.0, expand=2),
        _fit_rule(lambda l: l.func == "drawBttResultsOverlay", 9.0, 360.0),
        _fit_rule(lambda l: l.name == "snprintf" and l.arg == 2, 9.0, 180.0, buf=36.0, expand=2),
        _fit_rule(lambda l: l.name != "storage::notice", 9.0, 180.0),
    ],
    "extra/combo_lab.cpp": [
        _fit_rule(lambda l: l.func == "comboLabDraw2d", 8.0, 48.0, buf=10.0),
    ],
    "extra/input_timing_bar.cpp": [
        _fit_rule(lambda l: l.func == "inputTimingBarDraw2d", 9.0, 260.0, buf=36.0),
    ],
    "extra/study_tools_core.h": [
        _squeeze_rule(lambda l: l.func in ("studyRefVictim", "studyShareScopeName", "studyBlastZoneShort",
                                           "studyAtkRowLabel", "studyShareErrText", "studyFriendlyMoveName"),
                      10.5, 220.0),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 10.5, 220.0, buf=48.0),
        _squeeze_rule(lambda l: True, 10.5, 220.0),
    ],
    "extra/study_tools.cpp": [
        _take_rule(lambda l: l.name in ("write", "read", "fileSize", "strncmp")
                   or (l.func == "refreshLiveContext" and l.name == "copyNameSafe")),
        _squeeze_rule(lambda l: l.name == "drawModalFrame", 13.0, 280.0),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2
                      and ("atkStatus" in l.first or "shareStatus" in l.first or "shareKeypadMsg" in l.first),
                      9.0, 528.0, buf=56.0, expand=2),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 10.5, 260.0, buf=48.0, expand=2),
        _squeeze_rule(lambda l: l.name != "storage::notice", 10.5, 360.0),
    ],
    "extra/lcancel_hitlag_adapter.h": [
        _fit_rule(lambda l: True, 9.0, 140.0, buf=12.0),
    ],
    "extra/fighter_tech_eval.h": [
        Rule(lambda l: l.var == "kFteStr" or "\0" in l.text,
             emit=lambda c, l: [
                 (c.item("osd", l, part), c.buffer(l, part, 24.0))
                 for part in l.text.split("\0") if part.strip()]),
    ],
    "extra/fighter_tech_overlay_core.h": [
        Rule(lambda l: l.var == "kTechOverlayDescs" or "\0" in l.text,
             emit=lambda c, l: [
                 c.item("squeeze", l, part, scale_for_cap(8.0), 0, 500.0, 0.0)
                 for part in l.text.split("\0") if part.strip()]),
    ],
    "extra/char_drill_common_core.h": [
        _take_rule(lambda l: l.text == ""),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        Rule(lambda l: l.var == "kTable",
             emit=lambda c, l: c.item("squeeze", l, l.text, scale_for_cap(14.0), 1, 210.0, 0.0)),
    ],
    "extra/char_drill_pkt2_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_bomb_recovery_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_ic_handoff_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_yoshi_armor_core.h": [
        _take_rule(lambda l: l.func == "yoshiAerialLabel"),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_lucario_asc_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=24.0, expand=2),
    ],
    "extra/char_drill_luigi_misfire_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_spacie_shorten_core.h": [
        _take_rule(lambda l: l.func == "spacieTierName"),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_tether_survival_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_bowser_armor_core.h": [
        _take_rule(lambda l: l.func in ("bowserArmorModeLabel", "bowserMoveShortName", "bowserCpuAttackLabel")),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
        _squeeze_rule(lambda l: l.func == "bowserArmorFormatPanelB", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_ganon_reflect_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_gnw_core.h": [
        _take_rule(lambda l: l.func == "gnwJudgeFormatPanelB" and l.text in ("Odd", "Even")),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
        _squeeze_rule(lambda l: l.func == "gnwJudgeFormatPanelB" and l.text in ("Next", "React"), 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_wall_recovery_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_ic_belay_core.h": [
        _take_rule(lambda l: l.func == "icBelayFormatPanelB" and l.text in ("In", "Far")),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_lucas_magnet_core.h": [
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_drill_pika_qac_core.h": [
        _take_rule(lambda l: l.func == "pikaQacSetupName"),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
    ],
    "extra/char_training.cpp": [
        Rule(lambda l: l.func == "customCharDesc",
             emit=lambda c, l: c.item("squeeze", l, l.text, scale_for_cap(8.5), 0, 536.0, 0.0)),
        Rule(lambda l: l.var and l.var.startswith("kRows"),
             emit=lambda c, l: (
                 c.item("menu-row", l, l.text)
                 if len(l.text) <= 18 and " " not in l.text or l.text in (
                     "Spawn Depth", "Double Jump", "Start %", "Pikmin Mix", "CPU %", "CPU Defense",
                     "Target Zone", "Target Mode", "Aura Sphere", "Prime Odds", "Misfire Damage",
                     "Stage Zone", "CPU Mash & DI", "Start Holding", "Spawn Zone",
                     "CPU Attack", "Attack Delay", "Yoshi %", "Target Length", "CPU Ledge Hog",
                     "Bowser %", "Fire Timing", "Launch Power", "Bucket Fill", "Next Roll",
                     "Start Position", "Nana Split", "CPU DI", "Auto-Reset", "Drill", "Side",
                     "Distance", "Goal", "Position", "Maturity", "Spacing")
                 else c.item("squeeze", l, l.text, scale_for_cap(8.5), 0, 536.0, 0.0)
             )),
        Rule(lambda l: l.name == "TM_CD_SPEC",
             emit=lambda c, l: (
                 c.item("squeeze", l, l.text, scale_for_cap(11.0), 1, 104.0, 0.0) if l.arg == 0
                 else c.item("squeeze", l, l.text, scale_for_cap(14.0), 1, 210.0, 0.0) if l.arg == 1
                 else c.item("squeeze", l, l.text, scale_for_cap(12.0), 0, 102.0, 0.0) if l.arg == 2
                 else c.item("squeeze", l, l.text, scale_for_cap(10.5), 0, 404.0, 0.0)
             )),
        Rule(lambda l: l.var == "kCharDrillSpecs",
             emit=lambda c, l: (
                 c.item("squeeze", l, l.text, scale_for_cap(10.5), 0, 404.0, 0.0)
                 if len(l.text) > 22
                 else c.item("squeeze", l, l.text, scale_for_cap(14.0), 1, 210.0, 0.0)
             )),
        Rule(lambda l: l.func == "charFighterName",
             emit=lambda c, l: c.item("squeeze", l, l.text, scale_for_cap(13.0), 1, 184.0, 0.0)),
        Rule(lambda l: l.func == "charTrainingDrawPicker",
             emit=lambda c, l: c.item("squeeze", l, l.text, scale_for_cap(8.5), 0, 412.0, 0.0)),
        Rule(lambda l: l.func == "charTrainingDraw" and l.stmt.startswith("wMsg ="),
             emit=lambda c, l: c.item("squeeze", l, l.text, scale_for_cap(10.5), 0, 440.0, 0.0)),
        Rule(lambda l: l.var and l.var.startswith("k") and l.var.endswith("Labels"), kind="menu-value"),
        Rule(lambda l: l.name in ("setChoiceOpt", "setActionOpt"), kind="menu-row"),
        _take_rule(lambda l: l.var == "kAng"),
        _squeeze_rule(lambda l: l.name == "snprintf" and l.arg == 2, 12.0, 102.0, buf=32.0, expand=2),
        _squeeze_rule(lambda l: l.name == "charDrillPanelSetRow", 8.5, 102.0, buf=20.0),
        _squeeze_rule(lambda l: l.name != "storage::notice", 12.0, 102.0),
    ],
    "extra/slideoff_grab_eval.h": [
        Rule(lambda l: True, kind="osd", buf=24.0),
    ],
    "extra/pplus_tech_tracker.cpp": [
        Rule(lambda l: l.var == "kTechMenuNames" or "\0" in l.text,
             emit=lambda c, l: [c.item("menu-name", l, part) for part in l.text.split("\0") if part]),
        _take_rule(lambda l: l.func == "techTrackerHumanFighterLabel" and l.text == ""),
    ],
    "main/record/record.cpp": [
        Rule(lambda l: l.name == "message", kind="bar-message"),
    ],
    "main/record/record_menu.cpp": [
        Rule(lambda l: l.name == "message", kind="bar-message"),
        Rule(lambda l: l.name == "strcpy" and ("g_delete" in l.first or "g_resave" in l.first),
             kind="menu-value", buf=12.0),
        Rule(lambda l: l.name == "strcpy" and ("g_copySlot" in l.first or "g_trim" in l.first),
             kind="menu-value", buf=16.0),
        Rule(lambda l: l.name == "snprintf" and "g_trimLabel" in l.first and l.arg == 2,
             kind="menu-value", buf=16.0, expand=4),
        _take_rule(lambda l: l.func == "savePositions" and bool(re.search(r"why =$", l.stmt))),
    ],
    "main/savestate/savestate.cpp": [
        _take_rule(lambda l: l.name != "osd::post" and (l.name == "refusal" or l.func in ("blocked", "run"))),
        Rule(lambda l: l.func == "tmsResultMessage", kind="notice"),
    ],
    "main/savestate/snapshot_tms.cpp": [
        Rule(lambda l: l.func == "tmsResultMessageText", kind="notice"),
        _take_rule(lambda l: l.func == "tmsSlotOp" and l.name == "snprintf"),
    ],
    "main/lab.cpp": [
        Rule(lambda l: l.name == "strcpy" and "g_resetLabel" in l.first, kind="menu-value", buf=12.0),
        Rule(lambda l: (l.name == "strcpy" and "g_diPickLabel" in l.first) or "g_diPickLabel" in l.stmt,
             kind="menu-value", buf=16.0),
    ],
    "main/lab_menu_driver.cpp": [
        Rule(lambda l: (l.name == "strcpy" and "g_diPickLabel" in l.first) or "g_diPickLabel" in l.stmt or "lbl =" in l.stmt,
             kind="menu-value", buf=16.0),
    ],
    "main/lab_osd.cpp": [
        _take_rule(lambda l: l.var in ("kFrom", "kText") or l.name == "postTechFrame"),
    ],
    "main/cpu/options.cpp": [
        Rule(lambda l: l.name == "strcpy" and bool(re.match(r"g_\w+Label", l.first)),
             kind="menu-value", buf=12.0, skip_empty=True),
        _take_rule(lambda l: bool(re.search(r"char g_\w+Label\[\d+\] =$", l.stmt))),
    ],
    "main/ui/pages/cpu_options.cpp": [
        Rule(lambda l: l.name == "strcpy" and "s_poolConfirmLabels" in l.first,
             kind="menu-value", buf=12.0),
        Rule(lambda l: l.func in ("stripMarker", "revEnabled") or "s_revSlot1Label" in l.stmt,
             kind="menu-value", buf=28.0),
        Rule(lambda l: l.func == "poolPageActive" or "s_poolCatBuf" in l.stmt or "s_poolStatusLabel" in l.stmt,
             emit=_emit_cpu_pool),
    ],
    "main/storage/recording_file.cpp": [
        _take_rule(lambda l: l.func in ("fileName", "shortFighterTag", "shortStageTag", "applyImport")
                   or (l.name == "failNotice" and l.arg == 1)),
    ],
    "extra/item_spawn.cpp": [
        _take_rule(lambda l: l.func == "spawnItemForFighter"),
    ],
    "main/storage/settings_file.cpp": [
        _take_rule(lambda l: l.var in ("kNames", "kSpec")),
    ],
    "menu/bests_file.cpp": [
        _take_rule(lambda l: l.var in ("kNames", "kSpec")),
    ],
    "menu/replay_vault.cpp": [
        _take_rule(lambda l: l.var in ("kSettingsSpec", "kRoots") or l.func in (
            "scanDirFiles", "scanRoot", "scanSdReplays", "hydrateBrep", "hydrateBin", "loadTakeoverSetting",
            "toggleTakeover", "launchBinReplay", "launchBrepReplay", "findReplayWork", "endsWithCi")
            and l.name != "setNotice"),
        _squeeze_rule(lambda l: l.name == "setNotice" and l.arg == 0, 8.5, 504.0, buf=96.0),
        _squeeze_rule(lambda l: l.func == "formatMatchup", 12.0, 340.0, buf=56.0),
        _fit_rule(lambda l: l.func == "sourceLabel", 12.0, 140.0),
        _fit_rule(lambda l: l.func == "formatRecorded", 12.0, 180.0),
        _fit_rule(lambda l: l.func == "drawVaultRows", 12.0, 180.0),
        _fit_rule(lambda l: l.func == "drawStockStrip", 8.5, 160.0),
        _squeeze_rule(lambda l: l.func in ("drawDrawer", "drawDrawerDetail") and l.name == "snprintf" and l.arg == 2,
                      8.5, 504.0, buf=96.0),
        _squeeze_rule(lambda l: l.func in ("drawDrawer", "drawDrawerDetail"), 8.5, 504.0),
    ],
}


# ---- specialized handlers (pages, messages, browser, drill HUD) ----------------

def lab_page(c, src):
    base = os.path.basename(src.file)
    for lit in src.literals:
        if c.taken(lit):
            continue
        if lit.name.startswith("TM_") or lit.var:
            pass
        elif re.search(r"\.name = ", lit.stmt):
            c.item("menu-name", lit, lit.text)
        elif base == "general.cpp" and (lit.func == "refreshSavestateSlotLabel" or "s_saveSlotVal" in lit.stmt):
            t = "Slot 8 (Empty)" if "%d" in lit.text else lit.text
            c.item("menu-value", lit, t)
            c.buffer(lit, t, 20.0)
        elif base == "osd_menu.cpp" and (lit.func == "refreshSaveCustomLabel" or "s_saveCustomVal" in lit.stmt):
            t = "Custom 3 (Empty)" if "Empty" in lit.text else "Custom 3 (21)"
            c.item("menu-value", lit, t)
            c.buffer(lit, t, 24.0)
        elif base == "osd_menu.cpp" and lit.func == "fighterTechRowEnabled":
            t = "Fighter: Pluck & Whistle" if "%s" in lit.text else lit.text
            c.item("menu-name", lit, t)
            c.buffer(lit, t, 32.0)
        elif base == "controls.cpp" and lit.name == "strcpy" and "s_resetDataLabels" in lit.first:
            c.item("menu-value", lit, lit.text)
            c.buffer(lit, lit.text, 12.0)
        elif base == "info_display.cpp" and lit.func == "infoValueLabel":
            pass
        else:
            continue
        c.take(lit)


def messages(c, src):
    for lit in src.literals:
        if c.taken(lit):
            continue
        if lit.name == "osd::post" and lit.arg == 3:
            for t in c.expand(lit, 3, digits=2):
                c.item("osd", lit, t)
        elif lit.name in ("notice", "storage::notice") and lit.arg == 1:
            for t in c.expand(lit, 1):
                c.item("notice", lit, t)
        else:
            continue
        c.take(lit)


def browser(c, src):
    size = float(src.buffers.get("s_messageText", 0))
    for lit in src.literals:
        if c.taken(lit):
            continue
        if lit.name == "say" and lit.arg == 0:
            if "%s" in lit.text:
                detail = lit.call.args[1]
                given = [l.text for l in lit.call.literals if l.arg == 1]
                for l in lit.call.literals:
                    c.take(l)
                if given:
                    words = given
                elif "resultText" in detail:
                    words = file_results(c.sources)
                elif detail in ("why", "problem"):
                    words = returned("menu/game/training.cpp", "startMatch")(c.sources) + returned(
                        "menu/game/training.cpp", "checkStartPath")(c.sources) + returned(
                        "menu/game/training_validate.h", "validateMatchSetup")(c.sources)
                else:
                    words = [RECORDING_FILE]
                texts = [lit.text.replace("%s", w) for w in words]
            else:
                texts = [lit.text]
            for t in texts:
                c.item("browser-message", lit, t)
                c.buffer(lit, t, size)
        elif re.search(r"s_message =$", lit.stmt):
            c.item("browser-message", lit, lit.text)
        c.take(lit)


def drill_hud_core_h(c, src):
    def expand_part(part):
        convs = conversions(part)
        if not convs:
            return [render(part, [])]
        fixed = NUMBERS.get(("drill_hud_core.h", part)) or [None] * len(convs)
        vals = [fixed[k] if fixed[k] is not None else widest_number(m, 3) for k, m in enumerate(convs)]
        return [render(part, vals)]

    for lit in src.literals:
        if c.taken(lit):
            continue
        if lit.var == "kMsg" or "kMsg" in lit.stmt:
            parts = lit.text.split("\0")
            for idx, part in enumerate(parts):
                if idx < 40 or idx >= 59:
                    for t in expand_part(part):
                        c.item("squeeze", lit, t, scale_for_cap(8.0), 0, 168.0, 0.0)
                        c.buffer(lit, t, 28.0)
                elif idx < 51:
                    c.item("fit", lit, part, scale_for_cap(8.5), 0, 146.0, 0.0)
                else:
                    c.item("fit", lit, part, scale_for_cap(10.0), 0, 185.0, 0.0)
        elif lit.func == "drillHudTitle":
            for part in lit.text.split("\0"):
                c.item("fit", lit, part, scale_for_cap(8.5), 0, 146.0, 0.0)
        elif lit.func == "drillHighlightLabel":
            for part in lit.text.split("\0"):
                c.item("fit", lit, part, scale_for_cap(10.0), 0, 185.0, 0.0)
        elif lit.func == "drillHudFormatHighlight":
            texts = c.expand(lit, 2) if (lit.name == "snprintf" and lit.arg == 2) else [
                t for part in lit.text.split("\0") for t in expand_part(part)]
            for t in texts:
                c.item("fit", lit, t, scale_for_cap(10.0), 0, 144.0, 0.0)
                c.buffer(lit, t, 24.0)
        elif lit.func in ("drillHudInit", "drillHudStep", "drillHudPoll"):
            if not (lit.name == "snprintf" and lit.arg == 2):
                for part in lit.text.split("\0"):
                    for t in expand_part(part):
                        c.item("squeeze", lit, t, scale_for_cap(8.0), 0, 168.0, 0.0)
                        c.buffer(lit, t, 28.0)
        else:
            continue
        c.take(lit)


def drill_hud_cpp(c, src):
    for lit in src.literals:
        if c.taken(lit):
            continue
        if lit.var in ("kPromptLabels", "kPromptGlyphs") or "kPromptLabels" in lit.stmt or "kPromptGlyphs" in lit.stmt:
            for part in lit.text.split("\0"):
                c.item("fit", lit, part, scale_for_cap(9.5), 0, 110.0, 0.0)
        elif lit.func == "formatPanelBFeedback":
            if lit.name == "strncmp":
                c.take(lit)
                continue
            if lit.var == "kMap" or "kMap" in lit.stmt or "\0" in lit.text:
                for part in lit.text.split("\0")[1::2]:
                    if part:
                        c.item("squeeze", lit, part, scale_for_cap(13.0), 0, 108.0, 0.0)
            elif lit.name == "snprintf" and lit.arg == 2:
                for t in c.expand(lit, 2):
                    c.item("squeeze", lit, t, scale_for_cap(13.0), 0, 108.0, 0.0)
                    c.buffer(lit, t, 28.0)
            else:
                c.item("squeeze", lit, lit.text, scale_for_cap(13.0), 0, 108.0, 0.0)
        elif lit.func in ("drawLiveHud", "formatAngleDeg", "liveStr"):
            if lit.var == "kLegLbls" or "kLegLbls" in lit.stmt or "\0" in lit.text:
                # Indices 75..80 in kLiveStr are top-bar captions only (9px cap, 320px width).
                top_bar_only = {"Float Cancel", "Hover Cancel", "Dead Man's Float", "Dropped Float", "Missed L-Cancel"}
                for part in lit.text.split("\0"):
                    if part:
                        is_top = part in top_bar_only
                        c.item("squeeze", lit, part, scale_for_cap(9.0 if is_top else 13.0), 0,
                               320.0 if is_top else 108.0, 0.0)
            elif lit.name == "snprintf" and lit.arg == 2:
                is_cap = "caption" in lit.stmt
                is_lbl = "lbl2Buf" in lit.stmt
                cap = 9.0 if (is_cap or is_lbl) else 13.0
                room = 320.0 if is_cap else 108.0
                buf = 40.0 if is_cap else (20.0 if is_lbl else (28.0 if lit.text == "%s" else 24.0))
                for t in c.expand(lit, 2):
                    c.item("squeeze", lit, t, scale_for_cap(cap), 0, room, 0.0)
                    c.buffer(lit, t, buf)
            elif lit.name == "drawOutlinedCapCenter":
                c.item("squeeze", lit, lit.text, scale_for_cap(10.5), 0, 440.0, 0.0)
            else:
                c.item("squeeze", lit, lit.text, scale_for_cap(13.0), 0, 108.0, 0.0)
        else:
            continue
        c.take(lit)


CUSTOM_HANDLERS = {
    "menu/setup_browser.cpp": browser,
    "extra/drill_hud_core.h": drill_hud_core_h,
    "extra/drill_hud.cpp": drill_hud_cpp,
}


def collect(sources):
    c = Collector(sources)
    for table_name, table_keys in (("WALKED_FILES", WALKED_FILES), ("FILE_RULES", FILE_RULES),
                                   ("CUSTOM_HANDLERS", CUSTOM_HANDLERS)):
        for path in sorted(table_keys):
            if path not in sources:
                c.problem("tests/host/text_rules.py", "%s references missing source file %r" % (table_name, path))
    by_base = {}
    for rel, src in sources.items():
        base = os.path.basename(rel)
        bucket = by_base.setdefault(base, set())
        for lit in src.literals:
            bucket.add(lit.text)
            if "\0" in lit.text:
                for part in lit.text.split("\0"):
                    bucket.add(part)
    for base, fmt in NUMBERS:
        if base not in by_base or fmt not in by_base[base]:
            c.problem("tests/host/text_rules.py",
                      "NUMBERS[(%r, %r)] matches no literal in src/ (stale format entry)" % (base, fmt))
    for path in sorted(sources):
        src = sources[path]
        for lit in src.literals:
            if "TM_LOG" in lit.calls or lit.stmt.endswith("extern"):
                c.take(lit)
            elif any(n in LOG_CALLS or (path, n) in LOG_CALLS_IN for n in lit.calls):
                c.take(lit)
    for path in sorted(sources):
        src = sources[path]
        if path.startswith("main/ui/pages/"):
            lab_page(c, src)
        if path in WALKED_FILES:
            for lit in src.literals:
                c.take(lit)
        elif path in FILE_RULES:
            apply_rules(c, src, FILE_RULES[path])
        elif path in CUSTOM_HANDLERS:
            CUSTOM_HANDLERS[path](c, src)
        messages(c, src)
    for path in sorted(sources):
        for pattern, _ in NOT_DRAWN_FILES:
            if re.match(pattern, path):
                for lit in sources[path].literals:
                    c.take(lit)
    for path in sorted(sources):
        for lit in sources[path].literals:
            if not c.taken(lit):
                context = lit.name and ("argument %d of %s()" % (lit.arg, lit.name)) or (
                    lit.var and "in the table %s" % lit.var) or ("after `%s`" % lit.stmt[-40:])
                c.problem(lit.where, 'the text "%s" (%s) is not known to tests/host/text_rules.py: say there where '
                          "it is drawn, or that it is not" % (lit.text.replace("\n", "\\n")[:60], context))
    return c.items, c.problems


def read_sources(root):
    from text_scan import scan
    sources = {}
    for folder, _, names in os.walk(root):
        for name in sorted(names):
            if name.endswith((".cpp", ".h", ".inl")):
                path = os.path.join(folder, name)
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                with open(path, "r", encoding="utf-8") as f:
                    sources[rel] = scan(rel, f.read())
    return sources


def quoted(text):
    out = []
    for ch in text:
        if ch == "\n":
            out.append("\\n")
        elif ch in '"\\':
            out.append("\\" + ch)
        elif 32 <= ord(ch) < 127:
            out.append(ch)
        else:
            out.append('\\%03o' % ord(ch))
    return '"' + "".join(out) + '"'


def table(root):
    items, problems = collect(read_sources(root))
    seen = set()
    lines = ["// Written by tests/host/build.py from the mod's sources (tests/host/text_rules.py).",
             '#include "host/text_items.h"', "", "namespace host {", "namespace text {",
             "    extern const Item kItems[] = {"]
    for item in items:
        if "\0" in item["text"]:
            problems.append((item["where"], 'the text "%s" holds a NUL: a rule in tests/host/text_rules.py took more '
                             "than one text" % item["text"].replace("\0", "\\0")[:60]))
            continue
        key = (item["kind"], item["text"], item["n"], item["where"].split(":")[0])
        if key in seen:
            continue
        seen.add(key)
        lines.append("        {%s, %s, %s, {%s}}," % (quoted(item["kind"]), quoted(item["where"]), quoted(item["text"]),
                                                    ", ".join("%rf" % float(v) for v in item["n"])))
    for where, text in problems:
        lines.append("        {\"problem\", %s, %s, {0.0f, 0.0f, 0.0f, 0.0f}}," % (quoted(where), quoted(text)))
    lines += ["        {NULL, NULL, NULL, {0.0f, 0.0f, 0.0f, 0.0f}}", "    };", "}", "}", ""]
    return "\n".join(lines), items, problems


if __name__ == "__main__":
    root = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "src")
    _, items, problems = table(root)
    print("%d items, %d problems" % (len(items), len(problems)))
    for where, text in problems:
        print("  %s: %s" % (where, text))
    sys.exit(1 if problems else 0)
