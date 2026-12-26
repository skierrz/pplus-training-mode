#include "extra/replay_menu.h"

#include <cstdio>
#include <stddef.h>
#include <string.h>
#ifdef __MWERKS__
#include <gf/gf_pad_status.h>
#endif

#include "extra/fighter_swap.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/game/replay_takeover.h"
#include "main/settings.h"
#include "main/storage/settings_file.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "main/ui/scratch_layout.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/menu_sound.h"
#include "shared/game/name_tags.h"
#include "shared/interface.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kReplayCatCount = 3,
            kReplayUtilCount = 2,
            kReplayPageMain = ui::pages::P_COUNT,
            kReplayPageVisuals = ui::pages::P_COUNT + 1,
            kReplayPageCount = ui::pages::P_COUNT + 2,
            kReplayMainRowCount = 13,
            kReplayVisRowCount = 14,
            kStickDeadZone = 45
        };

        enum ReplayMainRow {
            kRmReturnWatch = 0,
            kRmTakeOver = 1,
            kRmToggleTakeover = 2,
            kRmTakeoverControls = 3,
            kRmTeammate = 4,
            kRmOpponent = 5,
            kRmLeadIn = 6,
            kRmAutoRetry = 7,
            kRmSpeed = 8,
            kRmBookmark = 9,
            kRmExportMoment = 10,
            kRmBrawlPause = 11,
            kRmReturnVault = 12
        };

        // Visuals tab rows mirrored directly from P_DISPLAY (zero duplicate callbacks/labels).
        static const u8 kReplayVisDisplayRows[kReplayVisRowCount] = {
            0,  // Hitboxes
            1,  // Hitbox Colors (conditional)
            2,  // DI Display
            10, // Frame Meter
            11, // Move Frame Data (conditional)
            5,  // Input Viewer
            6,  // Input History
            7,  // Background (conditional)
            8,  // Remapped Buttons (conditional)
            9,  // Button Labels (conditional)
            3,  // Overlays & Cues >
            12, // Match HUD
            13, // Colorblind Mode
            14  // Debug & Collision >
        };

        static const u8 kReplayCatPages[kReplayCatCount] = {
            kReplayPageMain,
            kReplayPageVisuals,
            ui::pages::P_OSD_MENU
        };

        static const char* const kReplayTabLabels[kReplayCatCount] = {
            "Playback",
            "Visuals",
            "OSDs"
        };

        TM_LABELS_BEGIN(kOppLabels)
            TM_L("Original Inputs") TM_L("Training CPU") TM_L("Match AI") TM_L("Stand")
        TM_LABELS_END
        TM_LABELS_BEGIN(kLeadInLabels)
            TM_L("Off") TM_L("15f") TM_L("30f") TM_L("60f")
        TM_LABELS_END
        TM_LABELS_BEGIN(kAutoRetryLabels)
            TM_L("Manual") TM_L("Combo Ends") TM_L("10s") TM_L("20s")
        TM_LABELS_END
        TM_LABELS_BEGIN(kSpeedLabels)
            TM_L("1x") TM_L("2x") TM_L("4x") TM_L("8x")
        TM_LABELS_END
        TM_LABELS_BEGIN(kTakeoverCtrlFallback)
            TM_L("From Replay")
        TM_LABELS_END

        // Plain Smash English descriptions for Replay tab rows and Left Rail items (packed NUL-separated).
        static const char kReplayDescs[] =
            "Leave live Takeover and resume watching the replay.\0"
            "Pick a player with Left/Right, then press A to take live control.\0"
            "Enable or disable Takeover controls and HUD (saved to SD).\0"
            "Use the replay's controls or a saved Brawl tag's layout and rumble.\0"
            "Control your 2v2 teammate via Original Inputs, AI, or a second controller.\0"
            "Original Inputs replays the opponent's moves, then hands off to Training CPU.\0"
            "Rewind and play a brief visual lead-in before handing you control.\0"
            "Choose whether a live try resets manually or auto-retries.\0"
            "Adjust passive replay playback speed while watching.\0"
            "Drop a gold bookmark on the timeline at the current frame.\0"
            "Save this moment (positions and opponent inputs) as a recording.\0"
            "Open Brawl's native pause screen to move the camera.\0"
            "Exit this replay and return to Vault Replays.\0"
            "Takeover controls, opponent behavior, lead-in, speed, and bookmarks.\0"
            "Study visuals: Hitboxes, DI Display, Frame Meter, Input Viewer, and Debug.\0"
            "Live text-card OSDs for L-Cancel, Wavedash, Advantage, and tech timing.\0";

        static const char* replayDescAt(int idx)
        {
            const char* p = kReplayDescs;
            while (idx > 0)
            {
                while (*p != '\0') p++;
                p++;
                idx--;
            }
            return p;
        }

        struct RepeatState {
            u16 held;
        };

        struct ReplayMenuNet {
            const ui::Page* pages[kReplayPageCount];
            ui::Page mainPage;
            ui::Page visualPage;
            ui::Option mainRows[kReplayMainRowCount];
            ui::Option visualRows[kReplayVisRowCount];
            ui::MenuAction railUtils[kReplayUtilCount];
            ui::MenuState state;
            char takeOverBuf[game::kReplayMaxPlayers][24];
            const char* takeOverLabels[game::kReplayMaxPlayers];
            u8 occupiedPlayerNo[game::kReplayMaxPlayers];
            u8 occupiedCount;
            char mateBuf[8][16];
            const char* mateLabels[12];
            u8 mateCodes[12]; // 0..3 = ReplayTeammateMode, 0x80|port = Co-Op partner port
            u8 mateCount;
            char bookmarkLabel[16];
            u8 ownerPort;
            u8 closingTicks;
            u8 nextCatHold;
            bool nextCatUsedFast;
            bool open;
            bool installed;
            bool fresh;
            bool closePending;
            u32 prevHeld[iface::kPadCount];
            RepeatState repeat[4]; // up, down, left, right
            RepeatState cRepeat[2];
            game::MatchState lastMatch;
        };

        static ReplayMenuNet* s_rm = NULL;
        static ui::MenuScope s_scope;

        static int stepRepeat(RepeatState& r, bool down, bool fast)
        {
            if (!down)
            {
                r.held = 0u;
                return 0;
            }
            r.held++;
            int after = static_cast<int>(r.held) - 1;
            if (after == 0) return 1;
            if (fast) return (after % ui::style::kRepeatFast) == 0 ? 1 : 0;
            return (after >= ui::style::kRepeatStart
                    && ((after - ui::style::kRepeatStart) % ui::style::kRepeatEvery) == 0)
                       ? 1
                       : 0;
        }

        static bool isTakeoverActive()
        {
            return game::replayCoreState().phase == game::kReplayActive;
        }

        static bool isWatchPhase()
        {
            return game::replayCoreState().phase == game::kReplayWatching;
        }

        static bool hasOccupiedFighters()
        {
            return s_rm != NULL && s_rm->occupiedCount > 0u;
        }

        static bool isTakeoverEnabled()
        {
            return main::settings().controls.replayTakeover != 0;
        }

        static bool canTakeOverRow()
        {
            return isTakeoverEnabled() && hasOccupiedFighters();
        }

        static bool isReplaySavestateSupported()
        {
            if (s_rm == NULL) return false;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            return core.sourceKind == game::kReplaySrcExternalBridge
                   || game::replaySavestateAllowed(core, static_cast<int>(s_rm->occupiedCount));
        }

        static bool canSavestateOption()
        {
            return isTakeoverEnabled() && isReplaySavestateSupported();
        }

        static bool canTeammateRow()
        {
            if (s_rm == NULL || !isTakeoverEnabled()) return false;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            if (core.isTeams == 0u || s_rm->mateCount == 0u) return false;
            u8 occ = 0u;
            for (u8 i = 0u; i < s_rm->occupiedCount; i++)
            {
                occ |= static_cast<u8>(1u << s_rm->occupiedPlayerNo[i]);
            }
            int activeP = (core.phase == game::kReplayActive) ? static_cast<int>(core.targetPlayer)
                                                              : static_cast<int>(core.armedPlayer);
            return game::replayFindTeammate(core, activeP, occ) >= 0;
        }

        static void syncTeammateChoices()
        {
            if (s_rm == NULL) return;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            u8 count = 0u;
            u8 dynIdx = 0u;
            u8 selIdx = 0u;
            if (core.sourceKind == game::kReplaySrcSdBrep)
            {
                s_rm->mateLabels[count] = "Original Inputs";
                s_rm->mateCodes[count++] = static_cast<u8>(game::kReplayMateReplaySlice);
            }
            static const char* const kBaseLabels[3] = {"Match AI", "Stand", "Training CPU"};
            for (u8 i = 0u; i < 3u; i++)
            {
                s_rm->mateLabels[count] = kBaseLabels[i];
                s_rm->mateCodes[count++] = static_cast<u8>(i + 1u);
            }
            u8 conn = game::replayConnectedPortsMask();
            int ownerP = (core.phase == game::kReplayActive) ? static_cast<int>(core.livePort)
                                                             : static_cast<int>(s_rm->ownerPort);
            for (int port = 0; port < game::kReplayMaxPorts && count < 12u && dynIdx < 8u; port++)
            {
                if (port == ownerP) continue;
                bool isAssigned = (core.coopPartnerPort == static_cast<u8>(port));
                if ((conn & (1u << port)) == 0u && !isAssigned) continue;
                if (game::replayPortHasHuman(core, port) && !isAssigned) continue;
                snprintf(s_rm->mateBuf[dynIdx], sizeof(s_rm->mateBuf[dynIdx]),
                         port < 4 ? "Co-Op Port %d" : "Co-Op Wii %d", port < 4 ? (port + 1) : (port - 3));
                s_rm->mateLabels[count] = s_rm->mateBuf[dynIdx++];
                s_rm->mateCodes[count++] = static_cast<u8>(0x80u | static_cast<u8>(port));
            }
            u8 wantCode = (core.coopPartnerPort < game::kReplayMaxPorts)
                              ? static_cast<u8>(0x80u | core.coopPartnerPort)
                              : core.teammateMode;
            if (wantCode == static_cast<u8>(game::kReplayMateReplaySlice)
                && core.sourceKind != game::kReplaySrcSdBrep)
            {
                wantCode = static_cast<u8>(game::kReplayMateGameAi);
            }
            for (u8 i = 0u; i < count; i++)
            {
                if (s_rm->mateCodes[i] == wantCode)
                {
                    selIdx = i;
                    break;
                }
            }
            s_rm->mateCount = count;
            s_rm->mainRows[kRmTeammate].max = static_cast<s16>(count > 0u ? (count - 1u) : 0u);
            ui::menuScratch()[ui::kReplayMateScratchOffset] = selIdx;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static void syncTakeOverTargets()
        {
            if (s_rm == NULL) return;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            u8 count = 0u;
            u8 selIdx = 0u;
            u8 curTarget = core.armedPlayer;
            for (int p = 0; p < game::kReplayMaxPlayers; p++)
            {
                bool found = false;
                for (int i = 0; i < n; i++)
                {
                    if (refs[i].playerNo == p)
                    {
                        found = true;
                        break;
                    }
                }
                if (!found) continue;
                s_rm->occupiedPlayerNo[count] = static_cast<u8>(p);
                const char* fname = fighterNameForPlayer(p);
                if (strcmp(fname, "Mr. Game & Watch") == 0)
                {
                    fname = "G&W";
                }
                snprintf(s_rm->takeOverBuf[count], sizeof(s_rm->takeOverBuf[count]), "P%d %s", p + 1, fname);
                s_rm->takeOverLabels[count] = s_rm->takeOverBuf[count];
                if (static_cast<u8>(p) == curTarget)
                {
                    selIdx = count;
                }
                count++;
            }
            if (count == 0u)
            {
                s_rm->occupiedPlayerNo[0] = 0u;
                strcpy(s_rm->takeOverBuf[0], "P1");
                s_rm->takeOverLabels[0] = s_rm->takeOverBuf[0];
                count = 1u;
                selIdx = 0u;
            }
            s_rm->occupiedCount = count;
            s_rm->mainRows[kRmTakeOver].max = static_cast<s16>(count > 0u ? (count - 1u) : 0u);
            ui::menuScratch()[ui::kReplayTargetScratchOffset] = selIdx;
        }

        static void syncScratchFromCore()
        {
            if (s_rm == NULL) return;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            u8* sc = ui::menuScratch();
            syncTakeOverTargets();
            syncTeammateChoices();
            sc[ui::kReplayOppScratchOffset] = game::replayOppModeToMenuIdx(core.opponentMode);
            u8 leadIdx = 0u;
            if (core.keyframes.prerollFrames >= 60u) leadIdx = 3u;
            else if (core.keyframes.prerollFrames >= 30u) leadIdx = 2u;
            else if (core.keyframes.prerollFrames >= 15u) leadIdx = 1u;
            sc[ui::kReplayLeadInScratchOffset] = leadIdx;
            sc[ui::kReplayAutoRetryScratchOffset] =
                core.tryEndMode < game::kReplayTryEndCount ? core.tryEndMode : 0u;
            u8 spdIdx = 0u;
            if (core.fastForwardMult >= 8u) spdIdx = 3u;
            else if (core.fastForwardMult >= 4u) spdIdx = 2u;
            else if (core.fastForwardMult >= 2u) spdIdx = 1u;
            sc[ui::kReplaySpeedScratchOffset] = spdIdx;
            sc[ui::kReplayToggleScratchOffset] = main::settings().controls.replayTakeover != 0 ? 1u : 0u;
            sc[ui::kReplayControlsScratchOffset] = static_cast<u8>(
                game::tags::findIndex(game::tags::liveRecords(), main::settings().replayControls.tag));
            if (core.markers.bookmarkCount > 0u)
            {
                snprintf(s_rm->bookmarkLabel, sizeof(s_rm->bookmarkLabel), "%u saved",
                         static_cast<unsigned>(core.markers.bookmarkCount));
            }
            else
            {
                s_rm->bookmarkLabel[0] = '\0';
            }
            bool canSavestateRetry = (core.phase == game::kReplayActive)
                                     && (core.sourceKind == game::kReplaySrcExternalBridge
                                         || game::replaySavestateAllowed(core, static_cast<int>(s_rm->occupiedCount)));
            bool canLiteReset = (core.phase == game::kReplayActive) && !canSavestateRetry && core.liteResetReady != 0u;
            s_scope.zActionLabel = canSavestateRetry ? "Retry" : (canLiteReset ? "Reset" : NULL);
        }

        static bool pushScratchToCore()
        {
            const u8* sc = ui::menuScratch();
            static const u8 kLeadFrames[4] = {0u, 15u, 30u, 60u};
            static const u8 kSpdMults[4] = {1u, 2u, 4u, 8u};
            u8 oppMode = game::replayMenuIdxToOppMode(sc[ui::kReplayOppScratchOffset]);
            u8 lead = kLeadFrames[sc[ui::kReplayLeadInScratchOffset] & 3u];
            u8 retry = sc[ui::kReplayAutoRetryScratchOffset] < game::kReplayTryEndCount
                           ? sc[ui::kReplayAutoRetryScratchOffset]
                           : 0u;
            u8 spd = kSpdMults[sc[ui::kReplaySpeedScratchOffset] & 3u];
            bool tkOn = sc[ui::kReplayToggleScratchOffset] != 0u;
            return game::replayMenuSyncSettings(oppMode, lead, retry, spd, tkOn);
        }

        static void onSettingsChanged()
        {
            bool shouldClose = pushScratchToCore();
            if (s_rm != NULL)
            {
                if (shouldClose)
                {
                    s_rm->closePending = true;
                }
                syncScratchFromCore();
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        static void onTakeoverControlsChanged()
        {
            u8 idx = ui::menuScratch()[ui::kReplayControlsScratchOffset];
            u16* dst = main::settings().replayControls.tag;
            const u8* rec = game::tags::recordAtIndex(game::tags::liveRecords(), static_cast<int>(idx));
            if (rec != NULL)
            {
                game::tags::nameOf(rec, dst);
            }
            else
            {
                memset(dst, 0, sizeof(main::settings().replayControls.tag));
            }
            game::replayApplyTakeoverControlsLive();
        }

        static void onTeammateChanged()
        {
            if (s_rm == NULL) return;
            u8 idx = ui::menuScratch()[ui::kReplayMateScratchOffset];
            if (idx >= s_rm->mateCount) return;
            u8 code = s_rm->mateCodes[idx];
            if ((code & 0x80u) != 0u)
            {
                game::replayMenuSyncTeammate(game::replayCoreState().teammateMode, static_cast<u8>(code & 0x07u));
            }
            else
            {
                game::replayMenuSyncTeammate(code, 0xFFu);
            }
            syncScratchFromCore();
        }

        static void onTargetMoved()
        {
            if (s_rm == NULL) return;
            u8 idx = ui::menuScratch()[ui::kReplayTargetScratchOffset];
            if (idx < s_rm->occupiedCount)
            {
                game::replayMenuSetArmedPlayer(s_rm->occupiedPlayerNo[idx]);
            }
        }

        static void onReturnToWatch()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayMenuActionReturnWatch();
        }

        static void onBookmark()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayMenuActionBookmark();
        }

        static void onExportMoment()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayMenuActionExport();
        }

        static void onBrawlPause()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayMenuActionVanillaPause();
        }

        static void onReturnVault()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayExitToVault();
        }

        static void onZRetry()
        {
            if (s_rm != NULL) s_rm->closePending = true;
            game::replayMenuActionRetry();
        }

        static bool replayHideOption(u8 pageId, const ui::Option& o)
        {
            if (pageId == ui::pages::P_HUD_OVERLAYS && o.kind == ui::kKindMenu)
            {
                return o.max == ui::pages::P_COMBO_METERS || o.max == ui::pages::P_P1_OVERLAYS
                       || o.max == ui::pages::P_CPU_OVERLAYS;
            }
            if ((o.flags & ui::kFlagScratch) != 0)
            {
                return false;
            }
            struct HiddenField {
                u8 page;
                u16 off;
            };
            static const HiddenField kHidden[] = {
                {ui::pages::P_OSD_MENU, static_cast<u16>(offsetof(main::Settings, osd.suggestedOsds))},
                {ui::pages::P_OSD_MENU, static_cast<u16>(offsetof(main::Settings, inputViewerOpts.autoFade))},
                {ui::pages::P_OSD_INDIVIDUAL, static_cast<u16>(offsetof(main::Settings, cpu.options.techTrackerOsd))},
                {ui::pages::P_HUD_OVERLAYS, static_cast<u16>(offsetof(main::Settings, osd.timingBar))},
                {ui::pages::P_HUD_OVERLAYS, static_cast<u16>(offsetof(main::Settings, osd.movementFx))},
                {ui::pages::P_HUD_OVERLAYS, static_cast<u16>(offsetof(main::Settings, osdPresets.movementFxStyle))},
                {ui::pages::P_HUD_OVERLAYS, static_cast<u16>(offsetof(main::Settings, inputViewerOpts.threatRange))},
                {ui::pages::P_DEBUG, static_cast<u16>(offsetof(main::Settings, stageOptions.ledgeGrabBox))},
                {ui::pages::P_DEBUG, static_cast<u16>(offsetof(main::Settings, display.heatmap))},
                {ui::pages::P_DEBUG, static_cast<u16>(offsetof(main::Settings, display.heatmapBounds))},
                {ui::pages::P_DEBUG, static_cast<u16>(offsetof(main::Settings, display.models))}
            };
            for (u32 i = 0u; i < sizeof(kHidden) / sizeof(kHidden[0]); i++)
            {
                if (kHidden[i].page == pageId && kHidden[i].off == o.offset)
                {
                    return true;
                }
            }
            return false;
        }

        static const char* replayOptionDesc(u8 pageId, u8 row, const ui::Option*)
        {
            if (pageId == 0xFFu)
            {
                if (row < kReplayCatCount)
                {
                    return replayDescAt(kReplayMainRowCount + row);
                }
                if (row < (kReplayCatCount + kReplayUtilCount))
                {
                    return replayDescAt(kRmBrawlPause + (row - kReplayCatCount));
                }
                return NULL;
            }
            if (pageId == kReplayPageMain)
            {
                if (row == kRmTakeOver && s_rm != NULL && s_rm->state.controllerType == gfPadType::WIIMOTE)
                {
                    return "Pick a player with Left/Right, then press 2 to take live control.";
                }
                return row < kReplayMainRowCount ? replayDescAt(row) : NULL;
            }
            if (pageId == kReplayPageVisuals)
            {
                return row < kReplayVisRowCount ? optionDesc(ui::pages::P_DISPLAY, kReplayVisDisplayRows[row]) : NULL;
            }
            return NULL;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static void buildPages(ReplayMenuNet& net)
        {
            const ui::Page* const* base = ui::labMenu().pages;
            for (int i = 0; i < ui::pages::P_COUNT; i++)
            {
                net.pages[i] = base[i];
            }
            net.pages[kReplayPageMain] = &net.mainPage;
            net.pages[kReplayPageVisuals] = &net.visualPage;

            static const ui::Option kMainRowTemplates[kReplayMainRowCount] = {
                TM_ROW(ui::kKindFunc, ui::kFlagHideWhenDisabled, 0, 0, 0, 0,
                       "Return to Watch", NULL, onReturnToWatch, game::replayCanReturnToWatch),
                TM_ROW(ui::kKindChoice, ui::kFlagScratch, ui::kReplayTargetScratchOffset, 0, 0, 0,
                       "Take Over", NULL, onTargetMoved, canTakeOverRow),
                TM_ROW(ui::kKindToggle, ui::kFlagScratch, ui::kReplayToggleScratchOffset, 0, 1, 1,
                       "Replay Takeover", NULL, onSettingsChanged, NULL),
                TM_ROW_CHOICE_P(ui::kFlagScratch, ui::kReplayControlsScratchOffset, 1, 0, "Takeover Controls",
                                kTakeoverCtrlFallback, onTakeoverControlsChanged, isTakeoverEnabled),
                TM_ROW(ui::kKindChoice, ui::kFlagScratch | ui::kFlagHideWhenDisabled, ui::kReplayMateScratchOffset, 0,
                       0, 0, "Teammate", NULL, onTeammateChanged, canTeammateRow),
                TM_ROW_CHOICE_P(ui::kFlagScratch, ui::kReplayOppScratchOffset, 4, 0, "Opponent",
                                kOppLabels, onSettingsChanged, isTakeoverEnabled),
                TM_ROW_CHOICE_P(ui::kFlagScratch | ui::kFlagHideWhenDisabled, ui::kReplayLeadInScratchOffset, 4, 2,
                                "Lead-In", kLeadInLabels, onSettingsChanged, canSavestateOption),
                TM_ROW_CHOICE_P(ui::kFlagScratch | ui::kFlagHideWhenDisabled, ui::kReplayAutoRetryScratchOffset, 4, 0,
                                "Auto-Retry", kAutoRetryLabels, onSettingsChanged, canSavestateOption),
                TM_ROW_CHOICE_P(ui::kFlagScratch, ui::kReplaySpeedScratchOffset, 4, 0, "Playback Speed",
                                kSpeedLabels, onSettingsChanged, isWatchPhase),
                TM_FUNC("Bookmark Frame", onBookmark),
                TM_ROW(ui::kKindFunc, 0, 0, 0, 0, 0, "Export Moment", NULL, onExportMoment, isTakeoverActive),
                TM_ROW(ui::kKindFunc, ui::kFlagTabsOnly, 0, 0, 0, 0, "Brawl Pause", NULL, onBrawlPause, NULL),
                TM_ROW(ui::kKindFunc, ui::kFlagTabsOnly, 0, 0, 0, 0, "Return to Vault", NULL, onReturnVault, NULL)
            };
            memcpy(net.mainRows, kMainRowTemplates, sizeof(net.mainRows));
            net.mainRows[kRmTakeOver].data = net.takeOverLabels;
            net.mainRows[kRmTeammate].data = net.mateLabels;
            net.mainRows[kRmBookmark].data = net.bookmarkLabel;

            net.mainPage.title = "Replay";
            net.mainPage.options = net.mainRows;
            net.mainPage.count = kReplayMainRowCount;

            // Compose Visuals tab directly from P_DISPLAY options.
            const ui::Page* disp = base[ui::pages::P_DISPLAY];
            u8 vCount = 0u;
            if (disp != NULL && disp->options != NULL)
            {
                for (int i = 0; i < kReplayVisRowCount; i++)
                {
                    u8 src = kReplayVisDisplayRows[i];
                    if (src < disp->count)
                    {
                        net.visualRows[vCount++] = disp->options[src];
                    }
                }
            }
            net.visualPage.title = "Visuals";
            net.visualPage.options = net.visualRows;
            net.visualPage.count = vCount;

            net.railUtils[0].name = "Brawl Pause";
            net.railUtils[0].label = NULL;
            net.railUtils[0].onSelect = onBrawlPause;
            net.railUtils[1].name = "Return to Vault";
            net.railUtils[1].label = NULL;
            net.railUtils[1].onSelect = onReturnVault;

            memset(&s_scope, 0, sizeof(s_scope));
            s_scope.hiddenPagesLo =
                (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
                | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_STAGE_CAST)
                | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_FIGHTER_SWAP) | (1u << ui::pages::P_OLIMAR)
                | (1u << ui::pages::P_RESET_DATA) | (1u << ui::pages::P_SAVESTATES) | (1u << ui::pages::P_LAB_ITEMS);
            s_scope.hideOption = replayHideOption;
            s_scope.zActionLabel = NULL;
            s_scope.onZAction = onZRetry;
            s_scope.optionDesc = replayOptionDesc;
            s_scope.hideBrawlTraining = true;
            s_scope.hideCredits = true;
            s_scope.hideResetSettings = true;
            s_scope.directGlobalOsds = true;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        static void ensureInstalled()
        {
            if (s_rm == NULL || s_rm->installed)
            {
                return;
            }
#ifdef __MWERKS__
            if (!ui::pages::pageStringsReady())
            {
                return;
            }
#endif
            const ui::MenuDef& curDef = ui::labMenu();
            if (curDef.pages == NULL || curDef.pages[ui::pages::P_DISPLAY] == NULL
                || curDef.pages[ui::pages::P_DISPLAY]->options == NULL)
            {
                return;
            }
            buildPages(*s_rm);
            ui::setLabMenuPages(s_rm->pages, kReplayPageCount);
            ui::setLabMenuLayout(kReplayCatCount, kReplayCatPages, kReplayTabLabels, kReplayUtilCount, s_rm->railUtils);
            ui::setMenuScope(&s_scope);
            s_rm->installed = true;
            s_rm->fresh = true;
        }
    }

    void replayMenuAttach()
    {
        if (s_rm != NULL)
        {
            return;
        }
        s_rm = static_cast<ReplayMenuNet*>(allocNetZero(static_cast<u32>(sizeof(ReplayMenuNet))));
        if (s_rm == NULL)
        {
            TM_LOG("replay menu: alloc failed\n");
            return;
        }
        s_rm->fresh = true;
        ensureInstalled();
    }

    void replayMenuDetach()
    {
        if (s_rm == NULL)
        {
            return;
        }
        if (ui::menuScope() == &s_scope)
        {
            ui::setMenuScope(NULL);
        }
        if (ui::labMenu().pages == s_rm->pages)
        {
            ui::resetLabMenuLayout();
        }
        void* slot = s_rm;
        s_rm = NULL;
        freeNetSlot(&slot);
    }

    bool replayMenuOpen(int ownerPort, const gfPadStatus* pads, const game::MatchState& match, int)
    {
        if (s_rm == NULL)
        {
            TM_LOG("replay menu: open blocked (s_rm=NULL)\n");
            return false;
        }
        ensureInstalled();
        if (!s_rm->installed)
        {
            TM_LOG("replay menu: open blocked (not installed)\n");
            return false;
        }
        {
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            if (core.phase == game::kReplayActive)
            {
                game::replayMenuSetArmedPlayer(core.targetPlayer);
            }
        }
        s_rm->ownerPort = static_cast<u8>(ownerPort >= 0 && ownerPort < iface::kPadCount ? ownerPort : 0);
        syncScratchFromCore();
        s_rm->open = true;
        s_rm->closePending = false;
        s_rm->nextCatHold = 0u;
        s_rm->nextCatUsedFast = false;
        s_rm->lastMatch = match;
        memset(s_rm->repeat, 0, sizeof(s_rm->repeat));
        memset(s_rm->cRepeat, 0, sizeof(s_rm->cRepeat));
        memset(s_rm->prevHeld, 0, sizeof(s_rm->prevHeld));
#ifdef __MWERKS__
        if (pads != NULL)
        {
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (game::padConnectedInMatch(p, pads[p]))
                {
                    s_rm->prevHeld[p] = pads[p].m_buttonsCurrentFrame.bits;
                    if (p == static_cast<int>(s_rm->ownerPort))
                    {
                        s_rm->prevHeld[p] |= game::inMatchPad(pads[p].m_controllerType).start;
                    }
                }
            }
            if (game::padConnectedInMatch(s_rm->ownerPort, pads[s_rm->ownerPort]))
            {
                s_rm->state.controllerType = static_cast<u8>(pads[s_rm->ownerPort].m_controllerType);
            }
        }
#else
        (void)pads;
#endif
        if (s_rm->fresh)
        {
            ui::menuReset(ui::labMenu(), s_rm->state);
            s_rm->fresh = false;
        }
        else
        {
            ui::menuEnsurePaneFocus(ui::labMenu(), s_rm->state);
            // Always enter deterministically on Left Rail in Sidebar mode (Start -> Up -> A exits cleanly).
            if (main::settings().controls.menuStyle != main::kMenuStyleTabs)
            {
                s_rm->state.railFocus = true;
                s_rm->state.railCursor = s_rm->state.category;
            }
        }
        s_rm->closingTicks = 0u;
        s_rm->state.openStart = true;
        ui::menuAnim(true);
        ui::menuSound(game::kSoundOpen);
        return true;
    }

    void replayMenuClose(bool playCloseSound)
    {
        if (s_rm == NULL || !s_rm->open)
        {
            return;
        }
        s_rm->open = false;
        s_rm->closePending = false;
        s_rm->closingTicks = 4u;
        if (playCloseSound)
        {
            ui::menuSound(game::kSoundClose);
        }
        ui::menuAnim(false);
        storage::settingsMenuClosed();
    }

    bool replayMenuIsOpen()
    {
        return s_rm != NULL && s_rm->open;
    }

    bool replayMenuStep(gfPadStatus* pads, const game::MatchState& match, int)
    {
        if (s_rm == NULL || !s_rm->open || pads == NULL)
        {
            return false;
        }
#ifdef __MWERKS__
        s_rm->lastMatch = match;
        syncScratchFromCore();

        // Snapshot buttons across all ports and detect fresh presses.
        u32 held[iface::kPadCount];
        u32 pressed[iface::kPadCount];
        for (int p = 0; p < iface::kPadCount; p++)
        {
            bool conn = game::padConnectedInMatch(p, pads[p]);
            held[p] = conn ? pads[p].m_buttonsCurrentFrame.bits : 0u;
            pressed[p] = conn ? (held[p] & ~s_rm->prevHeld[p]) : 0u;
            s_rm->prevHeld[p] = held[p];
        }

        // Start on any connected port closes immediately.
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (pressed[p] == 0u) continue;
            const game::InMatchPad& m = game::inMatchPad(pads[p].m_controllerType);
            if ((pressed[p] & m.start) != 0u)
            {
                replayMenuClose(true);
                return false;
            }
        }

        u8 op = s_rm->ownerPort;
        if (op >= iface::kPadCount || !game::padConnectedInMatch(op, pads[op]))
        {
            // Owner disconnected: let any connected port take ownership on a fresh press.
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (pressed[p] != 0u)
                {
                    s_rm->ownerPort = static_cast<u8>(p);
                    op = static_cast<u8>(p);
                    break;
                }
            }
            if (op >= iface::kPadCount || !game::padConnectedInMatch(op, pads[op]))
            {
                return true;
            }
        }

        const gfPadStatus& pad = pads[op];
        const game::InMatchPad& map = game::inMatchPad(pad.m_controllerType);
        s_rm->state.controllerType = static_cast<u8>(pad.m_controllerType);

        // Start -> Z Quick-Retry during Live Takeover.
        if ((pressed[op] & map.pauseLab) != 0u && s_scope.zActionLabel != NULL && s_scope.onZAction != NULL)
        {
            ui::menuSound(game::kSoundConfirm);
            replayMenuClose(false);
            s_scope.onZAction();
            return false;
        }

        bool up = (held[op] & game::kPadDUp) != 0u || pad.m_stickY > kStickDeadZone;
        bool down = (held[op] & game::kPadDDown) != 0u || pad.m_stickY < -kStickDeadZone;
        bool left = (held[op] & game::kPadDLeft) != 0u || pad.m_stickX < -kStickDeadZone;
        bool right = (held[op] & game::kPadDRight) != 0u || pad.m_stickX > kStickDeadZone;
        bool anyDir = up || down || left || right;
        bool fast = (held[op] & map.fastRepeat) != 0u
                    || game::analogTriggerHeld(pad.m_controllerType, pad.m_rTriggerAnalog);
        bool tabs = (main::settings().controls.menuStyle == main::kMenuStyleTabs);

        ui::MenuInput mi;
        memset(&mi, 0, sizeof(mi));
        mi.up = stepRepeat(s_rm->repeat[0], up && !down, false);
        mi.down = stepRepeat(s_rm->repeat[1], down && !up, false);
        mi.left = stepRepeat(s_rm->repeat[2], left && !right, fast);
        mi.right = stepRepeat(s_rm->repeat[3], right && !left, fast);
        mi.a = (pressed[op] & game::kPadA) != 0u;
        mi.b = (pressed[op] & game::kPadB) != 0u;
        mi.upHeld = up && !down;
        mi.downHeld = down && !up;
        mi.fastStep = fast;
        mi.prevCat = tabs && (pressed[op] & map.prevCat) != 0u;
        if (tabs && map.nextCat != 0u)
        {
            if ((map.nextCat & map.fastRepeat) == 0u)
            {
                mi.nextCat = (pressed[op] & map.nextCat) != 0u;
                s_rm->nextCatHold = 0u;
                s_rm->nextCatUsedFast = false;
            }
            else
            {
                bool nextHeld = (held[op] & map.nextCat) != 0u;
                if (nextHeld)
                {
                    if (s_rm->nextCatHold == 0u)
                    {
                        if ((pressed[op] & map.nextCat) != 0u)
                        {
                            s_rm->nextCatHold = 1u;
                            s_rm->nextCatUsedFast = anyDir || mi.prevCat;
                        }
                    }
                    else
                    {
                        if (anyDir || mi.prevCat)
                        {
                            s_rm->nextCatUsedFast = true;
                        }
                        if (s_rm->nextCatHold < 255u)
                        {
                            s_rm->nextCatHold++;
                        }
                    }
                }
                else if (s_rm->nextCatHold > 0u)
                {
                    if (!s_rm->nextCatUsedFast && s_rm->nextCatHold <= ui::style::kRepeatStart)
                    {
                        mi.nextCat = true;
                    }
                    s_rm->nextCatHold = 0u;
                    s_rm->nextCatUsedFast = false;
                }
            }
        }
        else
        {
            s_rm->nextCatHold = 0u;
            s_rm->nextCatUsedFast = false;
        }
        bool cUp = pad.m_subStickY > kStickDeadZone;
        bool cDn = pad.m_subStickY < -kStickDeadZone;
        if (stepRepeat(s_rm->cRepeat[0], cUp && !cDn, false) != 0) mi.pageStep = -1;
        else if (stepRepeat(s_rm->cRepeat[1], cDn && !cUp, false) != 0) mi.pageStep = 1;

        // Intercept A on the Take Over row: engage Takeover immediately on the selected port!
        if (mi.a && !s_rm->state.railFocus && ui::currentPage(s_rm->state) == kReplayPageMain
            && s_rm->state.cursor[kReplayPageMain] == kRmTakeOver && canTakeOverRow())
        {
            u8 idx = ui::menuScratch()[ui::kReplayTargetScratchOffset];
            int targetP = (idx < s_rm->occupiedCount) ? static_cast<int>(s_rm->occupiedPlayerNo[idx]) : 0;
            const game::ReplayTakeoverCore& core = game::replayCoreState();
            ui::menuSound(game::kSoundConfirm);
            replayMenuClose(false);
            if (!(core.phase == game::kReplayActive && static_cast<int>(core.targetPlayer) == targetP))
            {
                game::replayMenuActionTakeover(targetP, static_cast<int>(op), match);
            }
            return false;
        }

        bool prevRail = s_rm->state.railFocus;
        if (!ui::menuStep(ui::labMenu(), s_rm->state, mi) && (!s_rm->state.openStart || prevRail))
        {
            replayMenuClose(true);
            return false;
        }
        if (s_rm->closePending)
        {
            replayMenuClose(false);
            return false;
        }
        return true;
#else
        (void)pads;
        (void)match;
        return false;
#endif
    }

    void replayMenuDraw()
    {
        if (s_rm == NULL || !s_rm->installed)
        {
            return;
        }
        if (s_rm->open)
        {
            ui::menuDraw(ui::labMenu(), s_rm->state);
        }
        else if (s_rm->closingTicks > 0u)
        {
            s_rm->closingTicks--;
            ui::menuDrawClosing();
        }
    }

    bool replayMenuWantsDraw()
    {
        return s_rm != NULL && s_rm->installed && (s_rm->open || s_rm->closingTicks > 0u);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static int countReplayInfoRows(const main::InfoSettings& info)
    {
        int n = 0;
        for (int r = 0; r < main::kInfoRows; r++)
        {
            if (info.rows[r] != 0) n++;
        }
        return n;
    }

    bool replayMenuSubmenuSummary(u8 targetPageId, char* buf, u32 cap)
    {
        if (buf == NULL || cap == 0u)
        {
            return false;
        }
        const main::Settings& s = main::settings();
        int strIdx = -1;
        int n = 0;
        bool rowsFmt = false;
        if (targetPageId == ui::pages::P_HUD_OVERLAYS)
        {
            n = (s.general.ledgeHud != 0) + (s.inputViewerOpts.fighterTechOverlay != 0);
            if (n <= 0) strIdx = 5;
        }
        else if (targetPageId == ui::pages::P_P1_INFO || targetPageId == ui::pages::P_CPU_INFO)
        {
            const main::InfoSettings& info = s.info[targetPageId - ui::pages::P_P1_INFO];
            n = countReplayInfoRows(info);
            if (n <= 0) strIdx = 0;
            else if (info.preset > 0 && info.preset < 5) strIdx = 34 + info.preset;
            else rowsFmt = true;
        }
        else if (targetPageId == ui::pages::P_OSD_INDIVIDUAL)
        {
            for (u32 m = ui::activeEffectiveOsdMask(s) & ~ui::kSugTechTracker; m != 0u; m >>= 1)
            {
                n += static_cast<int>(m & 1u);
            }
            if (n <= 0) strIdx = 5;
        }
        else if (targetPageId == ui::pages::P_DEBUG)
        {
            const bool conds[7] = {
                s.inputViewerOpts.hitboxArrows != main::kStudyOff,
                s.display.stageModel == 0 || s.display.effects == 0,
                s.display.envCollision != 0,
                s.display.grabVisualizer != 0,
                s.display.debugOverlay != 0,
                countReplayInfoRows(s.info[0]) > 0 || countReplayInfoRows(s.info[1]) > 0,
                s.display.psaInspector != 0
            };
            static const u8 kIdx[7] = {7, 7, 14, 12, 18, 17, 15};
            int hit = 0;
            for (int i = 0; i < 7; i++)
            {
                if (conds[i])
                {
                    n++;
                    hit = kIdx[i];
                }
            }
            if (n <= 1)
            {
                strIdx = (hit == 15 && s.display.psaInspector != main::kPsaP1) ? 16 : hit;
            }
        }
        else
        {
            return false;
        }
        if (strIdx >= 0)
        {
            snprintf(buf, cap, "%s", extraString(kExtraStrSummaries, static_cast<u8>(strIdx)));
        }
        else
        {
            snprintf(buf, cap, rowsFmt ? "%d Rows" : "%d Active", n);
        }
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
