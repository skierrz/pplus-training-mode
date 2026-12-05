#pragma once

#include <types.h>

// Phase 1 capability-driven runtime build profile.
// Probed once per scene/match attach from live OSModuleInfo REL bases and
// Gecko C2 opcode signatures (via game::code_probe) so future P+ 3.x updates
// and custom Syriinge builds relocate cleanly or degrade per-feature instead
// of assuming fixed addresses. Compiled out of stub (0 B permanent stub cost).
namespace tm {
namespace game {
namespace build_profile {
    enum BuildKind {
        kBuildUnknown = 0,
        kBuildPPlus3x = 1,
        kBuildPPlusCustom = 2,
        kBuildPM = 3,
        kBuildBrawl = 4
    };

    // Capability bits resolved dynamically from memory at runtime.
    enum BuildCaps {
        kCapFpcRsbe = 1u << 0,
        kCapAis = 1u << 1,
        kCapTriss = 1u << 2,
        kCapHoldStart = 1u << 3,
        kCapCodeMenu = 1u << 4,
        kCapMultiGct = 1u << 5,
        kCapDebugDraw = 1u << 6,
        kCapEcbPatch = 1u << 7,
        kCapAltCostumes = 1u << 8,
        kCap50cc = 1u << 9,
        kCapAsl = 1u << 10,
        kCapMusicSelect = 1u << 11,
        kCapStageFiles = 1u << 12,
        kCapSavestateCore = kCapFpcRsbe | kCapAis
    };

    struct BuildProfile {
        u32 caps;
        u8 kind;
        u8 probed;
        u16 reserved;
        u32 soraSceneText;
        u32 soraMenuSelCharText;
        u32 soraMeleeText;
        u32 laRegionAddr;
        u32 trissAddr;
        u32 holdStartAddr;
        u32 stock50ccAddr;
        u32 aslButtonsAddr;
        u32 musicSelectAddr;
        u32 matchedAltStageAddr;
    };

    // Probes live MEM1 / OSModuleInfo state into `out`. Pure over RAM state
    // (safe to call in host tests with synthetic memory layouts).
    void probe(BuildProfile& out);

    // Refreshes and accesses the cached module-local profile.
    const BuildProfile& refreshCurrent();
    const BuildProfile& current();
    bool hasCap(u32 requiredCaps);
    const char* buildKindName(u8 kind);
    void logSummary(const BuildProfile& p);
}
}
}
