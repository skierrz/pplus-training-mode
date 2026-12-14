#!/usr/bin/env python3
"""Whole-program Wii PowerPC 32-bit call-graph stack depth analyzer.

Parses big-endian PowerPC 32-bit ELF binaries (built stub/main/menu/extra
modules or arbitrary --elf inputs) using pure Python stdlib:
  - Reads .symtab, .strtab, .text, and .rela.text (or .rel.text).
  - Computes per-function local stack frame size from `stwu r1, -N(r1)`
    (0x9421xxxx) and flags dynamic stack allocation `stwux r1, ...`
    (opcode 31, xo 183).
  - Builds intra-module directed call graphs from direct `bl` (LK=1),
    tail-call `b` (LK=0 targeting another function or self entry), and
    branch relocations (`R_PPC_REL24` type 10, `R_PPC_ADDR24` type 2, and
    type 6 on opcode-18 branches). Records indirect call sites (`bctrl`
    0x4E800421, `blrl` 0x4E800021, `bctr` 0x4E800420).
  - Builds explicit cross-module call chains across stub, main, menu, and
    extra using `build/main/exports.lst`, decoded `ExtraHooks` / `s_hooks`
    dispatch tables, and known stub/main callback dispatch edges.
  - Detects recursion/cycles cleanly via DFS 3-coloring and Tarjan SCCs,
    computes deepest cumulative call chains per module and cross-module
    from runtime entry points, and enforces configurable ceilings with
    --check.
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys

sys.dont_write_bytecode = True

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ELF constants (32-bit big-endian PowerPC).
ELF_MAGIC = b"\x7fELF"
ELFCLASS32 = 1
ELFDATA2MSB = 2
EM_PPC = 20

SHT_SYMTAB = 2
SHT_STRTAB = 3
SHT_RELA = 4
SHT_REL = 9

STT_NOTYPE = 0
STT_OBJECT = 1
STT_FUNC = 2
STT_SECTION = 3

STB_LOCAL = 0
STB_GLOBAL = 1
STB_WEAK = 2

SHN_UNDEF = 0
SHN_LORESERVE = 0xFF00

# PPC32 relocation types.
R_PPC_ADDR32 = 1
R_PPC_ADDR24 = 2
R_PPC_ADDR16_LO = 4
R_PPC_ADDR16_HI = 5
R_PPC_ADDR16_HA = 6
R_PPC_REL24 = 10

# PPC32 indirect branch/call instruction encodings.
INSN_BCTRL = 0x4E800421
INSN_BLRL = 0x4E800021
INSN_BCTR = 0x4E800420
INSN_LWZ_R1_0_R1 = 0x80210000

DEFAULT_MODULES = (
    ("stub", "stub/TrainingModeStub.elf"),
    ("main", "main/TrainingModeMain.elf"),
    ("menu", "menu/TrainingModeMenu.elf"),
    ("extra", "extra/TrainingModeExtra.elf"),
    ("extra_replay", "extra_replay/TrainingModeExtraReplay.elf"),
    ("extra_lab", "extra_lab/TrainingModeExtraLab.elf"),
    ("extra_scen", "extra_scen/TrainingModeExtraScen.elf"),
    ("extra_drills", "extra_drills/TrainingModeExtraDrills.elf"),
    ("extra_char", "extra_char/TrainingModeExtraChar.elf"),
)

# Per-function ceilings match tests/host/check_guardrails.py.
DEFAULT_FUNC_LIMITS = {
    "stub": 512,
    "menu": 768,
    "main": 1024,
    "extra": 1024,
    "extra_replay": 1024,
    "extra_lab": 1024,
    "extra_scen": 1024,
    "extra_drills": 1024,
    "extra_char": 1024,
    "default": 1024,
}

# Intra-module cumulative stack ceilings (bytes).
DEFAULT_CUM_LIMITS = {
    "stub": 1024,
    "menu": 2048,
    "main": 3072,
    "extra": 3072,
    "extra_replay": 3072,
    "extra_lab": 3072,
    "extra_scen": 3072,
    "extra_drills": 3072,
    "extra_char": 3072,
    "default": 3072,
}

# Cross-module cumulative stack ceiling (bytes).
DEFAULT_CROSS_LIMIT = 4096

# Max per-iteration stack frame sum across any recursive cycle (bytes).
DEFAULT_CYCLE_FRAME_LIMIT = 512

# Audited bounded recursion cycles permitted in default built modules.
# Any cycle outside this allowlist fails `--check` on default builds so
# accidental infinite recursion (e.g. detach self-calls) is caught at build time.
ALLOWED_CYCLES = frozenset({
    ("main", ("tm::cpu::Brain::counter", "tm::cpu::Brain::enterCounter",
              "tm::cpu::Brain::enterIdle", "tm::cpu::Brain::idle")),
    ("extra", ("tm::extra::conditional", "tm::extra::walk")),
    ("extra", ("tm::extra::walk",)),
    ("extra", ("tm::extra::scan",)),
})

# Known dispatch edges through function pointers in stub and main.
# Each tuple: (src_mod, src_sym, dst_mod, dst_sym, label).
KNOWN_DISPATCH_EDGES = (
    # Main internal callback wrapping (src/main/module.cpp, record.cpp, cpu.cpp).
    ("main", "onPadsOuter__Q22tm4mainFUlP11gfPadStatus",
     "main", "onPads__Q22tm6recordFUlP11gfPadStatus", "s_recordPads"),
    ("main", "onPads__Q22tm6recordFUlP11gfPadStatus",
     "main", "onPads__Q22tm4mainFUlP11gfPadStatus", "s_innerPads"),
    ("main", "onFighterInput__Q22tm6recordFPCQ32tm5iface12FighterInput",
     "main", "onFighterInput__Q22tm4mainFPCQ32tm5iface12FighterInput", "s_innerInput"),
    ("main", "onFighterInput__Q22tm4mainFPCQ32tm5iface12FighterInput",
     "main", "onFighterInput__Q22tm3cpuFPCQ32tm5iface12FighterInput", "s_cpuInput"),
    ("main", "onFighterInputReplay__Q22tm4mainFPCQ32tm5iface12FighterInput",
     "main", "onFighterInput__Q22tm3cpuFPCQ32tm5iface12FighterInput", "s_cpuInput"),
    # Stub -> Main / Menu callbacks (src/stub/render_hook.cpp, pad_hooks.cpp, input_hook.cpp).
    ("stub", "tmRenderHookBody",
     "main", "onRender__Q22tm4mainFUl", "callbacks.render"),
    ("stub", "tmRenderHookBody",
     "menu", "onRender__Q22tm4menuFUl", "callbacks.render"),
    ("stub", "dispatchPads__Q22tm4stubFUlP11gfPadStatus",
     "main", "onPadsOuter__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "dispatchPads__Q22tm4stubFUlP11gfPadStatus",
     "main", "onPadsReadOnly__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "dispatchPads__Q22tm4stubFUlP11gfPadStatus",
     "main", "onPadsReplay__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "dispatchPads__Q22tm4stubFUlP11gfPadStatus",
     "menu", "onPads__Q32tm4menu10modeSelectFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "tmPadsBody",
     "main", "onPadsOuter__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "tmPadsBody",
     "main", "onPadsReadOnly__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "tmPadsBody",
     "main", "onPadsReplay__Q22tm4mainFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "tmPadsBody",
     "menu", "onPads__Q32tm4menu10modeSelectFUlP11gfPadStatus", "callbacks.pads"),
    ("stub", "tmPadsFighterBody",
     "main", "onFighterPad__Q22tm3labFUlP11gfPadStatus", "callbacks.fighterPad"),
    ("stub", "tmFighterInputBody",
     "main", "onFighterInput__Q22tm6recordFPCQ32tm5iface12FighterInput", "callbacks.fighterInput"),
    ("stub", "tmFighterInputBody",
     "main", "onFighterInputReplay__Q22tm4mainFPCQ32tm5iface12FighterInput", "callbacks.fighterInput"),
    ("stub", "cursorEntry__Q22tm4stubFv",
     "main", "onFighterFixCamera__Q22tm4mainFPv", "callbacks.fighterFixCamera"),
    ("stub", "tmFighterFixCameraBody",
     "main", "onFighterFixCamera__Q22tm4mainFPv", "callbacks.fighterFixCamera"),
    # Stub loader -> ModuleInfo::attach / detach (src/stub/loader.cpp).
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "main", "attach__Q22tm4mainFPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra", "attach__Q22tm5extraFPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra_replay", "attach__Q22tm12extra_replayFPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra_lab", "attach__Q22tm6extra2FPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra_scen", "attach__Q22tm6extra2FPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra_drills", "attach__Q22tm6extra2FPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "extra_char", "attach__Q22tm6extra2FPQ32tm5iface9Interface", "module.attach"),
    ("stub", "onSceneStart__Q22tm6loaderFv",
     "menu", "attach__Q22tm4menuFPQ32tm5iface9Interface", "module.attach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "main", "detach__Q22tm4mainFv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra", "detach__Q22tm5extraFv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra_replay", "detach__Q22tm12extra_replayFv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra_lab", "detach__Q22tm6extra2Fv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra_scen", "detach__Q22tm6extra2Fv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra_drills", "detach__Q22tm6extra2Fv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "extra_char", "detach__Q22tm6extra2Fv", "module.detach"),
    ("stub", "unload__Q22tm6loaderFPCc",
     "menu", "detach__Q22tm4menuFv", "module.detach"),
    # Extra -> ExtraReplay bridge dispatch (src/extra/module.cpp -> src/extra_replay/module.cpp).
    ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
     "extra_replay", "onRenderPre__Q22tm12extra_replayFRCQ32tm4game10MatchState", "extra_replay.onRenderPre"),
    ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
     "extra_replay", "wantsRender2d__Q22tm12extra_replayFRCQ32tm4game10MatchState", "extra_replay.wantsRender2d"),
    ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
     "extra_replay", "onRender2d__Q22tm12extra_replayFRCQ32tm4game10MatchState", "extra_replay.onRender2d"),
    ("extra", "onFrame__Q22tm5extraFv",
     "extra_replay", "onFrame__Q22tm12extra_replayFv", "extra_replay.onFrame"),
    ("extra", "onReplayStepPads__Q22tm5extraFUlP11gfPadStatusRCQ32tm4game10MatchState",
     "extra_replay", "replayStepPads__Q22tm4gameFUlP11gfPadStatusRCQ32tm4game10MatchState", "extra_replay.stepPads"),
    ("extra", "onBackendHook__Q22tm5extraFUlUlPCv",
     "extra_replay", "onBackendOp__Q22tm12extra_replayFUlUlPCv", "extra_replay.backendOp"),
    # Extra -> Training Slot-2 bridge dispatch (extra_lab / extra_scen / extra_drills / extra_char).
    *[e for m in ("extra_lab", "extra_scen", "extra_drills", "extra_char") for e in (
        ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
         m, "onPreRender__Q22tm6extra2FRCQ32tm4game10MatchState", f"{m}.onPreRender"),
        ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
         m, "wantsRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebb", f"{m}.wantsRender2d"),
        ("extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState",
         m, "onRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebbUl", f"{m}.onRender2d"),
        ("extra", "onFrame__Q22tm5extraFv",
         m, "onFrame__Q22tm6extra2Fv", f"{m}.onFrame"),
        ("extra", "onComboReset__Q22tm5extraFv",
         m, "onComboReset__Q22tm6extra2Fv", f"{m}.onComboReset"),
        ("extra", "onTimingAndPracticeDraw__Q22tm5extraFRCQ32tm4game10MatchState",
         m, "onTimingAndPracticeDraw__Q22tm6extra2FRCQ32tm4game10MatchState", f"{m}.onTimingAndPracticeDraw"),
        ("extra", "onDrillHook__Q22tm5extraFUlP11gfPadStatus",
         m, "onDrillHook__Q22tm6extra2FUlP11gfPadStatus", f"{m}.onDrillHook"),
        ("extra", "onCpuStep__Q22tm5extraFRCQ32tm3cpu5OwnerRCQ32tm3cpu4ViewP7FighterRQ32tm3cpu5FrameUl",
         m, "onCpuStep__Q22tm6extra2FRCQ32tm3cpu5OwnerRCQ32tm3cpu4ViewP7FighterRQ32tm3cpu5FrameUl", f"{m}.onCpuStep"),
        ("extra", "onSavedView__Q22tm5extraFRQ32tm4main8Settings",
         m, "onSavedView__Q22tm6extra2FRQ32tm4main8Settings", f"{m}.onSavedView"),
        ("extra", "onDrawPageOverlay__Q22tm5extraFUcb",
         m, "fighterSwapDrawPageOverlay__Q22tm5extraFUcb", f"{m}.drawPageOverlay"),
        ("extra", "onBackendHook__Q22tm5extraFUlUlPCv",
         m, "fighterSwapGrid__Q22tm5extraFUlPCQ32tm4main7MenuPad", f"{m}.fighterSwapGrid"),
        ("extra", "extra2SwapOp__Q22tm5extraFUlPCvPCv",
         m, "onSwapOp__Q22tm6extra2FUlPCvPCv", f"{m}.onSwapOp"),
        ("extra", "extra2CpuInStandby__Q22tm5extraFv",
         m, "onQuery__Q22tm6extra2FUlPCv", f"{m}.onQuery"),
        ("extra", "extra2BreakTargetsActive__Q22tm5extraFv",
         m, "onQuery__Q22tm6extra2FUlPCv", f"{m}.onQuery"),
        ("extra", "extra2DrillHudActiveId__Q22tm5extraFv",
         m, "onQuery__Q22tm6extra2FUlPCv", f"{m}.onQuery"),
        ("extra", "extra2ScenarioWantsDraw__Q22tm5extraFRCQ32tm4game10MatchState",
         m, "onQuery__Q22tm6extra2FUlPCv", f"{m}.onQuery"),
        ("extra", "extra2ScenarioPlateRows__Q22tm5extraFRCQ32tm4game10MatchState",
         m, "onQuery__Q22tm6extra2FUlPCv", f"{m}.onQuery"),
        ("main", "extraComboDraw__Q22tm4mainFRCQ32tm4game10MatchState",
         m, "comboLabDraw__Q22tm5extraFRCQ32tm4game10MatchState", "trainHooks.comboDraw"),
        ("main", "extraSubmenuSummary__Q22tm4mainFUcPcUl",
         m, "menuSubmenuSummary__Q22tm5extraFUcPcUl", "trainHooks.submenuSummary"),
        ("main", "extraFighterTechName__Q22tm4mainFv",
         m, "techTrackerHumanFighterLabel__Q22tm5extraFv", "trainHooks.fighterTechName"),
        ("main", "extraCredits__Q22tm4mainFUlPCQ32tm4main7MenuPad",
         m, "onCreditsModal__Q22tm6extra2FUlPCQ32tm4main7MenuPad", "trainHooks.creditsHook"),
        ("main", "extraLabMenuStep__Q22tm4mainFib",
         m, "stepMenuHook__Q32tm3lab6detailFib", "trainHooks.labMenuStep"),
    )],
    # Mode-family-specific Main -> Slot-2 hooks.
    ("main", "extraAlterRow__Q22tm4mainFv",
     "extra_lab", "alterRow__Q22tm5extraFv", "trainHooks.alterRow"),
    ("main", "extraAlterEdited__Q22tm4mainFv",
     "extra_lab", "alterEdited__Q22tm5extraFv", "trainHooks.alterEdited"),
    ("main", "extraCharacterLab__Q22tm4mainFv",
     "extra_lab", "characterLab__Q22tm5extraFi", "trainHooks.characterLab"),
    ("main", "extraOlimarAction__Q22tm4mainFUlUlUl",
     "extra_lab", "olimarLabAction__Q22tm5extraFUlUlUl", "trainHooks.olimarAction"),
    ("extra", "onBackendHook__Q22tm5extraFUlUlPCv",
     "extra_lab", "fighterKitsInputOp__Q22tm5extraFUli", "extra_lab.fighterKitsInputOp"),
    ("main", "extraScenarioCall__Q22tm4mainFi",
     "extra_lab", "onLabScenarioCall__Q22tm6extra2Fi", "trainHooks.scenarioCall"),
    ("main", "extraScenarioCall__Q22tm4mainFi",
     "extra_scen", "scenarioPresetsCall__Q22tm5extraFi", "trainHooks.scenarioCall"),
    ("main", "extraScenarioCall__Q22tm4mainFi",
     "extra_drills", "onDrillsScenarioCall__Q22tm6extra2Fi", "trainHooks.scenarioCall"),
    ("main", "extraScenarioCall__Q22tm4mainFi",
     "extra_char", "onLabScenarioCall__Q22tm6extra2Fi", "trainHooks.scenarioCall"),
)

# Runtime entry points reported in cross-module and per-module summaries.
# Tuple: (label, mod, symbol_name, entered_via_preserving_call).
KNOWN_ENTRY_POINTS = (
    ("tmRenderHookBody", "stub", "tmRenderHookBody", True),
    ("onSystemPads", "stub", "tmPadsSystemBody", True),
    ("onSystemPads", "stub", "tmPadsBody", True),
    ("onGamePads", "stub", "tmPadsGameBody", True),
    ("onGamePads", "stub", "tmPadsBody", True),
    ("onFighterPad", "stub", "tmPadsFighterBody", True),
    ("onFighterInput", "stub", "tmFighterInputBody", True),
    ("onFighterFixCamera", "stub", "tmFighterFixCameraBody", True),
    ("onFighterFixCamera", "main", "onFighterFixCamera__Q22tm4mainFPv", True),
    ("onSceneStart", "stub", "tmSceneStartBody", True),
    ("onSceneExit", "stub", "tmSceneExitBody", True),
    ("main::onRender", "main", "onRender__Q22tm4mainFUl", False),
    ("main::onPadsOuter", "main", "onPadsOuter__Q22tm4mainFUlP11gfPadStatus", False),
    ("main::onFighterInput", "main", "onFighterInput__Q22tm6recordFPCQ32tm5iface12FighterInput", False),
    ("main::attach", "main", "attach__Q22tm4mainFPQ32tm5iface9Interface", False),
    ("menu::onRender", "menu", "onRender__Q22tm4menuFUl", False),
    ("menu::onPads", "menu", "onPads__Q32tm4menu10modeSelectFUlP11gfPadStatus", False),
    ("extra::onRender", "extra", "onRender__Q22tm5extraFUlRCQ32tm4game10MatchState", False),
    ("extra::onFrame", "extra", "onFrame__Q22tm5extraFv", False),
    ("extra_replay::onRender2d", "extra_replay", "onRender2d__Q22tm12extra_replayFRCQ32tm4game10MatchState", False),
    ("extra_replay::onFrame", "extra_replay", "onFrame__Q22tm12extra_replayFv", False),
    ("extra_lab::onRender2d", "extra_lab", "onRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebbUl", False),
    ("extra_lab::onFrame", "extra_lab", "onFrame__Q22tm6extra2Fv", False),
    ("extra_scen::onRender2d", "extra_scen", "onRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebbUl", False),
    ("extra_scen::onFrame", "extra_scen", "onFrame__Q22tm6extra2Fv", False),
    ("extra_drills::onRender2d", "extra_drills", "onRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebbUl", False),
    ("extra_drills::onFrame", "extra_drills", "onFrame__Q22tm6extra2Fv", False),
    ("extra_char::onRender2d", "extra_char", "onRender2d__Q22tm6extra2FRCQ32tm4game10MatchStatebbUl", False),
    ("extra_char::onFrame", "extra_char", "onFrame__Q22tm6extra2Fv", False),
)


class ELFError(Exception):
    """Raised when an input file is not a valid 32-bit big-endian PPC ELF."""


def _s16(val):
    val &= 0xFFFF
    return val - 0x10000 if (val & 0x8000) else val


def _s26(word):
    raw = word & 0x03FFFFFC
    return raw - 0x04000000 if (raw & 0x02000000) else raw


def _cstr(data, offset):
    if offset < 0 or offset >= len(data):
        return ""
    end = data.find(b"\x00", offset)
    if end < 0:
        end = len(data)
    return data[offset:end].decode("ascii", "replace")


def demangle_mwcc(name):
    """Best-effort short readable form for MWCC C++ mangled function names."""
    if "__" not in name or name.startswith("__"):
        return name
    idx = name.find("__")
    base = name[:idx]
    rest = name[idx + 2:]
    if not rest:
        return name
    parts = []
    pos = 0
    if rest.startswith("Q") and len(rest) >= 2 and rest[1].isdigit():
        count = int(rest[1])
        pos = 2
        for _ in range(count):
            m = re.match(r"(\d+)", rest[pos:])
            if not m:
                return name
            n = int(m.group(1))
            pos += len(m.group(1))
            if pos + n > len(rest):
                return name
            seg = rest[pos:pos + n]
            if seg.startswith("@unnamed@"):
                seg = "(anon:" + seg[len("@unnamed@"):].rstrip("@") + ")"
            parts.append(seg)
            pos += n
    elif rest[0].isdigit():
        m = re.match(r"(\d+)", rest)
        if m:
            n = int(m.group(1))
            pos = len(m.group(1))
            if pos + n <= len(rest):
                parts.append(rest[pos:pos + n])
                pos += n
    if parts:
        return "::".join(parts) + "::" + base
    if rest.startswith("F") or rest.startswith("CF"):
        return base
    return name


def _is_save_rest_helper(name):
    return (
        name.startswith("_savegpr_")
        or name.startswith("_restgpr_")
        or name.startswith("_savefpr_")
        or name.startswith("_restfpr_")
    )


def parse_ppc_elf(path, module_name=None):
    """Parse a 32-bit big-endian PowerPC ELF into functions, frames, and edges."""
    with open(path, "rb") as f:
        data = f.read()

    if len(data) < 52 or data[:4] != ELF_MAGIC:
        raise ELFError(f"{path}: not an ELF file")
    if data[4] != ELFCLASS32 or data[5] != ELFDATA2MSB:
        raise ELFError(f"{path}: expected 32-bit big-endian ELF (got class={data[4]}, data={data[5]})")
    e_type, e_machine = struct.unpack_from(">HH", data, 16)
    if e_machine != EM_PPC:
        raise ELFError(f"{path}: expected EM_PPC (20), got machine={e_machine}")

    e_shoff = struct.unpack_from(">I", data, 32)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 46)
    if e_shoff == 0 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise ELFError(f"{path}: missing section header table")

    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        if off + 40 > len(data):
            raise ELFError(f"{path}: truncated section header {i}")
        sh = struct.unpack_from(">10I", data, off)
        sections.append(sh)

    shstr_off = sections[e_shstrndx][4]
    sec_by_name = {}
    sec_names = []
    for i, sh in enumerate(sections):
        nm = _cstr(data, shstr_off + sh[0])
        sec_names.append(nm)
        if nm and nm not in sec_by_name:
            sec_by_name[nm] = (i, sh)

    if ".text" not in sec_by_name:
        raise ELFError(f"{path}: missing .text section")
    text_idx, text_sh = sec_by_name[".text"]
    text_off, text_size = text_sh[4], text_sh[5]

    # Locate .symtab (prefer section with SHT_SYMTAB).
    symtab_entry = None
    for i, sh in enumerate(sections):
        if sh[1] == SHT_SYMTAB:
            symtab_entry = (i, sh)
            break
    if symtab_entry is None:
        raise ELFError(f"{path}: missing .symtab section")
    _, sym_sh = symtab_entry
    sym_off, sym_size, sym_link, sym_entsize = sym_sh[4], sym_sh[5], sym_sh[6], sym_sh[9]
    if sym_entsize < 16 or sym_link >= e_shnum:
        raise ELFError(f"{path}: malformed .symtab header")
    str_off = sections[sym_link][4]

    raw_syms = []
    for off in range(sym_off, sym_off + sym_size, sym_entsize):
        st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(">3I2BH", data, off)
        raw_syms.append({
            "name": _cstr(data, str_off + st_name),
            "value": st_value,
            "size": st_size,
            "bind": st_info >> 4,
            "type": st_info & 0xF,
            "other": st_other,
            "shndx": st_shndx,
        })

    # Parse relocation tables for .text and data sections (.rela.* and .rel.*).
    text_relocs = {}       # offset -> (rtype, sym_idx, addend, is_rela)
    section_relocs = {}    # target_shndx -> list of (r_offset, rtype, sym_idx, addend)
    for i, sh in enumerate(sections):
        sh_type = sh[1]
        if sh_type not in (SHT_RELA, SHT_REL):
            continue
        r_off_sec, r_size, r_info_sec, r_entsize = sh[4], sh[5], sh[7], sh[9]
        is_rela = (sh_type == SHT_RELA)
        step = r_entsize if r_entsize > 0 else (12 if is_rela else 8)
        recs = []
        for pos in range(r_off_sec, r_off_sec + r_size, step):
            if is_rela:
                r_offset, r_info, r_addend = struct.unpack_from(">IIi", data, pos)
            else:
                r_offset, r_info = struct.unpack_from(">II", data, pos)
                r_addend = 0
            rtype = r_info & 0xFF
            sym_idx = r_info >> 8
            recs.append((r_offset, rtype, sym_idx, r_addend))
            if r_info_sec == text_idx or sec_names[i] in (".rela.text", ".rel.text"):
                text_relocs[r_offset] = (rtype, sym_idx, r_addend, is_rela)
        section_relocs.setdefault(r_info_sec, []).extend(recs)

    # Discover functions in .text.
    func_candidates = {}  # addr -> list of sym dicts
    notype_candidates = {}
    for sym in raw_syms:
        if sym["shndx"] != text_idx or not sym["name"]:
            continue
        if sym["type"] == STT_FUNC:
            func_candidates.setdefault(sym["value"], []).append(sym)
        elif sym["type"] == STT_NOTYPE:
            notype_candidates.setdefault(sym["value"], []).append(sym)

    # Prefer STT_FUNC; include named STT_NOTYPE symbols that do not overlap STT_FUNC
    # (for example _savegpr/_restgpr helpers or assembly-only synthetic ELFs).
    selected = {}  # addr -> sym dict

    def pick_best(sym_list):
        # Prefer global/weak over local, larger explicit size, then lexical name.
        return sorted(
            sym_list,
            key=lambda s: (0 if s["bind"] in (STB_GLOBAL, STB_WEAK) else 1, -s["size"], s["name"]),
        )[0]

    for addr, slist in func_candidates.items():
        selected[addr] = pick_best(slist)

    # Build occupied ranges from explicit-size STT_FUNC symbols.
    occupied = []
    for addr, sym in selected.items():
        if sym["size"] > 0:
            occupied.append((addr, addr + sym["size"]))
    occupied.sort()

    def in_occupied(addr):
        for lo, hi in occupied:
            if lo <= addr < hi:
                return True
            if lo > addr:
                break
        return False

    for addr, slist in notype_candidates.items():
        if addr not in selected and not in_occupied(addr):
            selected[addr] = pick_best(slist)

    sorted_addrs = sorted(selected.keys())
    # Infer size when st_size == 0 (up to next symbol or end of .text).
    mod = module_name or os.path.splitext(os.path.basename(path))[0]
    functions = {}
    name_counts = {}
    for idx, addr in enumerate(sorted_addrs):
        sym = selected[addr]
        sz = sym["size"]
        if sz == 0:
            next_addr = sorted_addrs[idx + 1] if idx + 1 < len(sorted_addrs) else text_size
            sz = max(0, next_addr - addr)
        if addr + sz > text_size:
            sz = max(0, text_size - addr)
        name_counts[sym["name"]] = name_counts.get(sym["name"], 0) + 1
        functions[addr] = {
            "module": mod,
            "addr": addr,
            "size": sz,
            "name": sym["name"],
            "bind": sym["bind"],
            "sym_type": sym["type"],
            "local_frame": 0,
            "stwu_frames": [],
            "dynamic_stack_sites": [],
            "indirect_calls": [],
            "edges": [],         # list of dicts: {target_addr, kind, caller_live_frame, site}
            "external_calls": [],  # list of dicts: {symbol, kind, caller_live_frame, site}
        }

    # Build display names (disambiguate duplicate local static names with @0xADDR).
    name_to_addrs = {}
    for addr in sorted_addrs:
        fn = functions[addr]
        nm = fn["name"]
        name_to_addrs.setdefault(nm, []).append(addr)
        short = demangle_mwcc(nm)
        if name_counts[nm] > 1:
            fn["unique_name"] = f"{nm}@0x{addr:x}"
            fn["display_name"] = f"{short}@0x{addr:x}"
        else:
            fn["unique_name"] = nm
            fn["display_name"] = short

    def find_func_at(addr):
        i = bisect.bisect_right(sorted_addrs, addr) - 1
        if i >= 0:
            base = sorted_addrs[i]
            fn = functions[base]
            if base <= addr < base + fn["size"]:
                return base
        return None

    # Disassemble instructions in each function for stack frames, branches, and indirect calls.
    for addr in sorted_addrs:
        fn = functions[addr]
        end = addr + fn["size"]

        # Pass 1: find local stack allocations (stwu r1, -N(r1)) and dynamic stwux r1, ...
        for pc in range(addr, end - (fn["size"] % 4), 4):
            (w,) = struct.unpack_from(">I", data, text_off + pc)
            if (w & 0xFFFF0000) == 0x94210000:
                imm = _s16(w)
                if imm < 0:
                    alloc = -imm
                    fn["stwu_frames"].append({"offset": pc - addr, "bytes": alloc})
                    if alloc > fn["local_frame"]:
                        fn["local_frame"] = alloc
            # stwux rS, rA, rB: op=31, xo=183 (bits 21..30), Rc=0; flag when rS==1 or rA==1.
            if (w >> 26) == 31 and ((w >> 1) & 0x3FF) == 183:
                rs = (w >> 21) & 0x1F
                ra = (w >> 16) & 0x1F
                if rs == 1 or ra == 1:
                    fn["dynamic_stack_sites"].append({
                        "offset": pc - addr,
                        "pc": pc,
                        "word": f"0x{w:08x}",
                    })

        # Pass 2: record calls (direct, tail, relocation-based) and indirect call sites.
        local_frame = fn["local_frame"]
        seen_edges = {}      # (target_addr, kind) -> min/max caller_live_frame
        seen_ext = {}        # (sym_name, kind) -> caller_live_frame
        epilogue_restored_pcs = set()
        if local_frame > 0:
            for pc in range(addr, end - (fn["size"] % 4), 4):
                (w,) = struct.unpack_from(">I", data, text_off + pc)
                if ((w & 0xFFFF0000) == 0x38210000 and _s16(w) == local_frame) or w == INSN_LWZ_R1_0_R1:
                    epilogue_restored_pcs.add(pc)

        def tail_frame_is_restored(branch_pc):
            if local_frame == 0:
                return True
            # Check if an epilogue r1 restore occurred within the preceding 16 instructions.
            lo = max(addr, branch_pc - 64)
            for probe in range(branch_pc - 4, lo - 1, -4):
                if probe in epilogue_restored_pcs:
                    return True
            return False

        for pc in range(addr, end - (fn["size"] % 4), 4):
            (w,) = struct.unpack_from(">I", data, text_off + pc)
            op = w >> 26

            # Indirect calls.
            if w == INSN_BCTRL:
                fn["indirect_calls"].append({"offset": pc - addr, "pc": pc, "insn": "bctrl"})
                continue
            if w == INSN_BLRL:
                fn["indirect_calls"].append({"offset": pc - addr, "pc": pc, "insn": "blrl"})
                continue
            if w == INSN_BCTR:
                fn["indirect_calls"].append({"offset": pc - addr, "pc": pc, "insn": "bctr"})
                continue

            rel = text_relocs.get(pc)
            if rel is not None:
                rtype, sym_idx, r_addend, is_rela = rel
                # Treat R_PPC_REL24 (10), R_PPC_ADDR24 (2), and type 6 when on opcode-18
                # branches (defensive support alongside standard R_PPC_ADDR16_HA on lis).
                is_branch_reloc = (
                    rtype in (R_PPC_REL24, R_PPC_ADDR24)
                    or (rtype == R_PPC_ADDR16_HA and op == 18)
                )
                if is_branch_reloc and sym_idx < len(raw_syms):
                    sym = raw_syms[sym_idx]
                    lk = w & 1
                    kind = "bl" if lk else "tail_b"
                    if kind == "bl":
                        live = local_frame
                    else:
                        live = 0 if tail_frame_is_restored(pc) else local_frame

                    if sym["shndx"] == text_idx:
                        if is_rela:
                            target_pc = sym["value"] + r_addend
                        else:
                            # SHT_REL uses instruction displacement as implicit addend.
                            disp = _s26(w)
                            target_pc = sym["value"] + disp
                        target_fn = find_func_at(target_pc)
                        if target_fn is not None:
                            # Ignore intra-function non-link branches unless targeting function entry.
                            if target_fn != addr or lk == 1 or target_pc == addr:
                                key = (target_fn, kind)
                                if key not in seen_edges or live > seen_edges[key][0]:
                                    seen_edges[key] = (live, pc - addr)
                    elif sym["shndx"] == SHN_UNDEF and sym["name"]:
                        key = (sym["name"], kind)
                        if key not in seen_ext or live > seen_ext[key][0]:
                            seen_ext[key] = (live, pc - addr)
                continue

            # Direct PPC branch instructions (opcode 18: b / bl / ba / bla) without relocation.
            if op == 18:
                aa = (w >> 1) & 1
                lk = w & 1
                disp = _s26(w)
                target_pc = disp if aa else (pc + disp)
                target_fn = find_func_at(target_pc)
                if target_fn is None:
                    continue
                if lk == 1:
                    # Skip `bl .+4` PIC idiom inside the same function.
                    if target_fn == addr and target_pc == pc + 4:
                        continue
                    key = (target_fn, "bl")
                    if key not in seen_edges or local_frame > seen_edges[key][0]:
                        seen_edges[key] = (local_frame, pc - addr)
                else:
                    # Tail-call `b` to another function, or self tail-recursion to exact entry.
                    if target_fn != addr or (target_pc == addr and pc != addr):
                        live = 0 if tail_frame_is_restored(pc) else local_frame
                        key = (target_fn, "tail_b")
                        if key not in seen_edges or live > seen_edges[key][0]:
                            seen_edges[key] = (live, pc - addr)

        for (target_fn, kind), (live, site) in sorted(seen_edges.items()):
            fn["edges"].append({
                "target_addr": target_fn,
                "kind": kind,
                "caller_live_frame": live,
                "site": site,
            })
        for (sym_name, kind), (live, site) in sorted(seen_ext.items()):
            fn["external_calls"].append({
                "symbol": sym_name,
                "kind": kind,
                "caller_live_frame": live,
                "site": site,
            })

    return {
        "module": mod,
        "path": path,
        "data": data,
        "sections": sections,
        "sec_names": sec_names,
        "sec_by_name": sec_by_name,
        "text_idx": text_idx,
        "text_off": text_off,
        "text_size": text_size,
        "raw_syms": raw_syms,
        "text_relocs": text_relocs,
        "section_relocs": section_relocs,
        "functions": functions,
        "sorted_addrs": sorted_addrs,
        "name_to_addrs": name_to_addrs,
    }


def _compute_sccs_and_cycles(nodes, adj):
    """Run Tarjan's SCC algorithm and 3-color DFS cycle detection.

    `nodes`: sorted iterable of node IDs.
    `adj`: dict node_id -> sorted list of edge dicts with key "dst".
    Returns (sccs, scc_id_map, cyclic_nodes, cycles_list).
    """
    old_limit = sys.getrecursionlimit()
    needed = max(old_limit, len(nodes) * 4 + 1000)
    if needed > old_limit:
        sys.setrecursionlimit(needed)

    # 1. Tarjan's SCC (iterative to avoid recursion depth issues on large graphs).
    index_counter = 0
    indices = {}
    lowlink = {}
    on_stack = set()
    tarjan_stack = []
    sccs = []

    for start in nodes:
        if start in indices:
            continue
        call_stack = [(start, 0)]
        indices[start] = lowlink[start] = index_counter
        index_counter += 1
        tarjan_stack.append(start)
        on_stack.add(start)

        while call_stack:
            v, ei = call_stack[-1]
            nbrs = adj.get(v, ())
            if ei < len(nbrs):
                call_stack[-1] = (v, ei + 1)
                w = nbrs[ei]["dst"]
                if w not in indices:
                    indices[w] = lowlink[w] = index_counter
                    index_counter += 1
                    tarjan_stack.append(w)
                    on_stack.add(w)
                    call_stack.append((w, 0))
                elif w in on_stack:
                    if indices[w] < lowlink[v]:
                        lowlink[v] = indices[w]
            else:
                call_stack.pop()
                if call_stack:
                    parent = call_stack[-1][0]
                    if lowlink[v] < lowlink[parent]:
                        lowlink[parent] = lowlink[v]
                if lowlink[v] == indices[v]:
                    comp = []
                    while True:
                        w = tarjan_stack.pop()
                        on_stack.remove(w)
                        comp.append(w)
                        if w == v:
                            break
                    sccs.append(comp)

    scc_id = {}
    scc_sets = {}
    cyclic_nodes = set()
    for cid, comp in enumerate(sccs):
        cset = set(comp)
        scc_sets[cid] = cset
        for u in comp:
            scc_id[u] = cid
        if len(comp) > 1:
            cyclic_nodes.update(comp)
        elif len(comp) == 1:
            u = comp[0]
            if any(e["dst"] == u for e in adj.get(u, ())):
                cyclic_nodes.add(u)

    # 2. Explicit 3-color DFS (0=WHITE, 1=GRAY, 2=BLACK) for cycle member reporting.
    color = {}
    cycles = []
    seen_cycle_keys = set()

    for start in nodes:
        if color.get(start, 0) != 0:
            continue
        color[start] = 1
        path = [start]
        path_pos = {start: 0}
        dfs_stack = [(start, 0)]
        while dfs_stack:
            u, ei = dfs_stack[-1]
            nbrs = adj.get(u, ())
            if ei < len(nbrs):
                dfs_stack[-1] = (u, ei + 1)
                v = nbrs[ei]["dst"]
                c = color.get(v, 0)
                if c == 1:
                    cycle = path[path_pos[v]:] + [v]
                    # Canonicalize cycle key (rotate to min node) to avoid duplicate reports.
                    body = cycle[:-1]
                    min_i = min(range(len(body)), key=lambda i: body[i])
                    key = tuple(body[min_i:] + body[:min_i])
                    if key not in seen_cycle_keys:
                        seen_cycle_keys.add(key)
                        cycles.append(cycle)
                elif c == 0:
                    color[v] = 1
                    path_pos[v] = len(path)
                    path.append(v)
                    dfs_stack.append((v, 0))
            else:
                dfs_stack.pop()
                path.pop()
                del path_pos[u]
                color[u] = 2

    return sccs, scc_id, scc_sets, cyclic_nodes, cycles


def _solve_max_depths(nodes, frames, adj, scc_id, scc_sets, cyclic_nodes):
    """Compute exact maximum cumulative stack depth and call chain for every node.

    Uses exact memoization for DAG nodes and exact (node, active_scc_subset)
    memoization for small cyclic SCCs (<= 12 nodes), with bounded simple-path
    fallback for very large SCCs.
    """
    dag_memo = {}    # u -> (depth, chain_list)
    scc_memo = {}    # (u, frozenset_in_scc) -> (depth, chain_list)
    visiting = set()

    def solve(u):
        if u not in cyclic_nodes:
            cached = dag_memo.get(u)
            if cached is not None:
                return cached
        else:
            cset = scc_sets[scc_id[u]]
            if len(cset) <= 12:
                key = (u, frozenset(visiting & cset))
                cached = scc_memo.get(key)
                if cached is not None:
                    return cached

        visiting.add(u)
        own = frames[u]
        best_depth = own
        best_chain = [(u, own, "self")]

        for edge in adj.get(u, ()):
            v = edge["dst"]
            if v in visiting:
                continue
            sub_depth, sub_chain = solve(v)
            live = edge["caller_live_frame"]
            cand = live + sub_depth
            if cand > best_depth or (cand == best_depth and len(sub_chain) + 1 < len(best_chain)):
                best_depth = cand
                best_chain = [(u, live, edge["kind"])] + sub_chain

        visiting.remove(u)

        result = (best_depth, best_chain)
        if u not in cyclic_nodes:
            dag_memo[u] = result
        else:
            cset = scc_sets[scc_id[u]]
            if len(cset) <= 12:
                scc_memo[(u, frozenset(visiting & cset))] = result
        return result

    depths = {}
    for u in nodes:
        depths[u] = solve(u)
    return depths


def _format_chain(chain, node_meta):
    out = []
    for uid, live_bytes, edge_kind in chain:
        meta = node_meta[uid]
        out.append({
            "module": meta["module"],
            "symbol": meta["name"],
            "display_name": meta["display_name"],
            "addr": f"0x{meta['addr']:x}",
            "local_frame": meta["local_frame"],
            "live_frame": live_bytes,
            "edge_kind": edge_kind,
        })
    return out


def _select_distinct_top_chains(nodes, depths, top_n):
    """Select top-N deepest chains, skipping interior suffixes of already-selected deeper chains."""
    ranked = sorted(
        nodes,
        key=lambda u: (-depths[u][0], -len(depths[u][1]), u),
    )
    selected = []
    covered_interior = set()
    for u in ranked:
        if len(selected) >= top_n:
            break
        if u in covered_interior:
            continue
        depth, chain = depths[u]
        selected.append((u, depth, chain))
        for step_u, _, _ in chain[1:]:
            covered_interior.add(step_u)
    return selected


def analyze_module_graph(mod_info, top_n=10):
    """Analyze intra-module stack frames, cycles, indirect calls, and deepest chains."""
    mod = mod_info["module"]
    funcs = mod_info["functions"]
    nodes = [(mod, addr) for addr in mod_info["sorted_addrs"]]
    frames = {}
    adj = {}
    node_meta = {}

    for addr in mod_info["sorted_addrs"]:
        uid = (mod, addr)
        fn = funcs[addr]
        frames[uid] = fn["local_frame"]
        node_meta[uid] = fn
        adj[uid] = [
            {
                "dst": (mod, e["target_addr"]),
                "kind": e["kind"],
                "caller_live_frame": e["caller_live_frame"],
            }
            for e in fn["edges"]
            if e["target_addr"] in funcs
        ]

    sccs, scc_id, scc_sets, cyclic_nodes, cycles = _compute_sccs_and_cycles(nodes, adj)
    depths = _solve_max_depths(nodes, frames, adj, scc_id, scc_sets, cyclic_nodes)

    max_local_func = None
    max_local_bytes = 0
    stwux_funcs = []
    indirect_counts = {"bctrl": 0, "blrl": 0, "bctr": 0}
    indirect_funcs = []

    for addr in mod_info["sorted_addrs"]:
        fn = funcs[addr]
        if fn["local_frame"] > max_local_bytes or (
            max_local_func is None and fn["local_frame"] == 0
        ):
            max_local_bytes = fn["local_frame"]
            max_local_func = fn
        if fn["dynamic_stack_sites"]:
            stwux_funcs.append({
                "symbol": fn["name"],
                "display_name": fn["display_name"],
                "addr": f"0x{fn['addr']:x}",
                "sites": fn["dynamic_stack_sites"],
            })
        if fn["indirect_calls"]:
            for site in fn["indirect_calls"]:
                indirect_counts[site["insn"]] = indirect_counts.get(site["insn"], 0) + 1
            indirect_funcs.append({
                "symbol": fn["name"],
                "display_name": fn["display_name"],
                "addr": f"0x{fn['addr']:x}",
                "count": len(fn["indirect_calls"]),
                "sites": fn["indirect_calls"],
            })

    top_local = sorted(
        (funcs[a] for a in mod_info["sorted_addrs"]),
        key=lambda f: (-f["local_frame"], f["addr"]),
    )[:top_n]

    max_cum_node = max(nodes, key=lambda u: depths[u][0]) if nodes else None
    max_cum_bytes = depths[max_cum_node][0] if max_cum_node is not None else 0
    max_cum_chain = _format_chain(depths[max_cum_node][1], node_meta) if max_cum_node is not None else []

    top_chains_raw = _select_distinct_top_chains(nodes, depths, top_n)
    top_chains = [
        {
            "bytes": d,
            "root": node_meta[u]["name"],
            "root_display": node_meta[u]["display_name"],
            "chain": _format_chain(ch, node_meta),
        }
        for u, d, ch in top_chains_raw
    ]

    formatted_cycles = [
        [
            {
                "module": node_meta[u]["module"],
                "symbol": node_meta[u]["name"],
                "display_name": node_meta[u]["display_name"],
                "local_frame": node_meta[u]["local_frame"],
            }
            for u in cyc
        ]
        for cyc in cycles
    ]

    return {
        "module": mod,
        "path": mod_info["path"],
        "function_count": len(nodes),
        "edge_count": sum(len(adj[u]) for u in nodes),
        "max_local_frame": {
            "bytes": max_local_bytes,
            "symbol": max_local_func["name"] if max_local_func else "",
            "display_name": max_local_func["display_name"] if max_local_func else "",
            "addr": f"0x{max_local_func['addr']:x}" if max_local_func else "0x0",
        },
        "max_cumulative": {
            "bytes": max_cum_bytes,
            "root": node_meta[max_cum_node]["name"] if max_cum_node else "",
            "root_display": node_meta[max_cum_node]["display_name"] if max_cum_node else "",
            "chain": max_cum_chain,
        },
        "top_local_frames": [
            {
                "bytes": f["local_frame"],
                "symbol": f["name"],
                "display_name": f["display_name"],
                "addr": f"0x{f['addr']:x}",
                "size": f["size"],
            }
            for f in top_local
        ],
        "top_chains": top_chains,
        "cycles": formatted_cycles,
        "dynamic_stack": stwux_funcs,
        "indirect_calls": {
            "counts": indirect_counts,
            "total": sum(indirect_counts.values()),
            "function_count": len(indirect_funcs),
        },
    }


def parse_exports_lst(path):
    """Parse elf2rel module export list (`ID,SEC,HEXOFF:symbol`)."""
    exports = {}
    if not path or not os.path.isfile(path):
        return exports
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.strip()
            if not line or line.startswith("//") or ":" not in line:
                continue
            lhs, sym = line.split(":", 1)
            sym = sym.strip()
            parts = [p.strip() for p in lhs.split(",")]
            if len(parts) == 3:
                try:
                    mid = int(parts[0], 0)
                    sec = int(parts[1], 0)
                    off = int(parts[2], 16)
                except ValueError:
                    continue
                exports[sym] = (mid, sec, off)
    return exports


def _discover_extra2_bridge_targets(extra_mod, modules):
    """Map ExtraHooks slot byte offsets populated in registerExtra2() to Slot-2 targets.

    Reads the `lwz rT, bridge_off(rB)` -> `stw rT, hook_off(rH)` pairs in
    `extra::registerExtra2`, then resolves `bridge_off` against each Slot-2
    module's `kBridge` table relocations.
    Returns `{hook_off: [(slot2_mod_name, fn_addr), ...]}`.
    """
    reg_addrs = []
    for nm, addrs in extra_mod["name_to_addrs"].items():
        if nm.startswith("registerExtra2__") or nm == "registerExtra2":
            reg_addrs.extend(addrs)
    if not reg_addrs:
        return {}

    edata = extra_mod["data"]
    etext_off = extra_mod["text_off"]
    hook_to_bridge = {}
    for addr in reg_addrs:
        fn = extra_mod["functions"][addr]
        end = addr + fn["size"]
        bridge_reg = 3
        loaded = {}  # reg -> bridge_off
        for pc in range(addr, end - (fn["size"] % 4), 4):
            (w,) = struct.unpack_from(">I", edata, etext_off + pc)
            op = w >> 26
            rd = (w >> 21) & 0x1F
            ra = (w >> 16) & 0x1F
            rb = (w >> 11) & 0x1F
            # mr rA, r3  (or rA, rS, rS -> op=31, xo=444, rs==rb)
            if op == 31 and ((w >> 1) & 0x3FF) == 444 and rd == rb and rd == 3:
                bridge_reg = ra
            elif op == 32 and ra == bridge_reg:  # lwz rd, disp(bridge_reg)
                disp = _s16(w)
                if disp >= 12 and (disp % 4) == 0:
                    loaded[rd] = disp
            elif op == 36 and rd in loaded and ra != bridge_reg and ra != 1:  # stw rd, disp(rH)
                h_off = _s16(w)
                if h_off >= 8 and (h_off % 4) == 0:
                    hook_to_bridge[h_off] = loaded[rd]
                del loaded[rd]
            elif op == 18:  # branch/call clobbers volatile load tracking
                loaded.clear()

    if not hook_to_bridge:
        return {}

    bridge_to_targets = {}
    for mod_name in ("extra_lab", "extra_scen", "extra_drills", "extra_char"):
        if mod_name not in modules:
            continue
        smod = modules[mod_name]
        kbridge_sym = None
        for s in smod["raw_syms"]:
            if s["name"].startswith("kBridge__") or s["name"] == "kBridge":
                if s["shndx"] != SHN_UNDEF and s["size"] >= 16:
                    kbridge_sym = s
                    break
        if kbridge_sym is None:
            continue
        b_val = kbridge_sym["value"]
        b_end = b_val + kbridge_sym["size"]
        b_shndx = kbridge_sym["shndx"]
        for r_off, _rt, sym_idx, r_addend in smod["section_relocs"].get(b_shndx, ()):
            if not (b_val <= r_off < b_end) or sym_idx >= len(smod["raw_syms"]):
                continue
            sym = smod["raw_syms"][sym_idx]
            if sym["shndx"] == smod["text_idx"]:
                t_addr = sym["value"] + r_addend
                if t_addr in smod["functions"]:
                    bridge_to_targets.setdefault(r_off - b_val, []).append((mod_name, t_addr))

    out = {}
    for h_off, b_off in hook_to_bridge.items():
        targets = bridge_to_targets.get(b_off)
        if targets:
            out[h_off] = targets
    return out


def _discover_extra_hooks_edges(main_mod, extra_mod, modules=None):
    """Automatically resolve `main -> extra/extra2` ExtraHooks dispatch edges.

    1. Reads `kHooks` in extra's .rodata/.data relocations -> `{slot_offset: [(mod, addr)]}`,
       plus Slot-2 `kBridge` overrides copied by `extra::registerExtra2`.
    2. Scans main's .text for functions loading `s_hooks` and performing either:
       - Direct `lwz rX, slot_off(r_hooks)` + `bctr`/`bctrl`, or
       - Indexed `lwzx rX, r_hooks, r3` + `bctr`/`bctrl` (helpers like `callVoid`,
         `callBool`, `callBoolInt`, `callMatch`, `callMatchBool`), then traces
         callers setting `li r3, slot_off` before calling those helpers.
    Returns list of (main_addr, dst_mod, dst_addr, caller_live_frame, slot_offset).
    """
    # Step 1: decode kHooks table in extra (+ registerExtra2 Slot-2 overrides).
    khooks_sym = None
    for s in extra_mod["raw_syms"]:
        if s["name"].startswith("kHooks__") or s["name"] == "kHooks":
            if s["shndx"] != SHN_UNDEF and s["size"] >= 4:
                khooks_sym = s
                break
    if khooks_sym is None:
        return []

    k_val = khooks_sym["value"]
    k_end = k_val + khooks_sym["size"]
    k_shndx = khooks_sym["shndx"]
    slot_targets = {}  # byte offset -> [(mod_name, func_addr), ...]
    for r_off, rtype, sym_idx, r_addend in extra_mod["section_relocs"].get(k_shndx, ()):
        if not (k_val <= r_off < k_end) or sym_idx >= len(extra_mod["raw_syms"]):
            continue
        sym = extra_mod["raw_syms"][sym_idx]
        if sym["shndx"] == extra_mod["text_idx"]:
            t_addr = sym["value"] + r_addend
            if t_addr in extra_mod["functions"]:
                slot_targets.setdefault(r_off - k_val, []).append(("extra", t_addr))
    if modules:
        for h_off, tgts in _discover_extra2_bridge_targets(extra_mod, modules).items():
            slot_targets.setdefault(h_off, []).extend(tgts)
    if not slot_targets:
        return []

    # Step 2: scan main for direct s_hooks->slot calls and indexed helpers.
    mdata = main_mod["data"]
    mtext_off = main_mod["text_off"]
    mrel = main_mod["text_relocs"]
    msyms = main_mod["raw_syms"]

    def rel_at_insn(pc):
        r = mrel.get(pc)
        if r is not None:
            return r
        return mrel.get(pc + 2)

    indexed_helpers = {}  # main_func_name -> main_func_addr
    edges = []            # (main_addr, dst_mod, dst_addr, caller_live_frame, slot_off)

    for addr in main_mod["sorted_addrs"]:
        fn = main_mod["functions"][addr]
        end = addr + fn["size"]
        s_hooks_reg = None
        uses_lwzx_r3 = False
        slot_offs = []
        has_bctrl = False
        has_bctr = False
        for pc in range(addr, end - (fn["size"] % 4), 4):
            (w,) = struct.unpack_from(">I", mdata, mtext_off + pc)
            rel = rel_at_insn(pc)
            op = w >> 26
            rd = (w >> 21) & 0x1F
            ra = (w >> 16) & 0x1F
            rb = (w >> 11) & 0x1F
            if rel is not None and rel[1] < len(msyms):
                sym_nm = msyms[rel[1]]["name"]
                if "s_hooks" in sym_nm:
                    if op == 32:  # lwz rd, s_hooks@l(ra)
                        s_hooks_reg = rd
                    continue
            if s_hooks_reg is not None:
                if op == 32 and ra == s_hooks_reg and rel is None:
                    imm = _s16(w)
                    if imm >= 0 and (imm % 4) == 0:
                        slot_offs.append(imm)
                elif op == 31 and ((w >> 1) & 0x3FF) == 23:  # lwzx rd, ra, rb
                    if (ra == s_hooks_reg and rb == 3) or (rb == s_hooks_reg and ra == 3):
                        uses_lwzx_r3 = True
            if w == INSN_BCTRL:
                has_bctrl = True
            elif w == INSN_BCTR:
                has_bctr = True

        if (has_bctrl or has_bctr) and uses_lwzx_r3:
            indexed_helpers[fn["name"]] = addr
        elif (has_bctrl or has_bctr) and slot_offs:
            live = fn["local_frame"] if has_bctrl else 0
            for off in slot_offs:
                for dst_mod, dst_addr in slot_targets.get(off, ()):
                    edges.append((addr, dst_mod, dst_addr, live, off))

    # Step 3: resolve callers passing `li r3, slot_off` into indexed helpers.
    for addr in main_mod["sorted_addrs"]:
        fn = main_mod["functions"][addr]
        end = addr + fn["size"]
        last_r3 = None
        for pc in range(addr, end - (fn["size"] % 4), 4):
            (w,) = struct.unpack_from(">I", mdata, mtext_off + pc)
            rel = rel_at_insn(pc)
            op = w >> 26
            if op == 14 and ((w >> 21) & 0x1F) == 3 and ((w >> 16) & 0x1F) == 0 and rel is None:
                last_r3 = _s16(w)
            elif op == 18 and rel is not None and rel[0] in (R_PPC_REL24, R_PPC_ADDR24):
                sym_nm = msyms[rel[1]]["name"] if rel[1] < len(msyms) else ""
                if sym_nm in indexed_helpers and last_r3 is not None and last_r3 in slot_targets:
                    lk = w & 1
                    helper_fn = main_mod["functions"][indexed_helpers[sym_nm]]
                    live = (fn["local_frame"] + helper_fn["local_frame"]) if lk else helper_fn["local_frame"]
                    for dst_mod, dst_addr in slot_targets[last_r3]:
                        edges.append((addr, dst_mod, dst_addr, live, last_r3))
                last_r3 = None
            elif op == 18:
                last_r3 = None

    return edges


def analyze_cross_module(modules, exports_path=None, top_n=10):
    """Build and analyze the unified cross-module call graph across stub/main/menu/extra."""
    nodes = []
    frames = {}
    adj = {}
    node_meta = {}

    for mod_name in sorted(modules.keys()):
        mod_info = modules[mod_name]
        funcs = mod_info["functions"]
        for addr in mod_info["sorted_addrs"]:
            uid = (mod_name, addr)
            fn = funcs[addr]
            nodes.append(uid)
            frames[uid] = fn["local_frame"]
            node_meta[uid] = fn
            adj[uid] = [
                {
                    "dst": (mod_name, e["target_addr"]),
                    "kind": e["kind"],
                    "caller_live_frame": e["caller_live_frame"],
                }
                for e in fn["edges"]
                if e["target_addr"] in funcs
            ]

    edge_summary = {
        "extra_to_main": 0,
        "main_to_extra": 0,
        "main_to_extra_slots": 0,
        "stub_dispatch": 0,
        "main_callback_chains": 0,
    }

    def add_edge(src_uid, dst_uid, kind, caller_live_frame):
        if src_uid not in adj or dst_uid not in adj:
            return False
        for existing in adj[src_uid]:
            if existing["dst"] == dst_uid and existing["kind"] == kind:
                if caller_live_frame > existing["caller_live_frame"]:
                    existing["caller_live_frame"] = caller_live_frame
                return False
        adj[src_uid].append({
            "dst": dst_uid,
            "kind": kind,
            "caller_live_frame": caller_live_frame,
        })
        return True

    # 1. extra/slot-2 -> main (and slot-2 -> extra) via exports.lst / global symbols.
    exports = parse_exports_lst(exports_path) if exports_path else {}
    slot2_mods = ("extra_replay", "extra_lab", "extra_scen", "extra_drills", "extra_char")
    for src_name in ("extra",) + slot2_mods:
        if src_name not in modules:
            continue
        src_mod = modules[src_name]
        targets = []
        if "main" in modules:
            targets.append(("main", modules["main"], exports))
        if src_name in slot2_mods and "extra" in modules:
            targets.append(("extra", modules["extra"], {}))
        for addr in src_mod["sorted_addrs"]:
            fn = src_mod["functions"][addr]
            src_uid = (src_name, addr)
            for ext in fn["external_calls"]:
                sym_name = ext["symbol"]
                for dst_name, dst_mod, dst_exports in targets:
                    target_addr = None
                    if sym_name in dst_exports:
                        _mid, sec, off = dst_exports[sym_name]
                        if sec == dst_mod["text_idx"] and off in dst_mod["functions"]:
                            target_addr = off
                    elif sym_name in dst_mod["name_to_addrs"]:
                        cands = [
                            a for a in dst_mod["name_to_addrs"][sym_name]
                            if dst_mod["functions"][a]["bind"] in (STB_GLOBAL, STB_WEAK)
                        ]
                        if cands:
                            target_addr = cands[0]
                    if target_addr is not None:
                        if add_edge(src_uid, (dst_name, target_addr), "cross_" + ext["kind"], ext["caller_live_frame"]):
                            edge_summary["extra_to_main"] += 1
                        break

    # 2. main -> extra / extra2 via ExtraHooks / s_hooks + registerExtra2 discovery.
    if "main" in modules and "extra" in modules:
        hook_edges = _discover_extra_hooks_edges(modules["main"], modules["extra"], modules)
        covered_slots = set()
        for m_addr, dst_mod, dst_addr, live, slot_off in hook_edges:
            covered_slots.add(slot_off)
            if add_edge(("main", m_addr), (dst_mod, dst_addr), "extra_hook", live):
                edge_summary["main_to_extra"] += 1
        edge_summary["main_to_extra_slots"] = len(covered_slots)

    # 3. Known stub dispatch and main callback chains.
    for sm, sn, dm, dn, label in KNOWN_DISPATCH_EDGES:
        if sm not in modules or dm not in modules:
            continue
        src_addrs = modules[sm]["name_to_addrs"].get(sn, ())
        dst_addrs = modules[dm]["name_to_addrs"].get(dn, ())
        for sa in src_addrs:
            live = modules[sm]["functions"][sa]["local_frame"]
            for da in dst_addrs:
                if add_edge((sm, sa), (dm, da), "dispatch:" + label, live):
                    if sm == "stub":
                        edge_summary["stub_dispatch"] += 1
                    else:
                        edge_summary["main_callback_chains"] += 1

    # Detect tmPreservingCall overhead in stub (0x90 = 144 B).
    preserving_frame = 0
    if "stub" in modules:
        p_addrs = modules["stub"]["name_to_addrs"].get("tmPreservingCall", ())
        if p_addrs:
            preserving_frame = modules["stub"]["functions"][p_addrs[0]]["local_frame"]

    # Deterministic edge ordering before SCC and longest-path computation.
    for u in nodes:
        adj[u].sort(key=lambda e: (e["dst"], e["kind"]))

    # Slot-2 modules are mutually exclusive on Wii hardware (at most one
    # resident at a time). Evaluate each valid resident configuration separately
    # so cross-module chains and cycles never mix two Slot-2 modules.
    present_slot2 = [m for m in slot2_mods if m in modules]
    if len(present_slot2) <= 1:
        sccs, scc_id, scc_sets, cyclic_nodes, cycles = _compute_sccs_and_cycles(nodes, adj)
        depths = _solve_max_depths(nodes, frames, adj, scc_id, scc_sets, cyclic_nodes)
    else:
        slot2_set = set(slot2_mods)
        base_mods = {m for m in modules if m not in slot2_set}
        depths = {}
        cycles = []
        seen_cycles = set()
        for active_s2 in present_slot2:
            allowed_mods = base_mods | {active_s2}
            sub_nodes = [u for u in nodes if u[0] in allowed_mods]
            sub_adj = {
                u: [e for e in adj[u] if e["dst"][0] in allowed_mods]
                for u in sub_nodes
            }
            _sccs, scc_id, scc_sets, cyclic_nodes, sub_cycles = _compute_sccs_and_cycles(sub_nodes, sub_adj)
            sub_depths = _solve_max_depths(sub_nodes, frames, sub_adj, scc_id, scc_sets, cyclic_nodes)
            for u, val in sub_depths.items():
                prev = depths.get(u)
                if prev is None or val[0] > prev[0] or (val[0] == prev[0] and len(val[1]) < len(prev[1])):
                    depths[u] = val
            for cyc in sub_cycles:
                key = tuple(cyc)
                if key not in seen_cycles:
                    seen_cycles.add(key)
                    cycles.append(cyc)

    # Evaluate known entry points (first match per label wins).
    entry_reports = []
    seen_labels = set()
    max_entry_with_preserving = 0
    for label, mod_name, sym_name, via_preserving in KNOWN_ENTRY_POINTS:
        if label in seen_labels or mod_name not in modules:
            continue
        addrs = modules[mod_name]["name_to_addrs"].get(sym_name, ())
        if not addrs:
            continue
        seen_labels.add(label)
        uid = (mod_name, addrs[0])
        d, ch = depths[uid]
        p_extra = preserving_frame if via_preserving else 0
        total_with_preserving = d + p_extra
        if total_with_preserving > max_entry_with_preserving:
            max_entry_with_preserving = total_with_preserving
        entry_reports.append({
            "entry": label,
            "module": mod_name,
            "symbol": sym_name,
            "bytes": d,
            "preserving_call_bytes": p_extra,
            "total_hook_bytes": total_with_preserving,
            "chain": _format_chain(ch, node_meta),
        })

    max_node = max(nodes, key=lambda u: depths[u][0]) if nodes else None
    max_bytes = depths[max_node][0] if max_node is not None else 0
    max_chain = _format_chain(depths[max_node][1], node_meta) if max_node is not None else []

    top_raw = _select_distinct_top_chains(nodes, depths, top_n)
    top_chains = [
        {
            "bytes": d,
            "root_module": node_meta[u]["module"],
            "root": node_meta[u]["name"],
            "root_display": node_meta[u]["display_name"],
            "chain": _format_chain(ch, node_meta),
        }
        for u, d, ch in top_raw
    ]

    formatted_cycles = [
        [
            {
                "module": node_meta[u]["module"],
                "symbol": node_meta[u]["name"],
                "display_name": node_meta[u]["display_name"],
                "local_frame": node_meta[u]["local_frame"],
            }
            for u in cyc
        ]
        for cyc in cycles
    ]

    return {
        "modules": sorted(modules.keys()),
        "node_count": len(nodes),
        "edge_summary": edge_summary,
        "preserving_call_frame": preserving_frame,
        "max_cumulative": {
            "bytes": max_bytes,
            "max_with_preserving_call": max(max_bytes, max_entry_with_preserving),
            "root_module": node_meta[max_node]["module"] if max_node else "",
            "root": node_meta[max_node]["name"] if max_node else "",
            "root_display": node_meta[max_node]["display_name"] if max_node else "",
            "chain": max_chain,
        },
        "entry_points": entry_reports,
        "top_chains": top_chains,
        "cycles": formatted_cycles,
    }


def _cycle_key(mod, cyc):
    return (mod, tuple(sorted({c["display_name"] for c in cyc[:-1]})))


def check_ceilings(
    module_reports,
    cross_report,
    func_limits=None,
    cum_limits=None,
    cross_limit=DEFAULT_CROSS_LIMIT,
    cycle_frame_limit=DEFAULT_CYCLE_FRAME_LIMIT,
    fail_on_stwux=True,
    fail_on_cycle=False,
    allowed_cycles=None,
):
    """Evaluate per-function, intra-module cumulative, cross-module, stwux, and cycle ceilings."""
    flims = dict(DEFAULT_FUNC_LIMITS)
    if func_limits:
        flims.update(func_limits)
    clims = dict(DEFAULT_CUM_LIMITS)
    if cum_limits:
        clims.update(cum_limits)

    violations = []
    for mod, rep in module_reports.items():
        flim = flims.get(mod, flims["default"])
        clim = clims.get(mod, clims["default"])
        got_f = rep["max_local_frame"]["bytes"]
        if got_f > flim:
            violations.append(
                f"{mod}: max local stack frame {got_f} B ({rep['max_local_frame']['display_name']}) > ceiling {flim} B"
            )
        got_c = rep["max_cumulative"]["bytes"]
        if got_c > clim:
            violations.append(
                f"{mod}: max intra-module cumulative stack {got_c} B ({rep['max_cumulative']['root_display']}) > ceiling {clim} B"
            )
        if fail_on_stwux and rep["dynamic_stack"]:
            names = ", ".join(x["display_name"] for x in rep["dynamic_stack"][:5])
            violations.append(
                f"{mod}: {len(rep['dynamic_stack'])} function(s) use dynamic stack allocation (stwux r1): {names}"
            )
        if fail_on_cycle and rep["cycles"]:
            violations.append(
                f"{mod}: {len(rep['cycles'])} recursion cycle(s) detected"
            )
        if allowed_cycles is not None:
            for cyc in rep["cycles"]:
                if _cycle_key(mod, cyc) not in allowed_cycles:
                    c_str = " -> ".join(f"{c['display_name']}({c['local_frame']})" for c in cyc)
                    violations.append(
                        f"{mod}: un-allowlisted recursion cycle detected: {c_str}"
                    )
        if cycle_frame_limit > 0:
            for cyc in rep["cycles"]:
                iter_bytes = sum(c["local_frame"] for c in cyc[:-1])
                if iter_bytes > cycle_frame_limit:
                    c_str = " -> ".join(f"{c['display_name']}({c['local_frame']})" for c in cyc)
                    violations.append(
                        f"{mod}: recursion cycle frame cost {iter_bytes} B/iter > ceiling {cycle_frame_limit} B: {c_str}"
                    )

    if cross_report is not None and cross_limit > 0:
        got_x = cross_report["max_cumulative"]["bytes"]
        got_xp = cross_report["max_cumulative"]["max_with_preserving_call"]
        if got_xp > cross_limit:
            violations.append(
                f"cross-module: max cumulative stack {got_x} B (with tmPreservingCall: {got_xp} B) > ceiling {cross_limit} B"
            )
        if fail_on_cycle and cross_report["cycles"]:
            violations.append(
                f"cross-module: {len(cross_report['cycles'])} recursion cycle(s) detected"
            )
        if allowed_cycles is not None:
            for cyc in cross_report["cycles"]:
                mods = {c["module"] for c in cyc[:-1]}
                key = _cycle_key(next(iter(mods)), cyc) if len(mods) == 1 else _cycle_key("cross-module", cyc)
                if key not in allowed_cycles:
                    c_str = " -> ".join(f"{c['module']}:{c['display_name']}({c['local_frame']})" for c in cyc)
                    violations.append(
                        f"cross-module: un-allowlisted recursion cycle detected: {c_str}"
                    )
        if cycle_frame_limit > 0:
            for cyc in cross_report["cycles"]:
                iter_bytes = sum(c["local_frame"] for c in cyc[:-1])
                if iter_bytes > cycle_frame_limit:
                    c_str = " -> ".join(f"{c['display_name']}({c['local_frame']})" for c in cyc)
                    violations.append(
                        f"cross-module: recursion cycle frame cost {iter_bytes} B/iter > ceiling {cycle_frame_limit} B: {c_str}"
                    )

    return len(violations) == 0, violations


def _chain_str(chain, raw_symbols=False, include_mod=False):
    parts = []
    for step in chain:
        nm = step["symbol"] if raw_symbols else step["display_name"]
        prefix = f"{step['module']}:" if include_mod else ""
        if step["edge_kind"] == "tail_b" and step["live_frame"] == 0 and step["local_frame"] > 0:
            parts.append(f"{prefix}{nm}(0 tail/{step['local_frame']})")
        else:
            parts.append(f"{prefix}{nm}({step['live_frame']})")
    return " -> ".join(parts)


def format_report(
    module_reports,
    cross_report,
    func_limits,
    cum_limits,
    cross_limit,
    top_n=10,
    raw_symbols=False,
):
    """Format a plain-ASCII human-readable summary report."""
    lines = []
    lines.append("PowerPC Stack Depth Analysis")
    lines.append("=" * 72)

    lines.append(
        f"{'Module':<8} {'Funcs':>6} {'MaxFunc':>9} {'FuncLim':>8} "
        f"{'MaxCum':>9} {'CumLim':>8} {'Cycles':>7} {'stwux':>6} {'IndCalls':>9}"
    )
    lines.append("-" * 72)
    for mod, rep in module_reports.items():
        flim = func_limits.get(mod, func_limits["default"])
        clim = cum_limits.get(mod, cum_limits["default"])
        lines.append(
            f"{mod:<8} {rep['function_count']:>6} {rep['max_local_frame']['bytes']:>7} B {flim:>6} B "
            f"{rep['max_cumulative']['bytes']:>7} B {clim:>6} B "
            f"{len(rep['cycles']):>7} {len(rep['dynamic_stack']):>6} {rep['indirect_calls']['total']:>9}"
        )

    if cross_report is not None:
        mx = cross_report["max_cumulative"]
        es = cross_report["edge_summary"]
        lines.append("-" * 72)
        lines.append(
            f"Cross-module max: {mx['bytes']} B "
            f"(with tmPreservingCall +{cross_report['preserving_call_frame']} B: "
            f"{mx['max_with_preserving_call']} B, ceiling {cross_limit} B)"
        )
        lines.append(
            f"Cross-module edges: extra->main={es['extra_to_main']}, "
            f"main->extra={es['main_to_extra']} ({es['main_to_extra_slots']} ExtraHooks slots), "
            f"stub_dispatch={es['stub_dispatch']}, main_chains={es['main_callback_chains']}"
        )

    for mod, rep in module_reports.items():
        lines.append("")
        lines.append(f"[{mod}] Top {min(top_n, len(rep['top_chains']))} Deepest Intra-Module Call Chains")
        lines.append("-" * 72)
        for i, item in enumerate(rep["top_chains"][:top_n], 1):
            lines.append(f"  {i:2d}. {item['bytes']:4d} B  {_chain_str(item['chain'], raw_symbols, False)}")
        if rep["cycles"]:
            lines.append(f"  Cycles ({len(rep['cycles'])}):")
            for cyc in rep["cycles"]:
                iter_bytes = sum(c["local_frame"] for c in cyc[:-1])
                c_str = " -> ".join(
                    (c["symbol"] if raw_symbols else c["display_name"]) + f"({c['local_frame']})"
                    for c in cyc
                )
                lines.append(f"    * [{iter_bytes} B/iter] {c_str}")
        if rep["dynamic_stack"]:
            lines.append(f"  Dynamic stack (stwux r1) ({len(rep['dynamic_stack'])}):")
            for ds in rep["dynamic_stack"]:
                nm = ds["symbol"] if raw_symbols else ds["display_name"]
                lines.append(f"    * {nm} @ {ds['addr']}: {ds['sites']}")

    if cross_report is not None:
        lines.append("")
        lines.append("[cross-module] Runtime Entry Point Stack Depths")
        lines.append("-" * 72)
        for ep in sorted(cross_report["entry_points"], key=lambda x: (-x["total_hook_bytes"], x["entry"])):
            extra_note = (
                f" (+{ep['preserving_call_bytes']} B hook = {ep['total_hook_bytes']} B)"
                if ep["preserving_call_bytes"] > 0
                else ""
            )
            lines.append(f"  {ep['bytes']:4d} B{extra_note:<26} {ep['entry']}")
            lines.append(f"         {_chain_str(ep['chain'], raw_symbols, True)}")

        lines.append("")
        lines.append(f"[cross-module] Top {min(top_n, len(cross_report['top_chains']))} Distinct Deepest Chains")
        lines.append("-" * 72)
        for i, item in enumerate(cross_report["top_chains"][:top_n], 1):
            lines.append(f"  {i:2d}. {item['bytes']:4d} B  {_chain_str(item['chain'], raw_symbols, True)}")

    return "\n".join(lines)


def _parse_limit_overrides(items):
    out = {}
    for item in items:
        if "=" not in item:
            raise SystemExit(f"error: expected MOD=BYTES, got {item!r}")
        mod, val = item.split("=", 1)
        out[mod.strip()] = int(val.strip(), 0)
    return out


def _has_any_default_elf(bdir):
    return any(os.path.isfile(os.path.join(bdir, rel_path)) for _, rel_path in DEFAULT_MODULES)


def _resolve_build_dir(build_dir, explicit=False):
    if os.path.isdir(build_dir) and (explicit or _has_any_default_elf(build_dir)):
        return build_dir
    alt = os.path.join(ROOT, build_dir)
    if os.path.isdir(alt):
        return alt
    return build_dir


def main(argv=None):
    ap = argparse.ArgumentParser(description="Whole-program Wii PowerPC call-graph stack depth analyzer.")
    ap.add_argument("--build-dir", default=None, help="Build directory containing stub/main/menu/extra ELFs (default: build)")
    ap.add_argument("--elf", action="append", default=[], help="Analyze specific PPC ELF file(s) instead of default build/ modules")
    ap.add_argument("--exports", default="", help="Path to main exports.lst (default: <build-dir>/main/exports.lst)")
    ap.add_argument("--top", type=int, default=10, help="Number of top deepest chains per section (default: 10)")
    ap.add_argument("--check", action="store_true", help="Enforce stack depth and stwux ceilings (exit 1 on violation)")
    ap.add_argument("--func-limit", action="append", default=[], help="Override per-function limit MOD=BYTES (repeatable)")
    ap.add_argument("--cum-limit", action="append", default=[], help="Override intra-module cumulative limit MOD=BYTES (repeatable)")
    ap.add_argument("--cross-limit", type=int, default=DEFAULT_CROSS_LIMIT, help=f"Cross-module cumulative ceiling in bytes (default: {DEFAULT_CROSS_LIMIT})")
    ap.add_argument("--cycle-frame-limit", type=int, default=DEFAULT_CYCLE_FRAME_LIMIT, help=f"Max per-iteration frame sum across any recursive cycle in bytes (default: {DEFAULT_CYCLE_FRAME_LIMIT}, 0 disables)")
    ap.add_argument("--fail-on-cycle", action="store_true", help="Fail --check if any recursion cycle is detected")
    ap.add_argument("--allow-stwux", action="store_true", help="Do not fail --check on dynamic stwux r1 allocations")
    ap.add_argument("--no-cross", action="store_true", help="Skip cross-module call-chain analysis")
    ap.add_argument("--raw-symbols", action="store_true", help="Print raw mangled symbol names instead of demangled names")
    ap.add_argument("--json", dest="as_json", action="store_true", help="Output structured JSON report")
    args = ap.parse_args(argv)

    func_limits = dict(DEFAULT_FUNC_LIMITS)
    func_limits.update(_parse_limit_overrides(args.func_limit))
    cum_limits = dict(DEFAULT_CUM_LIMITS)
    cum_limits.update(_parse_limit_overrides(args.cum_limit))

    explicit_bdir = args.build_dir is not None
    bdir = _resolve_build_dir(args.build_dir or "build", explicit=explicit_bdir)

    modules = {}
    if args.elf:
        for path in args.elf:
            if not os.path.isfile(path):
                raise SystemExit(f"error: ELF not found: {path}")
            mod_name = os.path.splitext(os.path.basename(path))[0]
            modules[mod_name] = parse_ppc_elf(path, module_name=mod_name)
    else:
        for mod_name, rel_path in DEFAULT_MODULES:
            full = os.path.join(bdir, rel_path)
            if os.path.isfile(full):
                modules[mod_name] = parse_ppc_elf(full, module_name=mod_name)

    if not modules:
        raise SystemExit("error: no PowerPC ELF files found to analyze")

    module_reports = {}
    for mod_name, mod_info in modules.items():
        module_reports[mod_name] = analyze_module_graph(mod_info, top_n=args.top)

    cross_report = None
    if not args.no_cross and len(modules) > 1:
        exports_path = args.exports or os.path.join(bdir, "main", "exports.lst")
        cross_report = analyze_cross_module(modules, exports_path=exports_path, top_n=args.top)

    passed = True
    violations = []
    if args.check:
        passed, violations = check_ceilings(
            module_reports,
            cross_report,
            func_limits=func_limits,
            cum_limits=cum_limits,
            cross_limit=args.cross_limit,
            cycle_frame_limit=args.cycle_frame_limit,
            fail_on_stwux=not args.allow_stwux,
            fail_on_cycle=args.fail_on_cycle,
            allowed_cycles=None if args.elf else ALLOWED_CYCLES,
        )

    payload = {
        "schema_version": 1,
        "modules": module_reports,
        "cross_module": cross_report,
        "limits": {
            "func": func_limits,
            "cumulative": cum_limits,
            "cross": args.cross_limit,
        },
        "check": {
            "enabled": args.check,
            "passed": passed,
            "violations": violations,
        },
    }

    if args.as_json:
        print(json.dumps(payload, indent=2))
    else:
        print(
            format_report(
                module_reports,
                cross_report,
                func_limits=func_limits,
                cum_limits=cum_limits,
                cross_limit=args.cross_limit,
                top_n=args.top,
                raw_symbols=args.raw_symbols,
            )
        )
        if args.check:
            print("")
            if passed:
                print("ppc-stack-check: PASS")
            else:
                for v in violations:
                    print(f"ppc-stack-check: FAIL: {v}")

    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
