#include <gf/gf_pad_status.h>
#include <types.h>

#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/pad_inmatch.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/savestate/settings.h"
#include "main/savestate/snapshot.h"
#include "main/extra.h"
#include "main/settings.h"
#include "main/storage/settings_file.h"
#include "main/ui/info_display.h"
#include "main/ui/osd.h"
#include "menu/game/training.h"
#include "menu/services.h"
#include "menu/sound.h"
#include "shared/game/pad_map.h"
#include "shared/log.h"

// Functions of sources that are not in the PC build which the sources that
// are in it name without the tests ever depending on their answer: what the
// lab menu's rows run when they change (the pages are compiled for their
// tables) and the like. Here they do nothing and answer "no".
// Each group names the source that holds the real one. A test that needs
// one of them to answer something moves it to fakes.cpp and gives it a
// value to set.
namespace tm {
namespace lab {
    // src/main/lab.cpp.
    void applyPercent(int)
    {
    }
    void closeMenu()
    {
    }
    void resetMenuState()
    {
    }
    void openTrainingMenu()
    {
    }
    void openCreditsModal()
    {
        main::extraCredits(main::kCreditsOpen);
    }
    bool creditsModalAvailable()
    {
        return main::extraCredits(main::kCreditsAvailable) != 0u;
    }
    void openMoveKbModal()
    {
        main::extraCredits(main::kCreditsOpen | (1u << 16));
    }
    void openAttackEditorModal()
    {
        main::extraCredits(main::kCreditsOpen | (2u << 16));
    }
    void openShareCodeModal()
    {
        main::extraCredits(main::kCreditsOpen | (3u << 16));
    }
    void openTechGuideModal()
    {
        main::extraCredits(main::kCreditsOpen | (4u << 16));
    }
    void openWarmupModal()
    {
        main::extraCredits(main::kCreditsOpen | (5u << 16));
    }
    bool studyModalAvailable()
    {
        return main::extraCredits(main::kCreditsAvailable | (1u << 16)) != 0u;
    }
    void labGiveItemPressed()
    {
        main::extraScenarioCall(main::kScenarioLabGiveItem);
    }
    void labClearItemsPressed()
    {
        main::extraScenarioCall(main::kScenarioLabClearItems);
    }
    void exitMatch()
    {
    }
    char g_resetLabel[12];
    void resetAllPressed()
    {
    }
    char g_diPickLabel[16] = "Tilt + A";
    void toggleDiStickPicker()
    {
    }
    void frameAdvanceChanged()
    {
    }
    bool menuOpen()
    {
        return false;
    }
    bool comboLHeldOnPads(const gfPadStatus*)
    {
        return false;
    }
    bool olimarDpadActive(const game::MatchState& m)
    {
        u8 mode = static_cast<u8>((main::settings().fighterMechanics.olimarColorMatAndMode >> 10) & 0x3u);
        return mode != main::kOlimarDpadOff && mode < main::kOlimarDpadModeCount && m.running && m.training
               && !m.paused && main::extraOlimarP1();
    }
    bool minusBoundToFrameAdvance(const game::MatchState& m)
    {
        if (!main::settings().general.frameAdvance || !m.running || !m.training)
        {
            return false;
        }
        u32 bits = game::faButtonBits(gfPadType::WIIMOTE, main::settings().controls.advanceButton, false)
                   | game::faButtonBits(gfPadType::WIIMOTE, main::settings().controls.rewindButton, true);
        return (bits & game::kPadWiiMinus) != 0;
    }
    void osdSettingsChanged()
    {
    }
    void resetLabSettings()
    {
        main::resetSettings();
        storage::settingsReset();
    }
}

namespace cpu {
    // src/main/cpu/options.cpp.
    char g_freezeCpuLabel[32] = "";
    char g_moveCpuLabel[32] = "";
    void controlledByChanged()
    {
    }
    void freezeCpuToggle()
    {
        g_freezeCpuLabel[0] = g_freezeCpuLabel[0] ? '\0' : 'F';
    }
    void moveCpuToggle()
    {
        g_moveCpuLabel[0] = g_moveCpuLabel[0] ? '\0' : 'M';
    }
    bool freezeCpuActive()
    {
        return g_freezeCpuLabel[0] != '\0';
    }
    bool moveCpuActive()
    {
        return g_moveCpuLabel[0] != '\0';
    }
    void nudgePos(Fighter*, float, float)
    {
    }
    // src/main/cpu/driver.cpp, view.cpp.
    bool controlled(int)
    {
        return false;
    }
    bool take(const Owner&, Source*, u32)
    {
        return false;
    }
    bool fighterX(int, float&)
    {
        return false;
    }
    bool firstCpuX(float&)
    {
        return false;
    }
    bool cpuPlayer(int playerNo, bool)
    {
        return playerNo != 0;
    }
    bool humanPlayer(int playerNo)
    {
        return playerNo == 0;
    }
}

namespace record {
    // src/main/record/record.cpp.
    void chanceChanged(int, int)
    {
    }
    void equalizeChances(int)
    {
    }
    void copyManagedSlot()
    {
    }
    void cpuModeChanged()
    {
    }
    void deleteManagedSlot()
    {
    }
    void deletePositions()
    {
    }
    char g_deletePosLabel[12];
    char g_deleteSlotLabel[12];
    char g_resavePosLabel[12];
    char g_copySlotLabel[16];
    char g_trimLabel[16];
    void deletePositionsPressed()
    {
    }
    void deleteManagedSlotPressed()
    {
    }
    void resavePositionsPressed()
    {
    }
    void prunePositionsPressed()
    {
    }
    void copyManagedSlotPressed()
    {
    }
    void refreshTrimLabel()
    {
    }
    void clearDeleteConfirm()
    {
    }
    void hmnModeChanged()
    {
    }
    void mirroredChanged()
    {
    }
    void prunePositions()
    {
    }
    void resavePositions()
    {
    }
    void saveOrRestore()
    {
    }
    void slotChanged()
    {
    }
    int stopEscapeKind()
    {
        return kStopNone;
    }
    bool playbackActive()
    {
        return false;
    }
    void stopPlayback()
    {
    }
    RecordingPhase currentPhase()
    {
        return kRecPhaseIdle;
    }
    DpadLoadRoute dpadLoadAction(int)
    {
        return kDpadLoadQuick;
    }
    void triggerDpadLiteRestore()
    {
    }
}

namespace osd {
    float fighterOcclusionAlpha(float, float, float, float)
    {
        return 1.0f;
    }
}

namespace savestate {
    // src/main/savestate/savestate.cpp, snapshot.cpp.
    static int s_hostSelectedSlot = 0;
    bool recordingStateValid()
    {
        return false;
    }
    void requestLoad()
    {
    }
    void requestSave()
    {
    }
    bool hasQuickState()
    {
        return false;
    }
    bool selectSlot(int slot)
    {
        if (slot < 0 || slot >= 4)
        {
            return false;
        }
        s_hostSelectedSlot = slot;
        return true;
    }
    int selectedSlot()
    {
        return s_hostSelectedSlot;
    }
    int slotCount()
    {
        return 4;
    }
    bool slotHasState(int slot)
    {
        return slot == 0;
    }
    bool slotReady(int slot)
    {
        return slot == 0;
    }
    bool modeBlocked()
    {
        return false;
    }
    TmsResult slotSdOp(int slot, bool load)
    {
        if (load)
        {
            return kTmsErrIoOpen;
        }
        return slot == 0 ? kTmsOk : kTmsErrInvalidArg;
    }
    const char* tmsResultMessage(TmsResult r)
    {
        return r == kTmsOk ? "OK" : "File not found or SD unavailable";
    }
    bool loadingFiles()
    {
        return false;
    }
    u32 boundBits()
    {
        const main::ControlSettings& c = main::settings().controls;
        return (c.dpadLeft == kLeftLoadState ? 1u : 0u) | (c.dpadRight == kRightSaveState ? 2u : 0u);
    }
    u32 rawSystemHeld(int)
    {
        return 0u;
    }
    void setOwnExclusion(u32, u32)
    {
    }
    void setOwnExclusionAt(u32, u32, u32)
    {
    }
}

namespace menu {
    // src/menu/module.cpp: log menu sounds on PC so host tests can verify SFX parity.
    void sound(int id)
    {
        TM_LOG("menu: sound %d\n", id);
    }

namespace select {
    // src/menu/game/select.cpp: no character select to shape on the PC.
    void attach(int)
    {
    }
    void detach(bool)
    {
    }
    void update()
    {
    }
    void refreshPill()
    {
    }
    bool needsRebuild(int)
    {
        return false;
    }
    int humanControllerPort(int, u32)
    {
        return -1;
    }
    const char* reopen()
    {
        return "not rebuilt on the PC";
    }
}
}
}
