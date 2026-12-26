#include "extra/pplus_tech_tracker.h"

#include <gm/gm_global.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/auto_fade.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/fighter_tech_eval.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/slideoff_grab_eval.h"
#include "extra/stage_geom.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    namespace {
        struct TechTrackerNet {
#if TM_TEST_TELEMETRY
            TechTrackerBlock block;
#else
            TechSlotStats slots[kTechTrackerMaxPlayers];
#endif
            FighterTechEvalState eval[game::kMaxTracked];
            PivotGrabEval pivotGrab[game::kMaxTracked];
            float prevDamage[game::kMaxTracked];
            u8 prevDamageValid[game::kMaxTracked];
            u8 prevHadItem[game::kMaxTracked];
            s32 itemReleaseFrame[game::kMaxTracked];
#if TM_TEST_TELEMETRY
            u32 resetCount;
#endif
        };

        TechTrackerNet* s_net = NULL;
        TechTrackerNet s_netBuf;

        inline TechSlotStats* netSlots(TechTrackerNet& net)
        {
#if TM_TEST_TELEMETRY
            return net.block.slots;
#else
            return net.slots;
#endif
        }

        void resetAll(TechTrackerNet* const net, bool countReset)
        {
            if (net == NULL)
            {
                return;
            }
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                fighterTechEvalReset(net->eval[i]);
                net->pivotGrab[i].reset();
                net->prevDamage[i] = 0.0f;
                net->prevDamageValid[i] = 0u;
                net->prevHadItem[i] = 0u;
                net->itemReleaseFrame[i] = game::kNoFrame;
            }
#if TM_TEST_TELEMETRY
            if (countReset)
            {
                net->resetCount++;
            }
            memset(&net->block, 0, sizeof(net->block));
            net->block.magic = kTechTrackerMagic;
            net->block.version = kTechTrackerVersion;
            net->block.resetCount = net->resetCount;
#else
            (void)countReset;
            memset(net->slots, 0, sizeof(net->slots));
#endif
            TechSlotStats* slots = netSlots(*net);
            for (int p = 0; p < kTechTrackerMaxPlayers; p++)
            {
                techSlotStatsReset(slots[p]);
            }
        }

#ifndef TM_MODULE_EXTRA
        static const char kTechMenuNames[] =
            "\0JC Shine\0Float Cancel\0Hover & Teleport\0DJC & Armor\0PSI & DJC\0Shellshift\0"
            "Beam & Whip\0SWD & Missiles\0Bomb AGT\0Banana AGT\0Boost & Gyro\0Flip & Tether\0"
            "ASC\0Quick Draw JC\0Glide Cancel\0Glide & Climb\0Farore & Kicks\0IC Desync\0"
            "Tipper\0Hilt Sweetspot\0Sweet Knee\0Rest & Sing\0Misfire\0Cypher & C4\0Judge & Brake\0Spinshot\0"
            "Pluck & Whistle\0Up-B Wall Jump\0Giant Punch\0Cutter Dash\0QAC\0Fortress Hog\0"
            "Shoulder Bash\0Waddle Dash\0Needle Cancel\0Glide Turn\0Float & Choke";
#endif

        const char* uniqueFighterMenuLabel(int ftKind)
        {
            static const u8 kIdx[50] = {
                28, 29,  9,  8,  4, 30,  1, 31, 23, 21, // 0x00..0x09 (Mario=28, DK=29, Link=9, Samus=8, Yoshi=4, Kirby=30, Fox=1, Pika=31, Luigi=23, Falcon=21)
                 5, 32,  2, 17, 35, 18, 18, 19, 25,  1, // 0x0A..0x13 (Ness=5, Bowser=32, Peach=2, Zelda=17, Sheik=35, ICs=18, Marth=19, G&W=25, Falco=1)
                37, 33, 15, 15, 12, 27,  5, 10,  0, 36, // 0x14..0x1D (Ganon=37, Wario=33, MK/Pit=15, ZSS=12, Olimar=27, Lucas=5, Diddy=10, Charizard=36)
                 6,  7, 34, 13, 14, 11,  0, 22,  3, 20, // 0x1E..0x27 (Squirtle=6, Ivy=7, Dedede=34, Lucario=13, Ike=14, ROB=11, Puff=22, Mewtwo=3, Roy=20)
                 0,  9,  0,  0,  1, 16, 24, 26, 32, 33  // 0x28..0x31 (TL=9, Wolf=1, Knux=16, Snake=24, Sonic=26, GigaBowser=32, WarioMan=33)
            };
            if (ftKind < 0 || ftKind >= 50 || kIdx[ftKind] == 0)
            {
                return NULL;
            }
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrTechNames, kIdx[ftKind]);
#else
            const char* p = kTechMenuNames;
            for (u8 n = kIdx[ftKind]; n > 0; n--)
            {
                while (*p++ != '\0') {}
            }
            return p;
#endif
        }

        gfx::Rgba gradeToOsdColor(u8 grade)
        {
            return grade == kFtTechGradeEmerald ? osd::kGreen : (grade == kFtTechGradeGold ? osd::kYellow : osd::kRed);
        }
    }

    void techTrackerAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        TechTrackerNet* const net = &s_netBuf;
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        resetAll(net, false);
#if TM_TEST_TELEMETRY
        TM_LOG("tech_tracker: debug block at %08x\n", &net->block);
#endif
    }

    void techTrackerDetach()
    {
        resetAll(s_net, false);
        s_net = NULL;
    }

    void techTrackerReset()
    {
        resetAll(s_net, true);
    }

    void techTrackerFrame()
    {
        TechTrackerNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            resetAll(net, true);
        }
#if TM_TEST_TELEMETRY
        net->block.frame = static_cast<u32>(f >= 0 ? f : 0);
#endif

        const u32 effOsdMask = ui::activeEffectiveOsdMask(main::settings());
        const bool postTechOsd = (effOsdMask & ui::kSugTechTracker) != 0u;
        const bool postJcPivotOsd = (effOsdMask & ui::kSugJumpCancel) != 0u;
        const bool postItemOsd = (effOsdMask & ui::kSugItemThrow) != 0u;
        const bool missesOnly = (main::settings().osdPresets.flags & main::kOsdFlagMissesOnly) != 0u;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid)
            {
                continue;
            }
            const game::Tracked* t = ss.tracked;
            if (!techTrackerEligibleSlot(t->used, t->partner, t->playerNo))
            {
                continue;
            }

            if (ss.identityChanged || ss.outOfPlay != 0)
            {
                net->pivotGrab[i].reset();
                net->prevHadItem[i] = 0u;
                net->itemReleaseFrame[i] = game::kNoFrame;
            }
            else
            {
                // General Lab + Curated Z-Catch OSD ("Z-Catch\n%df") inside existing Glide Toss / Items slot.
                u8 hasItem = 0u;
                if (ss.modules != NULL && game::isRam(ss.modules->m_itemManageModule))
                {
                    hasItem = ss.modules->m_itemManageModule->isHaveItem(0u) ? 1u : 0u;
                }
                if (net->prevHadItem[i] != 0u && hasItem == 0u)
                {
                    net->itemReleaseFrame[i] = f;
                }
                else if (net->prevHadItem[i] == 0u && hasItem != 0u && postItemOsd && !missesOnly)
                {
                    const bool recatchWindow = (net->itemReleaseFrame[i] != game::kNoFrame
                                                && (f - net->itemReleaseFrame[i]) >= 1
                                                && (f - net->itemReleaseFrame[i]) <= 60);
                    if (recatchWindow && t->cur.airborne != 0
                        && (t->cur.status < game::kStatusSpecialN || t->cur.status > game::kStatusSpecialLw))
                    {
                        int cf = static_cast<int>(f - net->itemReleaseFrame[i]);
                        osd::post(t->playerNo, osd::kIdItemThrow, osd::kGreen, "Z-Catch\n%df", cf);
                        net->itemReleaseFrame[i] = game::kNoFrame;
                    }
                }
                net->prevHadItem[i] = hasItem;

                // Pivot Grab precision inside existing JC / Pivot Grab OSD slot (0 new rows).
                if (postJcPivotOsd)
                {
                    PivotGrabInput pgi;
                    memset(&pgi, 0, sizeof(pgi));
                    pgi.frame = f;
                    pgi.status = t->cur.status;
                    pgi.outOfPlay = ss.outOfPlay;
                    pgi.lr = ss.lrSign;
                    pgi.stickX = ss.hasBody ? ss.body.stickX : 0.0f;
                    u8 evN = t->eventCount < kSogMaxEvents ? static_cast<u8>(t->eventCount) : static_cast<u8>(kSogMaxEvents);
                    pgi.eventCount = evN;
                    for (u8 k = 0; k < evN; k++)
                    {
                        pgi.events[k].status = t->events[k].status;
                        pgi.events[k].prev = t->events[k].prev;
                    }
                    if (net->pivotGrab[i].step(pgi))
                    {
                        const PivotGrabResult& pg = net->pivotGrab[i].last;
                        // JC Grab is already posted by main/lab_osd.cpp; post Pivot Grab and Dash Grab miss here.
                        if (pg.outcome != kPgEvalJcGrab
                            && !(missesOnly && pg.grade == kSogGradeEmerald))
                        {
                            osd::post(t->playerNo, osd::kIdJumpCancel, gradeToOsdColor(pg.grade), "%s\n%s",
                                      pg.title, pg.detail);
                        }
                    }
                }
            }

            // Multi-tech 45-fighter character-specific OSD (zero "Count:" / zero fake universal techs).
            const int ftKind = ss.ftKind;
            if (!fighterHasUniqueTech(ftKind))
            {
                continue;
            }

            FighterTechEvalInput in;
            memset(&in, 0, sizeof(in));
            in.frame = f;
            in.ftKind = ftKind;
            in.status = t->cur.status;
            in.motionKind = ss.hasBody ? static_cast<s16>(ss.body.motionKind) : -1;
            in.hitlag = t->cur.hitlag;
            in.hitstun = t->cur.hitstun;
            in.airborne = t->cur.airborne;
            in.actionable = t->cur.actionable;
            in.outOfPlay = ss.outOfPlay;
            const bool dealt = (ss.hitDealt != 0);
            in.hitDealt = dealt ? 1 : 0;
            if (dealt)
            {
                const s8 tgt = ss.hitDealtTarget >= 0 ? ss.hitDealtTarget : t->lastDealt.other;
                if (tgt >= 0 && tgt < game::kMaxTracked && snap->slots[tgt].valid
                    && net->prevDamageValid[tgt] != 0u && !snap->slots[tgt].identityChanged)
                {
                    const float dd = snap->slots[tgt].damage - net->prevDamage[tgt];
                    if (dd > 0.0f)
                    {
                        in.hitDamage = dd;
                    }
                }
            }
            in.guardDamage = (t->cur.status == game::kStatusGuardDamage) ? 1 : 0;
            in.jumpGroupOpen = ((t->cur.groups & ((1u << game::kGroupGroundJump) | (1u << game::kGroupAirJumpAerial))) != 0u) ? 1 : 0;
            if (net->prevDamageValid[i] != 0u && !ss.identityChanged && ss.damage > net->prevDamage[i])
            {
                in.selfDamageDelta = ss.damage - net->prevDamage[i];
            }
            in.lr = ss.lrSign;
            in.vx = ss.vx;
            in.animFrame = 0.0f;
            if (ss.hasBody)
            {
                in.x = ss.body.x;
                in.y = ss.body.y;
                in.vy = ss.body.vy;
                in.stickX = ss.body.stickX;
                in.stickY = ss.body.stickY;
                in.animFrame = (ss.body.motionKind >= 0 && ss.body.motionFrame >= 0)
                                   ? static_cast<float>(ss.body.motionFrame + 1)
                                   : 0.0f;
                in.lCancel = ss.body.lCancel > 0 ? 1 : 0;
            }
            if (ss.work != NULL)
            {
                // Compact lookup avoids MWCC .data jump tables over sparse ftKind IDs.
                // mode: 0=LA-Bit->workBit, 1=RA-Bit->workBit, 2=LA-Basic->workInt, 3=LA-Float->workFloat,
                //       4=LA-Bit->workBit2, 5=RA-Bit->workBit2, 6=LA-Basic->workInt2, 7=RA-Basic->workInt2
                static const struct { u8 kind; u8 mode; u8 idx; } kWorkSpec[] = {
                    { kFtEvalMario,     0u, 117u },
                    { kFtEvalKirby,     0u, 119u },
                    { kFtEvalPikachu,   1u, 28u  },
                    { kFtEvalYoshi,     1u, 33u  },
                    { kFtEvalYoshi,     5u, 17u  },
                    { kFtEvalNess,      1u, 33u  },
                    { kFtEvalNess,      3u, 60u  },
                    { kFtEvalNess,      6u, 55u  },
                    { kFtEvalLucas,     1u, 33u  },
                    { kFtEvalLucas,     6u, 55u  },
                    { kFtEvalLuigi,     0u, 113u },
                    { kFtEvalLuigi,     2u, 91u  },
                    { kFtEvalFalcon,    6u, 67u  },
                    { kFtEvalMewtwo,    6u, 98u  },
                    { kFtEvalIke,       5u, 34u  },
                    { kFtEvalIke,       7u, 13u  },
                    { kFtEvalSnake,     4u, 61u  },
                    { kFtEvalLink,      2u, 81u  },
                    { kFtEvalToonLink,  2u, 81u  },
                    { kFtEvalDiddy,     2u, 81u  },
                    { kFtEvalRob,       2u, 81u  },
                    { kFtEvalSheik,     2u, 64u  },
                    { kFtEvalGameWatch, 2u, 68u  },
                    { kFtEvalIvysaur,   3u, 27u  }
                };
                static const u32 kWorkBase[8] = {
                    0x12000000u, 0x22000000u, 0x10000000u, 0x11000000u,
                    0x12000000u, 0x22000000u, 0x10000000u, 0x20000000u
                };
                for (u32 w = 0; w < sizeof(kWorkSpec) / sizeof(kWorkSpec[0]); w++)
                {
                    if (ftKind != static_cast<int>(kWorkSpec[w].kind))
                    {
                        continue;
                    }
                    const u8 md = kWorkSpec[w].mode;
                    const u32 id = kWorkBase[md] | static_cast<u32>(kWorkSpec[w].idx);
                    if (md <= 1u || md == 4u || md == 5u)
                    {
                        const u8 b = ss.work->isFlag(id) ? 1u : 0u;
                        if (md <= 1u) in.workBit = b;
                        else in.workBit2 = b;
                    }
                    else if (md == 3u)
                    {
                        in.workFloat = ss.work->getFloat(id);
                    }
                    else
                    {
                        const s32 iv = ss.work->getInt(id);
                        if (md == 2u) in.workInt = iv;
                        else in.workInt2 = iv;
                    }
                }
            }
            if (ftKind == kFtEvalSamus && ss.hasBody)
            {
                float bestSq = 1.0e12f;
                for (int j = 0; j < game::kMaxTracked; j++)
                {
                    const ExtraSlotSnap& os = snap->slots[j];
                    if (j == i || !os.valid || os.tracked == NULL || os.tracked->playerNo == t->playerNo
                        || os.tracked->partner || !os.hasBody || os.outOfPlay != 0)
                    {
                        continue;
                    }
                    const float dx = os.body.x - in.x;
                    const float dy = os.body.y - in.y;
                    const float dSq = dx * dx + dy * dy;
                    if (dSq < bestSq)
                    {
                        bestSq = dSq;
                        in.hasOpp = 1;
                        in.oppX = os.body.x;
                        in.oppY = os.body.y;
                    }
                }
            }
            if ((ftKind == kFtEvalNess || ftKind == kFtEvalLucas)
                && t->cur.status == kFteStPsiPktRocket && ss.hasBody)
            {
                StageGeometry geom;
                if (queryStageGeometry(geom, false, false) && geom.hasLedges)
                {
                    const float dl = math::absf(geom.leftLedge.x - in.x);
                    const float dr = math::absf(geom.rightLedge.x - in.x);
                    in.hasLedge = 1;
                    in.ledgeX = dl <= dr ? geom.leftLedge.x : geom.rightLedge.x;
                    in.ledgeY = dl <= dr ? geom.leftLedge.y : geom.rightLedge.y;
                }
            }
            if (ftKind == kFtEvalPopo || ftKind == kFtEvalNana)
            {
                if (game::isRam(g_GameGlobal) && game::isRam(g_GameGlobal->m_modeMelee)
                    && t->playerNo >= 0 && t->playerNo < game::kMaxFighters)
                {
                    const u8 charKind = g_GameGlobal->m_modeMelee->m_playersInitData[t->playerNo].m_characterKind;
                    if (charKind == 0x11 || charKind == 0x12)
                    {
                        in.isSopo = 1;
                    }
                }
                for (int j = 0; j < game::kMaxTracked; j++)
                {
                    const ExtraSlotSnap& ps = snap->slots[j];
                    if (ps.valid && ps.tracked != NULL && ps.tracked->playerNo == t->playerNo && ps.tracked->partner)
                    {
                        in.hasPartner = 1;
                        in.partnerStatus = ps.tracked->cur.status;
                        in.partnerHurt = (ps.tracked->cur.hitstun > 0 || ps.tracked->cur.status == game::kStatusDamage
                                          || ps.tracked->cur.status == game::kStatusDamageAir
                                          || ps.tracked->cur.status == game::kStatusDamageFly) ? 1 : 0;
                        in.partnerGrabbed = (ps.tracked->cur.status == game::kStatusCatchPull
                                             || ps.tracked->cur.status == game::kStatusCatchWait
                                             || ps.tracked->cur.status == game::kStatusThrow) ? 1 : 0;
                        if (ps.hasBody)
                        {
                            in.partnerX = ps.body.x;
                            in.partnerY = ps.body.y;
                        }
                        break;
                    }
                }
            }
            u8 evN = t->eventCount < kFtTechMaxEvents ? static_cast<u8>(t->eventCount)
                                                      : static_cast<u8>(kFtTechMaxEvents);
            in.eventCount = evN;
            for (u8 k = 0; k < evN; k++)
            {
                in.events[k].status = t->events[k].status;
                in.events[k].prev = t->events[k].prev;
                in.events[k].motionKind = t->events[k].motionKind;
                if (t->events[k].status == game::kStatusLandingAttackAir && t->events[k].lCancel > 0)
                {
                    in.lCancel = 1;
                }
            }

            FighterTechEvent ev = fighterTechEvalStep(net->eval[i], in);
            if (ev.fired)
            {
                TechSlotStats& stats = netSlots(*net)[t->playerNo];
                stats.ftKind = static_cast<u8>(ftKind);
                stats.lastFrame = f;
                bool passed = (ev.grade != kFtTechGradeRed);
                if (passed)
                {
                    stats.successes++;
                }
                if (postTechOsd)
                {
                    if (!t->cpu)
                    {
                        autoFadeNotifyRep(passed);
                    }
                    if (autoFadeCurrentFlags().showOsd
                        && !(missesOnly && ev.grade == kFtTechGradeEmerald))
                    {
                        osd::post(t->playerNo, osd::kIdPPlusTech, gradeToOsdColor(ev.grade), "%s\n%s",
                                  ev.title, ev.detail);
                        stats.osdPosted++;
                    }
                }
            }
        }
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            if (snap->slots[i].valid)
            {
                net->prevDamage[i] = snap->slots[i].damage;
                net->prevDamageValid[i] = 1u;
            }
            else
            {
                net->prevDamage[i] = 0.0f;
                net->prevDamageValid[i] = 0u;
            }
        }
    }

    const char* techTrackerHumanFighterLabel()
    {
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL)
        {
            return NULL;
        }
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked == NULL || ss.tracked->cpu || ss.tracked->partner)
            {
                continue;
            }
            const char* lbl = uniqueFighterMenuLabel(ss.ftKind);
            return lbl != NULL ? lbl : "";
        }
        return NULL;
    }

#if TM_TEST_TELEMETRY
    const TechTrackerBlock* techTrackerBlock()
    {
        return s_net != NULL ? &s_net->block : NULL;
    }
#endif
}
}
