// General > DI Display (di_display.h): predicts and draws a hit fighter's
// path from its knockback and gravity energies, P+'s DI rules and the
// stage's rays. Game state: P+'s own Draw DI Code Menu value is set to 0
// while the display is shown, put back after. Measured on RSBE01 rev 2 with
// P+ 3.2.1 (scripts/di_tests.py --measure, --measure-ray, --measure-bounce:
// Mario's smashes and up tilt on Fox, Final Destination and Battlefield);
// "read": the game's code in a memory dump.
// Long form: docs/internals-extra.md, "DI Display".
#include "extra/di_display.h"
#include "extra/di_cstick_core.h"
#include "extra/di_picker_core.h"
#include "extra/di_stage_physics_core.h"
#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/extra2_bridge.h"
#include "extra/stage_options.h"

#include <GX/GXTypes.h>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <ip/ip_padconfig.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <so/stop/so_stop_module_impl.h>
#include <st/st_utility.h>
#include <cstdio>
#include <string.h>

#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/gfx/draw.h"
#include "shared/game/code_probe.h"
#include "shared/game/frame.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/menu.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/pad_bits.h"
#include "shared/pplus_addrs.h"
#include "shared/game/stick.h"
#include "shared/log.h"

// Flight (measured):
//  - Kinetic module (soModuleEnumeration +0x7C): energies from +0x4C, 12
//    bytes each (pointer, id); id 1 gravity, id 4 knockback (kEnergy*; fall
//    acceleration -0.23, largest fall 2.8 for Fox). In hitlag the knockback
//    holds the launch speed before DI and gravity's speed is 0.
//  - Trajectory DI, first frame after hitlag: the launch turns by 18 degrees
//    times c squared (sign kept), c the stick's part across it, positive
//    counter-clockwise, after P+ scales the stick onto a circle of 1.0025
//    (P+ 3.2.1 Source/ProjectM/DirectionalInfluence.asm:25-88).
//  - ASDI on that frame: ASDI distance x the hit's SDI multiplier (damage
//    log +0x30) x the last hitlag frame's stick, if past the threshold. SDI:
//    SDI distance x the stick on a hitlag frame it enters a new one of 8
//    directions. Neither moves down through the floor.
//  - Threshold 0.7: parameter 3173 at 0x80B88350. SDI 6, ASDI 3, decay 0.051:
//    Code Menu values P+ writes every frame (P+ 3.2.1
//    Source/CodeMenu/CodeMenu.asm:2218-2251, hook 0x80023D60, which also
//    writes 3285; addresses in kEnvAt).
//  - P+'s Random DI drives a fighter whose AI flag is set
//    (cpu/fighter_input.h): no-DI path only.
// Stage (read, then measured):
//  - stRayCheck(pos, dir, hit, normal, b1, collision, b2, mask) (0x809326D8,
//    sora_melee +0x227CC4) tests the segment pos to pos + dir: collision list
//    0x8049E57C walked by 0x80138348, each line by 0x801380BC; P+ skips lines
//    facing no side (patch 0x80138154); pass-through lines (+0x10 bit 0x01)
//    only with b1; target kinds (+0xE) must meet the mask (1 finds every line
//    here, 2 and 4 none); b2 false: front faces only (0x80138240). Returns
//    the normal facing the start. About 0.6 us a call, 3 to 4.5 on a hit.
//  - A landing shows at the crossing frame's x, feet on the floor. The ECB's
//    bottom is at the feet standing and ~5 frames after launch, then 3.5 to
//    6.7 up (Fox, tumble): taken as 0.4 of its height, so a landing can show
//    a frame early or late.
//  - Rays cover 4 frames, then each frame of a span that meets the stage;
//    the arc leaves that chord by ~0.5, so a grazed ceiling may be missed.
//    One fighter's paths take 0.1 to 0.3 ms over or near the stage.
// After contact, no tech (dashed):
//  - DamageFly or DamageFall landing becomes Down (0x4A; Fighter.pac
//    transition 10012).
//    Downward ASDI on the ground stays grounded (Landing 0x16 or Down) unless
//    the launch rises more (inferred from measurements, not read in code).
//    The slide loses Ground_Brake (3004) x Damage_Ground_Mul (3293, 1.0) a
//    frame (ftKineticEnergyDamage::updateEnergy 0x80869938; Fox 0.08,
//    measured); under two frames of brake, none (Down's own 0.3 a frame for
//    3 to 6 frames is not knockback, not drawn).
//  - Bounce above Damage_Fly_Reflect_Speed (3284, 1.0): DamageFlyReflect
//    (0x47 wall, 0x48 ceiling; transitions 10006-10008), gravity 0,
//    knockback mirrored on getTouchNormal x 3285 (0.8), no pause (0x8086DCD4
//    wall, 0x8086DF20 ceiling). Followed only off upright walls and level
//    ceilings (elsewhere the ECB is pushed up to 7 along the line); the
//    line ends at the next contact.
// Not predicted: teching, slope or corner contacts, Down's own movement,
// wind, moving platforms, later hits.
namespace tm {
namespace extra {
#if TM_TEST_TELEMETRY
    u8 g_diTrace = 0;
#endif

    enum {
        kEnergyGravity = 0x58,
        kEnergyDamage = 0x7C,
        kSpeed = 0x8,
        kAccel = 0x10,
        kMaxFall = 0x14,
        kDamageLog = 0x88, // getDamageLog's slot in the damage module's vtable (at +8)
        kLogSdiMul = 0x30,
        kMaxFrames = 150,
        kTrail = 9,
        kWidthMain = 24,         // 4.00 Wii px: Tier 1 solid Live DI arc
        kWidthGuide = 15,        // 2.50 Wii px: Tier 2 Survival / Combo / No-DI guide arcs
        kWidthContactMain = 16,  // 2.67 Wii px: Tier 3 crisp contact mark for Live DI
        kWidthContactGuide = 12, // 2.00 Wii px: Tier 3 crisp contact mark for guide arcs
        kGuideSlots = 3,  // 0: Survival, 1: Combo, 2: No-DI
        kGuideMaxPts = 152,
        kChord = 4,
        kGroundBrake = 3004, // the fighter's Ground_Brake
        kRayFighter = 1 // stRayCheck's target mask: the lines fighters touch
    };

    static const gfx::Rgba kLand = 0xFFFFFFFF;
    static const gfx::Rgba kHit = 0xFFE040FF;
    static const float kMark = 6.0f;
    static const float kLowEcb = 0.5f;
    static const float kTumbleBottom = 0.4f;
    static const float kFloorProbe = 3.0f;
    static const float kOnFloor = 0.1f;
    static const float kProbe = 4.0f;
    static const float kSameLine = 0.999f;
    static const float kUpright = 0.98f;
    static const float kDashOn = 3.0f;  // units drawn, then
    static const float kDashOff = 2.0f; // units skipped
    static const float kMaxDi = 0.31415927f; // 18 degrees

    // The positions a fighter (main fighters only) took during hitlag: the
    // hit's, then one per smash DI.
    struct Trail {
        s32 entryId;
        u32 lastFrame;
        s32 n;
        float xy[kTrail][2];
    };

    // Per-fighter raw C-stick tracking (fallback if ipPadConfig state bytes are
    // unreadable; cleared in diReset() and on entry change / hitlag end).
    struct CStickTrack {
        s32 entryId;
        u32 lastFrame;
        int lastHitlag;
        s8 prevCx, prevCy;
        bool valid;
    };

#if TM_TEST_TELEMETRY
    // RAM debug block for live Dolphin verification ("TMDP").
    struct DiPickerDebugBlock {
        u32 magic;        // 0x00 "TMDP"
        u32 compassDrawn; // 0x04
        u32 totalDrawn;   // 0x08
        u32 mode;         // 0x0C
        float launchX;    // 0x10
        float launchY;    // 0x14
        float diX;        // 0x18
        float diY;        // 0x1C
    };
#endif

    struct DiEnv {
        float threshold, sdi, asdi, decay;
        float reflectSpeed, reflectMul, groundMul;
        float left, right, top, bottom;
    };

    // Compact 612-byte quantized polyline for one cached background DI guide.
    struct CachedGuidePoly {
        u16 count;
        u8 kind; // ui::DiLineKind
        u8 valid;
        s16 xy[kGuideMaxPts][2];
    };

    enum GuidePhase {
        kGuideIdle = 0,
        kGuideHitlag = 1,
        kGuideFlight = 2,
        kGuideFading = 3
    };

    // Per-fighter hitstun-cached background DI guides (~1.85 KiB/fighter in Network heap).
    struct FighterGuideCache {
        s32 entryId;
        u32 lastFrame;
        int initialHitstun;
        int lastHitstun;
        u8 phase; // GuidePhase
        u8 fadeTicks;
        u8 launchedGrounded;
        u8 guideMask;
        CachedGuidePoly poly[kGuideSlots];
    };

    struct DiBody {
        float x, y, lift;
        float down, up, half, mid;
        float brake; // knockback lost per frame on the ground
        int frames;
        gfx::Rgba blastCol;
        bool ground, floor;
        bool hasWind;
        int movingPlatCount;
        DiWhispyWind wind;
        DiMovingPlat movingPlats[2];
#if TM_TEST_TELEMETRY
        bool trace;
#endif
    };

    struct DiNet {
        Trail trails[game::kMaxFighters];
        CStickTrack cstick[game::kMaxFighters];
        FighterGuideCache guides[game::kMaxFighters];
#if TM_TEST_TELEMETRY
        DiPickerDebugBlock pickerDebug;
#endif
        DiEnv env;
        DiBody body;
    };

    static DiNet* s_net = NULL;

    // Where each is read (the common parameters 3284 Damage_Fly_Reflect_Speed,
    // 3285 its multiplier and 3293 Damage_Ground_Mul last) and the largest
    // value it is accepted with.
    static const u32 kEnvAt[7] = {
        addrs::rel::kDiEnv0, addrs::rel::kDiEnv1, addrs::rel::kDiEnv2,
        addrs::rel::kDiEnv3, addrs::rel::kDiEnv4, addrs::rel::kDiEnv5, addrs::rel::kDiEnv6
    };
    static const float kEnvMax[7] = {1.0f, 20.0f, 20.0f, 1.0f, 10.0f, 2.0f, 10.0f};

    // A fighter in flight.
    struct Flight {
        float x, y;   // position (feet)
        float vx, vy; // knockback speed
        float g;      // gravity speed (y)
        float accel;  // fall acceleration (negative)
        float maxFall;
        float wx;     // accumulated Dream Land Whispy horizontal wind velocity
    };

    // stRayCheck's first words as read on this setup (its fifth word, a
    // relative call, is skipped); checked once per attach.
    static const u32 kRayWords[] = {0x9421FF70, 0x7C0802A6, 0x90010094, 0x39610090,
                                    0, 0x7C781B78, 0x7C992378, 0x7CBA2B78};
    static bool s_rays = false;

#pragma dont_inline on
    static bool within(float v, float lo, float hi)
    {
        return v >= lo && v <= hi;
    }

    static inline float root(float v)
    {
        return game::stickRoot(v);
    }

    // Scales (x, y) back onto a circle of `radius` if it is longer.
    static inline void clampLength(float& x, float& y, float radius)
    {
        game::clampVec2(x, y, radius);
    }

    // The energy with `id` at its place in the kinetic module's list; NULL
    // if the list is not as measured.
    static const void* energy(const soModuleEnumeration* m, u32 at, u32 id)
    {
        const void* kinetic = m->m_kineticModule;
        if (!game::isRamWord(kinetic, at + 4) || game::wordAt(kinetic, at + 4) != id)
        {
            return NULL;
        }
        const void* e = reinterpret_cast<const void*>(game::wordAt(kinetic, at));
        return game::isRamWord(e, kMaxFall) ? e : NULL;
    }

    // The hit's smash DI multiplier from the damage log, where the game's
    // getDamageLog finds it (its code read in the emulator: "addi r3, r3,
    // offset; blr"); 1 if anything differs.
    static float sdiMul(const soModuleEnumeration* m)
    {
        const void* damage = m->m_damageModule;
        const void* vtable = game::isRamWord(damage, 8) ? reinterpret_cast<const void*>(game::wordAt(damage, 8)) : NULL;
        const u32* fn = game::isRamWord(vtable, kDamageLog) ? reinterpret_cast<const u32*>(game::wordAt(vtable, kDamageLog)) : NULL;
        if (!game::isRamWord(fn, 4) || (fn[0] & 0xFFFF0000) != 0x38630000 || fn[1] != 0x4E800020)
        {
            return 1.0f;
        }
        s32 off = static_cast<s32>(static_cast<s16>(fn[0] & 0xFFFF)) + static_cast<s32>(kLogSdiMul);
        if (off < 0 || !game::isRamWord(damage, static_cast<u32>(off)))
        {
            return 1.0f;
        }
        float v = floatAt(damage, static_cast<u32>(off));
        return within(v, 0.0f, 10.0f) ? v : 1.0f;
    }
#pragma dont_inline reset

    struct Stick {
        float x, y;   // main stick now
        float cx, cy; // C-stick now (humans' pads only)
        float lx, ly; // main stick on the fighter's last game frame
        s8 rawMainX, rawMainY;
        s8 rawCx, rawCy;
        u8 cstickMode;
        bool hasHumanPad;
        bool cstickWasActive;
    };

    // The hardware pad port (0-3 GameCube, 4-7 Wii) for a human fighter from
    // ipPadConfig (+0xB5 + playerNo) lives in hud_draw.cpp (`extraHumanPort`).

    // The sticks the fighter's DI will come from; false if P+'s Random DI
    // decides instead. A human's stick now: the game pads' (read also while
    // frame advance holds the game); a fighter the lab drives: what the lab
    // writes (the CPU Options' planned DI while they handle a hit).
    static bool readStick(const game::FighterRef& ref, bool partner, int hitlag, Stick& out)
    {
        memset(&out, 0, sizeof(out));
        out.cstickMode = kCStickNone;
        ftEntry* entry = extraEntry(ref.entryId);
        if (!game::isRam(entry) || !game::isRam(entry->m_input))
        {
            return true;
        }
        int slot = entry->m_slotIndex;
        u8 ai = 0;
        if (cpu::aiFlag(slot, ai) && ai != 0)
        {
            return false;
        }
        u32 inOff = partner ? 0x10u : 0xCu;
        const void* input = game::isRamWord(entry->m_input, inOff)
                                ? reinterpret_cast<const void*>(game::wordAt(entry->m_input, inOff))
                                : NULL;
        if (game::isRamWord(input, 0x14u))
        {
            out.lx = out.x = floatAt(input, 0x10);
            out.ly = out.y = floatAt(input, 0x14);
        }
        s8 raw[4];
        u8 controllerType = kPadGcc;
        if (cpu::optionsDi(slot, out.x, out.y))
        {
            out.lx = out.x;
            out.ly = out.y;
        }
        else if (!ref.cpu && !cpu::controlled(slot))
        {
            const u8* cfg = reinterpret_cast<const u8*>(ipPadConfig::getInstance());
            int contNo = extraHumanPort(ref);
            if (display::inputStickWithType(contNo, raw, &controllerType))
            {
                if (controllerType == kPadWiimote)
                {
                    display::ViewerPad vp;
                    raw[0] = raw[1] = raw[2] = raw[3] = 0;
                    if (display::inputViewerPad(contNo, vp) && vp.connected != 0)
                    {
                        raw[0] = static_cast<s8>(((vp.buttons & game::kPadDRight) ? 100 : 0)
                                                 - ((vp.buttons & game::kPadDLeft) ? 100 : 0));
                        raw[1] = static_cast<s8>(((vp.buttons & game::kPadDUp) ? 100 : 0)
                                                 - ((vp.buttons & game::kPadDDown) ? 100 : 0));
                    }
                }
                out.hasHumanPad = true;
                out.rawMainX = raw[0];
                out.rawMainY = raw[1];
                out.rawCx = raw[2];
                out.rawCy = raw[3];
                game::mainStick(raw[0], raw[1], &out.x, &out.y);
                out.x = mainDeadZone(out.x);
                out.y = mainDeadZone(out.y);
                game::cStick(raw[2], raw[3], &out.cx, &out.cy);
                if (game::isRam(cfg))
                {
                    out.cstickMode = cstickModeFromConfig(cfg, contNo, controllerType);
                    out.cstickWasActive = cstickWasActiveFromConfig(cfg, contNo, out.cstickMode);
                }
                else
                {
                    out.cstickMode = (controllerType == kPadGcc || controllerType == kPadClassic) ? kCStickSmash
                                                                                                   : kCStickNone;
                    DiNet* const net = s_net;
                    if (net != NULL && !partner && ref.playerNo >= 0 && ref.playerNo < game::kMaxFighters)
                    {
                        CStickTrack& ct = net->cstick[ref.playerNo];
                        out.cstickWasActive = ct.valid && cstickActiveRaw(ct.prevCx, ct.prevCy);
                    }
                }
                DiNet* const net = s_net;
                if (net != NULL && !partner && ref.playerNo >= 0 && ref.playerNo < game::kMaxFighters)
                {
                    CStickTrack& ct = net->cstick[ref.playerNo];
                    if (ct.entryId != ref.entryId || !ct.valid || ct.lastHitlag != hitlag)
                    {
                        ct.entryId = ref.entryId;
                        ct.lastHitlag = hitlag;
                        ct.prevCx = raw[2];
                        ct.prevCy = raw[3];
                        ct.valid = true;
                    }
                }
            }
        }
        return true;
    }

#pragma dont_inline on
    // Moves the start by `distance` along the stick (scaled onto a circle of
    // 1); never down through the floor.
    static void shift(Flight& s, float x, float y, float distance)
    {
        clampLength(x, y, 1.0f);
        s.x += x * distance;
        s.y += (s_net->body.ground && y < 0.0f) ? 0.0f : y * distance;
    }

    // Turns the knockback by trajectory DI from stick (sx, sy).
    static void applyDi(Flight& s, float sx, float sy)
    {
        float len = root(s.vx * s.vx + s.vy * s.vy);
        if (len < 0.00001f)
        {
            return;
        }
        clampLength(sx, sy, 1.0025f);
        float c = (s.vx * sy - s.vy * sx) / len;
        c = c > 1.0f ? 1.0f : (c < -1.0f ? -1.0f : c);
        float a = kMaxDi * c * (c < 0.0f ? -c : c);
        float a2 = a * a;
        float sn = a * (1.0f - a2 / 6.0f * (1.0f - a2 / 20.0f));
        float cs = 1.0f - a2 / 2.0f * (1.0f - a2 / 12.0f);
        float x = s.vx * cs - s.vy * sn;
        s.vy = s.vx * sn + s.vy * cs;
        s.vx = x;
    }

    static gfx::Rgba colourAt(const Flight& s, gfx::Rgba colour)
    {
        const DiEnv& env = s_net->env;
        bool out = s.x < env.left || s.x > env.right || s.y > env.top || s.y < env.bottom;
        return out ? s_net->body.blastCol : colour;
    }

    // One frame of flight.
    static void step(Flight& s)
    {
        float decay = s_net->env.decay;
        float len = root(s.vx * s.vx + s.vy * s.vy);
        float k = len > decay ? (len - decay) / len : 0.0f;
        s.vx *= k;
        s.vy *= k;
        s.g += s.accel;
        s.g = s.g < -s.maxFall ? -s.maxFall : s.g;
        if (s_net->body.hasWind)
        {
            diStepWhispyWindX(s_net->body.wind, s.x, s.y, s.wx);
        }
        s.x += s.vx + s.wx;
        s.y += s.vy + s.g;
    }
#pragma dont_inline reset

    // Where a path first meets the stage.
    struct Contact {
        int frame;    // the path's frame that touches
        float x, y;   // the fighter's position when it touches
        float sx, sy; // the point of the stage touched
        float nx, ny; // the line's normal, facing the fighter
        float t;      // how far into the frame's move (dx, dy)
        float dx, dy;
        bool land;    // a floor, from above
    };

    // stRayCheck from (ox, oy) by (dx, dy); keeps the hit in `c` if it is
    // nearer than the fraction `t` of the way. Only the ECB's bottom lands:
    // a floor met from a side point (one at the height of a platform, say)
    // does not count.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void ray(float ox, float oy, float dx, float dy, float& t, Contact& c, bool side)
    {
        Vec3f pos(ox, oy, 0.0f);
        Vec3f dir(dx, dy, 0.0f);
        Vec3f hit, normal;
        if (!extraRayCheck(&pos, &dir, &hit, &normal, true, NULL, false, kRayFighter))
        {
            return;
        }
        float denom = dx * dx + dy * dy;
        if (!(denom > 1.0e-12f))
        {
            return;
        }
        float f = ((hit.m_x - ox) * dx + (hit.m_y - oy) * dy) / denom;
        bool floor = normal.m_y > 0.5f;
        if (f >= 0.0f && f < t && !(side && floor))
        {
            t = f;
            c.sx = hit.m_x;
            c.sy = hit.m_y;
            c.nx = normal.m_x;
            c.ny = normal.m_y;
            c.land = floor;
        }
    }

    // Whether the fighter's ECB meets the stage (or a swept moving platform)
    // on its way from a to b over [tStart, tEnd].
    static bool touches(const Flight& a, const Flight& b, float tStart, float tEnd, Contact& c)
    {
        const DiBody& body = s_net->body;
        float dx = b.x - a.x;
        float dy = b.y - a.y;
        float t = 2.0f;
        if (dy != 0.0f)
        {
            ray(a.x, a.y + (dy < 0.0f ? body.down : body.up), dx, dy, t, c, false);
        }
        if (dx != 0.0f)
        {
            ray(a.x + (dx < 0.0f ? -body.half : body.half), a.y + body.mid, dx, dy, t, c, true);
        }
        if (body.movingPlatCount > 0 && dy <= 0.0f)
        {
            for (int p = 0; p < body.movingPlatCount; p++)
            {
                DiPlatHit hit;
                if (intersectSweptMovingPlat(body.movingPlats[p], tStart, tEnd, a.x, a.y + body.down, b.x,
                                             b.y + body.down, hit)
                    && hit.u < t)
                {
                    t = hit.u;
                    c.sx = hit.x;
                    c.sy = hit.y;
                    c.nx = 0.0f;
                    c.ny = 1.0f;
                    c.land = true;
                }
            }
        }
        if (t > 1.0f)
        {
            return false;
        }
        // A landing shows on the frame whose move crossed the floor, at that
        // frame's x, the feet put on the floor.
        c.x = c.land ? b.x : a.x + t * dx;
        c.y = c.land ? c.sy : a.y + t * dy;
        c.t = t;
        c.dx = dx;
        c.dy = dy;
        return true;
    }

    // The first frame on which the path from `start` meets the stage, in
    // c.frame; 0 if it does not within the frames drawn. One pair of rays
    // covers kChord frames; only a chord that meets the stage is cast again
    // frame by frame.
    static int firstContact(const Flight& start, int frames, Contact& c, int baseFrame = 0)
    {
        if (!s_rays)
        {
            return 0;
        }
        Flight a = start;
        for (int i = 0; i < frames;)
        {
            Flight b = a;
            int k = frames - i < kChord ? frames - i : kChord;
            for (int j = 0; j < k; j++)
            {
                step(b);
            }
            if (touches(a, b, static_cast<float>(baseFrame + i), static_cast<float>(baseFrame + i + k), c))
            {
                Flight p = a;
                for (int j = 1; j <= k; j++)
                {
                    Flight q = p;
                    step(q);
                    if (touches(p, q, static_cast<float>(baseFrame + i + j - 1),
                                static_cast<float>(baseFrame + i + j), c))
                    {
                        return c.frame = i + j;
                    }
                    p = q;
                }
            }
            a = b;
            i += k;
        }
        return 0;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // "Lands here": a line down to the floor and a bar along it. "Hits the
    // stage here": a line to the point touched and a cross on it.
    static void drawContact(const Contact& c, float lift, u8 markWidth)
    {
        gfx::Rgba m = c.land ? kLand : kHit;
        float w = c.land ? kMark : kMark * 0.6f;
        float h = c.land ? 0.0f : w;
        gfx::lineBegin(GX_LINES, c.land ? 4 : 6, markWidth);
        gfx::vertex(c.x, c.y + lift, m);
        gfx::vertex(c.sx, c.sy, m);
        gfx::vertex(c.sx - w, c.sy - h, m);
        gfx::vertex(c.sx + w, c.sy + h, m);
        if (!c.land)
        {
            gfx::vertex(c.sx - w, c.sy + h, m);
            gfx::vertex(c.sx + w, c.sy - h, m);
        }
    }

    // Whether there is a floor at x within kFloorProbe of y; y becomes its
    // height.
    static bool floorAt(float x, float& y)
    {
        Contact f;
        float t = 2.0f;
        if (!s_rays)
        {
            return false;
        }
        ray(x, y + kFloorProbe, 0.0f, -2.0f * kFloorProbe, t, f, false);
        if (t > 1.0f || !f.land)
        {
            return false;
        }
        y = f.sy;
        return true;
    }

    // A dashed line, kDashOn units drawn and kDashOff skipped, measured
    // along the path; it only counts its pieces unless `draw` is set.
    struct Dash {
        bool draw;
        int pieces;
        float phase; // how far into the pattern
        float x, y;  // the point reached
        gfx::Rgba colour;
    };

    static const int kMaxDashPieces = 1024;

    static void dashTo(Dash& d, float x, float y)
    {
        float dx = x - d.x;
        float dy = y - d.y;
        float len = root(dx * dx + dy * dy);
        if (!(len > 0.0f) || len > 2000.0f || d.pieces >= kMaxDashPieces)
        {
            d.x = x;
            d.y = y;
            return;
        }
        const DiEnv& env = s_net->env;
        const float lift = s_net->body.lift;
        for (float done = 0.0f; done < len && d.pieces < kMaxDashPieces;)
        {
            bool on = d.phase < kDashOn;
            float span = (on ? kDashOn : kDashOn + kDashOff) - d.phase;
            float part = len - done < span ? len - done : span;
            if (on)
            {
                d.pieces++;
                if (d.draw)
                {
                    float a = done / len;
                    float b = (done + part) / len;
                    float ex = d.x + dx * b;
                    float ey = d.y + dy * b;
                    bool out = ex < env.left || ex > env.right || ey > env.top || ey < env.bottom;
                    gfx::Rgba c = out ? s_net->body.blastCol : d.colour;
                    gfx::vertex(d.x + dx * a, d.y + dy * a + lift, c);
                    gfx::vertex(ex, ey + lift, c);
                }
            }
            d.phase += part;
            d.phase = d.phase >= kDashOn + kDashOff ? 0.0f : d.phase;
            done += part;
        }
        d.x = x;
        d.y = y;
    }

#if TM_TEST_TELEMETRY
    // Batches trace point lines ("di: %c %d %.3f %.3f\n" or with "+") using
    // integer fixed-point formatting so tracing a 70-150 frame arc does not
    // spend a full console frame in per-line OSReport / float formatting.
    struct TraceBuf {
        char data[240];
        int len;
        void init() { len = 0; }
        void flush()
        {
            if (len > 0)
            {
                data[len] = '\0';
                TM_LOG("%s", data);
                len = 0;
            }
        }
        void addPoint(char tag, bool plus, int frame, float x, float y);
    };

#pragma dont_inline on
    void TraceBuf::addPoint(char tag, bool plus, int frame, float x, float y)
    {
        if (len > static_cast<int>(sizeof(data)) - 48)
        {
            flush();
        }
        float cx = within(x, -100000.0f, 100000.0f) ? x : 0.0f;
        float cy = within(y, -100000.0f, 100000.0f) ? y : 0.0f;
        int n = snprintf(data + len, static_cast<size_t>(sizeof(data) - static_cast<size_t>(len)),
                         plus ? "di: %c+ %d %.3f %.3f\n" : "di: %c %d %.3f %.3f\n", tag, frame, cx, cy);
        if (n > 0)
        {
            int rem = static_cast<int>(sizeof(data)) - 1 - len;
            len += n < rem ? n : rem;
        }
    }
#pragma dont_inline reset
#endif

    // What follows a contact without a tech (rules above): the slide after
    // a landing (or from a grounded start) or the flight after a bounce,
    // from the contact frame's flight `at` for at most `left` frames, dashed
    // into `d`. Stops where the fighter stops, leaves the floor or meets the
    // stage again.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void follow(const Flight& at, const Contact& c, int left, Dash& d, char tag)
    {
        const DiBody& body = s_net->body;
        const DiEnv& env = s_net->env;
        Flight s = at;
        s.x = c.x;
        s.y = c.y;
        int n = 0;
#if TM_TEST_TELEMETRY
        TraceBuf tb;
        tb.init();
#else
        (void)tag;
#endif
        if (c.land)
        {
            float b = body.brake;
            float v = s.vx;
            if (b <= 0.0f || (v < 0.0f ? -v : v) <= 2.0f * b)
            {
                return;
            }
            while (n < kMaxFrames)
            {
                v = v > b ? v - b : (v < -b ? v + b : 0.0f);
                if (v == 0.0f)
                {
                    break;
                }
                if (!floorAt(s.x + v, s.y))
                {
                    break;
                }
                s.x += v;
                n++;
                dashTo(d, s.x, s.y);
#if TM_TEST_TELEMETRY
                if (d.draw && body.trace)
                {
                    tb.addPoint(tag, true, c.frame + n, s.x, s.y);
                }
#endif
            }
#if TM_TEST_TELEMETRY
            tb.flush();
#endif
            return;
        }
        // Multi-bounce reflection (up to kDiExtDefaultMaxBounces = 4) off verified
        // Brawl bounce surfaces: upright walls and level ceilings (on sloped
        // undersides Brawl pushes the ECB up to 7 units or triggers axis-aligned
        // wall reflect 0x47 rather than 2D normal reflection, and near open ledge
        // corners the fighter clears the corner with no bounce).
        DiBounceChain chain;
        initDiBounceChain(chain, kDiExtDefaultMaxBounces);
        Contact curC = c;
        int rem = left;
        int elapsed = c.frame;
        while (rem > 0 && !curC.land && chain.count < chain.maxBounces)
        {
            if (curC.nx * curC.nx < kUpright && curC.ny * curC.ny < kUpright)
            {
                break;
            }
            bool hasCorner = false;
            bool unpredictableEdge = false;
            float nbNx = 0.0f, nbNy = 0.0f;
            for (int side = -1; side <= 1; side += 2)
            {
                Contact o;
                float t = 2.0f;
                float px = curC.sx + kProbe * (curC.nx - side * curC.ny);
                float py = curC.sy + kProbe * (curC.ny + side * curC.nx);
                ray(px, py, -2.0f * kProbe * curC.nx, -2.0f * kProbe * curC.ny, t, o, false);
                if (t > 1.0f)
                {
                    unpredictableEdge = true;
                    break;
                }
                if (o.nx * curC.nx + o.ny * curC.ny < kSameLine)
                {
                    const bool nbAxis = (o.nx * o.nx >= kUpright || o.ny * o.ny >= kUpright);
                    if (nbAxis && (s.vx * o.nx + s.vy * o.ny) < 0.0f)
                    {
                        hasCorner = true;
                        nbNx = o.nx;
                        nbNy = o.ny;
                    }
                    else
                    {
                        unpredictableEdge = true;
                        break;
                    }
                }
            }
            if (unpredictableEdge)
            {
                break;
            }
            float effG = 0.0f; // Match DamageFlyReflect impact check on knockback speed.
            DiBounceStep bStep;
            if (!diStepMultiBounce(chain, s.vx, s.vy, effG, curC.nx, curC.ny, hasCorner, nbNx, nbNy, env.reflectMul,
                                   env.reflectMul, env.reflectSpeed, bStep))
            {
                break;
            }
            float along = (1.0f - curC.t) * (curC.dx * curC.ny - curC.dy * curC.nx);
            s.x += along * curC.ny + bStep.nx * kDiStageSkinEps;
            s.y -= along * curC.nx - bStep.ny * kDiStageSkinEps;
            s.g = 0.0f;
            Contact again;
            int end = firstContact(s, rem, again, elapsed);
            int seg = end != 0 ? end - 1 : rem;
            for (int i = 0; i <= seg; i++)
            {
                dashTo(d, s.x, s.y);
#if TM_TEST_TELEMETRY
                if (d.draw && body.trace)
                {
                    tb.addPoint(tag, true, elapsed + i, s.x, s.y);
                }
#endif
                step(s);
            }
            if (end == 0 || again.land)
            {
                break;
            }
            elapsed += end;
            rem -= end;
            curC = again;
            s.x = curC.x;
            s.y = curC.y;
        }
#if TM_TEST_TELEMETRY
        tb.flush();
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // The continuation from (x, y), dashed, two thirds of `width`.
    static void drawFollow(const Flight& at, const Contact& c, int left, float x, float y, u8 width,
                           gfx::Rgba colour, char tag)
    {
        Dash d = {false, 0, 0.0f, x, y, colour};
        follow(at, c, left, d, tag);
        if (d.pieces > 0)
        {
            gfx::lineBegin(GX_LINES, 2 * d.pieces, static_cast<u8>(width * 2 / 3));
            Dash e = {true, 0, 0.0f, x, y, colour};
            follow(at, c, left, e, tag);
        }
    }

    // Draws the path from the body through the start of `start` until
    // hitstun ends or the fighter meets the stage, then what follows if it
    // does not tech, dashed and thinner; logs it while traced. On the
    // ground a knockback that does not lift the fighter only slides it.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void drawPath(const Flight& start, u8 width, gfx::Rgba colour, char tag)
    {
        const DiBody& body = s_net->body;
        Flight s = start;
        float lift = body.lift;
        Contact c;
        if (body.floor && s.vy <= 0.0f)
        {
            c.frame = 0;
            c.x = s.x;
            c.y = s.y;
            c.land = true;
            drawFollow(s, c, 0, s.x, s.y, width, colour, tag);
            return;
        }
        int end = firstContact(s, body.frames, c);
        int n = end != 0 ? end : body.frames;
#if TM_TEST_TELEMETRY
        TraceBuf tb;
        tb.init();
#endif
        gfx::lineBegin(GX_LINESTRIP, n + 2, width);
        gfx::vertex(body.x, body.y + lift, colour);
        gfx::vertex(s.x, s.y + lift, colourAt(s, colour));
        for (int i = 1; i <= n; i++)
        {
            step(s);
            if (i == end)
            {
                gfx::vertex(c.x, c.y + lift, colourAt(s, colour));
                break;
            }
            gfx::vertex(s.x, s.y + lift, colourAt(s, colour));
#if TM_TEST_TELEMETRY
            if (body.trace)
            {
                tb.addPoint(tag, false, i, s.x, s.y);
            }
#endif
        }
#if TM_TEST_TELEMETRY
        tb.flush();
#endif
        if (end == 0)
        {
            return;
        }
        drawFollow(s, c, body.frames - end, c.x, c.y, width, colour, tag);
        u8 contactWidth = static_cast<u8>(width == kWidthMain ? kWidthContactMain : kWidthContactGuide);
        drawContact(c, lift, contactWidth);
#if TM_TEST_TELEMETRY
        if (body.trace)
        {
            TM_LOG("di: %c %s %d %.3f %.3f normal %.3f %.3f speed %.3f %.3f\n", tag, c.land ? "lands" : "touches", end,
                   c.x, c.y, c.nx, c.ny, s.vx, s.vy);
        }
#endif
    }

    // Alternating SDI shift ticks during hitlag (anchored to exact hitlag ECB Y).
    static void drawTrail(const Trail& t, u8 cbMode)
    {
        if (t.n < 2)
        {
            return;
        }
        gfx::Rgba cA = ui::diLineColor(ui::kDiLineSdiA, cbMode);
        gfx::Rgba cB = ui::diLineColor(ui::kDiLineSdiB, cbMode);
        gfx::lineBegin(GX_LINES, 2 * (t.n - 1), kWidthMain);
        for (int k = 1; k < t.n; k++)
        {
            gfx::Rgba c = (k & 1) ? cA : cB;
            gfx::vertex(t.xy[k - 1][0], t.xy[k - 1][1], c);
            gfx::vertex(t.xy[k][0], t.xy[k][1], c);
        }
    }

    static void clearGuideCache(FighterGuideCache& gc)
    {
        gc.lastFrame = 0u;
        gc.phase = kGuideIdle;
        gc.fadeTicks = 0u;
        gc.initialHitstun = 0;
        gc.lastHitstun = 0;
        gc.launchedGrounded = 0u;
        gc.guideMask = 0u;
        for (int k = 0; k < kGuideSlots; k++)
        {
            gc.poly[k].valid = 0u;
            gc.poly[k].count = 0u;
        }
    }

    // Replays one cached whisper-thin background guide (~10 us on Wii GX, zero raycasts).
    static void drawCachedGuidePoly(const CachedGuidePoly& poly, gfx::Rgba colour)
    {
        if (poly.valid == 0u || poly.count < 2u || (colour & 0xFFu) < 4u)
        {
            return;
        }
        gfx::lineBegin(GX_LINESTRIP, poly.count, kWidthGuide);
        for (u16 i = 0; i < poly.count; i++)
        {
            gfx::vertex(diDequantizeCoord(poly.xy[i][0]), diDequantizeCoord(poly.xy[i][1]), colour);
        }
    }

    // Replays all valid cached guides in hitlag paint order (No-DI -> Combo -> Survival)
    // so Survival always sits above No-DI and Combo when overlapping.
    static void drawCachedGuides(const FighterGuideCache& gc, int hitstun, u8 cbMode)
    {
        bool live = (gc.phase == kGuideHitlag || gc.phase == kGuideFlight);
        float aScale = diGuideAlphaScale(hitstun, gc.initialHitstun, live, gc.fadeTicks);
        if (aScale <= 0.02f)
        {
            return;
        }
        for (int k = kGuideSlots - 1; k >= 0; k--)
        {
            if (gc.poly[k].valid == 0u) continue;
            gfx::Rgba base = ui::diLineColor(gc.poly[k].kind, cbMode);
            drawCachedGuidePoly(gc.poly[k], ui::style::scaleAlpha(base, aScale));
        }
    }

    // Computes, draws, and optionally caches one whisper-thin background DI guide
    // radiating from the exact SDI/ASDI-shifted launch origin `start`.
    static void drawAndCacheGuide(const Flight& start, u8 lineKind, gfx::Rgba colour, CachedGuidePoly* dst)
    {
        const DiBody& body = s_net->body;
        Flight s = start;
        const float lift = body.lift;
        if (dst != NULL)
        {
            dst->valid = 0u;
            dst->count = 0u;
            dst->kind = lineKind;
        }
        if (body.floor && s.vy <= 0.0f)
        {
            return;
        }
        Contact c;
        int end = firstContact(s, body.frames, c);
        int n = end != 0 ? end : body.frames;
        if (n < 1)
        {
            return;
        }
        if (n > kGuideMaxPts - 1) n = kGuideMaxPts - 1;
        u16 maxPts = static_cast<u16>(n + 1);
        gfx::lineBegin(GX_LINESTRIP, maxPts, kWidthGuide);
        float px = s.x;
        float py = s.y + lift;
        gfx::vertex(px, py, colour);
        u16 written = 0u;
        if (dst != NULL)
        {
            dst->xy[written][0] = diQuantizeCoord(px);
            dst->xy[written][1] = diQuantizeCoord(py);
            written++;
        }
        for (int i = 1; i <= n; i++)
        {
            step(s);
            px = (i == end) ? c.x : s.x;
            py = ((i == end) ? c.y : s.y) + lift;
            gfx::vertex(px, py, colour);
            if (dst != NULL && written < kGuideMaxPts)
            {
                dst->xy[written][0] = diQuantizeCoord(px);
                dst->xy[written][1] = diQuantizeCoord(py);
                written++;
            }
        }
        if (dst != NULL && written >= 2u)
        {
            dst->count = written;
            dst->valid = 1u;
        }
    }

    static void emitDiGuide(const Flight& origin, float sink, float dx, float dy, bool applyVec, u8 lineKind,
                            u8 cbMode, CachedGuidePoly* dst)
    {
        const DiBody& body = s_net->body;
        Flight f = origin;
        if (applyVec)
        {
            applyDi(f, dx, dy);
        }
        applyHitlagGroundSlideClamp(body.floor, sink, body.y, f.accel, f.vy, f.y);
        drawAndCacheGuide(f, lineKind, ui::diLineColor(lineKind, cbMode), dst);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool readEnv()
    {
        DiEnv& env = s_net->env;
        float* v = &env.threshold;
        for (int i = 0; i < 7; i++)
        {
            u32 addr = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 6u, addrs::rel::kSoraMeleeBss, kEnvAt[i]);
            if (!game::isRamWord(reinterpret_cast<const void*>(addr)))
            {
                return false;
            }
            v[i] = *reinterpret_cast<const float*>(addr);
            if (!within(v[i], 0.0f, kEnvMax[i]))
            {
                return false;
            }
        }
        void* camera = display::cameraController();
        if ((reinterpret_cast<u32>(camera) & 3u) != 0u
            || !game::isRamSpan(reinterpret_cast<u32>(camera), 0x168u))
        {
            return false;
        }
        const float* zones = reinterpret_cast<const float*>(reinterpret_cast<u32>(camera) + 0x158);
        for (int i = 0; i < 4; i++)
        {
            v[7 + i] = zones[i];
        }
        return env.left < env.right && env.bottom < env.top;
    }

    static void fighter(const game::FighterRef& ref, Fighter* f, bool partner, Trail* t, FighterGuideCache* gc,
                        bool simPaused, u32 curFrame)
    {
        DiNet* const net = s_net;
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL || !game::isRam(m->m_postureModule) || !game::isRam(m->m_stopModule)
            || !game::isRam(m->m_groundModule) || !game::isRam(m->m_situationModule))
        {
            return;
        }
        const void* gravity = energy(m, kEnergyGravity, 1);
        const void* damage = energy(m, kEnergyDamage, 4);
        int hitlag = static_cast<soStopModuleImpl*>(m->m_stopModule)->getHitStopRealFrame();
        int hitstun = game::fighterHitstun(m);
        const u8 cbMode = ui::activeColorblindMode();
        const u8 diGuides = main::settings().display.diVectorMode;
        Flight s;
        s.x = floatAt(m->m_postureModule, 0xC);
        s.y = floatAt(m->m_postureModule, 0x10);
        if (!math::inCoordRange(s.x) || !math::inCoordRange(s.y))
        {
            return;
        }
        float rawLift = m->m_groundModule->getCenterPos(0).m_y - s.y;
        float ecbLift = within(rawLift, 0.0f, 40.0f) ? rawLift : 0.0f;
        if (t != NULL)
        {
            bool trailGap = !simPaused && t->lastFrame != 0u && (curFrame < t->lastFrame || curFrame > t->lastFrame + 2u);
            if (t->entryId != ref.entryId || hitlag <= 0 || trailGap)
            {
                t->entryId = ref.entryId;
                t->n = 0;
            }
            t->lastFrame = curFrame;
            float wy = s.y + ecbLift;
            if (hitlag > 0 && t->n < kTrail && (t->n == 0 || t->xy[t->n - 1][0] != s.x || t->xy[t->n - 1][1] != wy))
            {
                t->xy[t->n][0] = s.x;
                t->xy[t->n][1] = wy;
                t->n++;
            }
        }
        if (net != NULL && !partner && ref.playerNo >= 0 && ref.playerNo < game::kMaxFighters)
        {
            CStickTrack& ct = net->cstick[ref.playerNo];
            bool csGap = !simPaused && ct.lastFrame != 0u && (curFrame < ct.lastFrame || curFrame > ct.lastFrame + 2u);
            if (ct.entryId != ref.entryId || hitlag <= 0 || csGap)
            {
                ct.entryId = ref.entryId;
                ct.lastHitlag = 0;
                ct.prevCx = 0;
                ct.prevCy = 0;
                ct.valid = false;
            }
            ct.lastFrame = curFrame;
        }
        if (gc != NULL)
        {
            bool gapReset = !simPaused && gc->lastFrame != 0u && (curFrame < gc->lastFrame || curFrame > gc->lastFrame + 2u);
            if (gc->entryId != ref.entryId || diGuides == main::kDiGuideOff || gc->guideMask != diGuides || gapReset)
            {
                gc->entryId = ref.entryId;
                clearGuideCache(*gc);
            }
            if (gc->phase != kGuideIdle)
            {
                gc->lastFrame = curFrame;
            }
        }
        if (hitstun <= 0 || gravity == NULL || damage == NULL)
        {
            // Hitstun just ended: run brief 6f quick-fade on any cached guides, then clear.
            if (gc != NULL && gc->phase != kGuideIdle)
            {
                if (gc->phase != kGuideFading)
                {
                    gc->phase = kGuideFading;
                    gc->fadeTicks = kDiGuideFadeFrames;
                }
                drawCachedGuides(*gc, 0, cbMode);
                if (!simPaused && gc->fadeTicks > 0u)
                {
                    gc->fadeTicks--;
                }
                if (gc->fadeTicks == 0u)
                {
                    clearGuideCache(*gc);
                }
            }
            return;
        }
        s.vx = floatAt(damage, kSpeed);
        s.vy = floatAt(damage, kSpeed + 4);
        s.g = floatAt(gravity, kSpeed + 4);
        s.accel = floatAt(gravity, kAccel);
        s.maxFall = floatAt(gravity, kMaxFall);
        s.wx = 0.0f;
        if (!within(s.vx, -1000.0f, 1000.0f) || !within(s.vy, -1000.0f, 1000.0f) || !within(s.g, -1000.0f, 1000.0f)
            || !within(s.accel, -2.0f, 0.0f) || !within(s.maxFall, 0.0f, 20.0f))
        {
            return;
        }
        DiBody& body = net->body;
        const DiEnv& env = net->env;
        body.frames = hitstun < kMaxFrames ? hitstun : kMaxFrames;
        body.x = s.x;
        body.y = s.y;
        body.blastCol = ui::diLineColor(ui::kDiLineBlast, cbMode);
        // Draw trajectories from the fighter's ECB centre.
        body.lift = ecbLift;
        soGroundModule* ground = m->m_groundModule;
        Vec2f left = ground->getLeftPos(0);
        body.down = ground->getDownPos(0).m_y - s.y;
        body.up = ground->getUpPos(0).m_y - s.y;
        body.half = (ground->getRightPos(0).m_x - left.m_x) * 0.5f;
        body.mid = left.m_y - s.y;
        if (!math::inCoordRange(body.down) || !math::inCoordRange(body.up)
            || !math::inCoordRange(body.half) || !math::inCoordRange(body.mid))
        {
            return;
        }
        soModuleAccesser* accesser = reinterpret_cast<soModuleAccesser*>(game::wordAt(f, 0x60));
        body.brake = extraConstFloat(accesser, kGroundBrake) * env.groundMul;
        body.brake = within(body.brake, 0.0f, 1.0f) ? body.brake : 0.0f;
        if (body.down < kLowEcb)
        {
            // The ECB's bottom is at the feet (standing, or held there just
            // after the launch); in tumble it rises (see the flight notes at the top).
            body.down = kTumbleBottom * (body.up - body.down);
        }
        if (t != NULL && hitlag > 0)
        {
            drawTrail(*t, cbMode);
        }
        // In hitlag a fighter hit on the ground can already be in the air
        // situation (its smash DI then moves it down in full); for staying
        // on the ground and sliding, its feet on a floor count.
        float feet = s.y;
        body.ground = m->m_situationModule->getKind() != Situation_Air;
        body.floor = body.ground || (hitlag > 0 && floorAt(s.x, feet) && s.y - feet < kOnFloor);
        Stick st;
        memset(&st, 0, sizeof(st));
        st.cstickMode = kCStickNone;
        bool own = hitlag > 0 && readStick(ref, partner, hitlag, st);
        float stageCenterX = (env.left + env.right) * 0.5f;
        float facing = s.vx >= 0.0f ? 1.0f : -1.0f;
        const gfx::Rgba liveCol = ui::diLineColor(ui::kDiLineLive, cbMode);
#if TM_TEST_TELEMETRY
        int player = ref.playerNo + (partner ? 4 : 0);
        body.trace = g_diTrace == player + 1;
        if (body.trace)
        {
            TM_LOG("di: P%d at %.3f %.3f hitlag %d hitstun %d speed %.4f %.4f stick %.3f %.3f\n", player + 1, s.x, s.y,
                   hitlag, hitstun, s.vx, s.vy, st.x, st.y);
        }
#endif
        if (hitlag <= 0)
        {
            // Launched: replay cached whisper-thin guides (~0.01ms) behind slim Live DI.
            if (gc != NULL && gc->phase != kGuideIdle)
            {
                if (gc->phase == kGuideHitlag)
                {
                    gc->phase = kGuideFlight;
                }
                if (!body.ground)
                {
                    gc->launchedGrounded = 0u;
                }
                int status = game::fighterStatus(m);
                if (gc->phase == kGuideFlight
                    && diGuideShouldTerminate(hitstun, gc->lastHitstun, body.ground, gc->launchedGrounded != 0u, status))
                {
                    if (gc->lastHitstun > 0 && hitstun > gc->lastHitstun)
                    {
                        clearGuideCache(*gc);
                    }
                    else
                    {
                        gc->phase = kGuideFading;
                        gc->fadeTicks = kDiGuideFadeFrames;
                    }
                }
                gc->lastHitstun = hitstun;
                drawCachedGuides(*gc, hitstun, cbMode);
                if (!simPaused && gc->phase == kGuideFading && gc->fadeTicks > 0u)
                {
                    gc->fadeTicks--;
                    if (gc->fadeTicks == 0u)
                    {
                        clearGuideCache(*gc);
                    }
                }
            }
            // Launched: the speeds already carry the DI.
            drawPath(s, kWidthMain, liveCol, 'l');
            return;
        }

        // Hitlag frame: compute SDI + ASDI launch origin FIRST so Live DI and any opt-in
        // background guides radiate honestly from the exact same launch point.
        Flight sOrigin = s;
        float sink = 0.0f;
        HitlagPreviewResult preview;
        memset(&preview, 0, sizeof(preview));
        if (own)
        {
            float mul = sdiMul(m);
            HitlagPreviewInput pin;
            pin.hitlag = hitlag;
            pin.mode = st.cstickMode;
            pin.hasHumanPad = st.hasHumanPad;
            pin.rawMainX = st.rawMainX;
            pin.rawMainY = st.rawMainY;
            pin.rawCx = st.rawCx;
            pin.rawCy = st.rawCy;
            pin.cstickWasActive = st.cstickWasActive;
            pin.prevMainX = st.lx;
            pin.prevMainY = st.ly;
            pin.fallbackMainX = st.x;
            pin.fallbackMainY = st.y;
            pin.threshold = env.threshold;
            preview = previewHitlagFrame(pin);
            for (int k = 0; k < preview.sdiCount; k++)
            {
                shift(sOrigin, preview.sdiX[k], preview.sdiY[k], env.sdi * mul);
            }
            // Downward ASDI on the ground keeps the fighter there, to slide,
            // unless the launch lifts it more than the ASDI moved it down.
            if (preview.hasAsdi)
            {
                sink = body.floor && preview.asdiY < 0.0f ? -preview.asdiY * env.asdi * mul : 0.0f;
                shift(sOrigin, preview.asdiX, preview.asdiY, env.asdi * mul);
            }
        }

        // Draw and cache any opted-in whisper-thin guides BEFORE Live DI (background layer).
        if (diGuides != main::kDiGuideOff)
        {
            if (gc != NULL)
            {
                clearGuideCache(*gc);
                gc->entryId = ref.entryId;
                gc->lastFrame = curFrame;
                gc->phase = kGuideHitlag;
                gc->fadeTicks = 0u;
                gc->initialHitstun = hitstun;
                gc->lastHitstun = hitstun;
                gc->launchedGrounded = body.ground ? 1u : 0u;
                gc->guideMask = diGuides;
            }
            if (diGuideWantsNoDi(diGuides))
            {
                emitDiGuide(sOrigin, sink, 0.0f, 0.0f, false, ui::kDiLineNoDi, cbMode,
                            gc != NULL ? &gc->poly[2] : NULL);
            }
            if (diGuideWantsCombo(diGuides) || diGuideWantsSurvival(diGuides))
            {
                DiVectorResult surv = resolveSurvivalDi(sOrigin.vx, sOrigin.vy, sOrigin.x, stageCenterX, facing);
                if (diGuideWantsCombo(diGuides))
                {
                    emitDiGuide(sOrigin, sink, -surv.dx, -surv.dy, true, ui::kDiLineCombo, cbMode,
                                gc != NULL ? &gc->poly[1] : NULL);
                }
                if (diGuideWantsSurvival(diGuides))
                {
                    emitDiGuide(sOrigin, sink, surv.dx, surv.dy, true, ui::kDiLineSurvival, cbMode,
                                gc != NULL ? &gc->poly[0] : NULL);
                }
            }
        }

        if (!own)
        {
            drawPath(s, kWidthMain, liveCol, 'n');
            return;
        }
        Flight sLive = sOrigin;
        applyDi(sLive, preview.tdiX, preview.tdiY);
        applyHitlagGroundSlideClamp(body.floor, sink, body.y, sLive.accel, sLive.vy, sLive.y);
        drawPath(sLive, kWidthMain, liveCol, 'p');
    }

    void diDraw(const game::MatchState& m)
    {
        DiNet* const net = s_net;
        if (net == NULL || !m.running || !readEnv())
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        const bool simPaused = m.paused || game::frozen() || game::categoriesPaused();
        const u32 curFrame = game::frameCounter();
        DiStageLiveState stLive;
        memset(&stLive, 0, sizeof(stLive));
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
        extra2StageOptionsDiState(&stLive);
#else
        stageOptionsDiState(stLive);
#endif
        net->body.hasWind = stLive.whispyState != 0u;
        if (net->body.hasWind)
        {
            initDiWhispyWind(net->body.wind, stLive.whispyState, false);
        }
        int mCnt = 0;
        if (stLive.svMoving != 0u)
        {
            DiMovingPlat& mp = net->body.movingPlats[mCnt++];
            initDiMovingPlat(mp);
            mp.mode = kDiPlatOscillate;
            mp.active = true;
            mp.centerX = stLive.svHazardOff != 0u ? 0.0f : 1.585f;
            mp.centerY = 28.86f;
            mp.halfWidth = 21.1f;
            mp.ampX = stLive.svHazardOff != 0u ? 68.0f : 104.15f;
            mp.periodFrames = 1200.0f;
            mp.phaseFrames = stLive.svPhase;
        }
        else if (stLive.fodMovingMask != 0u)
        {
            for (int side = 0; side < 2; side++)
            {
                if ((stLive.fodMovingMask & (1u << side)) != 0u)
                {
                    DiMovingPlat& mp = net->body.movingPlats[mCnt++];
                    initDiMovingPlat(mp);
                    mp.mode = kDiPlatLinear;
                    mp.active = true;
                    mp.useTarget = true;
                    mp.disableBelowY = true;
                    mp.centerX = side == 1 ? 36.5f : -36.5f;
                    mp.centerY = stLive.fodCurY[side];
                    mp.halfWidth = 19.0f;
                    mp.velY = stLive.fodTgtY[side] > stLive.fodCurY[side] ? 0.375f : -0.375f;
                    mp.targetX = mp.centerX;
                    mp.targetY = stLive.fodTgtY[side];
                }
            }
        }
        net->body.movingPlatCount = mCnt;
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            Trail* tr = (p >= 0 && p < game::kMaxFighters) ? &net->trails[p] : NULL;
            FighterGuideCache* gc = (p >= 0 && p < game::kMaxFighters) ? &net->guides[p] : NULL;
            fighter(refs[i], refs[i].fighter, false, tr, gc, simPaused, curFrame);
            if (refs[i].partner != NULL)
            {
                fighter(refs[i], refs[i].partner, true, NULL, NULL, simPaused, curFrame);
            }
        }
    }

    // P+'s Draw DI (Code Menu > Debug Mode Settings) follows its Code Menu
    // line, found by its text from 0x804E0000 (u16 size, value +8, range
    // +0x10/+0x14, text +0x1C); not found, it is left alone. Hidden while the
    // DI Display is on: with both on it read the human's pad under frame
    // advance and left lines on screen (seen; setup not recorded).
    enum { kMenuData = addrs::pplus::kCodeMenuBase, kMenuScan = 0x3000, kLineText = 0x1C, kLineValue = 8 };
    static u32* s_drawDi = NULL;
    static bool s_drawDiSearched = false;
    static bool s_drawDiHidden = false;
    static u32 s_drawDiSaved = 0;

    static u32* findDrawDi()
    {
        if (!game::code_probe::hasCodeMenu())
        {
            return NULL;
        }
        for (u32 at = kMenuData; at < kMenuData + kMenuScan; at += 4)
        {
            const void* line = reinterpret_cast<const void*>(at);
            u32 size = *reinterpret_cast<const u16*>(line);
            if (game::sameString(reinterpret_cast<const char*>(at + kLineText), "Draw DI:  %s") && size >= 0x2A
                && size <= 0x40 && game::wordAt(line, 0x10) == 0 && game::wordAt(line, 0x14) == 1
                && game::wordAt(line, kLineValue) <= 1)
            {
                return reinterpret_cast<u32*>(at + kLineValue);
            }
        }
        return NULL;
    }

    void diHideDrawDi(bool hide)
    {
        if (hide && !s_drawDiSearched)
        {
            s_drawDiSearched = true;
            s_drawDi = findDrawDi();
            TM_LOG("di: Project+ Draw DI line %08x\n", s_drawDi);
        }
        if (s_drawDi == NULL)
        {
            return;
        }
        if (hide)
        {
            // Turned on in the Code Menu while hidden: that is the value
            // to put back.
            if (!s_drawDiHidden || *s_drawDi != 0)
            {
                s_drawDiSaved = *s_drawDi;
                *s_drawDi = 0;
                s_drawDiHidden = true;
            }
        }
        else if (s_drawDiHidden)
        {
            *s_drawDi = s_drawDiSaved;
            s_drawDiHidden = false;
        }
    }

    bool diCompassVisible(const game::MatchState& m, bool menuOpen)
    {
        (void)m;
        (void)menuOpen;
        // Live floating corner DI radar box window retired; 3D trajectory arcs
        // (diDraw) and the menu Pick DI Angle overlay (diDrawCustomPickerOverlay)
        // remain active and untouched.
        return false;
    }

    void diCompassDraw(const game::MatchState& m, bool menuOpen)
    {
        (void)m;
        (void)menuOpen;
#if TM_TEST_TELEMETRY
        if (s_net != NULL)
        {
            s_net->pickerDebug.compassDrawn = 0;
        }
#endif
    }

    static int atan2Deg360(float x, float y)
    {
        float ax = x < 0.0f ? -x : x;
        float ay = y < 0.0f ? -y : y;
        if (ax < 0.0001f && ay < 0.0001f)
        {
            return 0;
        }
        bool swap = ay > ax;
        float t = swap ? (ax / ay) : (ay / ax);
        float deg = 45.0f * t + 15.6f * t * (1.0f - t);
        if (swap)
        {
            deg = 90.0f - deg;
        }
        if (x < 0.0f)
        {
            deg = 180.0f - deg;
        }
        if (y < 0.0f)
        {
            deg = 360.0f - deg;
        }
        int d = f2i(deg + 0.5f);
        if (d >= 360)
        {
            d -= 360;
        }
        return d < 0 ? 0 : d;
    }

    static u8 activeHumanControllerType()
    {
        display::ViewerPad vp;
        int hPort = game::primaryHumanPort();
        if (hPort >= 0 && hPort < display::kPortPads && display::inputViewerPad(hPort, vp) && vp.connected != 0)
        {
            return vp.controllerType;
        }
        for (int p = 0; p < display::kPortPads; p++)
        {
            if (display::inputViewerPad(p, vp) && vp.connected != 0)
            {
                return vp.controllerType;
            }
        }
        return kPadGcc;
    }

    static const char* diPickerPromptText(u8 controllerType, bool picking)
    {
        // gfPadType: 0 GCC, 1 Classic, 2 Sideways Wiimote, 3 Wiimote + Nunchuk.
        if (picking)
        {
            return controllerType == 2u ? "D-Pad: Aim angle" : "Tilt stick to aim";
        }
        if (controllerType == 2u)
        {
            return "2: Aim / Lock";
        }
        if (controllerType == 1u)
        {
            return "R-Stick: Aim   A: Stick / Lock";
        }
        if (controllerType == 3u)
        {
            return "A: Stick Aim / Lock";
        }
        return "C-Stick: Aim   A: Stick / Lock";
    }

    static void drawPickerFitLine(float x, float capY, const char* text, gfx::Rgba color, float cap, float maxW)
    {
        float sc = ui::style::scaleForCap(cap);
        float tw = gfx::textWidth(text, sc);
        float sx = (maxW > 0.0f && tw > maxW && tw > 0.0f) ? (sc * maxW / tw) : sc;
        float dy = ui::style::textYForCap(capY, sc);
        gfx::text(x + gfx::xScale(), dy + 1.0f, text, 0x000000C8u, sx, sc);
        gfx::text(x, dy, text, color, sx, sc);
    }

    void diDrawCustomPickerOverlay(bool railMode)
    {
        const main::Settings& set = main::settings();
        if (set.cpu.options.control != cpu::kControlLab || set.cpu.options.tdi != cpu::kTdiCustom)
        {
            return;
        }
        bool picking = ui::menuScratch()[ui::kDiPickActiveScratchOffset] != 0;
        u8 padType = activeHumanControllerType();
        float xs = gfx::xScale();
        float paneCenter = railMode ? 392.0f : 315.0f;
        bool compact = !railMode;
        float topY = compact ? 252.0f : 244.0f;
        float cardW = ui::style::w(276.0f);
        float cardH = compact ? 104.0f : 114.0f;
        float cardX = ui::style::cx(paneCenter) - cardW * 0.5f;

        // Pass 1: smoked-charcoal card + octagonal gate + dial ray (all shapes before text).
        float bx = ui::style::w(2.0f);
        gfx::Rgba borderCol = picking ? ui::style::kLabFocusGold : kHudSteelBorder;
        gfx::fillRect(cardX - bx, topY - 2.0f, cardW + 2.0f * bx, cardH + 4.0f, ui::style::kLabBorderColor);
        gfx::fillRect(cardX, topY, cardW, cardH, borderCol);
        gfx::fillGradV(cardX + bx, topY + 2.0f, cardW - 2.0f * bx, cardH - 4.0f, kHudCardGlassTop, kHudCardGlassBot);

        float ry = compact ? 31.0f : 35.0f;
        float rx = ry * xs;
        float cx = cardX + ui::style::w(50.0f);
        float cy = topY + cardH * 0.5f;

        gfx::fillEllipse(cx, cy, rx * 0.94f, ry * 0.94f, kHudDialBg);
        gfx::lineBegin(GX_LINES, 4, 8);
        gfx::vertex(cx - rx * 0.92f, cy, kHudAxisLine);
        gfx::vertex(cx + rx * 0.92f, cy, kHudAxisLine);
        gfx::vertex(cx, cy - ry * 0.92f, kHudAxisLine);
        gfx::vertex(cx, cy + ry * 0.92f, kHudAxisLine);

        gfx::Rgba rimCol = picking ? ui::style::kLabFocusGold : 0xDCE5EEFFu;
        gfx::lineBegin(GX_LINESTRIP, 9, 12);
        for (int k = 0; k <= 16; k += 2)
        {
            float ux, uy;
            unitPoint16(k & 15, ux, uy);
            gfx::vertex(cx + ux * rx, cy - uy * ry, rimCol);
        }

        float vx = i2fScale(set.cpuTables.customDiX, 0.01f);
        float vy = i2fScale(set.cpuTables.customDiY, 0.01f);
        clampLength(vx, vy, 1.0f);
        bool hasVec = (vx * vx + vy * vy > 0.0004f);
        drawDialRayDot(cx, cy, rx, ry, vx, vy, 0.90f, 3.0f, xs, ui::style::kLabTealTop, ui::style::kLabFocusGold, 16,
                       hasVec);

        // Pass 2: batched text (>= 8.0 px 480i cap floor on every row, controller-accurate glyphs).
        float tx = cardX + ui::style::w(98.0f);
        float textMaxW = (cardX + cardW - ui::style::w(8.0f)) - tx;
        float rowStep = compact ? 26.0f : 28.0f;
        float row0 = topY + (compact ? 18.0f : 20.0f);
        drawPickerFitLine(tx, row0, picking ? "Aiming DI Angle" : "Custom DI Angle", ui::style::kLabFocusGold,
                          ui::style::kTypeMeta, textMaxW);
        char line[32];
        if (hasVec)
        {
            int deg = atan2Deg360(vx, vy);
            if (deg > 180)
            {
                deg -= 360;
            }
            snprintf(line, sizeof(line), "%+d deg", deg);
        }
        else
        {
            snprintf(line, sizeof(line), "Neutral (0 deg)");
        }
        drawPickerFitLine(tx, row0 + rowStep, line, kHudTextValue, 9.5f, textMaxW);
        drawPickerFitLine(tx, row0 + rowStep * 2.0f, diPickerPromptText(padType, picking),
                          picking ? ui::style::kLabFocusGold : kHudTextLabel, ui::style::kTypeMicro, textMaxW);
    }

    void diReset()
    {
        DiNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            net->trails[i].n = 0;
            net->cstick[i].entryId = -1;
            net->cstick[i].lastHitlag = 0;
            net->cstick[i].prevCx = 0;
            net->cstick[i].prevCy = 0;
            net->cstick[i].valid = false;
            net->guides[i].entryId = -1;
            clearGuideCache(net->guides[i]);
        }
    }

    void diAttach()
    {
        freeNetPtr(s_net);
        DiNet* const net = allocNetArray<DiNet>(1);
        s_net = net;
        diReset();
#if TM_TEST_TELEMETRY
        if (net != NULL)
        {
            memset(&net->pickerDebug, 0, sizeof(net->pickerDebug));
            net->pickerDebug.magic = 0x544D4450u; // "TMDP"
        }
        g_diTrace = 0;
#endif
        typedef bool (*RayFn)(Vec3f*, Vec3f*, Vec3f*, Vec3f*, bool, grCollision*, bool, u8);
        const u32* code = reinterpret_cast<const u32*>(static_cast<RayFn>(&stRayCheck));
        s_rays = true;
        for (u32 i = 0; i < sizeof(kRayWords) / 4; i++)
        {
            s_rays = s_rays && (kRayWords[i] == 0 || code[i] == kRayWords[i]);
        }
#if TM_TEST_TELEMETRY
        if (net != NULL)
        {
            TM_LOG("di: trace byte at %08x; picker block at %08x; stage rays %s\n", &g_diTrace, &net->pickerDebug,
                   s_rays ? "ok" : "not as expected: off");
        }
#else
        if (net != NULL)
        {
            TM_LOG("di: stage rays %s\n", s_rays ? "ok" : "not as expected: off");
        }
#endif
    }

    void diDetach()
    {
        diReset();
        freeNetPtr(s_net);
    }
}
}
