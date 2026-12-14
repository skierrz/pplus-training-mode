#pragma once

#include <types.h>

// Pure C++03 bounds validation for Project+ 3.2.1b direct match setup
// (MatchSetup + Looks from imported .tmr files or curated mode starters).
namespace tm {
namespace menu {
namespace training {
    static const u8 kValidStages[] = {
        0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u, 0x09u, 0x0Bu, 0x0Cu, 0x0Du, 0x0Eu,
        0x13u, 0x14u, 0x15u, 0x16u, 0x17u, 0x18u, 0x19u, 0x1Cu, 0x1Du, 0x1Eu, 0x1Fu, 0x20u, 0x21u,
        0x22u, 0x23u, 0x24u, 0x25u, 0x29u, 0x2Au, 0x2Bu, 0x2Cu, 0x2Du, 0x2Eu, 0x2Fu, 0x30u, 0x31u,
        0x32u, 0x33u, 0x35u, 0x37u, 0x40u, 0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x46u, 0x47u, 0x48u,
        0x49u, 0x4Au, 0x4Bu, 0x4Cu, 0x4Du, 0x4Eu, 0x4Fu, 0x50u, 0x51u, 0x52u
    };

    static inline bool isValidFighterKind(u8 gmKind)
    {
        if (gmKind == 0x12u) // solo Nana is not a valid match player kind
        {
            return false;
        }
        return gmKind <= 0x2Du || gmKind == 0x32u || gmKind == 0x33u || gmKind == 0x35u;
    }

    static inline bool isValidCssIcon(u8 icon)
    {
        return icon <= 0x35u;
    }

    static inline bool isValidCostumeByte(u8 color)
    {
        return color <= 49u || color == 61u || color == 62u;
    }

    static inline bool isValidStageKind(u16 stage)
    {
        if (stage > 0xFFu)
        {
            return false;
        }
        u8 s = static_cast<u8>(stage);
        for (u32 i = 0u; i < sizeof(kValidStages) / sizeof(kValidStages[0]); i++)
        {
            if (kValidStages[i] == s)
            {
                return true;
            }
        }
        return false;
    }

    static inline const char* validateMatchSetup(u8 p1Kind, u8 p1Icon, u8 cpuKind, u8 cpuIcon, u16 stage,
                                                 bool hasLooks, u8 p1ColorFile, u8 p1Color, u8 cpuColorFile,
                                                 u8 cpuColor)
    {
        if (!isValidFighterKind(p1Kind) || !isValidFighterKind(cpuKind))
        {
            return "unsupported fighter";
        }
        if (!isValidCssIcon(p1Icon) || !isValidCssIcon(cpuIcon))
        {
            return "unsupported fighter icon";
        }
        if (!isValidStageKind(stage))
        {
            return "unsupported stage";
        }
        if (hasLooks
            && (!isValidCostumeByte(p1ColorFile) || !isValidCostumeByte(p1Color)
                || !isValidCostumeByte(cpuColorFile) || !isValidCostumeByte(cpuColor)))
        {
            return "unsupported costume";
        }
        return NULL;
    }
}
}
}
