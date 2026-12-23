# Compiler/linker flags and the elf -> rel steps are adapted from
# SyriingePluginTemplate Makefile @ 2b3ba22 (MIT, see THIRD_PARTY_NOTICES.md).
#
# The plugin file is the stub (src/stub/ and src/shared/), which Syriinge
# loads, packed together with the modules the stub loads for particular
# scenes: the main module (src/main/ and src/shared/, kind "match") and the
# extra module (src/extra/, kind "extra", linked against the main module)
# for Training matches, and the menu module (src/menu/, kind "menu") for
# Training's character select. See docs/building.md.
#
# Targets:
#   make          generate tables into build/gen and build build/TrainingMode.rel
#   make gen      generate compressed tables into build/gen
#   make check-gen verify generated compressed tables in build/gen are up to date
#   make clean    remove build/
#   make tools    populate tools/ (MWCC 4.2 + elf2rel), see scripts/fetch-tools.sh
#   make negative build the deliberately broken plugin files test-reject uses,
#                 and the padded one test-big-file uses
#   make sd-folder    extract the clean SD card image into SD_FOLDER (once)
#   make install      copy the plugin into SD_FOLDER's pf/plugins
#   make run          install, then start Dolphin booting Project+
#   make test-load    install, boot unattended: stub loaded, hooks in, no main module
#   make test-match   install, play into a Training match and out again: main
#                     module loaded, overlay on screen, unloaded, heap back to baseline
#   make test-stress  install, repeat Training matches (STRESS_ARGS), checking
#                     every load and unload
#   make test-reject KIND=badversion|corrupt|truncated
#                     install a broken plugin file, play a match, expect a clean
#                     rejection; puts the normal build back afterwards
#   make test-big-file    test-match with the plugin file padded by BIG_PAD bytes
#                     (1 MiB): module loads do not depend on the file's size
#   make test-lab     install, play a Training match driving the lab menu by
#                     scripted input: percents, lock, info rows, frame advance
#   make test-displays install, play scripted attacks in a Training match and
#                     check the trackers and frame advantage messages against the game
#   make test-osds    install, play scripted techniques in a Training match and
#                     check the technique messages, Ledgedash HUD, colour overlays
#                     and tech invisibility against the game
#   make test-drills  install, boot into Training: the drill list on its character
#                     select, Training Lab matches (DRILLS_ARGS, e.g. --cycles 10)
#   make test-cpu     install, play a Training match driving the CPU through the
#                     fighter-input hook: scripted inputs and the CPU Options,
#                     checked against the game (CPU_ARGS, e.g. --only c1 tdi)
#   make test-display install, play a Training match with each Display Options
#                     row and the General display rows on and off, checked in the
#                     game's memory and on screenshots (DISPLAY_ARGS)
#   make test-di      install, play hits in a Training match and compare the DI
#                     Display's predicted paths with where the fighter really goes
#                     (DI_ARGS, e.g. --only fsmash; --measure prints the measurements)
#   make test-frames  install, play moves with Mario, Fox, Bowser and Jigglypuff and
#                     compare the frame data service's first actionable frame and
#                     frame advantage with what the game then does (FRAMES_ARGS,
#                     e.g. --chars bowser --only rollf rollb)
#   make test-savestate install, save and load Training matches by scripted input and
#                     check the restored state, replays and refusals (SAVESTATE_ARGS,
#                     e.g. --long for the whole matrix)
#   make test-charges install, check character charge states (Lucas, Samus, Mewtwo,
#                     Lucario, DK, Ivysaur, Wario, Squirtle, R.O.B.) across quick
#                     savestates, Recording Save/Restore Positions and the 3-CPU lite
#                     fallback through the real controller path (CHARGES_ARGS)
#   make test-record  install, play a Training match recording and playing back
#                     inputs (RECORD_ARGS, e.g. --only hmn cpu)
#   make test-storage build, then five boots on the tests' own writable copy of
#                     the SD card: settings saved and loaded, export and import,
#                     the browser, a locked card (STORAGE_ARGS, e.g. --evaluate)
#   make test-card CARD=<path> [REL=<path>] [REF=<path>] [CARD_ARGS=...]
#                     check a ready-made SD card image: static checks against REL
#                     and optional REF, then boot a copy in Dolphin through the
#                     real controller path (settings save and persistence)
#   make test-sounds  install, press through the drill list, the browser and the
#                     lab menu: each press must ask the game for its menu sound once
#   make test-rng     install, play Peach against a Peach CPU and check the Character
#                     RNG page's Peach rows: every value's turnip pulls and forward
#                     smashes in the game's memory, also across the lab's savestate
#                     loads and a recording's playback (RNG_ARGS, e.g. --only smash-pan)
#   make test-match-hud install, lab match: Brawl's match timer shown, counting
#                     and hidden on every way out, across savestates (MATCH_HUD_ARGS)
#   make test-harness install, play the same frames twice from a savestate and
#                     compare the test scripts' batched reads with reads sent one
#                     by one (HARNESS_ARGS, e.g. --bench)
#   make match-baseline  test-match's navigation and screenshots without the plugin
#   make match-compare   test-match, then match-baseline, then compare the two
#                     running-match screenshots pixel for pixel
#   make check-host   build parts of the mod with the PC's own C++ compiler and run
#                     their logic tests on the PC, in seconds, without the emulator or
#                     the console toolchain (HOST_DUMP=prefix of a memory dump for the
#                     tests that read one; HOST_ARGS, e.g. "--only frame_data --log").
#                     Also checks that every text the mod draws fits its box, line
#                     count and buffer at the game's font widths; texts that do not
#                     fit today are listed in tests/host/tests/test_text_fit.cpp
#                     (HOST_ARGS="--only text_fit --log" prints each with its numbers)
#
# `make PERF=1 ...` builds into build/perf with the time measurements of
# src/shared/perf.h; `make PERF=1 test-perf` plays the scenarios of
# scripts/perf_tests.py and prints the times (PERF_ARGS, e.g. "--only idle").
#
# The emulator targets are run by scripts/emu.py; see docs/testing.md.
# Machine-specific settings go in local.mk (see local.mk.example).

.SUFFIXES:
.DELETE_ON_ERROR:

-include local.mk

TARGET   := TrainingMode
STUB_ID         := 21581
MAIN_ID         := 21582
MENU_ID         := 21583
EXTRA_ID        := 21584
EXTRA_REPLAY_ID := 21585
EXTRA_LAB_ID    := 21586
EXTRA_SCEN_ID   := 21587
EXTRA_DRILLS_ID := 21588
EXTRA_CHAR_ID   := 21589
BUILD   := build
# PERF=1: the time measurements of src/shared/perf.h (into build/perf);
# make PERF=1 test-perf runs them (scripts/perf_tests.py).
PERF ?= 0
ifeq ($(PERF),1)
BUILD   := build/perf
STUB_BUDGET ?= 24576
endif
# TELEMETRY=1: compile test-only RAM debug/test telemetry blocks (default).
# TELEMETRY=0: strip test-only telemetry blocks into build/release.
TELEMETRY ?= 1
ifeq ($(TELEMETRY),0)
ifeq ($(PERF),1)
$(error TELEMETRY=0 cannot be combined with PERF=1)
endif
BUILD   := build/release
STUB_BUDGET ?= 20480
endif
TOOLS   ?= tools
# Optional local copy of the upstream template for `make tools`.
TOOLS_SRC ?=
PYTHON  ?= py -3

# Size limits the build enforces (bytes), each on a module's permanent
# block: fixSize + .bss, each rounded up to 32 (relocation data past fixSize
# lives only in a temporary buffer while linking, scripts/pack-rel.py).
# STUB_BUDGET applies to the stub, which lives in the 64 KiB Syringe heap
# shared with sy_core and the other plugins. MAIN_BUDGET applies to the
# block the stub keeps for the main module. The number is the largest block that passed the
# stress tests in its heap (Training with 1 and 3 CPUs, items, and 2- and
# 4-player Versus through the results screen).
# With Project+ 3.2.1's stock plugins loaded the heap has about 50 KiB free
# before the stub; 20 KiB (release) / 21 KiB (dev telemetry) leaves ~29+ KiB free.
STUB_BUDGET ?= 21504
MAIN_BUDGET ?= 292832
# The menu module (its block, as above), loaded for Training's character
# select (293,728 B free in OverlayMenu) and Vault Replays scReplay
# (217,664 B free in OverlayMenu alongside mod6+mod7; match is not loaded).
MENU_BUDGET ?= 147456
# Core extra module (HUD/DI/VS/core drill engines): loaded into PokemonResource
# (1,024 KiB) or AssistFigureResource (409.6 KiB) for Offline VS when Poke Balls
# are on. Mode-family Slot-2 modules co-locate after extra and unload strictly LIFO.
EXTRA_BUDGET        ?= 344064
EXTRA_REPLAY_BUDGET ?= 81920
EXTRA_LAB_BUDGET    ?= 372736
EXTRA_SCEN_BUDGET   ?= 372736
EXTRA_DRILLS_BUDGET ?= 327680
EXTRA_CHAR_BUDGET   ?= 360448
# Peak split-stream relocation tail buffer during OSLinkFixed (current peak is
# ~35 KiB across Normal/PERF=1/TELEMETRY=0; 64 KiB cap catches any split-stream
# regression well below MenuInstance's 0x79A60 = 498,272 B free ceiling).
TEMP_BUDGET ?= 65536

MWCC    := $(TOOLS)/MWCC4_2/mwcceppc.exe
MWLD    := $(TOOLS)/MWCC4_2/mwldeppc.exe
ELF2REL := $(TOOLS)/elf2rel.exe

BH      := lib/BrawlHeaders
SY      := lib/sy_core/include
LCF     := link/rel.lcf
SYMBOLS := $(BH)/RSBE01.lst link/EXTRA.lst
PACK    := scripts/pack-rel.py

# Every .cpp under a folder, at any depth.
rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))
SHARED_SRCS := $(filter-out src/shared/game/build_profile.cpp src/shared/game/menu_sound.cpp,$(sort $(call rwildcard,src/shared,*.cpp)))
STUB_SRCS   := $(sort $(call rwildcard,src/stub,*.cpp)) $(filter-out src/shared/per_char_bests.cpp,$(SHARED_SRCS))
INFO_EXTRA_SRCS := src/main/ui/info_display.cpp src/main/game/status_names.cpp src/main/ui/ledgedash_hud.cpp \
                   src/main/ui/debug_overlay.cpp src/main/display/debug_draw.cpp \
                   src/main/ui/menu_draw.cpp src/main/ui/pages/page_strings.cpp \
                   src/main/ui/match_hud.cpp \
                   src/main/game/ready_go_skip.cpp \
                   src/main/storage/recording_file.cpp src/main/cpu/script_source.cpp \
                   src/main/record/slots.cpp
EXTRA_REPLAY_MAIN_SRCS := src/main/game/replay_takeover.cpp
EXTRA_REPLAY_CORE_SRCS := src/extra/brep_player.cpp src/extra/brep_tramp_install.cpp src/extra/replay_hud.cpp src/extra/replay_menu.cpp
EXTRA2_SHARED_MAIN_SRCS := src/main/lab_menu_driver.cpp src/main/ui/settings_modal.cpp \
                           src/main/game/code_menu.cpp src/main/game/training_controller.cpp \
                           src/main/game/training_damage.cpp src/main/game/overlays.cpp \
                           src/main/game/olimar_warp.cpp src/main/ui/pages/scenarios.cpp
EXTRA2_LAB_MAIN_SRCS := src/main/record/hud.cpp src/main/savestate/snapshot_tms.cpp \
                        src/main/ui/pages/recording.cpp src/main/ui/pages/olimar.cpp \
                        src/main/ui/pages/slot_odds.cpp src/main/ui/pages/recording_slots.cpp \
                        src/main/ui/pages/frame_editor.cpp
EXTRA2_MAIN_SRCS := $(EXTRA2_SHARED_MAIN_SRCS) $(EXTRA2_LAB_MAIN_SRCS)
MAIN_MOVED_SRCS :=
MAIN_SRCS   := $(filter-out $(INFO_EXTRA_SRCS) $(EXTRA_REPLAY_MAIN_SRCS) $(EXTRA2_MAIN_SRCS),$(sort $(call rwildcard,src/main,*.cpp))) $(MAIN_MOVED_SRCS) \
               $(filter-out src/shared/per_char_bests.cpp,$(SHARED_SRCS)) src/shared/game/menu_sound.cpp
# The menu module draws with the main module's 2D helpers and reads the SD
# card with its file helpers, compiled again from where they live.
MENU_SRCS   := $(sort $(call rwildcard,src/menu,*.cpp)) src/main/gfx/draw.cpp src/main/gfx/text.cpp \
               src/main/ui/style.cpp src/main/storage/file_io.cpp $(SHARED_SRCS) src/shared/game/menu_sound.cpp
# Training mode-family Slot-2 partitions (at most one resident per Training
# scMelee, co-located after extra in PokemonResource with AssistFigureResource
# fallback): General Lab (extra_lab), Curated Scenarios (extra_scen), and
# Curated Drills/BTT/Item Training (extra_drills).
EXTRA2_SHARED_CORE_SRCS := src/extra/auto_fade.cpp src/extra/combo_lab.cpp src/extra/credits_modal.cpp \
                           src/extra/fighter_swap.cpp \
                           src/extra/ledge_pocket_draw.cpp \
                           src/extra/menu_summaries.cpp src/extra/movement_fx.cpp \
                           src/extra/pplus_tech_tracker.cpp src/extra/stage_options.cpp \
                           src/extra/theme_ini.cpp src/extra/input_timing_bar.cpp
EXTRA2_CHAR_LAB_SRCS    := src/extra/character_lab.cpp src/extra/fighter_kits.cpp \
                           src/extra/fighter_mechanics.cpp src/extra/item_spawn.cpp \
                           src/extra/olimar_lab.cpp
EXTRA2_CURATED_SRCS     := src/extra/curated_isolation.cpp src/extra/curated_menu.cpp \
                           src/extra/hud_draw_curated.cpp
EXTRA2_LAB_CORE_SRCS    := src/extra/adaptive_cpu.cpp src/extra/attack_editor.cpp src/extra/hud_draw_lab.cpp \
                           src/extra/lab_tools.cpp \
                           src/extra/move_framedata.cpp src/extra/study_tools.cpp \
                           src/extra/tms_streamer.cpp src/extra/lab_aids.cpp
EXTRA2_SCEN_CORE_SRCS   := src/extra/scenario_presets.cpp src/extra/move_framedata.cpp \
                           src/extra/olimar_lab.cpp
EXTRA2_DRILLS_CORE_SRCS := src/extra/break_targets.cpp src/extra/drill_float_ps_engines.cpp \
                           src/extra/drill_hud.cpp \
                           src/extra/drill_practice_driver.cpp src/extra/item_spawn.cpp \
                           src/extra/item_training.cpp src/extra/olimar_lab.cpp
EXTRA2_CHAR_CORE_SRCS   := src/extra/char_training.cpp src/extra/olimar_lab.cpp
EXTRA2_CORE_SRCS := $(EXTRA2_SHARED_CORE_SRCS) $(EXTRA2_CHAR_LAB_SRCS) $(EXTRA2_CURATED_SRCS) \
                    $(EXTRA2_LAB_CORE_SRCS) $(EXTRA2_SCEN_CORE_SRCS) $(EXTRA2_DRILLS_CORE_SRCS) \
                    $(EXTRA2_CHAR_CORE_SRCS)
EXTRA2_BOILERPLATE := src/extra2/module.cpp src/extra2/rel.cpp \
                      src/extra/save_rest_gpr_fpr.cpp src/shared/global_chain.cpp
# Core extra module (HUD/DI/VS/core drill engines, minus Replay & Training-only Slot-2).
EXTRA_SRCS  := $(filter-out $(MAIN_MOVED_SRCS) $(EXTRA_REPLAY_CORE_SRCS) $(EXTRA2_CORE_SRCS) src/extra/attack_editor.cpp src/extra/move_framedata.cpp src/extra/scenario_presets_core.cpp src/extra/tms_streamer.cpp,$(sort $(call rwildcard,src/extra,*.cpp))) $(INFO_EXTRA_SRCS) \
               src/main/ui/style.cpp \
               src/shared/per_char_bests.cpp src/shared/global_chain.cpp src/shared/game/build_profile.cpp
EXTRA_REPLAY_SRCS := $(EXTRA_REPLAY_CORE_SRCS) $(EXTRA_REPLAY_MAIN_SRCS) \
                     src/extra_replay/module.cpp src/extra_replay/rel.cpp \
                     src/extra/save_rest_gpr_fpr.cpp src/shared/global_chain.cpp
EXTRA_LAB_SRCS    := $(EXTRA2_SHARED_CORE_SRCS) $(EXTRA2_CHAR_LAB_SRCS) $(EXTRA2_LAB_CORE_SRCS) \
                     $(EXTRA2_SHARED_MAIN_SRCS) $(EXTRA2_LAB_MAIN_SRCS) $(EXTRA2_BOILERPLATE)
EXTRA_SCEN_SRCS   := $(EXTRA2_SHARED_CORE_SRCS) $(EXTRA2_CURATED_SRCS) \
                     $(EXTRA2_SCEN_CORE_SRCS) $(EXTRA2_SHARED_MAIN_SRCS) \
                     src/main/ui/pages/olimar.cpp $(EXTRA2_BOILERPLATE)
EXTRA_DRILLS_SRCS := $(EXTRA2_SHARED_CORE_SRCS) $(EXTRA2_CURATED_SRCS) $(EXTRA2_DRILLS_CORE_SRCS) \
                     $(EXTRA2_SHARED_MAIN_SRCS) src/main/ui/pages/olimar.cpp $(EXTRA2_BOILERPLATE)
EXTRA_CHAR_SRCS   := $(EXTRA2_SHARED_CORE_SRCS) $(EXTRA2_CURATED_SRCS) $(EXTRA2_CHAR_CORE_SRCS) \
                     $(EXTRA2_SHARED_MAIN_SRCS) $(EXTRA2_BOILERPLATE)
# Each module compiles its sources into $(BUILD)/<mod>/ with its own TM_MODULE_*.
STUB_OBJS         := $(patsubst src/%.cpp,$(BUILD)/stub/%.o,$(STUB_SRCS))
MAIN_OBJS         := $(patsubst src/%.cpp,$(BUILD)/main/%.o,$(MAIN_SRCS))
MENU_OBJS         := $(patsubst src/%.cpp,$(BUILD)/menu/%.o,$(MENU_SRCS))
EXTRA_OBJS        := $(patsubst src/%.cpp,$(BUILD)/extra/%.o,$(EXTRA_SRCS))
EXTRA_REPLAY_OBJS := $(patsubst src/%.cpp,$(BUILD)/extra_replay/%.o,$(EXTRA_REPLAY_SRCS))
EXTRA_LAB_OBJS    := $(patsubst src/%.cpp,$(BUILD)/extra_lab/%.o,$(EXTRA_LAB_SRCS))
EXTRA_SCEN_OBJS   := $(patsubst src/%.cpp,$(BUILD)/extra_scen/%.o,$(EXTRA_SCEN_SRCS))
EXTRA_DRILLS_OBJS := $(patsubst src/%.cpp,$(BUILD)/extra_drills/%.o,$(EXTRA_DRILLS_SRCS))
EXTRA_CHAR_OBJS   := $(patsubst src/%.cpp,$(BUILD)/extra_char/%.o,$(EXTRA_CHAR_SRCS))

BUILT_REL        := $(BUILD)/$(TARGET).rel
REL              ?= $(BUILT_REL)
STUB_REL         := $(BUILD)/stub/$(TARGET)Stub.rel
MAIN_REL         := $(BUILD)/main/$(TARGET)Main.rel
MENU_REL         := $(BUILD)/menu/$(TARGET)Menu.rel
EXTRA_REL        := $(BUILD)/extra/$(TARGET)Extra.rel
EXTRA_REPLAY_REL := $(BUILD)/extra_replay/$(TARGET)ExtraReplay.rel
EXTRA_LAB_REL    := $(BUILD)/extra_lab/$(TARGET)ExtraLab.rel
EXTRA_SCEN_REL   := $(BUILD)/extra_scen/$(TARGET)ExtraScen.rel
EXTRA_DRILLS_REL := $(BUILD)/extra_drills/$(TARGET)ExtraDrills.rel
EXTRA_CHAR_REL   := $(BUILD)/extra_char/$(TARGET)ExtraChar.rel
# Export tables for inter-module REL linking (main -> extra -> extra2).
MAIN_EXPORTS := $(BUILD)/main/exports.lst
EXTRA_EXPORTS := $(BUILD)/extra/exports.lst
NEGATIVE := $(BUILD)/negative

# Optional build-time override for TM_VERSION_MARK (written to $(BUILD)/version_mark.h
# so spaces never pass through shell or MWCC CLI quoting) and NIGHTLY=1 experimental flag.
VERSION_MARK ?=
export VERSION_MARK
NIGHTLY ?= 0
ifneq ($(filter-out 0 1,$(NIGHTLY)),)
$(error NIGHTLY must be 0 or 1 (got $(NIGHTLY)))
endif
export NIGHTLY
VERSION_MARK_HDR := $(BUILD)/version_mark.h

# Paths before -I- are searched for "quoted" includes only; the rest for both.
INCLUDES := -Isrc -I$(BUILD) -Ibuild/gen -I- \
            -I$(SY) \
            -I$(BH)/Brawl/Include \
            -I$(BH)/nw4r/include \
            -I$(BH)/OpenRVL/include \
            -I$(BH)/OpenRVL/include/MetroTRK \
            -I$(BH)/OpenRVL/include/revolution \
            -I$(BH)/OpenRVL/include/RVLFaceLib \
            -I$(BH)/OpenRVL/include/stl \
            -I$(BH)/std/Include \
            -I$(BH)/utils/include

CFLAGS   := -msgstyle gcc -Cpp_exceptions off -proc gekko -nostdinc \
            -opt level=4,space,peephole,nostrength \
            -inline auto -fp hard -enum int -sdata 0 -sdata2 0 -func_align 4 -use_lmw_stmw on
CXXFLAGS := -lang=c++ $(CFLAGS) -DTM_STUB_MODULE_ID=$(STUB_ID) -DTM_VERSION_MARK_HEADER=1
ifeq ($(PERF),1)
CXXFLAGS += -DTM_PERF=1
endif
ifeq ($(TELEMETRY),0)
CXXFLAGS += -DTM_TEST_TELEMETRY=0
endif
ifeq ($(NIGHTLY),1)
CXXFLAGS += -DTM_NIGHTLY=1
endif
# -r1: partial link (elf2rel resolves game symbols); -m: module entry point.
LDFLAGS  := -lcf $(LCF) -r1 -fp hard -m _prolog -g -strip_partial -code_merging all,aggressive

# MWCC writes dependency files with CRLF, backslashes and absolute Windows
# paths (C:\...), which make cannot parse. Rewrite build/x.d into build/x.dep
# with forward slashes, stripping the repo root so project and build/gen paths
# match Make's relative targets, plus an empty rule per header so a deleted
# header does not break the build.
ROOT_DIR := $(shell pwd -W 2>/dev/null || pwd)
FIXDEPS = tr -d '\r' < $(@:.o=.d) \
    | sed -e 's|\\$$||' -e 's|\\|/|g' \
    | awk -v r="$(ROOT_DIR)" \
          'BEGIN { if (r ~ /^[A-Za-z]:\//) r = "/" tolower(substr(r, 1, 1)) substr(r, 3); \
                   if (substr(r, length(r)) != "/") r = r "/"; rl = length(r) } \
           { for (i = 1; i <= NF; i++) { p = $$i; \
                 if (p ~ /^[A-Za-z]:\//) p = "/" tolower(substr(p, 1, 1)) substr(p, 3); \
                 if (tolower(substr(p, 1, rl)) == tolower(r)) p = substr(p, rl + 1); \
                 w[n++] = p } } \
           END { line = w[0]; for (i = 1; i < n; i++) line = line " " w[i]; print line; \
                 for (i = 2; i < n; i++) print w[i] ":" }' \
    > $(@:.o=.dep) && rm -f $(@:.o=.d)

ifeq ($(V),1)
Q :=
else
Q := @
endif

.PHONY: all gen check-gen clean tools negative sd-folder install run test-load \
        test-reject test-storage test-card test-release-smoke test-fighter-sets-no-extra \
        test-wii-torture test-perf test-big-file match-baseline match-compare check-host fuzz-host \
        fuzz-deep fuzz-godmode verify-release __version_mark_force

GEN_DIR := build/gen
GEN_SCRIPTS := scripts/gen_psa_opcodes.py scripts/gen_page_strings.py scripts/gen_menu_descriptions.py scripts/gen_status_names.py scripts/gen_menu_strings.py
GEN_FILES := $(GEN_DIR)/psa_opcodes_data.inc \
             $(GEN_DIR)/page_strings_offs.h \
             $(GEN_DIR)/page_strings_data.inc \
             $(GEN_DIR)/page_specs_gen.h \
             $(GEN_DIR)/menu_descriptions_data.inc \
             $(GEN_DIR)/menu_descriptions_size.inc \
             $(GEN_DIR)/status_names_data.inc \
             $(GEN_DIR)/menu_strings_offs.h \
             $(GEN_DIR)/menu_strings_data.inc

PAGE_GEN_INPUTS := $(filter-out src/main/ui/pages/page_strings.cpp,$(sort $(wildcard src/main/ui/pages/*.cpp))) \
                   src/main/ui/pages/pages.h src/main/ui/pages/cpu_rows.h
MENU_GEN_INPUTS := src/menu/mode_select.cpp src/menu/quick_setup.cpp src/menu/names.cpp \
                   src/menu/setup_browser.cpp src/common/credits_modal.h

all: $(GEN_FILES) $(VERSION_MARK_HDR) $(BUILT_REL)

__version_mark_force:

$(VERSION_MARK_HDR): __version_mark_force
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) scripts/write_version_mark.py --out $@ $(if $(filter 1,$(NIGHTLY)),--nightly,--no-nightly)

gen: $(GEN_FILES)

check-gen: $(GEN_FILES)
	$(Q)for s in $(GEN_SCRIPTS); do $(PYTHON) $$s --check || exit 1; done

$(GEN_DIR)/.psa_opcodes.stamp: scripts/gen_psa_opcodes.py scripts/gen_codec.py
	$(Q)$(PYTHON) scripts/gen_psa_opcodes.py
	@touch $@
$(GEN_DIR)/psa_opcodes_data.inc: $(GEN_DIR)/.psa_opcodes.stamp
	@test -f $@ || $(PYTHON) scripts/gen_psa_opcodes.py

$(GEN_DIR)/.page_strings.stamp: scripts/gen_page_strings.py scripts/gen_codec.py $(PAGE_GEN_INPUTS)
	$(Q)$(PYTHON) scripts/gen_page_strings.py
	@touch $@
$(GEN_DIR)/page_strings_offs.h $(GEN_DIR)/page_strings_data.inc $(GEN_DIR)/page_specs_gen.h: $(GEN_DIR)/.page_strings.stamp
	@test -f $@ || $(PYTHON) scripts/gen_page_strings.py

EXTRA_STR_INPUTS := src/extra/curated_menu.cpp src/extra/drill_hud.cpp src/extra/drill_hud_core.h \
                    src/extra/hud_draw.cpp src/extra/hud_draw_curated.cpp src/extra/menu_summaries.cpp \
                    src/main/ui/info_display.cpp src/extra/scenario_presets_core.inl src/extra/fighter_swap.cpp \
                    src/extra/replay_hud.cpp src/extra/pplus_tech_tracker.cpp src/extra/fighter_tech_eval.h \
                    src/extra/fighter_tech_overlay_core.h src/common/credits_modal.h

$(GEN_DIR)/.menu_descriptions.stamp: scripts/gen_menu_descriptions.py scripts/gen_codec.py $(EXTRA_STR_INPUTS)
	$(Q)$(PYTHON) scripts/gen_menu_descriptions.py
	@touch $@
$(GEN_DIR)/menu_descriptions_data.inc $(GEN_DIR)/menu_descriptions_size.inc: $(GEN_DIR)/.menu_descriptions.stamp
	@test -f $@ || $(PYTHON) scripts/gen_menu_descriptions.py

$(GEN_DIR)/.status_names.stamp: scripts/gen_status_names.py scripts/gen_codec.py
	$(Q)$(PYTHON) scripts/gen_status_names.py
	@touch $@
$(GEN_DIR)/status_names_data.inc: $(GEN_DIR)/.status_names.stamp
	@test -f $@ || $(PYTHON) scripts/gen_status_names.py

$(GEN_DIR)/.menu_strings.stamp: scripts/gen_menu_strings.py scripts/gen_codec.py $(MENU_GEN_INPUTS)
	$(Q)$(PYTHON) scripts/gen_menu_strings.py
	@touch $@
$(GEN_DIR)/menu_strings_offs.h $(GEN_DIR)/menu_strings_data.inc: $(GEN_DIR)/.menu_strings.stamp
	@test -f $@ || $(PYTHON) scripts/gen_menu_strings.py

SLOT2_RELS := $(EXTRA_REPLAY_REL) $(EXTRA_LAB_REL) $(EXTRA_SCEN_REL) $(EXTRA_DRILLS_REL) $(EXTRA_CHAR_REL)
# Optional inner-loop filter: SLOT2=extra_lab|extra_scen|extra_drills|extra_char|extra_replay
# recompiles only the chosen Slot-2 family while reusing existing sibling .rels via
# $(wildcard ...) parse-time filtering (any missing sibling builds automatically).
# Default SLOT2=all builds all 9 ELFs; run SLOT2=all after editing main/extra/shared headers.
SLOT2 ?= all
ifeq ($(SLOT2),all)
SLOT2_BUILD_RELS := $(SLOT2_RELS)
SLOT2_SKIP_RELS  :=
else ifeq ($(SLOT2),extra_replay)
SLOT2_BUILD_RELS := $(EXTRA_REPLAY_REL)
SLOT2_SKIP_RELS  := $(filter-out $(EXTRA_REPLAY_REL),$(SLOT2_RELS))
else ifeq ($(SLOT2),extra_lab)
SLOT2_BUILD_RELS := $(EXTRA_LAB_REL)
SLOT2_SKIP_RELS  := $(filter-out $(EXTRA_LAB_REL),$(SLOT2_RELS))
else ifeq ($(SLOT2),extra_scen)
SLOT2_BUILD_RELS := $(EXTRA_SCEN_REL)
SLOT2_SKIP_RELS  := $(filter-out $(EXTRA_SCEN_REL),$(SLOT2_RELS))
else ifeq ($(SLOT2),extra_drills)
SLOT2_BUILD_RELS := $(EXTRA_DRILLS_REL)
SLOT2_SKIP_RELS  := $(filter-out $(EXTRA_DRILLS_REL),$(SLOT2_RELS))
else ifeq ($(SLOT2),extra_char)
SLOT2_BUILD_RELS := $(EXTRA_CHAR_REL)
SLOT2_SKIP_RELS  := $(filter-out $(EXTRA_CHAR_REL),$(SLOT2_RELS))
else
$(error invalid SLOT2=$(SLOT2); expected all, extra_replay, extra_lab, extra_scen, extra_drills, or extra_char)
endif
SLOT2_NEED_RELS := $(SLOT2_BUILD_RELS) $(foreach r,$(SLOT2_SKIP_RELS),$(if $(wildcard $(r)),,$(r)))
MODULES := --module match:$(MAIN_ID):$(MAIN_REL) --module menu:$(MENU_ID):$(MENU_REL) \
           --module extra:$(EXTRA_ID):$(EXTRA_REL) \
           --module extra_replay:$(EXTRA_REPLAY_ID):$(EXTRA_REPLAY_REL) \
           --module extra_lab:$(EXTRA_LAB_ID):$(EXTRA_LAB_REL) \
           --module extra_scen:$(EXTRA_SCEN_ID):$(EXTRA_SCEN_REL) \
           --module extra_drills:$(EXTRA_DRILLS_ID):$(EXTRA_DRILLS_REL) \
           --module extra_char:$(EXTRA_CHAR_ID):$(EXTRA_CHAR_REL)
PACK_FAR_CALLS := --far-calls extra --far-calls extra_replay --far-calls extra_lab \
                  --far-calls extra_scen --far-calls extra_drills --far-calls extra_char

$(BUILT_REL): $(STUB_REL) $(MAIN_REL) $(MENU_REL) $(EXTRA_REL) $(SLOT2_NEED_RELS) $(PACK)
ifneq ($(SLOT2),all)
	@echo "note    SLOT2=$(SLOT2): reusing existing sibling Slot-2 .rels (run SLOT2=all before landing)"
endif
	@echo "pack    $@"
	$(Q)$(PYTHON) $(PACK) pack --stub $(STUB_REL) $(MODULES) $(PACK_FAR_CALLS) --stub-budget $(STUB_BUDGET) \
	    --temp-budget $(TEMP_BUDGET) \
	    --budget match=$(MAIN_BUDGET) --budget menu=$(MENU_BUDGET) --budget extra=$(EXTRA_BUDGET) \
	    --budget extra_replay=$(EXTRA_REPLAY_BUDGET) --budget extra_lab=$(EXTRA_LAB_BUDGET) \
	    --budget extra_scen=$(EXTRA_SCEN_BUDGET) --budget extra_drills=$(EXTRA_DRILLS_BUDGET) \
	    --budget extra_char=$(EXTRA_CHAR_BUDGET) -o $@

negative: $(STUB_REL) $(MAIN_REL) $(MENU_REL) $(EXTRA_REL) $(SLOT2_RELS) $(PACK)
	@mkdir -p $(NEGATIVE)
	$(Q)for kind in badversion corrupt truncated; do \
	    $(PYTHON) $(PACK) pack --stub $(STUB_REL) $(MODULES) $(PACK_FAR_CALLS) \
	        --break $$kind -o $(NEGATIVE)/$(TARGET)-$$kind.rel || exit 1; done
	$(Q)$(PYTHON) $(PACK) pack --stub $(STUB_REL) $(MODULES) $(PACK_FAR_CALLS) --break corrupt --break-module extra \
	    -o $(NEGATIVE)/$(TARGET)-extra-corrupt.rel
	$(Q)$(PYTHON) $(PACK) pack --stub $(STUB_REL) $(MODULES) $(PACK_FAR_CALLS) --pad $(BIG_PAD) -o $(NEGATIVE)/$(TARGET)-big.rel

REL_ID = $(if $(findstring /stub/,$@),$(STUB_ID),$(if $(findstring /menu/,$@),$(MENU_ID),$(if \
         $(findstring /extra_replay/,$@),$(EXTRA_REPLAY_ID),$(if \
         $(findstring /extra_lab/,$@),$(EXTRA_LAB_ID),$(if \
         $(findstring /extra_scen/,$@),$(EXTRA_SCEN_ID),$(if \
         $(findstring /extra_drills/,$@),$(EXTRA_DRILLS_ID),$(if \
         $(findstring /extra_char/,$@),$(EXTRA_CHAR_ID),$(if \
         $(findstring /extra/,$@),$(EXTRA_ID),$(MAIN_ID)))))))))
# $(1): the symbol files. elf2rel takes the first definition of a name, so
# the game's symbols win over the main module's exports.
ELF2REL_RUN = out=$$($(ELF2REL) -i $< -o $@ -s $(1) --rel-id $(REL_ID) 2>&1); \
	  st=$$?; if [ -n "$$out" ]; then echo "$$out"; fi; \
	  if [ $$st -ne 0 ] || echo "$$out" | grep -q "Unresolved"; then \
	    echo "error: $@: a symbol did not resolve" >&2; rm -f $@; exit 1; fi

%.rel: %.elf $(SYMBOLS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS))

# The extra module also links against the main module's symbols.
$(EXTRA_REL): $(BUILD)/extra/$(TARGET)Extra.elf $(SYMBOLS) $(MAIN_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS))

# Slot-2 mode-family modules link against both main and extra.
$(EXTRA_REPLAY_REL): $(BUILD)/extra_replay/$(TARGET)ExtraReplay.elf $(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS))

$(EXTRA_LAB_REL): $(BUILD)/extra_lab/$(TARGET)ExtraLab.elf $(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS))

$(EXTRA_SCEN_REL): $(BUILD)/extra_scen/$(TARGET)ExtraScen.elf $(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS))

$(EXTRA_DRILLS_REL): $(BUILD)/extra_drills/$(TARGET)ExtraDrills.elf $(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS))

$(EXTRA_CHAR_REL): $(BUILD)/extra_char/$(TARGET)ExtraChar.elf $(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS) | $(ELF2REL)
	@echo "rel     $@"
	$(Q)$(call ELF2REL_RUN,$(SYMBOLS) $(MAIN_EXPORTS) $(EXTRA_EXPORTS))

$(MAIN_EXPORTS): $(BUILD)/main/$(TARGET)Main.elf scripts/rel-exports.py
	$(Q)$(PYTHON) scripts/rel-exports.py $< --id $(MAIN_ID) -o $@

$(EXTRA_EXPORTS): $(BUILD)/extra/$(TARGET)Extra.elf scripts/rel-exports.py
	$(Q)$(PYTHON) scripts/rel-exports.py $< --id $(EXTRA_ID) -o $@

$(BUILD)/stub/$(TARGET)Stub.elf: $(STUB_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(STUB_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/main/$(TARGET)Main.elf: $(MAIN_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(MAIN_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/menu/$(TARGET)Menu.elf: $(MENU_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(MENU_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra/$(TARGET)Extra.elf: $(EXTRA_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra_replay/$(TARGET)ExtraReplay.elf: $(EXTRA_REPLAY_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_REPLAY_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra_lab/$(TARGET)ExtraLab.elf: $(EXTRA_LAB_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_LAB_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra_scen/$(TARGET)ExtraScen.elf: $(EXTRA_SCEN_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_SCEN_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra_drills/$(TARGET)ExtraDrills.elf: $(EXTRA_DRILLS_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_DRILLS_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/extra_char/$(TARGET)ExtraChar.elf: $(EXTRA_CHAR_OBJS) $(LCF) | $(MWLD)
	@echo "link    $@"
	$(Q)$(MWLD) $(EXTRA_CHAR_OBJS) $(LDFLAGS) -map $(@:.elf=.map) -o $@

$(BUILD)/stub/shared/global_chain.o: src/shared/global_chain.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (stub)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_STUB=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/stub/stub/rel.o: src/stub/rel.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (stub)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_STUB=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/stub/%.o: src/%.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (stub)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(COMPACT_CXXFLAGS) -DTM_MODULE_STUB=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

# Main and extra use -O4,s -ipa file -inline on,noauto -schedule off
# -func_align 4 -use_lmw_stmw on -str pool,reuse,readonly -fp_contract on for
# strong code-size headroom while keeping global_chain.cpp and rel.cpp at
# standard CXXFLAGS. External calls from extra are deduplicated into 16-byte
# far-call trampolines at pack time by scripts/pack-rel.py --far-calls extra.
COMMA := ,
COMPACT_CXXFLAGS := $(subst -inline auto,-inline on$(COMMA)noauto,$(CXXFLAGS)) \
                    -ipa file -schedule off -func_align 4 -use_lmw_stmw on -str pool,reuse,readonly -fp_contract on

$(BUILD)/main/shared/global_chain.o: src/shared/global_chain.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (main)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_MAIN=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/main/main/rel.o: src/main/rel.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (main)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_MAIN=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/main/%.o: src/%.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (main)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(COMPACT_CXXFLAGS) -DTM_MODULE_MAIN=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/menu/shared/global_chain.o: src/shared/global_chain.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (menu)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_MENU=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/menu/menu/rel.o: src/menu/rel.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (menu)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_MENU=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/menu/%.o: src/%.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (menu)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(COMPACT_CXXFLAGS) -DTM_MODULE_MENU=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/extra/shared/global_chain.o: src/shared/global_chain.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (extra)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_EXTRA=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/extra/extra/rel.o: src/extra/rel.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (extra)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_EXTRA=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/extra/extra/save_rest_gpr_fpr.o: src/extra/save_rest_gpr_fpr.cpp Makefile | $(MWCC) $(VERSION_MARK_HDR)
	@echo "c++     $< (extra)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(CXXFLAGS) -DTM_MODULE_EXTRA=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

$(BUILD)/extra/%.o: src/%.cpp Makefile | $(MWCC) $(GEN_FILES) $(VERSION_MARK_HDR)
	@echo "c++     $< (extra)"
	@mkdir -p $(@D)
	$(Q)$(MWCC) $(COMPACT_CXXFLAGS) -DTM_MODULE_EXTRA=1 -MMD -gccdep $(INCLUDES) -c $< -o $@
	$(Q)$(FIXDEPS)

define SLOT2_RULES
$$(BUILD)/$(1)/shared/global_chain.o: src/shared/global_chain.cpp Makefile | $$(MWCC) $$(VERSION_MARK_HDR)
	@echo "c++     $$< ($(1))"
	@mkdir -p $$(@D)
	$$(Q)$$(MWCC) $$(CXXFLAGS) $(2) -MMD -gccdep $$(INCLUDES) -c $$< -o $$@
	$$(Q)$$(FIXDEPS)

$$(BUILD)/$(1)/$(3)/rel.o: src/$(3)/rel.cpp Makefile | $$(MWCC) $$(GEN_FILES) $$(VERSION_MARK_HDR)
	@echo "c++     $$< ($(1))"
	@mkdir -p $$(@D)
	$$(Q)$$(MWCC) $$(CXXFLAGS) $(2) -MMD -gccdep $$(INCLUDES) -c $$< -o $$@
	$$(Q)$$(FIXDEPS)

$$(BUILD)/$(1)/extra/save_rest_gpr_fpr.o: src/extra/save_rest_gpr_fpr.cpp Makefile | $$(MWCC) $$(VERSION_MARK_HDR)
	@echo "c++     $$< ($(1))"
	@mkdir -p $$(@D)
	$$(Q)$$(MWCC) $$(CXXFLAGS) $(2) -MMD -gccdep $$(INCLUDES) -c $$< -o $$@
	$$(Q)$$(FIXDEPS)

$$(BUILD)/$(1)/%.o: src/%.cpp Makefile | $$(MWCC) $$(GEN_FILES) $$(VERSION_MARK_HDR)
	@echo "c++     $$< ($(1))"
	@mkdir -p $$(@D)
	$$(Q)$$(MWCC) $$(COMPACT_CXXFLAGS) $(2) -MMD -gccdep $$(INCLUDES) -c $$< -o $$@
	$$(Q)$$(FIXDEPS)
endef

$(eval $(call SLOT2_RULES,extra_replay,-DTM_MODULE_EXTRA=1 -DTM_MODULE_EXTRA_REPLAY=1,extra_replay))
$(eval $(call SLOT2_RULES,extra_lab,-DTM_MODULE_EXTRA=1 -DTM_MODULE_EXTRA2=1 -DTM_MODULE_EXTRA_LAB=1,extra2))
$(eval $(call SLOT2_RULES,extra_scen,-DTM_MODULE_EXTRA=1 -DTM_MODULE_EXTRA2=1 -DTM_MODULE_EXTRA_SCEN=1,extra2))
$(eval $(call SLOT2_RULES,extra_drills,-DTM_MODULE_EXTRA=1 -DTM_MODULE_EXTRA2=1 -DTM_MODULE_EXTRA_DRILLS=1,extra2))
$(eval $(call SLOT2_RULES,extra_char,-DTM_MODULE_EXTRA=1 -DTM_MODULE_EXTRA2=1 -DTM_MODULE_EXTRA_CHAR=1,extra2))

$(BH)/RSBE01.lst:
	@echo "error: $@ is missing; run: git submodule update --init --recursive" >&2
	@exit 1

$(MWCC) $(MWLD) $(ELF2REL):
	@echo "error: $@ is missing; run: make tools" >&2
	@exit 1

tools:
	@sh scripts/fetch-tools.sh --dest "$(TOOLS)" $(if $(TOOLS_SRC),--from "$(TOOLS_SRC)")

clean:
	rm -rf build

# The tests on the PC (tests/host/; docs/testing.md, "Tests on the PC"). They
# need neither the console toolchain nor the emulator, and nothing else
# depends on them. HOST_DUMP (here, in local.mk, or TM_HOST_DUMP in the
# environment) names a memory dump of the running game for the tests that
# read one; without it those are skipped.
HOST_DUMP ?=
HOST_ARGS ?=
ifneq ($(HOST_DUMP),)
export TM_HOST_DUMP := $(HOST_DUMP)
endif
check-host:
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py $(HOST_ARGS)

FUZZ_ITERS ?= 1000
FUZZ_SEED ?=
FUZZ_ARGS ?=
fuzz-host:
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters $(FUZZ_ITERS) $(if $(FUZZ_SEED),--seed $(FUZZ_SEED)) $(FUZZ_ARGS)
	$(Q)TM_FUZZ_ITERS=$(FUZZ_ITERS) MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_tm_cli_fuzz.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tools/lab_studio/verify_codecs.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_ppc_stack_and_profile.py

# Tier 2 (Pre-merge deep fuzz): 2-seed x 10,000 iterations across all 64 property,
# shrinking, and god-mode fuzzers under ASan + RTC, plus 2,000-iteration CLI codec fuzzing.
fuzz-deep:
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters 10000 --seed 0x544D465A $(FUZZ_ARGS)
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters 10000 --seed 0x1337C0DE $(FUZZ_ARGS)
	$(Q)TM_FUZZ_ITERS=2000 MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_tm_cli_fuzz.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tools/lab_studio/verify_codecs.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_ppc_stack_and_profile.py

# Tier 3 (Release heavy fuzz): 3-seed x 50,000 iterations across all fuzzers under
# ASan + RTC plus 5,000-iteration hostile CLI codec fuzzing.
fuzz-godmode:
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters 50000 --seed 0x544D465A $(FUZZ_ARGS)
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters 50000 --seed 0x1337C0DE $(FUZZ_ARGS)
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/build.py --only-cpp --asan --rtc --fuzz --fuzz-iters 50000 --seed 0xDEADBEEF $(FUZZ_ARGS)
	$(Q)TM_FUZZ_ITERS=5000 MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_tm_cli_fuzz.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tools/lab_studio/verify_codecs.py
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) tests/host/test_ppc_stack_and_profile.py

VERIFY_RELEASE_ARGS ?=
verify-release:
	$(Q)MSYS2_ARG_CONV_EXCL='*' $(PYTHON) scripts/verify_release.py $(VERIFY_RELEASE_ARGS)

# Emulator targets. Settings are passed in the environment, not on the command
# line, so paths with spaces need no quoting. MSYS2_ARG_CONV_EXCL stops MSYS2
# from rewriting arguments that look like POSIX paths. EMU_SPEED=0 runs a
# harness test without Dolphin's speed limit, HARNESS_AUDIT=1 checks every
# batched read against a read of its own (docs/testing.md).
TEST_TIMEOUT ?= 600
export DOLPHIN DOLPHIN_USER LAUNCHER_DOL BRAWL_ISO SD_SOURCE SD_FOLDER SD_IMAGE NAND_SEED TEST_TIMEOUT \
       SCREENSHOT_DIR VIDEO_BACKEND HARNESS_PORT EMU_SPEED EMU_CSS_STATE EMU_CSS_CACHE_DIR EMU_MAX_CONCURRENT \
       EMU_FAST_SD_PATCH HARNESS_BATCH HARNESS_AUDIT HARNESS_PROFILE EMU_HOLD_FILE EMU_MIN_FREE_MB EMU_MIN_FREE_DISK_MB
EMU = MSYS2_ARG_CONV_EXCL='*' $(PYTHON) scripts/emu.py

sd-folder:
	$(Q)$(EMU) sd-folder

install: $(REL)
	$(Q)$(EMU) install $(REL)

run: install
	$(Q)$(EMU) run $(REL)

test-load: install
	$(Q)$(EMU) test-load $(REL)

# Standard Dolphin suites: table-driven so every target stays .PHONY and
# preserves its exact make test-* name and *_ARGS variable.
define EMU_TEST_TARGET
.PHONY: $(1)
$(1): install
	$$(Q)$$(EMU) $(1) $$(REL) $(if $(2),$$($(2)))
endef

STANDARD_EMU_TESTS := \
	test-match:MATCH_ARGS \
	test-stress:STRESS_ARGS \
	test-lab:LAB_ARGS \
	test-displays:DISPLAYS_ARGS \
	test-osds:OSDS_ARGS \
	test-drills:DRILLS_ARGS \
	test-select:SELECT_ARGS \
	test-cpu:CPU_ARGS \
	test-recovery-combo:RECOVERY_COMBO_ARGS \
	test-cpu-ledge-adaptive:CPU_LEDGE_ADAPTIVE_ARGS \
	test-scenarios:SCENARIOS_ARGS \
	test-savestate:SAVESTATE_ARGS \
	test-charges:CHARGES_ARGS \
	test-record:RECORD_ARGS \
	test-extra-heaps:EXTRA_HEAPS_ARGS \
	test-fighter-sets: \
	test-fighter-swap:FIGHTER_SWAP_ARGS \
	test-display:DISPLAY_ARGS \
	test-controls:CONTROLS_ARGS \
	test-di:DI_ARGS \
	test-frames:FRAMES_ARGS \
	test-sounds: \
	test-rng:RNG_ARGS \
	test-fighter-mechanics:FIGHTER_MECH_ARGS \
	test-stage-options:STAGE_OPTIONS_ARGS \
	test-heatmap-cc:HEATMAP_CC_ARGS \
	test-ledge-wall-ics:LEDGE_WALL_ICS_ARGS \
	test-drill-engines:DRILL_ENGINES_ARGS \
	test-skill-drills-ui:SKILL_DRILLS_UI_ARGS \
	test-char-training:CHAR_TRAINING_ARGS \
	test-study-tools:STUDY_TOOLS_ARGS \
	test-grab-visualizer:GRAB_VIZ_ARGS \
	test-psa-inspector:PSA_ARGS \
	test-frame-meter:FRAME_METER_ARGS \
	test-break-targets:BREAK_TARGETS_ARGS \
	test-hud-theme-meter:HUD_THEME_METER_ARGS \
	test-match-hud:MATCH_HUD_ARGS \
	test-code-menu:CODE_MENU_ARGS \
	test-boot:BOOT_ARGS \
	test-harness:HARNESS_ARGS \
	test-wii-strict:WII_STRICT_ARGS \
	test-torture:TORTURE_ARGS \
	test-roster-sweep:ROSTER_SWEEP_ARGS \
	test-chaos-matrix:CHAOS_ARGS \
	test-noninterference:NONINTERFERENCE_ARGS \
	test-replay-takeover:REPLAY_TAKEOVER_ARGS \
	audit-visuals:VISUAL_AUDIT_ARGS

$(foreach entry,$(STANDARD_EMU_TESTS),$(eval $(call EMU_TEST_TARGET,$(word 1,$(subst :, ,$(entry))),$(word 2,$(subst :, ,$(entry))))))

# Special-dependency Dolphin targets (negative builds, custom SD image, or build-flag gates).
test-fighter-sets-no-extra: install negative
	$(Q)$(EMU) test-fighter-sets $(REL) --without-extra $(NEGATIVE)/$(TARGET)-extra-corrupt.rel

# STORAGE_ARGS, e.g. STORAGE_ARGS="--only save load" or "--evaluate". Uses
# its own copy of SD_IMAGE (see scripts/emu.py, storage_image), not SD_FOLDER.
test-storage: $(REL)
	$(Q)$(EMU) test-storage $(REL) $(STORAGE_ARGS)

# CARD=<path to sd.raw>, optional REF=<path to reference sd.raw>, REL (default
# build/TrainingMode.rel), CARD_ARGS (e.g. --only static play persist upgrade).
CARD ?=
REF ?=
CARD_ARGS ?=
test-card: $(if $(filter $(BUILT_REL),$(REL)),$(BUILT_REL))
	@if [ -z "$(CARD)" ]; then echo "error: test-card needs CARD=<path to sd.raw>" >&2; exit 2; fi
	$(Q)$(EMU) test-card "$(CARD)" --rel "$(REL)" $(if $(REF),--ref "$(REF)") $(CARD_ARGS)

# End-to-end Dolphin smoke test for the shipping TELEMETRY=0 release binary
# (build/release/TrainingMode.rel), restoring $(REL) into the sandbox afterwards.
RELEASE_REL ?= build/release/$(TARGET).rel
RELEASE_SMOKE_ARGS ?=
test-release-smoke: $(if $(filter $(BUILT_REL),$(REL)),$(BUILT_REL))
	$(Q)$(EMU) test-release-smoke "$(RELEASE_REL)" --restore "$(REL)" $(RELEASE_SMOKE_ARGS)

# Full 8-scenario real-Wii hardware-accuracy torture gauntlet (MMU + AccurateCPUCache +
# synchronous DSP LLE + real D3D SyncGPU + multi-slot/Zelda-Sheik + Replay Takeover + Wiimote).
WII_TORTURE_ARGS ?=
test-wii-torture: install
	$(Q)$(EMU) test-wii-strict $(REL) --tier all $(WII_TORTURE_ARGS)

# PERF_ARGS, e.g. PERF_ARGS="--only idle fight --frames 300". Needs PERF=1.
test-perf: install
ifneq ($(PERF),1)
	$(error test-perf needs the PERF=1 build: make PERF=1 test-perf)
endif
	$(Q)$(EMU) test-perf $(REL) $(PERF_ARGS)

KIND ?= badversion
test-reject: install negative
	$(Q)$(EMU) test-reject $(NEGATIVE)/$(TARGET)-$(KIND).rel $(KIND) --restore $(REL)

# The plugin file padded far past the heaps it was once read whole into
# (MenuInstance is 0x79B00 bytes in the match layout): the modules still load
# at the character select and in a Training match.
BIG_PAD ?= 0x100000
test-big-file: install negative
	$(Q)$(EMU) test-match $(REL) --install $(NEGATIVE)/$(TARGET)-big.rel

match-baseline: $(REL)
	$(Q)$(EMU) test-match $(REL) --without-plugin $(MATCH_ARGS)

# Both runs pause at the same game frame with identical input; compares the
# running-match screenshots outside the overlay.
SHOTS_DIR = $(or $(SCREENSHOT_DIR),$(DOLPHIN_USER)/ScreenShots)
match-compare: test-match match-baseline
	$(Q)$(EMU) compare-shots "$(SHOTS_DIR)/match-plugin.png" "$(SHOTS_DIR)/match-noplugin.png"

-include $(STUB_OBJS:.o=.dep) $(MAIN_OBJS:.o=.dep) $(MENU_OBJS:.o=.dep) $(EXTRA_OBJS:.o=.dep) \
         $(EXTRA_REPLAY_OBJS:.o=.dep) $(EXTRA_LAB_OBJS:.o=.dep) $(EXTRA_SCEN_OBJS:.o=.dep) \
         $(EXTRA_DRILLS_OBJS:.o=.dep) $(EXTRA_CHAR_OBJS:.o=.dep)
