#include "main/lab_internal.h"

#include "main/game/advantage.h"
#include "main/game/match.h"
#include "main/game/techniques.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/perf.h"

namespace tm {
namespace lab {
    using main::settings;

    static u32 activeEffectiveOsdMask()
    {
        return ui::activeEffectiveOsdMask(settings(), main::extraLoaded());
    }

    // Frame advantage OSD for the attacker (human or CPU): sign-based colours
    // (+N green, 0 neutral, -N red).
    void detail::onAdvantage(const game::Advantage& r)
    {
        // With the extra module a shield hit's value was shown when it landed
        // (extra/frame_data.h). The measured value checks it: the same is not
        // posted again, a different one is posted marked as actual, even past
        // the display limit (true: dealt with). Past the limit with nothing
        // shown stays unshown, as in ProjectPunch.
        if (main::extraAdvantageMeasured(r) || r.hidden)
        {
            return;
        }
        const u32 eff = activeEffectiveOsdMask();
        if ((eff & (r.shield ? ui::kSugFrameAdvantage : ui::kSugFrameAdvantageHit)) == 0u)
        {
            return;
        }
        osd::post(r.attackerPlayer, r.shield ? osd::kIdFrameAdvantage : osd::kIdFrameAdvantageHit,
                  osd::frameAdvantageColor(r.value), r.shield ? "Shield Adv.\n%+df" : "Hit Adv.\n%+df", r.value);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static osd::Message* postTechFrame(const game::Technique& t, osd::Id id, gfx::Rgba col, const char* title,
                                       gfx::Rgba line1Col = 0)
    {
        osd::Message* m = osd::post(t.player, id, col, "%s\nFrame %d", title, t.frame);
        if (line1Col != 0)
        {
            osd::lineColor(m, 1, line1Col);
        }
        return m;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Suggested-OSD bit per game::TechniqueKind (order matches techniques.h).
    static const u32 kTechSugMask[game::kTechKindCount] = {
        ui::kSugWavedash,      // kTechWavedash
        ui::kSugLCancel,       // kTechLCancel
        ui::kSugActOos,        // kTechActOos
        ui::kSugActOoLag,      // kTechActOoLag
        ui::kSugJumpCancel,    // kTechJumpCancel
        ui::kSugFastfall,      // kTechFastfall
        ui::kSugComboCounter,  // kTechCombo
        ui::kSugSdi,           // kTechSdi
        ui::kSugLedgedashInfo, // kTechCliffwait
        ui::kSugLedgedashInfo, // kTechGalint
        ui::kSugActOoHitstun,  // kTechActOoHitstun
        ui::kSugActOoAirborne, // kTechActOoAirborne
        ui::kSugDashback,      // kTechDashback
        ui::kSugPowershield,   // kTechPowershield
        ui::kSugLockoutTimers, // kTechTechLockout
        ui::kSugItemThrow,     // kTechItemThrow
        ui::kSugBoostGrab,     // kTechBoostGrab
        ui::kSugGrabBreakout   // kTechGrabBreakout
    };

    // Technique OSD messages for the fighter they describe (human or CPU).
    void detail::onTechnique(const game::Technique& t)
    {
        if (t.kind == game::kTechCombo && (t.flag & game::kComboFlagString) == 0 && game::humanPlayer(t.player)
            && t.a > 0 && game::trainingGameMode())
        {
            int hits = static_cast<int>(t.a);
            main::extraRecordMaxComboBest(static_cast<u16>(hits > 65535 ? 65535 : hits));
        }
        if (t.kind >= game::kTechKindCount || (activeEffectiveOsdMask() & kTechSugMask[t.kind]) == 0u)
        {
            return;
        }
        if ((main::settings().osdPresets.flags & main::kOsdFlagMissesOnly) != 0u && game::techniqueIsCleanSuccess(t))
        {
            return;
        }
        osd::Message* m = NULL;
        bool first = t.frame == 1;
        switch (t.kind)
        {
        case game::kTechWavedash:
        {
            float angle = game::i2fScale(game::f2i(t.angle * 10.0f), 0.1f);
            m = osd::post(t.player, osd::kIdWavedash, osd::kWhite, "Wavedash f%d\nAngle %2.1f", t.frame, angle);
            osd::lineColor(m, 0, first ? osd::kGreen : osd::kWhite);
            osd::lineColor(m, 1, osd::wavedashAngleColor(angle));
            break;
        }
        case game::kTechLCancel:
        {
            int rate = t.b > 0 ? t.a * 100 / t.b : 0;
            bool isAuto = t.flag == game::kLCancelAuto;
            gfx::Rgba c = t.flag == game::kLCancelHit ? osd::kGreen : osd::kRed;
            if (t.frame == game::kNoValue)
            {
                m = osd::post(t.player, osd::kIdLCancel, osd::kWhite,
                              isAuto ? "L-Cancel (%d%%)\nMissed (Auto)" : "L-Cancel (%d%%)\nMissed", rate);
            }
            else if (isAuto)
            {
                m = osd::post(t.player, osd::kIdLCancel, osd::kWhite, "L-Cancel (%d%%)\n%d/7 (Auto)", rate, t.frame);
            }
            else
            {
                m = osd::post(t.player, osd::kIdLCancel, osd::kWhite, "L-Cancel (%d%%)\nFrame %d/7", rate, t.frame);
            }
            osd::lineColor(m, 1, c);
            break;
        }
        case game::kTechActOos:
            postTechFrame(t, osd::kIdActOos, first ? osd::kGreen : osd::kWhite, "Act OoS");
            break;
        case game::kTechActOoLag:
            postTechFrame(t, osd::kIdActOoLag, osd::kWhite, t.flag ? "Act OoAC" : "Act OoLag",
                          first ? osd::kGreen : (t.frame <= 3 ? osd::kYellow : osd::kRed));
            break;
        case game::kTechJumpCancel:
            postTechFrame(t, osd::kIdJumpCancel, first ? osd::kGreen : osd::kRed, "Jump Cancel");
            break;
        case game::kTechFastfall:
            postTechFrame(t, osd::kIdFastfall, osd::kWhite, "Fastfall", first ? osd::kGreen : osd::kWhite);
            break;
        case game::kTechCombo:
            // Superseded by the live True/String Combo Counter (Max Combo PB still recorded above).
            break;
        case game::kTechSdi:
            osd::post(t.player, osd::kIdSdi, t.a > 0 ? osd::kGreen : osd::kRed, "SDI\n%d/%d Shifts", t.a, t.b);
            break;
        case game::kTechCliffwait:
            // Suppress redundant Ledgedash text OSD when the dedicated Ledgedash HUD is active,
            // and consolidate onto single kIdGalint slot so 1 ledgedash never consumes 2 cards.
            if (settings().general.ledgeHud != 0)
            {
                break;
            }
            if (t.frame == game::kNoValue && t.b > 5)
            {
                osd::post(t.player, osd::kIdGalint, osd::kRed, "Ledgedash\nGrab %d/5", t.b);
            }
            else
            {
                osd::post(t.player, osd::kIdGalint, t.flag ? osd::kGreen : osd::kYellow, "Ledgedash\nHang %df",
                          t.frame);
            }
            break;
        case game::kTechGalint:
            if (settings().general.ledgeHud != 0)
            {
                break;
            }
            if (t.flag)
            {
                osd::post(t.player, osd::kIdGalint, osd::kRed,
                          t.b > 5 ? "Ledgedash\nLimit %d/5" : "Ledgedash\nNo GALINT", t.b);
            }
            else if (t.frame >= -24)
            {
                osd::post(t.player, osd::kIdGalint, t.frame > 0 ? osd::kGreen : osd::kRed, "Ledgedash\nGALINT %+df",
                          t.frame);
            }
            break;
        case game::kTechActOoAirborne:
        {
            // Single card ID (kIdActOoAirborne) and honest grading (f1 Emerald, f2+ neutral White).
            static const char* const kFrom[] = {"", "Jump", "DJ", "Fall", "Drop"};
            int from = t.flag & game::kAirFromMask;
            if (from > game::kAirDrop)
            {
                break;
            }
            bool dj = (t.flag & game::kAirToJump) != 0;
            osd::post(t.player, osd::kIdActOoAirborne, first ? osd::kGreen : osd::kWhite, "%s (%s)\nFrame %d",
                      dj ? "DJ" : (t.flag & game::kAirSpecial) != 0 ? "Special" : "Aerial", kFrom[from], t.frame);
            break;
        }
        case game::kTechDashback:
        {
            static const char* const kText[] = {"Missed Dashback", "Dashback", "Slow Dashback"};
            static const gfx::Rgba kColor[] = {osd::kRed, osd::kGreen, osd::kYellow};
            if (static_cast<u32>(t.flag) >= 3u)
            {
                break;
            }
            m = osd::post(t.player, osd::kIdDashback, osd::kWhite, "%s\nRate: %d%%", kText[t.flag],
                          t.b > 0 ? t.a * 100 / t.b : 0);
            osd::lineColor(m, 0, kColor[t.flag]);
            break;
        }
        case game::kTechPowershield:
            if (t.flag == game::kPowershieldDone)
            {
                postTechFrame(t, osd::kIdPowershield, osd::kGreen, "Powershield");
                break;
            }
            m = osd::post(t.player, osd::kIdPowershield, osd::kRed,
                          t.flag == game::kPowershieldEarly ? "Missed PS\n%df Early" : "Missed PS\nBuffered",
                          t.frame);
            osd::lineColor(m, 0, osd::kWhite);
            break;
        case game::kTechTechLockout:
            osd::post(t.player, osd::kIdLockout, osd::kRed, "Tech Lockout\n%df Left", t.frame);
            break;
        case game::kTechItemThrow:
        {
            gfx::Rgba col = t.frame <= 1 ? osd::kGreen : (t.frame == 2 ? osd::kYellow : 0xFA961CFFu);
            postTechFrame(t, osd::kIdItemThrow, col, t.flag ? "Air Item Throw" : "Glide Toss");
            break;
        }
        case game::kTechBoostGrab:
            if (t.flag == game::kBoostGrabDone)
            {
                postTechFrame(t, osd::kIdBoostGrab, osd::kWhite, "Boost Grab");
            }
            else if (t.flag == game::kDacusSuccess || t.flag == game::kDacusGatling)
            {
                osd::post(t.player, osd::kIdBoostGrab, osd::kGreen,
                          t.flag == game::kDacusSuccess ? "DACUS\nSuccess" : "Gatling DACUS");
            }
            else
            {
                osd::post(t.player, osd::kIdBoostGrab, osd::kRed, "DACUS\nFailed (+%df)", t.frame);
            }
            break;
        case game::kTechGrabBreakout:
            if (t.flag != 0)
            {
                osd::post(t.player, osd::kIdGrabBreakout, t.frame <= t.a + 3 ? osd::kGreen : osd::kWhite,
                          "Mash Out\n%d/%df", t.frame, t.a);
            }
            else
            {
                osd::post(t.player, osd::kIdGrabBreakout, osd::kWhite, "Mash Out\n%df", t.a);
            }
            break;
        case game::kTechActOoHitstun:
            postTechFrame(t, osd::kIdActOoHitstun, first ? osd::kGreen : osd::kWhite, "Act OoHitstun");
            break;
        default:
            break;
        }
    }

    void detail::onTrackerFrame()
    {
        {
            TM_PERF_SCOPE(kAdvantage);
            game::advantageFrame();
        }
        {
            TM_PERF_SCOPE(kFrameData);
            main::extraFrameData();
        }
        {
            TM_PERF_SCOPE(kTechniques);
            game::setComboStringMode(settings().general.comboCounter == main::kComboCounterString);
            game::techniquesFrame();
        }
        if (detail::s_net != NULL && !detail::s_net->vsReadOnly)
        {
            {
                TM_PERF_SCOPE(kCharacterRng);
                main::extraCharacterRng();
            }
            main::extraStageOptionsTick();
        }
    }
}
}
