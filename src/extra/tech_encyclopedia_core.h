#pragma once

#include <types.h>

#include "shared/version.h"

// Ultra-compact (< 4 KiB) indexed Project+ 3.2.1b In-Game Tech Encyclopedia
// backend core. Zero Brawl headers, zero GX rendering, zero heap allocation,
// zero pointer relocations; compiles cleanly on MWCC 4.2 PowerPC C++03 and
// 32-bit PC host tests.
//
// All frame windows are verified against Project+ 3.2.1b source and Fit*.pac.
namespace tm {
namespace extra {
    enum TechEncCategory {
        kTechCatAll = 0,
        kTechCatMovement = 1,
        kTechCatDefense = 2,
        kTechCatOffense = 3,
        kTechCatRecovery = 4,
        kTechCatItemsLedge = 5,
        kTechCatCount = 6
    };

    enum TechEncConst {
        kTechEncCount = 22,
        kTechEncUniversalCount = 16,
        kTechEncCharCount = 6,
        kTechEncMaxFootprintBytes = 4096
    };

    struct TechEncEntry {
        u8 index;
        u8 category;   // TechEncCategory (1..5)
        u8 isCharTech; // 0 = Universal P+ Tech, 1 = Character Tech
        u8 pad;
        const char* title;
        const char* window;
        const char* input;
        const char* note;
    };

    namespace tech_enc_detail {
        struct Meta {
            u8 category;
            u8 isCharTech;
        };

        static const char kCategoryNames[] =
            "All\0"
            "Movement\0"
            "Defense\0"
            "Offense\0"
            "Recovery\0"
            "Items & Ledge";

        static const Meta kMeta[kTechEncCount] = {
            // 16 Universal P+ Tech entries
            {kTechCatMovement,   0u}, // 0: Wavedash
            {kTechCatItemsLedge, 0u}, // 1: Ledgedash
            {kTechCatOffense,    0u}, // 2: L-Cancel
            {kTechCatDefense,    0u}, // 3: Powershield
            {kTechCatDefense,    0u}, // 4: Crouch Cancel
            {kTechCatDefense,    0u}, // 5: ASDI Down
            {kTechCatDefense,    0u}, // 6: SDI
            {kTechCatDefense,    0u}, // 7: Shield Drop
            {kTechCatOffense,    0u}, // 8: DACUS
            {kTechCatMovement,   0u}, // 9: RAR
            {kTechCatMovement,   0u}, // 10: B-Reverse
            {kTechCatMovement,   0u}, // 11: Wavebounce
            {kTechCatOffense,    0u}, // 12: Pivot Grab
            {kTechCatDefense,    0u}, // 13: Slide-Off
            {kTechCatOffense,    0u}, // 14: Footstool
            {kTechCatItemsLedge, 0u}, // 15: AGT
            // 6 Representative Character Tech highlights
            {kTechCatOffense,    1u}, // 16: Shine Jump Cancel
            {kTechCatOffense,    1u}, // 17: Float Cancel
            {kTechCatOffense,    1u}, // 18: Double-Jump Cancel
            {kTechCatOffense,    1u}, // 19: Aura Sphere Cancel
            {kTechCatRecovery,   1u}, // 20: Wolf Flash Shorten
            {kTechCatRecovery,   1u}  // 21: Snake C4 Recovery
        };

        // Single packed NUL-separated string table: 4 consecutive strings per
        // entry (title, exact P+ 3.2.1b window, plain Smash input, crisp note).
        static const char kStrings[] =
            // 0: Wavedash
            "Wavedash\0"
            "Frame 1 air dodge, 10f lag\0"
            "Jump, then diagonal down + L or R\0"
            "Slide across ground with full actionability after 10f lag.\0"
            // 1: Ledgedash
            "Ledgedash\0"
            "31f ledge invuln, 10f lag\0"
            "Tap back or down, double jump, waveland onstage\0"
            "Grabs 1-5 grant 31f invuln; land fast for actionable GALINT.\0"
            // 2: L-Cancel
            "L-Cancel\0"
            "f1-7 pre-land\0"
            "Press L, R, or Z within 7f before landing\0"
            "Halves aerial landing lag; hitlag pauses the 7f timer.\0"
            // 3: Powershield
            "Powershield\0"
            "f1-2 (5f drop)\0"
            "Hard-press L or R right as the attack hits\0"
            "Reflects projectiles on f1-2 and allows quick shield-drop cancel.\0"
            // 4: Crouch Cancel
            "Crouch Cancel\0"
            "Squat (2/3 KB)\0"
            "Hold down to crouch before impact\0"
            "Cuts knockback and hitlag to two-thirds while crouching.\0"
            // 5: ASDI Down
            "ASDI Down\0"
            "Last hitlag f\0"
            "Hold C-Stick or Control Stick down at hitlag end\0"
            "Pulls you into the floor to cancel hitstun into landing lag.\0"
            // 6: SDI
            "SDI\0"
            "Every hitlag f\0"
            "Tap or roll Control Stick during hitlag\0"
            "Shifts your hurtbox each hitlag frame to escape multi-hits.\0"
            // 7: Shield Drop
            "Shield Drop\0"
            "4f notch window\0"
            "Hold shield on a platform, roll stick to side notch\0"
            "Drops through platforms out of shield without spotdodging.\0"
            // 8: DACUS
            "DACUS\0"
            "f2-3 dash atk\0"
            "Dash, C-Stick down or forward, then Up + Z or A\0"
            "Cancels dash attack momentum into a sliding Up Smash.\0"
            // 9: RAR
            "RAR\0"
            "Turn-run jump\0"
            "Run forward, tap back, jump, and press Back-Air\0"
            "Carries forward run speed into a rising or falling Back-Air.\0"
            // 10: B-Reverse
            "B-Reverse\0"
            "f5 of special\0"
            "Press B, then tap the opposite direction by frame 5\0"
            "Flips facing and reverses full horizontal air momentum.\0"
            // 11: Wavebounce
            "Wavebounce\0"
            "f1 + f5 special\0"
            "Tap back before B, then snap forward by frame 5\0"
            "Keeps original facing while snapping momentum backward.\0"
            // 12: Pivot Grab
            "Pivot Grab\0"
            "f1-4 turn\0"
            "Dash, flick stick back, and press Z within 4f\0"
            "Extends standing grab range behind your dash momentum.\0"
            // 13: Slide-Off
            "Slide-Off\0"
            "f1 off edge\0"
            "DI toward a platform edge on hit, then act at once\0"
            "Sliding off a platform during hitstun lets you act instantly.\0"
            // 14: Footstool
            "Footstool\0"
            "20f lockout\0"
            "Press Taunt in midair right above a foe's head\0"
            "Bounces off foes for locks; needs 20f since last taunt.\0"
            // 15: AGT
            "AGT\0"
            "Airdodge to throw\0"
            "Airdodge while holding an item, then flick C-Stick or Z\0"
            "Cancels airdodge into a momentum boost and item throw.\0"
            // 16: Shine Jump Cancel (Fox, Falco, Wolf)
            "Shine Jump Cancel\0"
            "f4+ Down B\0"
            "Press Down B, then Jump on frame 4 or later\0"
            "Spacies can jump or wavedash out of Shine starting frame 4.\0"
            // 17: Float Cancel (Peach, Mewtwo)
            "Float Cancel\0"
            "4f land lag\0"
            "Hold Jump in midair, attack, and touch the floor\0"
            "Peach and Mewtwo skip aerial landing lag by floating low.\0"
            // 18: Double-Jump Cancel (Ness, Lucas, Yoshi, Mewtwo, Peach)
            "Double-Jump Cancel\0"
            "f1-2 instant\0"
            "Double jump, then press an aerial within 1-2 frames\0"
            "Halts double-jump rise for ultra-low fast aerial pressure.\0"
            // 19: Aura Sphere Cancel (Lucario)
            "Aura Sphere Cancel\0"
            "20f on-hit, 7f cancel\0"
            "Hit a normal, tap Neutral B, then tap L or R to cancel\0"
            "Lucario cancels normals on hit via Neutral B shield-cancel.\0"
            // 20: Wolf Flash Shorten (Wolf)
            "Wolf Flash Shorten\0"
            "f1-3 dash\0"
            "Side B, angle Stick Y up or down, tap B during dash\0"
            "Wolf aims three angles and shortens Side B for sweetspots.\0"
            // 21: Snake C4 Recovery (Snake)
            "Snake C4 Recovery\0"
            "Refresh Up B\0"
            "Drop C4 offstage, press Down B to detonate, then Up B\0"
            "Self-exploding refreshes Snake's Cypher lockout offstage.";

        TM_STATIC_ASSERT(sizeof(kMeta) / sizeof(kMeta[0]) == kTechEncCount, tm_tech_enc_meta_count_exact);
        TM_STATIC_ASSERT(sizeof(kStrings) + sizeof(kMeta) + sizeof(kCategoryNames) <= kTechEncMaxFootprintBytes,
                         tm_tech_enc_footprint_under_4kib);

        static inline const char* nthStr(const char* p, int idx)
        {
            while (idx > 0)
            {
                while (*p++ != '\0') {}
                idx--;
            }
            return p;
        }
    }

    static inline u32 techEncTableBytes()
    {
        return static_cast<u32>(sizeof(tech_enc_detail::kStrings) + sizeof(tech_enc_detail::kMeta)
                                + sizeof(tech_enc_detail::kCategoryNames));
    }

    static inline const char* techEncCategoryName(u8 category)
    {
        if (category >= kTechCatCount)
        {
            return tech_enc_detail::nthStr(tech_enc_detail::kCategoryNames, 0);
        }
        return tech_enc_detail::nthStr(tech_enc_detail::kCategoryNames, static_cast<int>(category));
    }

    static inline int techEncCount()
    {
        return kTechEncCount;
    }

    static inline int techEncCountUniversal()
    {
        int n = 0;
        for (int i = 0; i < kTechEncCount; i++)
        {
            if (tech_enc_detail::kMeta[i].isCharTech == 0u)
            {
                n++;
            }
        }
        return n;
    }

    static inline int techEncCountCharTech()
    {
        int n = 0;
        for (int i = 0; i < kTechEncCount; i++)
        {
            if (tech_enc_detail::kMeta[i].isCharTech != 0u)
            {
                n++;
            }
        }
        return n;
    }

    static inline int techEncCountByCategory(u8 category)
    {
        if (category == kTechCatAll)
        {
            return kTechEncCount;
        }
        if (category >= kTechCatCount)
        {
            return 0;
        }
        int n = 0;
        for (int i = 0; i < kTechEncCount; i++)
        {
            if (tech_enc_detail::kMeta[i].category == category)
            {
                n++;
            }
        }
        return n;
    }

    static inline bool techEncAt(int index, TechEncEntry& out)
    {
        if (index < 0 || index >= kTechEncCount)
        {
            return false;
        }
        const int base = index * 4;
        const char* p = tech_enc_detail::nthStr(tech_enc_detail::kStrings, base);
        out.index = static_cast<u8>(index);
        out.category = tech_enc_detail::kMeta[index].category;
        out.isCharTech = tech_enc_detail::kMeta[index].isCharTech;
        out.pad = 0u;
        out.title = p;
        while (*p++ != '\0') {}
        out.window = p;
        while (*p++ != '\0') {}
        out.input = p;
        while (*p++ != '\0') {}
        out.note = p;
        return true;
    }

    static inline bool techEncAtFiltered(u8 category, int filteredIndex, TechEncEntry& out)
    {
        if (filteredIndex < 0 || category >= kTechCatCount)
        {
            return false;
        }
        if (category == kTechCatAll)
        {
            return techEncAt(filteredIndex, out);
        }
        int seen = 0;
        for (int i = 0; i < kTechEncCount; i++)
        {
            if (tech_enc_detail::kMeta[i].category == category)
            {
                if (seen == filteredIndex)
                {
                    return techEncAt(i, out);
                }
                seen++;
            }
        }
        return false;
    }
}
}
