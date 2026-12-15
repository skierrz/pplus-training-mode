#include "main/game/overlays.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

#include <string.h>

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kPreset)
        TM_L("Off") TM_L("Actionable") TM_L("Audio Cues") TM_L("Movement") TM_L("Custom")
    TM_LABELS_END
    // In game::OverlayChoice order (Play Sound promoted to index 1).
    TM_LABELS_BEGIN(kColor)
        TM_L("None") TM_L("Play Sound") TM_L("Red") TM_L("Green") TM_L("Blue")
        TM_L("Yellow") TM_L("White") TM_L("Black") TM_L("Cyan") TM_L("Orange")
    TM_LABELS_END
    TM_LABELS_ASSERT(kPreset, 5, tm_overlay_preset_match);
    TM_LABELS_ASSERT(kColor, game::kOverlayChoiceCount, tm_overlay_choices_match);
#endif

    // Display row index (1..16) -> internal OverlayGroup index (top 9 competitive states first).
    static const u8 kRowToGroup[16] = {
        game::kGroupActionable, game::kGroupIasa, game::kGroupHitstun, game::kGroupShieldStun,
        game::kGroupInvincible, game::kGroupLedgeActionable, game::kGroupMissedLCancel,
        game::kGroupCanFastfall, game::kGroupAutocancel,
        game::kGroupWait, game::kGroupCrouch, game::kGroupWalk, game::kGroupDash,
        game::kGroupRun, game::kGroupFullHop, game::kGroupShortHop
    };

    // Pro Action Overlay presets:
    //   0 = Off (clears all 16 groups)
    //   1 = Actionable (Actionable Green, IASA Cyan, Hitstun Red, Shieldstun Orange, Missed L-Cancel Red)
    //   2 = Audio Cues (zero-pixel 60 fps rhythm: IASA, Can Fastfall, Missed L-Cancel, Ledge Actionable)
    //   3 = Movement (Wait Green, Dash Cyan, Run Blue, IASA Orange; classic ProjectPunch layout)
    //   4 = Custom (manual edits preserved)
    static void applyPreset(int side)
    {
        main::OverlaySettings& o = main::settings().overlay[side];
        if (o.preset == 4)
        {
            return;
        }
        for (int g = 0; g < main::kOverlayGroups; g++)
        {
            o.groups[g] = game::kOverlayNone;
        }
        if (o.preset == 1)
        {
            o.groups[game::kGroupActionable] = game::kOverlayGreen;
            o.groups[game::kGroupIasa] = game::kOverlayCyan;
            o.groups[game::kGroupHitstun] = game::kOverlayRed;
            o.groups[game::kGroupShieldStun] = game::kOverlayOrange;
            o.groups[game::kGroupMissedLCancel] = game::kOverlayRed;
        }
        else if (o.preset == 2)
        {
            o.groups[game::kGroupIasa] = game::kOverlaySound;
            o.groups[game::kGroupCanFastfall] = game::kOverlaySound;
            o.groups[game::kGroupMissedLCancel] = game::kOverlaySound;
            o.groups[game::kGroupLedgeActionable] = game::kOverlaySound;
        }
        else if (o.preset == 3)
        {
            o.groups[game::kGroupWait] = game::kOverlayGreen;
            o.groups[game::kGroupDash] = game::kOverlayCyan;
            o.groups[game::kGroupRun] = game::kOverlayBlue;
            o.groups[game::kGroupIasa] = game::kOverlayOrange;
        }
    }

    static void hmnPreset()
    {
        applyPreset(main::kSideHuman);
    }

    static void cpuPreset()
    {
        applyPreset(main::kSideCpu);
    }

    // Changing a group by hand switches the preset to Custom (or Off if all clear)
    // and auditions the cue when switching to Play Sound.
    static void groupChanged(int side)
    {
        main::OverlaySettings& o = main::settings().overlay[side];
        bool any = false;
        for (int g = 0; g < main::kOverlayGroups; g++)
        {
            if (o.groups[g] != game::kOverlayNone)
            {
                any = true;
                break;
            }
        }
        o.preset = any ? 4 : 0;
        int r = ui::activeRow();
        if (r >= 1 && r <= 16)
        {
            int g = kRowToGroup[r - 1];
            if (g < main::kOverlayGroups && o.groups[g] == game::kOverlaySound)
            {
                ui::auditionAudioCue(game::overlaySoundForGroup(g));
            }
        }
    }

    static void hmnGroup()
    {
        groupChanged(main::kSideHuman);
    }

    static void cpuGroup()
    {
        groupChanged(main::kSideCpu);
    }

#ifndef __MWERKS__
#define TM_GROUP(side, g, name, onGroup) TM_CHOICE_P(name, overlay[side].groups[g], kColor, game::kOverlayChoiceCount, 0, onGroup)
#define TM_OVERLAY_PAGE(side, onPreset, onGroup)                                                                     \
    TM_CHOICE_P("Preset", overlay[side].preset, kPreset, 5, 0, onPreset),                                            \
        TM_GROUP(side, 0, "Actionable", onGroup), TM_GROUP(side, 15, "IASA", onGroup),                               \
        TM_GROUP(side, 1, "Hitstun", onGroup), TM_GROUP(side, 16, "Shieldstun", onGroup),                            \
        TM_GROUP(side, 2, "Invincible", onGroup), TM_GROUP(side, 3, "Ledge Actionable", onGroup),                    \
        TM_GROUP(side, 4, "Missed L-Cancel", onGroup), TM_GROUP(side, 5, "Can Fastfall", onGroup),                   \
        TM_GROUP(side, 6, "Autocancel", onGroup),                                                                    \
        TM_GROUP(side, 8, "Wait", onGroup), TM_GROUP(side, 7, "Crouch", onGroup),                                    \
        TM_GROUP(side, 9, "Walk", onGroup), TM_GROUP(side, 10, "Dash", onGroup),                                     \
        TM_GROUP(side, 11, "Run", onGroup), TM_GROUP(side, 13, "Full Hop", onGroup),                                 \
        TM_GROUP(side, 14, "Short Hop", onGroup)

    static const Option kHmnRows[] = {TM_OVERLAY_PAGE(0, hmnPreset, hmnGroup)};
    static const Option kCpuRows[] = {TM_OVERLAY_PAGE(1, cpuPreset, cpuGroup)};
    TM_STATIC_ASSERT(TM_COUNT(kHmnRows) + TM_COUNT(kCpuRows) == kOverlayRowCount, overlay_row_count);

    extern const Page kP1Overlays = TM_PAGE("Player Color Overlays", kHmnRows);
    extern const Page kCpuOverlays = TM_PAGE("CPU Color Overlays", kCpuRows);
#undef TM_OVERLAY_PAGE
#undef TM_GROUP
#else
#define TM_PAGE_GEN_COLOR_OVERLAYS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_COLOR_OVERLAYS
#endif
}
}
}
