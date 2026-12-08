#pragma once

#include <types.h>

// Single-line lab menu option descriptions stored in the extra module so
// the match module carries zero description string bloat.
namespace tm {
namespace extra {
    void menuDescAttach();
    void menuDescDetach();

    // Returns a single-line ASCII description for (pageId, row), or for a
    // Category Rail entry when pageId == ui::pages::P_COUNT (row 0..9).
    const char* optionDesc(u8 pageId, u8 row);

    // Compressed UI string tables shared inside the same Huff+LZSS blob as optionDesc.
    enum ExtraStrTable {
        kExtraStrCurStrings = 0,
        kExtraStrDrillLive,
        kExtraStrDrillMsg,
        kExtraStrHudCpu,
        kExtraStrHudHints,
        kExtraStrSummaries,
        kExtraStrInfoFmts,
        kExtraStrScenTips,
        kExtraStrScenPlate,
        kExtraStrRosterNames,
        kExtraStrReplayHud,
        kExtraStrSynthNames,
        kExtraStrSynthChoices,
        kExtraStrTechNames,
        kExtraStrFighterTech,
        kExtraStrCredits,
        kExtraStrTableCount
    };

    const char* extraString(u8 tableId, u8 idx);
}
}
