#include "main/ui/info_display.h"

#include <cstdio>

#include <cm/cm_camera_controller.h>
#include <ft/fighter.h>
#include <gf/gf_pad_system.h>
#include <so/controller/so_controller_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>

#include "shared/game/stick.h"

#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/extra.h"
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#endif
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/motion.h"
#include "main/game/replay_takeover.h"
#include "main/game/status_names.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu_theme_core.h"
#include "main/ui/osd.h"
#include "main/ui/style.h"
#include "main/ui/wall_info_core.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"

// Neutral dark-slate per-fighter info panels; reads game state only.
// Geometry lives in ui/hud_layout.h. Rows draw up to the last non-None slot;
// None rows in between remain blank.
namespace tm {
namespace ui {
    using main::settings;

    static const float kCap[main::kInfoSizeCount] = {10.5f, 10.5f, 11.2f};
    static const float kPitch[main::kInfoSizeCount] = {12.5f, 13.0f, 14.5f};

    // Per side: frames in the current status kind per simulated step
    // (re-entering the same kind does not restart it), and the last shield
    // hit's stun ("left/total").
    struct StatusClock {
        int entryId;
        int status;
        int frames;
        int stunLeft;
        int stunTotal;
    };
    static StatusClock s_clock[main::kSideCount];
    static bool s_clockInit = false;

    static bool findInfoFighter(int side, game::FighterRef& ref)
    {
        int rp = game::replayPrimaryPlayer();
        if (rp >= 0)
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            if (side == main::kSideHuman)
            {
                for (int i = 0; i < n; i++)
                {
                    if (refs[i].playerNo == rp)
                    {
                        ref = refs[i];
                        return true;
                    }
                }
                return false;
            }
            int bestIdx = -1;
            for (int i = 0; i < n; i++)
            {
                if (refs[i].playerNo != rp && (bestIdx < 0 || refs[i].playerNo < refs[bestIdx].playerNo))
                {
                    bestIdx = i;
                }
            }
            if (bestIdx >= 0)
            {
                ref = refs[bestIdx];
                return true;
            }
            return false;
        }
        return game::findFighter(side == main::kSideCpu, ref);
    }

    void infoStep(bool previousRan)
    {
        if (!s_clockInit)
        {
            infoReset();
        }
        for (int side = 0; side < main::kSideCount; side++)
        {
            game::FighterRef ref;
            game::FighterState st;
            StatusClock& c = s_clock[side];
            if (!findInfoFighter(side, ref) || !game::readState(ref, st))
            {
                c.entryId = -1;
                continue;
            }
            if (ref.entryId != c.entryId || st.status != c.status)
            {
                c.entryId = ref.entryId;
                c.status = st.status;
                c.frames = 1;
            }
            else if (previousRan)
            {
                c.frames++;
            }
            if (st.shieldStun > c.stunLeft)
            {
                c.stunTotal = st.shieldStun;
            }
            else if (st.shieldStun == 0 && c.stunLeft == 0)
            {
                c.stunTotal = 0;
            }
            c.stunLeft = st.shieldStun;
        }
    }

    void infoReset()
    {
        s_clockInit = true;
        for (int side = 0; side < main::kSideCount; side++)
        {
            s_clock[side].entryId = -1;
            s_clock[side].status = -1;
            s_clock[side].frames = 0;
            s_clock[side].stunLeft = 0;
            s_clock[side].stunTotal = 0;
        }
    }

    int statusFrames(int side)
    {
        return side >= 0 && side < main::kSideCount ? s_clock[side].frames : 0;
    }

    static int rowCount(int side)
    {
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
        if (side == main::kSideCpu && extra::drillPracticeCpuInStandby())
#else
        if (side == main::kSideCpu && main::extraCpuInStandby())
#endif
        {
            return 0;
        }
        const main::InfoSettings& s = settings().info[side];
        int n = 0;
        for (int r = 0; r < main::kInfoRows; r++)
        {
            if (s.rows[r] != kInfoNone)
            {
                n = r + 1;
            }
        }
        return n;
    }

    bool infoWanted()
    {
        return rowCount(main::kSideHuman) > 0 || rowCount(main::kSideCpu) > 0;
    }

    void applyInfoPreset(int side)
    {
        static const u8 kPresets[kInfoPresetCount][main::kInfoRows] = {
            {kInfoNone},
            {kInfoStateName, kInfoStateFrame, kInfoActionable, kInfoActIn},
            {kInfoPosition, kInfoVelocityTotal, kInfoIntangibility, kInfoEcbLock, kInfoEcbBottom, kInfoJumps},
            {kInfoDamage, kInfoHitlag, kInfoHitstun, kInfoShieldHealth, kInfoShieldStun, kInfoVelocityKb},
            {kInfoStateName, kInfoSubaction, kInfoStateFrame, kInfoActIn, kInfoCancelFlags, kInfoAirborne}
        };
        main::InfoSettings& s = settings().info[side];
        int preset = s.preset < kInfoPresetCount ? s.preset : kInfoPresetNone;
        for (int r = 0; r < main::kInfoRows; r++)
        {
            s.rows[r] = kPresets[preset][r];
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* infoNthStr(const char* p, int idx)
    {
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Short names for Brawl interrupt groups 1..0x12 (ProjectPunch's
    // AnimCmdInterruptGroup in include/pp/anim_cmd_utils.h).
    static const char kGroupNames[] =
        "\0Spc\0Itm\0Grab\0Atk\0Roll\0Shld\0Jump\0Move\0"
        "Land\0Ledge\0ASpc\0AItm\0Tthr\0ADodge\0AAtk\0Trd\0WJmp\0DJmp";

    static void groupText(u32 groups, bool cancel, char* buf, u32 size)
    {
        u32 used = snprintf(buf, size, "IASA:");
        for (int g = 1; g < game::kGroupCount && used + 1 < size; g++)
        {
            if (groups & (1u << g))
            {
                used += snprintf(buf + used, size - used, " %s", infoNthStr(kGroupNames, g));
            }
        }
        if (groups == 0 && used + 1 < size)
        {
            used += snprintf(buf + used, size - used, " -");
        }
        if (cancel && used + 1 < size)
        {
            snprintf(buf + used, size - used, "  Cancel: Yes");
        }
    }

    static int since(const game::Tracked* t, s32 frame)
    {
        return frame == game::kNoFrame ? 0 : t->cur.frame - frame + 1;
    }

    // Compact panel labels where shorter than the menu name.
    static const char* panelLabel(int value)
    {
        static const u8 kOvIds[12] = {
            kInfoVelocitySelf, kInfoVelocityKb, kInfoEngineLStick, kInfoSystemLStick,
            kInfoSystemCStick, kInfoEngineTrigger, kInfoSystemTrigger,
            kInfoIntangibility, kInfoGripStrength, kInfoLineInfo,
            kInfoBlastzoneLeftRight, kInfoBlastzoneUpDown
        };
        static const char kOvLbls[] =
            "Vel (Self)\0Vel (KB)\0Stick (Game)\0Stick (Raw)\0"
            "C-Stick (Raw)\0Trig (Game)\0Trig (Raw)\0"
            "Intangibility\0Grab Release\0Stage Coll\0Blast L/R\0Blast U/D";
        for (int i = 0; i < 12; i++)
        {
            if (kOvIds[i] == value)
            {
                return infoNthStr(kOvLbls, i);
            }
        }
        return infoValueLabel(value);
    }

    // Values read from the game, not the trackers: docs/internals.md,
    // "Where the info display's values come from".
    enum {
        kLedgeInt = 2,
        kJumpsInt = 1,
        kWallJumpsInt = 3,
        kAirFrames = 0x10,
        kDropLock = 0x18,
        kJumpMax = 23003,
        kDeadRange = 0x158,
        kCatchPull = 0x35,
        kCatchAttack = 0x3A,
        kCapturePulled = 0x3D,
        kCaptureDamage = 0x3F
    };

    static bool captured(int s)
    {
        return s >= kCapturePulled && s <= kCaptureDamage;
    }

    // The grab timer of the grab this fighter is in, held or holding.
    static float grip(const game::FighterRef& ref, const game::FighterState& st)
    {
        bool holding = st.status >= kCatchPull && st.status <= kCatchAttack;
        float bestClatter = 0.0f;
        float bestDist2 = 0.0f;
        bool found = false;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* o = game::tracked(i);
            const soModuleEnumeration* m = o != NULL ? game::fighterModules(o->fighter) : NULL;
            if (m == NULL || !captured(game::fighterStatus(m)) || !game::isRam(m->m_controllerModule))
            {
                continue;
            }
            if (!holding)
            {
                if (o->entryId == ref.entryId)
                {
                    return m->m_controllerModule->getClatterTime(0);
                }
                continue;
            }
            if (o->entryId == ref.entryId)
            {
                continue;
            }
            float clatter = m->m_controllerModule->getClatterTime(0);
            if (!found)
            {
                bestClatter = clatter;
                found = true;
                if (game::isRam(m->m_postureModule))
                {
                    u32 base = reinterpret_cast<u32>(m->m_postureModule);
                    float dx = *reinterpret_cast<const float*>(base + 0x0Cu) - st.x;
                    float dy = *reinterpret_cast<const float*>(base + 0x10u) - st.y;
                    bestDist2 = dx * dx + dy * dy;
                }
                else
                {
                    bestDist2 = 1e30f;
                }
            }
            else if (game::isRam(m->m_postureModule))
            {
                u32 base = reinterpret_cast<u32>(m->m_postureModule);
                float dx = *reinterpret_cast<const float*>(base + 0x0Cu) - st.x;
                float dy = *reinterpret_cast<const float*>(base + 0x10u) - st.y;
                float d2 = dx * dx + dy * dy;
                if (d2 < bestDist2)
                {
                    bestDist2 = d2;
                    bestClatter = clatter;
                }
            }
        }
        return bestClatter;
    }

    static inline float i2f(s32 v)
    {
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
        return extra::i2f(v);
#else
        return game::i2f(v);
#endif
    }
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
    static inline s32 constInt(soModuleAccesser* acc, u32 id)
    {
        return extra::extraConstInt(acc, id);
    }
#else
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static s32 constInt(soModuleAccesser* acc, u32 id)
    {
        return soValueAccesser::getConstantInt(acc, id, 0);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* infoFmt(int idx)
    {
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
        return extra::extraString(extra::kExtraStrInfoFmts, static_cast<u8>(idx));
#else
        static const char kFmts[] =
            "%s: %.0f\0"                    // 0
            "%s: (%+.2f,%+.2f)\0"           // 1
            "%s: (%+.4f,%+.4f)\0"           // 2
            "%s: (%+.3f)\0"                 // 3
            "%s: lab\0"                     // 4
            "%s: move\0"                    // 5
            "%s: %.3f\0"                    // 6
            "%s: %.0f/%.0f\0"               // 7
            "%s: (%+.3f,%+.3f)\0"           // 8
            "%s: (%.2f,%.2f)\0"             // 9
            "Pos: (%+.2f, %+.2f)\0"         // 10
            "Vel (Tot): (%+.2f,%+.2f)\0"    // 11
            "Damage: %.1f%%\0"              // 12
            "Hitstun: %d\0"                 // 13
            "Shieldstun: %d/%d\0"           // 14
            "Coll: G:%d C:%d L:%d R:%d\0"   // 15
            "Actionable In: %d\0"           // 16
            "Actionable In: -\0"            // 17
            "State: %s\0"                   // 18
            "State: 0x%X\0"                 // 19
            "Sub: ?\0"                      // 20
            "Sub: %.19s %d/%d\0"            // 21
            "Sub: 0x%X %d/%d\0"             // 22
            "%s: -\0"                       // 23
            "Frame: %d/%d\0"                // 24
            "Frame: %d\0"                   // 25
            "Actionable: Yes (%df)\0"       // 26
            "Actionable: No (%df)\0"        // 27
            "Hitlag: %d\0"                  // 28
            "Airborne: %s\0"                // 29
            "Yes\0"                         // 30
            "No\0"                          // 31
            "Last Hit: none\0"              // 32
            "Hit: P%d%s %df ago\0"          // 33
            " shld\0"                       // 34
            "";                             // 35
        return infoNthStr(kFmts, idx);
#endif
    }

    // Formats direct game-module values; returns false if unhandled or unreadable.
    static bool gameText(int value, const game::FighterState& st, const game::FighterRef& ref, int side, char* buf,
                         u32 size)
    {
        const soModuleEnumeration* m = game::fighterModules(ref.fighter);
        if (m == NULL)
        {
            return false;
        }
        display::ViewerPad livePad;
        bool hasPad = false;
        if (ref.port >= 0 && ref.port < 8)
        {
            if (display::inputViewerPad(ref.port, livePad) && livePad.connected != 0)
            {
                hasPad = true;
            }
            else
            {
                const gfPadSystem* pads = g_gfPadSystem;
                if (game::isRam(pads))
                {
                    const gfPadStatus* cand =
                        ref.port < 4 ? &pads->m_gameGcnPads[ref.port] : &pads->m_gameWiiPads[ref.port - 4];
                    if (game::padConnected(ref.port, *cand))
                    {
                        livePad.buttons = cand->m_buttonsCurrentFrame.bits;
                        livePad.sx = static_cast<s8>(cand->m_stickX);
                        livePad.sy = static_cast<s8>(cand->m_stickY);
                        livePad.cx = static_cast<s8>(cand->m_subStickX);
                        livePad.cy = static_cast<s8>(cand->m_subStickY);
                        livePad.lTrig = static_cast<u8>(cand->m_lTriggerAnalog);
                        livePad.rTrig = static_cast<u8>(cand->m_rTriggerAnalog);
                        livePad.controllerType = static_cast<u8>(cand->m_controllerType);
                        livePad.connected = 1;
                        hasPad = true;
                    }
                }
            }
        }
        soModuleAccesser* acc = ref.fighter->m_moduleAccesser;
        int fmtIdx = 0;
        float x = 0.0f;
        float y = 0.0f;
        if (value == kInfoWallCling)
        {
            // P+ ftInfo +0x28 via getConstantInt(23190); Knuckles (0x2D) uses
            // custom WallClimb* actions; LA-Basic[11..12] track 1 cling/airtime.
            bool air = game::isRam(m->m_situationModule) && m->m_situationModule->getKind() == Situation_Air;
            int can = constInt(acc, kParamCanWallCling);
            int kind = game::fighterKind(ref.entryId);
            int count = game::instanceInt(m, kWallClingCountLa);
            int noAttach = game::instanceInt(m, kWallClingNoAttachLa);
            formatWallCling(can, kind, air, count, noAttach, buf, size);
            return true;
        }
        if (value < kInfoLedgegrabTimer)
        {
            if (value == kInfoVelocitySelf || value == kInfoVelocityKb)
            {
                soKineticModule* k = m->m_kineticModule;
                if (!game::isRam(k))
                {
                    return false;
                }
                Vec2f v = k->getSumSpeed(soKineticEnergy::AttributeFlag(value - kInfoVelocitySelf + 1));
                fmtIdx = 1;
                x = v.m_x;
                y = v.m_y;
            }
            else if (value == kInfoEngineLStick)
            {
                game::Body b;
                if (!game::readBody(ref.fighter, b))
                {
                    return false;
                }
                fmtIdx = 2;
                x = b.stickX;
                y = b.stickY;
            }
            else if (value == kInfoSystemLStick || value == kInfoSystemCStick || value == kInfoSystemTrigger)
            {
                if (!hasPad)
                {
                    return false;
                }
                fmtIdx = 2;
                if (value == kInfoSystemLStick)
                {
                    if (ref.port >= 4 && livePad.controllerType == gfPadType::WIIMOTE)
                    {
                        int dx = ((livePad.buttons & game::kPadDRight) != 0 ? 1 : 0)
                                 - ((livePad.buttons & game::kPadDLeft) != 0 ? 1 : 0);
                        int dy = ((livePad.buttons & game::kPadDUp) != 0 ? 1 : 0)
                                 - ((livePad.buttons & game::kPadDDown) != 0 ? 1 : 0);
                        x = i2f(dx);
                        y = i2f(dy);
                    }
                    else
                    {
                        // Raw pad scaled by P+'s directional-input rule (shared/game/stick.h).
                        game::mainStick(livePad.sx, livePad.sy, &x, &y);
                    }
                }
                else if (value == kInfoSystemCStick)
                {
                    game::cStick(livePad.cx, livePad.cy, &x, &y);
                }
                else
                {
                    fmtIdx = 1;
                    x = i2f(livePad.lTrig) * (1.0f / 255.0f);
                    y = i2f(livePad.rTrig) * (1.0f / 255.0f);
                    if (ref.port >= 4)
                    {
                        if (x == 0.0f && (livePad.buttons & (game::kPadL | game::kPadClassicZL | game::kPadWiiB)) != 0)
                        {
                            x = 1.0f;
                        }
                        if (y == 0.0f && (livePad.buttons & (game::kPadR | game::kPadClassicZR | game::kPadZ)) != 0)
                        {
                            y = 1.0f;
                        }
                    }
                }
            }
            else if (value == kInfoEngineTrigger)
            {
                soController* c = game::isRam(m->m_controllerModule) ? m->m_controllerModule->getController() : NULL;
                if (!game::isRam(c))
                {
                    return false;
                }
                fmtIdx = 6;
                x = c->getLr();
                // P+ stores remap-aware analog shield values in LA-Float[36..37]
                // (0x11000024/25) rather than soController::m_lr (ButtonPresses.asm).
                if (game::isRam(m->m_workManageModule))
                {
                    float laL = m->m_workManageModule->getFloat(0x11000024);
                    float laR = m->m_workManageModule->getFloat(0x11000025);
                    if (laL > x)
                    {
                        x = laL;
                    }
                    if (laR > x)
                    {
                        x = laR;
                    }
                }
            }
            else
            {
                return false;
            }
        }
        else if (value < kInfoGripStrength)
        {
            if (value == kInfoLedgegrabTimer)
            {
                x = i2f(game::instanceInt(m, kLedgeInt));
            }
            else if (value == kInfoIntangibility)
            {
                game::Body b;
                if (!game::readBody(ref.fighter, b))
                {
                    return false;
                }
                x = i2f(b.xluFrames > b.invFrames ? b.xluFrames : b.invFrames);
                if (side == main::kSideCpu && settings().cpu.options.intangible && x > 0.0f)
                {
                    fmtIdx = 4;
                }
                else if (x <= 0.0f && b.intangible)
                {
                    fmtIdx = 5;
                }
            }
            else if (value == kInfoShieldHealth)
            {
                cpu::shieldHealth(ref.fighter, x);
                fmtIdx = 6;
            }
            else
            {
                return false;
            }
        }
        else if (value <= kInfoCanWalljump)
        {
            if (value == kInfoGripStrength)
            {
                x = grip(ref, st);
            }
            else if (value == kInfoEcbLock)
            {
                const void* info = game::extraInfo(m);
                if (info != NULL)
                {
                    s32 air = static_cast<s32>(game::wordAt(info, kAirFrames));
                    s32 drop = static_cast<s32>(game::wordAt(info, kDropLock));
                    s32 left = air >= 1 && air <= 9 ? 10 - air : 0;
                    x = i2f(drop > left ? drop : left);
                }
            }
            else if (value == kInfoEcbBottom)
            {
                // ECB bottom offset above the fighter's root position.
                soGroundModule* g = m->m_groundModule;
                if (!game::isRam(g))
                {
                    return false;
                }
                fmtIdx = 6;
                x = g->getDownPos(0).m_y - st.y;
            }
            else if (value == kInfoJumps)
            {
                // The accesser is in RAM: fighterModules checked it.
                fmtIdx = 7;
                x = i2f(game::instanceInt(m, kJumpsInt));
                y = i2f(constInt(acc, kJumpMax));
            }
            else if (value == kInfoWalljumps)
            {
                // Brawl's wall jump count (LA int 3), read by the wall jump at
                // 0x8086e4a4 with parameter 3224; landing clears it (Mario, FD).
                x = i2f(game::instanceInt(m, kWallJumpsInt));
            }
            else
            {
                // kInfoCanWalljump: P+ ftInfo +0x24 via getConstantInt(23189); LA-Basic[4]
                // counts down from IC-Basic[23069] (20f) after a walljump.
                bool air = game::isRam(m->m_situationModule) && m->m_situationModule->getKind() == Situation_Air;
                int can = constInt(acc, kParamCanWalljump);
                int count = game::instanceInt(m, kWallJumpCountLa);
                int cd = game::instanceInt(m, kWallJumpCooldownLa);
                formatCanWalljump(can, air, count, cd, buf, size);
                return true;
            }
        }
        else if (value == kInfoBlastzoneLeftRight || value == kInfoBlastzoneUpDown)
        {
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
            const void* cam = display::cameraController();
#else
            const CameraController* cam = CameraController::getInstance();
#endif
            if (!game::isRam(cam))
            {
                return false;
            }
            const float* d = reinterpret_cast<const float*>(reinterpret_cast<u32>(cam) + kDeadRange);
            fmtIdx = 1;
            x = d[0];
            y = d[1];
            if (value == kInfoBlastzoneUpDown)
            {
                // Top, then bottom (observed on Final Destination: 188, -140).
                x = d[2];
                y = d[3];
            }
        }
        else
        {
            return false;
        }
        snprintf(buf, size, infoFmt(fmtIdx), panelLabel(value), x, y);
        return true;
    }

    // Stage collision line ids currently touched by the ECB (ground, ceiling,
    // left wall, right wall; -1 when not touching).
    static bool touchedLines(Fighter* fighter, int* out)
    {
        const soModuleEnumeration* m = game::fighterModules(fighter);
        soGroundModule* g = m != NULL ? m->m_groundModule : NULL;
        if (!game::isRam(g))
        {
            return false;
        }
        out[0] = g->isTouch(grCollStatus::TOUCH_MASK_DOWN, 0) ? static_cast<int>(g->getDownLineId(0)) : -1;
        out[1] = g->isTouch(grCollStatus::TOUCH_MASK_UP, 0) ? static_cast<int>(g->getUpLineId(0)) : -1;
        out[2] = g->isTouch(grCollStatus::TOUCH_MASK_LEFT, 0) ? static_cast<int>(g->getLeftLineId(0)) : -1;
        out[3] = g->isTouch(grCollStatus::TOUCH_MASK_RIGHT, 0) ? static_cast<int>(g->getRightLineId(0)) : -1;
        return true;
    }

    static bool extraDirectRowText(int value, const game::FighterState& st, const game::FighterRef& ref,
                                   char* buf, u32 size)
    {
        if (value == kInfoDamage)
        {
            snprintf(buf, size, infoFmt(12), st.damage);
            return true;
        }
        if (value == kInfoSubaction)
        {
            game::MotionInfo mi;
            if (!game::readMotion(ref.fighter, mi))
            {
                snprintf(buf, size, infoFmt(20));
            }
            else if (mi.name != NULL)
            {
                snprintf(buf, size, infoFmt(21), mi.name, game::motionDisplayFrame(mi), game::motionFrameCount(mi));
            }
            else
            {
                snprintf(buf, size, infoFmt(22), mi.kind, game::motionDisplayFrame(mi), game::motionFrameCount(mi));
            }
            return true;
        }
        if (value == kInfoActIn)
        {
            // Read ahead from the move's scripts by the frame data service; blank
            // when the scripts do not settle it.
            int how = main::kActNone;
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
            int n = extra::framesUntilActionable(ref.fighter, &how);
#else
            int n = main::extraActIn(ref.fighter, &how);
#endif
            snprintf(buf, size, infoFmt(n >= 0 ? 16 : 17), n);
            return true;
        }
        if (value == kInfoLineInfo)
        {
            int l[4];
            if (touchedLines(ref.fighter, l))
            {
                snprintf(buf, size, infoFmt(15), l[0], l[1], l[2], l[3]);
            }
            return true;
        }
        return false;
    }

    static void trackedRowText(int value, const game::FighterRef& ref, const game::Tracked* t, char* buf, u32 size)
    {
        const game::FighterFrame& f = t->cur;
        if (value == kInfoStateFrame)
        {
            // 1-indexed animation frame over true animation length (falls back to status clock).
            game::MotionInfo mi;
            if (game::readMotion(ref.fighter, mi) && game::motionFrameCount(mi) > 0)
            {
                snprintf(buf, size, infoFmt(24), game::motionDisplayFrame(mi), game::motionFrameCount(mi));
            }
            else
            {
                snprintf(buf, size, infoFmt(25), since(t, t->statusStart));
            }
        }
        else if (value == kInfoActionable)
        {
            if (f.actionable)
            {
                snprintf(buf, size, infoFmt(26), since(t, t->actionableSince));
            }
            else
            {
                snprintf(buf, size, infoFmt(27), since(t, t->busySince));
            }
        }
        else if (value == kInfoHitlag)
        {
            snprintf(buf, size, infoFmt(28), f.hitlag);
        }
        else if (value == kInfoCancelFlags)
        {
            groupText(f.groups, f.cancel != 0, buf, size);
        }
        else if (value == kInfoAirborne)
        {
            snprintf(buf, size, infoFmt(29), infoFmt(f.airborne ? 30 : 31));
        }
        else if (value == kInfoLastHit)
        {
            const game::Tracked* by = game::tracked(t->lastReceived.other);
            if (t->lastReceived.frame == game::kNoFrame)
            {
                snprintf(buf, size, infoFmt(32));
            }
            else
            {
                snprintf(buf, size, infoFmt(33), by != NULL ? by->playerNo + 1 : 0,
                         infoFmt(t->lastReceived.shield ? 34 : 35), f.frame - t->lastReceived.frame);
            }
        }
    }

    // Formats one info row; returns false for unbuilt values (drawn muted).
    static bool rowText(int value, const game::FighterState& st, const game::FighterRef& ref,
                        const game::Tracked* t, int side, char* buf, u32 size)
    {
        buf[0] = '\0';
        if (value == kInfoPosition)
        {
            snprintf(buf, size, infoFmt(10), st.x, st.y);
            return true;
        }
        if (value == kInfoStateName)
        {
            const char* name = game::statusName(st.status);
            if (name != NULL)
            {
                snprintf(buf, size, infoFmt(18), name);
            }
            else
            {
                snprintf(buf, size, infoFmt(19), st.status);
            }
            return true;
        }
        if (value == kInfoVelocityTotal)
        {
            // Position change over the last frame (self + knockback).
            snprintf(buf, size, infoFmt(11), st.vx, st.vy);
            return true;
        }
        if (value == kInfoHitstun)
        {
            snprintf(buf, size, infoFmt(13), st.hitstun);
            return true;
        }
        if (value == kInfoShieldStun)
        {
            snprintf(buf, size, infoFmt(14), st.shieldStun, s_clock[side].stunTotal);
            return true;
        }
        if (value >= kInfoLineInfo && extraDirectRowText(value, st, ref, buf, size))
        {
            return true;
        }
        if (gameText(value, st, ref, side, buf, size))
        {
            return true;
        }
        if (!infoValueAvailable(value))
        {
            snprintf(buf, size, infoFmt(23), panelLabel(value));
            return false;
        }
        if (t == NULL || t->cur.frame == game::kNoFrame)
        {
            return true;
        }
        trackedRowText(value, ref, t, buf, size);
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // One side's quiet Panel B smoked-plate panel from `top`; returns its bottom (`top` if nothing drawn).
    static float drawSide(int side, float top, float width, bool drawTopDivider)
    {
        int rows = rowCount(side);
        game::FighterRef ref;
        game::FighterState st;
        if (rows == 0 || (side == main::kSideCpu && main::extraCpuInStandby())
            || !findInfoFighter(side, ref) || !game::readState(ref, st))
        {
            return top;
        }
        const main::InfoSettings& s = settings().info[side];
        const int size = main::kInfoMedium;
        bool wide = gfx::widescreen();
        float xs = layout::xsOf(wide);
        float height = layout::infoHeight(rows, size);
        float left = layout::infoLeft(wide);
        float occ = osd::fighterOcclusionAlpha(left, top, left + width, top + height);
        gfx::Rgba fillCol = style::scaleAlpha(0x1010106Cu, occ);
        // Quiet borderless Panel B smoked plate (zero outer wireframe border, zero title tab).
        if (fillCol != 0)
        {
            gfx::fillRect(left, top, width, height, fillCol);
        }
        if (drawTopDivider)
        {
            float divInset = 8.0f * xs;
            gfx::fillRect(left + divInset, top - 1.0f, width - 2.0f * divInset, 2.0f,
                          style::scaleAlpha(style::kSmokedDivider, occ));
        }

        const game::Tracked* t = game::trackedEntry(ref.entryId);
        float scale = style::scaleForCap(kCap[size]);
        float inset = 8.0f * xs;
        float maxW = width - 2.0f * inset;
        float capTop = top + 6.0f;
        float tx = left + inset;
        gfx::Rgba shCol = style::scaleAlpha(0x000000D4u, occ);
        gfx::Rgba fgBuilt = style::scaleAlpha(style::kText, occ);
        gfx::Rgba fgDisabled = style::scaleAlpha(style::kTextDisabled, occ);
        char buf[64];
        for (int r = 0; r < rows; r++)
        {
            int value = s.rows[r];
            if (value != kInfoNone)
            {
                bool built = rowText(value, st, ref, t, side, buf, sizeof(buf));
#if TM_TEST_TELEMETRY
                if (game::g_trackerTrace)
                {
                    TM_LOG("info P%d: %s\n", ref.playerNo + 1, buf);
                }
#endif
                float ty = style::textYForCap(capTop + r * kPitch[size], scale);
                gfx::textTabularShadowFit(tx, ty, maxW, buf, built ? fgBuilt : fgDisabled, shCol, scale, xs, 1.0f);
            }
        }
        return top + height;
    }

    void drawInfo()
    {
        if (gfx::lineHeight(1.0f) <= 0.0f)
        {
            return;
        }
        // Step cleanly below Brawl's native top-left Training Info/Combo HUD (y = 83)
        // when visible (IfTraining +0x30), or labBand (y = 69) when either intersects
        // horizontally; default y0 = 24. Unify width across P1, CPU, and PSA Inspector
        // so stacked Panel B blocks never form a staircase notch.
        bool wide = gfx::widescreen();
        float width = 0.0f;
        for (int side = 0; side < main::kSideCount; side++)
        {
            float w = rowCount(side) > 0 ? layout::infoWidth(main::kInfoMedium, wide) : 0.0f;
            width = w > width ? w : width;
        }
        if (width > 0.0f && settings().display.psaInspector != main::kPsaOff)
        {
            float psaW = layout::kPsaWidth * layout::xsOf(wide);
            if (psaW > width)
            {
                width = psaW;
            }
        }
        float top = layout::infoTop(layout::topBand(), width, wide);
        if (game::trainingGameMode() && settings().display.hud != main::kMatchHudOff
            && (ui::matchHudCounterShown() || ui::matchHudComboCounterShown()))
        {
            float cX0 = wide ? 106.0f : 31.0f;
            float cX1 = wide ? 183.0f : 130.0f;
            float cY1 = 77.0f;
            if (layout::kInfoLeft < cX1 && cX0 < layout::kInfoLeft + width && cY1 + layout::kStepGap > top)
            {
                top = cY1 + layout::kStepGap;
            }
        }
        // In 4:3, keep Info Display below the top-center Timing Bar / Ledgedash bar
        // so wide value rows never collide with or get overwritten by top-center cells.
        if (!wide && (settings().osd.timingBar != main::kTimingBarOff || settings().general.ledgeHud != 0))
        {
            const float kTimingFloorY = 122.0f;
            if (top < kTimingFloorY)
            {
                top = kTimingFloorY;
            }
        }
        float bottom = drawSide(main::kSideHuman, top, width, false);
        bool hasBoth = bottom > top && rowCount(main::kSideCpu) > 0;
        drawSide(main::kSideCpu, hasBoth ? bottom : top, width, hasBoth);
    }
}
}
