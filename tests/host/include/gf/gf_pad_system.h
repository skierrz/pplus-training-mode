#pragma once

#include <gf/gf_pad_status.h>

// Stand-in (PC build) for Brawl's gfPadSystem.
class gfPadSystem {
public:
    void getSysPadStatus(int padNum, gfPadStatus* dest);
    gfPadStatus m_gameGcnPads[4];
    gfPadStatus m_gameWiiPads[4];
};

extern gfPadSystem* g_gfPadSystem;
