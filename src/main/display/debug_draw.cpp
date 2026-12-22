#include "main/display/debug_draw.h"

#include <gf/gf_camera.h>
#include <gf/gf_task.h>
#include <so/so_kind.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/extra2_bridge.h"
#include "extra/hitbox_colors.h"
#include "extra/hitbox_colors_core.h"
#include "extra/pplus_collision.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/replay_takeover.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"

// Draws hitboxes, hurtboxes, shields, ECBs and stage collision by calling
// P+ 3.2.1's renderDebug routines from the render hook: docs/internals.md,
// "Hitbox and collision drawing". Each entry is checked against its expected
// code first; a mismatch turns the option off.
namespace tm {
namespace extra {
    bool drawColoredHitboxesModules(const soModuleEnumeration* m, bool isFighter);
}
namespace display {
    enum {
        kAttackDraw = addrs::pplus::kAttackRenderDebug,
        kHitDraw = addrs::pplus::kHitRenderDebug,
        kShieldColourHook = addrs::pplus::kShieldColorHook,
        kEcbPatch1 = addrs::pplus::kEcbPatch1,
        kEcbPatch2 = addrs::pplus::kEcbPatch2,
        kDrawCollisionList = addrs::pplus::kDrawCollisionList,
        kCollisionList = addrs::dol::kGrCollisionList,
        kDebugDataReady = addrs::pplus::kDebugDataReady,
        kSlotHit = 0xD8,
        kSlotAttack = 0x120,
        kSlotShield = 0x88,
        kSlotEcb = 0x21C,
        kModGround = 0x10,
        kModAttack = 0x1C,
        kModHit = 0x20,
        kModShield = 0x24,
        kModReflector = 0x28,
        kModAbsorber = 0x2C,
        kSoraMeleeText = addrs::rel::kSoraMeleeText,
        kSoraMeleeEnd = addrs::rel::kSoraMeleeEnd,
        kCodeStart = 0x80000000,
        kCodeEnd = 0x81800000,
        kMaxCollisionEntries = 512
    };

    // First words of the bodies the entries branch to (read in the emulator).
    static const u32 kAttackBody[] = {0x9421FFB0, 0x7C0802A6, 0x90010054, 0x93E1004C, 0x93C10048,
                                      0x93A10044, 0x93810040, 0x7C7C1B78, 0x3D808001, 0x618C9FA4};
    static const u32 kHitBody[] = {0x9421FFB0, 0x7C0802A6, 0x90010054, 0x93E1004C, 0x93C10048,
                                   0x93A10044, 0x93810040, 0x7C7C1B78, 0x7C9D2378};
    static const u32 kCollisionBody[] = {0x9421FFB0, 0x7C0802A6, 0x90010054, 0xBEE1002C, 0x7C771B78, 0x88A3002C};
    static const u32 kEcbPatchWords[] = {0x480000EC, 0x38A00000};

    static bool s_checked = false;
    static bool s_boxes = false;
    static bool s_collision = false;
    static bool s_ecb = false;
    static bool s_ecbChecked = false;
    static u32 s_meleeDelta = 0;

    static u32 word(u32 address)
    {
        return *reinterpret_cast<const u32*>(address);
    }

    // P+ 3.2.1's DebugFileLoader (HOOK @ 0x800B08A0) sets 0x805483FF to 1 once
    // /menu3/data.debug is loaded at 0x80548400 (capsule display lists + colours).
    static bool debugDataReady()
    {
        return *reinterpret_cast<volatile const u8*>(kDebugDataReady) == 1;
    }

    void debugDrawCheck()
    {
        s_checked = true;
        s_meleeDelta = game::code_probe::moduleTextBase(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText)
                       - addrs::rel::kSoraMeleeText;
        s_boxes = game::code_probe::matchC2(kAttackDraw + s_meleeDelta, kAttackBody, sizeof(kAttackBody) / 4u)
                  && game::code_probe::matchC2(kHitDraw + s_meleeDelta, kHitBody, sizeof(kHitBody) / 4u)
                  && game::code_probe::followC2(kShieldColourHook + s_meleeDelta) != 0u;
        s_collision = game::code_probe::matchC2(kDrawCollisionList, kCollisionBody, sizeof(kCollisionBody) / 4u)
                      && game::code_probe::matchWords(kEcbPatch1, kEcbPatchWords, 1u)
                      && game::code_probe::matchWords(kEcbPatch2, kEcbPatchWords + 1, 1u);
        s_ecbChecked = false;
        TM_LOG("display: Project+ debug draw: boxes %s, collision %s\n", s_boxes ? "ok" : "not as expected: off",
               s_collision ? "ok" : "not as expected: off");
    }

    bool boxesAvailable()
    {
        if (!s_checked)
        {
            debugDrawCheck();
        }
        return s_boxes && debugDataReady();
    }

    bool collisionAvailable()
    {
        if (!s_checked)
        {
            debugDrawCheck();
        }
        return s_collision && debugDataReady();
    }

    // Calls fn(object) with r31 set to `r31Value` for the call.
    static asm void callWithR31(register void* object, register const void* r31Value, register u32 fn)
    {
        nofralloc
        stwu r1, -0x20(r1)
        mflr r0
        stw r0, 0x24(r1)
        stw r31, 0x1C(r1)
        mr r31, r4
        mtctr r5
        bctrl
        lwz r31, 0x1C(r1)
        lwz r0, 0x24(r1)
        mtlr r0
        addi r1, r1, 0x20
        blr
    }

    // The function in vtable slot `slot` of the object at `module`, whose
    // vtable pointer is at `vtableAt`; 0 if anything is not in RAM.
    static u32 slotOf(const void* module, u32 vtableAt, u32 slot)
    {
        if (!game::isRam(module))
        {
            return 0;
        }
        const void* vtable = reinterpret_cast<const void*>(game::wordAt(module, vtableAt));
        if (!game::isRam(vtable))
        {
            return 0;
        }
        return game::wordAt(vtable, slot);
    }

    static void* moduleAt(const void* modules, u32 offset)
    {
        void* m = reinterpret_cast<void*>(game::wordAt(modules, offset));
        return game::isRam(m) ? m : NULL;
    }

    void debugDrawBegin()
    {
        gfCameraManager* cam = gfCameraManager::getManager();
        if (game::isRam(cam))
        {
            cam->m_cameras[0].setGX();
        }
    }

    void debugDrawEnd()
    {
        gfx::restoreGxDefaults();
        gfx::forgetState();
        gfCameraManager* cam = gfCameraManager::getManager();
        if (game::isRam(cam))
        {
            cam->m_cameras[0].setGX();
        }
    }

    static void drawObjectBoxes(const void* accesser, const soModuleEnumeration* modules, bool isFighter)
    {
        if (!boxesAvailable() || modules == NULL)
        {
            return;
        }
        void* hit = moduleAt(modules, kModHit);
        void* attack = moduleAt(modules, kModAttack);
        u32 hitDraw = kHitDraw + s_meleeDelta;
        u32 attackDraw = kAttackDraw + s_meleeDelta;
        if (hit != NULL && slotOf(hit, 0, kSlotHit) == hitDraw)
        {
            callWithR31(hit, accesser, hitDraw);
        }
        static const u32 kShields[] = {kModShield, kModReflector, kModAbsorber};
        for (int i = 0; i < 3; i++)
        {
            void* m = moduleAt(modules, kShields[i]);
            u32 fn = slotOf(m, 0, kSlotShield);
            if (m != NULL && fn >= kCodeStart && fn < kCodeEnd)
            {
                callWithR31(m, accesser, fn);
            }
        }
        if (attack != NULL && slotOf(attack, 0, kSlotAttack) == attackDraw)
        {
            const main::Settings& set = main::settings();
            bool wantColored = set.display.hitboxColorMode != main::kHitboxColorDefault;
            bool inFrameAdv =
                (game::matchState().training
                 && (set.general.frameAdvance != 0u || game::heldByOthers() || game::otherStopBits() != 0u))
                || (game::replaySession() && game::replayWatchPaused());
            bool wantArrows = main::studyDisplayActive(set.inputViewerOpts.hitboxArrows, inFrameAdv);
            bool colored = wantColored && extra::drawColoredHitboxesModules(modules, isFighter);
            if (!colored)
            {
                callWithR31(attack, accesser, attackDraw);
                if (wantArrows)
                {
                    extra::drawColoredHitboxesModules(modules, isFighter);
                }
            }
        }
    }

    void drawBoxes(Fighter* fighter)
    {
        const soModuleEnumeration* modules = game::fighterModules(fighter);
        if (modules == NULL)
        {
            return;
        }
        const void* accesser = reinterpret_cast<const void*>(game::wordAt(fighter, 0x60));
        drawObjectBoxes(accesser, modules, true);
    }

    struct NonFighterBoxCtx {
        u8 who;
        bool slotWanted[game::kMaxFighters];
    };

    static void visitNonFighterBoxes(const soModuleEnumeration* m, int ownerSlot, void* user)
    {
        const NonFighterBoxCtx* ctx = static_cast<const NonFighterBoxCtx*>(user);
        if (m == NULL || !extra::hitboxObjectWanted(ownerSlot, game::kMaxFighters, ctx->slotWanted, ctx->who))
        {
            return;
        }
        // Recover enclosing soModuleAccesser (+0x0C -> m_moduleEnumeration, +0xD8 -> m_enumerationStart).
        const soModuleAccesser* acc =
            reinterpret_cast<const soModuleAccesser*>(reinterpret_cast<u32>(m) - 0x0Cu);
        const void* accesser = (game::isRamWord(acc, 0xD8u) && acc->m_enumerationStart == m)
                                   ? static_cast<const void*>(acc)
                                   : static_cast<const void*>(m);
        drawObjectBoxes(accesser, m, false);
    }

    void drawHitboxPass()
    {
        const u8 who = main::settings().display.hitboxes;
        if (who == kWhoNone || !boxesAvailable())
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        extra::CollFighterSlot slots[game::kMaxFighters];
        NonFighterBoxCtx ctx;
        memset(slots, 0, sizeof(slots));
        memset(&ctx, 0, sizeof(ctx));
        ctx.who = who;

        int n = game::listFighters(refs, game::kMaxFighters);
        bool cpuStandby = extra::extra2CpuInStandby();
        for (int i = 0; i < n; i++)
        {
            bool isCpu = cpuPlayer(refs[i]);
            bool wanted = !(cpuStandby && isCpu) && ((who & (isCpu ? kWhoCpu : kWhoHuman)) != 0);
            int p = refs[i].playerNo;
            if (p >= 0 && p < game::kMaxFighters)
            {
                extra::collFillFighterSlot(slots[p], refs[i], wanted);
                ctx.slotWanted[p] = wanted;
            }
            if (wanted)
            {
                drawBoxes(refs[i].fighter);
                if (refs[i].partner != NULL && refs[i].partner != refs[i].fighter)
                {
                    drawBoxes(refs[i].partner);
                }
            }
        }
        extra::collWalkCategoryTasks(gfTask::Category_Weapon, StageObject_Weapon, false, true, slots,
                                     game::kMaxFighters, visitNonFighterBoxes, &ctx);
        extra::collWalkCategoryTasks(gfTask::Category_Item, StageObject_Item, false, true, slots,
                                     game::kMaxFighters, visitNonFighterBoxes, &ctx);
    }

    void drawEcb(Fighter* fighter)
    {
        const soModuleEnumeration* modules = game::fighterModules(fighter);
        if (!collisionAvailable() || modules == NULL)
        {
            return;
        }
        void* ground = moduleAt(modules, kModGround);
        u32 fn = slotOf(ground, 8, kSlotEcb);
        if (!s_ecbChecked)
        {
            // The patched routine holds both of P+'s patch sites.
            s_ecbChecked = true;
            u32 meleeLo = kSoraMeleeText + s_meleeDelta;
            u32 meleeHi = kSoraMeleeEnd + s_meleeDelta;
            s_ecb = fn >= meleeLo && fn < meleeHi;
            TM_LOG("display: ECB routine %08x %s\n", fn, s_ecb ? "ok" : "not as expected: off");
        }
        if (s_ecb && ground != NULL && fn != 0)
        {
            const void* accesser = reinterpret_cast<const void*>(game::wordAt(fighter, 0x60));
            callWithR31(ground, accesser, fn);
        }
    }

    void drawStageCollision()
    {
        if (!collisionAvailable())
        {
            return;
        }
        u32 sentinel = kCollisionList + 4;
        u32 node = word(sentinel);
        for (int n = 0; n < kMaxCollisionEntries && node != sentinel; n++)
        {
            if (!game::isRam(reinterpret_cast<const void*>(node)))
            {
                return;
            }
            if (*reinterpret_cast<const u8*>(node - 4) & 0x80)
            {
                callWithR31(reinterpret_cast<void*>(node - 48), NULL, kDrawCollisionList);
            }
            node = word(node);
        }
    }
}
}
