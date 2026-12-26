// Training's character select shaped by the chosen drill's rule; see
// select.h. Changes the selection data (GameGlobal+0x10) and, while the
// select runs, places in its code (sora_menu_sel_char, RSBE01 rev 2 with
// P+ 3.2.1) and data: the player-area count; the coin's pickup, recall, drop
// and hover; the icon list and its layout counts. Darkens icons (their
// models' light channels) while a limited coin is held.
#include "menu/game/select.h"

#include <OS/OSCache.h>
#include <gf/gf_scene.h>
#include <gm/gm_global.h>

#include "main/storage/file_io.h"
#include "menu/game/training.h"
#include "menu/session.h"
#include "shared/game/code_patch.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/pplus_addrs.h"
#include "shared/select_rules.h"

// Bit n set: the coin of player area n can't be picked up (read by lockHook).
extern "C" {
u32 tmSelectLockMask = 0;
}

namespace tm {
namespace menu {
namespace select {
    using game::isRam;
    using drills::SelectRule;

    // The selection data, as training.cpp writes it for a direct start.
    // Player 0 is the human (area 0), player 1 the CPU (area 1, which the
    // select makes the CPU in Training: 0x80685ADC-EC).
    enum {
        kSelHasChoice = 0x7,
        kSelIcons = 0x8, // a word per player, the icon in bits 8-15
        kSelPlayers = 0xB8,
        kPlayerSize = 0x5C,
        kPlayerKind = 0x0,
        kPlayerState = 0x1, // 0 human, 1 CPU, 3 none
        kPlayerStocks = 0x4,
        kPlayerColorFile = 0x5,
        kPlayerColor = 0x6,
        kPlayerController = 0x7,
        kPlayerNameId = 0x18,
        kNoNameId = 0x78,
        kStateCpu = 1,
        kStateNone = 3,
        kAreaHuman = 0,
        kAreaCpu = 1
    };

    struct Patch {
        const char* what;
        u32 at;
        u32 game;    // the game's word there
        u32 context; // a word next to it that must be the game's too
        u32 contextAt;
        bool on;
        u32 ours;
    };

    // The player-area count, set in the task's init (0x8068342C-DC): Training
    // (mode 10) takes the `li r0,2` at 0x806834D0 before `stw r0,0x648(r30)`.
    // Only Training's select loads this module, so the word is changed, not
    // the mode test.
    static Patch s_oneArea = {"area count", addrs::rel::kSelCharOneAreaAt, 0x38000002, 0x901E0648,
                              addrs::rel::kSelCharOneAreaCtx, false, 0x38000001};

    // The coin pickup on A (0x8068ADC4): 0x8069DB68 returns 1 with the area
    // of the coin under the hand at r1+8, then `cmpwi r3,1` / `bne-` skips
    // the pickup. The compare becomes a call to lockHook. LR is free there:
    // the function saved it in its prologue and reloads it before returning.
    static Patch s_lock = {"coin pickup", addrs::rel::kSelCharLockAt, 0x2C030001, 0x408200C8,
                           addrs::rel::kSelCharLockCtx, false, 0};

    // As the select would: r3 == 1 with the coin's area index at the
    // caller's r1+8; a locked area's coin answers 0 (no pickup). Leaves the
    // compare in cr0 for the bne that follows.
    static asm void lockHook()
    {
        nofralloc
        cmpwi r3, 1
        bnelr
        lwz r0, 8(r1)
        lis r12, tmSelectLockMask@h
        ori r12, r12, tmSelectLockMask@l
        lwz r12, 0(r12)
        srw r12, r12, r0
        clrlwi. r12, r12, 31
        beq unlocked
        li r3, 0
    unlocked:
        cmpwi r3, 1
        blr
    }

    // B calls an area's coin back to its own hand (0x80689DD4-E64, with the
    // area index in r25): it goes ahead when the hand holds no coin, `lwz
    // r0,0xA0(r30)` / `cmpwi r0,0` / `bne-` past it. The compare becomes a
    // call to recallHook. LR is free there as above (0x80689EB4 reloads it).
    static Patch s_recall = {"coin recall", addrs::rel::kSelCharRecallAt, 0x2C000000, 0x801E00A0,
                             addrs::rel::kSelCharRecallCtx, false, 0};

    // A locked area's hand answers "holding a coin" (no recall).
    static asm void recallHook()
    {
        nofralloc
        lis r12, tmSelectLockMask@h
        ori r12, r12, tmSelectLockMask@l
        lwz r12, 0(r12)
        srw r12, r12, r25
        clrlwi. r12, r12, 31
        beq unlocked
        li r0, 1
    unlocked:
        cmpwi r0, 0
        blr
    }

    // Dropping the held coin (A, 0x8068ADF8-E68): the icon under it is read
    // into r27 from its area (r28) +0x1B8, then `cmpwi r27,40` (40: no icon,
    // which P+'s hook at 0x8068AE24 turns into a random pick). The compare
    // becomes a call to dropHook; a refused drop leaves through the
    // function's own epilogue (0x8068AF48), where the coin stays in hand.
    static Patch s_drop = {"coin drop", addrs::rel::kSelCharDropAt, 0x2C1B0028, 0x837C01B8,
                           addrs::rel::kSelCharDropCtx, false, 0};
    static const u32 kDropEpilogueWord = 0x39610040; // addi r11,r1,64
    static const u32 kDropExitDefault = addrs::rel::kSelCharDropExit;

    extern "C" {
    u32 tmSelectDropExit = kDropExitDefault;
    void tmSelectDropRefused();
    }

    // Icons area n's coin may take: bit i of word 2n + i / 32 (all set: any).
    // Area index: muSelCharPlayerArea +0x1B0 (BrawlHeaders m_areaIdx; the
    // select passes it from there at 0x8068AE58).
    extern "C" {
    u32 tmSelectAllowed[4] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
    }

    static asm void dropHook()
    {
        nofralloc
        lwz r12, 0x1B0(r28)
        cmplwi r12, 1
        bgt allowed
        cmplwi r27, 63
        bgt allowed
        slwi r12, r12, 3
        srwi r11, r27, 5
        slwi r11, r11, 2
        add r12, r12, r11
        lis r11, tmSelectAllowed@h
        ori r11, r11, tmSelectAllowed@l
        lwzx r11, r11, r12
        clrlwi r12, r27, 27
        srw r11, r11, r12
        clrlwi. r11, r11, 31
        beq refused
    allowed:
        cmpwi r27, 40
        blr
    refused:
        lis r12, tmSelectDropExit@h
        ori r12, r12, tmSelectDropExit@l
        lwz r12, 0(r12)
        mtlr r12
        lis r12, tmSelectDropRefused@h
        ori r12, r12, tmSelectDropRefused@l
        mtctr r12
        bctr
    }

    // ---- a refused icon is dead to the held coin ------------------------
    //
    // moveCoin (0x80689548, per area, P+ Teams.asm:116 names it) puts the
    // icon under the coin in r31 (the lookup 0x806913B8, its only caller;
    // 40 off the grid, 0x806895E4); where the two paths meet (0x806895E8,
    // `lwz r0,0x1B8(r27)`) it compares that with the area's kind and, when
    // they differ, sets the kind (the panel's portrait), plays the icon's
    // hover animation (0x8068FE04, 3) and the hover sound (playSE 0 at
    // 0x80689784). That load becomes a call to hoverHook: an icon the coin's
    // area can't take reads as 40, empty grid space, so none of that happens
    // and the drop (which reads the kind) is refused.
    static Patch s_hover = {"coin hover", addrs::rel::kSelCharHoverAt, 0x801B01B8, 0x3BE00028,
                            addrs::rel::kSelCharHoverCtx, false, 0};

    static asm void hoverHook()
    {
        nofralloc
        cmplwi r30, 1
        bgt done
        cmplwi r31, 63
        bgt done
        slwi r12, r30, 3
        srwi r11, r31, 5
        slwi r11, r11, 2
        add r12, r12, r11
        lis r11, tmSelectAllowed@h
        ori r11, r11, tmSelectAllowed@l
        lwzx r11, r11, r12
        clrlwi r12, r31, 27
        srw r11, r11, r12
        clrlwi. r11, r11, 31
        bne done
        li r31, 40
    done:
        lwz r0, 0x1B8(r27)
        blr
    }

    // ---- the grid without the icons no coin can take --------------------
    //
    // The select's init copies P+'s roster (CSS.ASM:47-58, from 0x80680DE0,
    // which the code list writes again every frame) into the task's icon
    // list (+0x70, a word per icon) and stores the count at 0x8068317C. The
    // `mr r3,r30` the copy branches to (0x80683170) becomes a call to
    // rosterHook, which drops the icons outside tmSelectGrid, keeping the
    // order; the icons fill the first slots of P+'s layout.
    static Patch s_roster = {"roster", addrs::rel::kSelCharRosterAt, 0x7FC3F378, 0x937E0138,
                             addrs::rel::kSelCharRosterCtx, false, 0};

    // The layout (P+ has only its ninth, FaceI) is the first of nine counts
    // at 0x806A0AFC (10, 12, 18, 21, 24, 32, 36, 40, 50) the icon count
    // doesn't exceed; three places read them (0x8068E6F8, 0x8068EC4C,
    // 0x80690010). The first eight become 0, so any count up to 50 gets P+'s.
    enum {
        kLayoutCounts = addrs::rel::kSelCharLayoutCounts,
        kLayouts = 9
    };
    static const u32 kLayoutCount[kLayouts] = {10, 12, 18, 21, 24, 32, 36, 40, 50};
    static bool s_layoutOn = false;

    // Two paths turn a coin with no character (40) into Random (41) and look
    // its icon up, which a grid without Random doesn't have (the lookup at
    // 0x80690318 answers -1 and the coin is put at an unset position): the
    // panel's player-kind button (0x8068B808) and a hand's controller
    // leaving (0x806892B4). Their Random branch is skipped instead.
    static Patch s_kindRandom = {"kind button random", addrs::rel::kSelCharKindRandomAt, 0x7FC3F378, 0x4082021C,
                                 addrs::rel::kSelCharKindRandomCtx, false, 0x48000218}; // b 0x8068BA2C
    static Patch s_padRandom = {"pad leaving random", addrs::rel::kSelCharPadRandomAt, 0x7F83E378, 0x40820024,
                                addrs::rel::kSelCharPadRandomCtx, false, 0x48000030}; // b 0x806892EC

    extern "C" {
    u32 tmSelectGrid[2] = {0xFFFFFFFF, 0xFFFFFFFF}; // icons the grid keeps: bit i of word i / 32
    u32 tmSelectFilterRoster(u8* task, u32 count);
    }

    enum {
        kTaskRoster = 0x70,
        kRosterMax = 50
    };

    static u32 s_dark[2]; // bit slot is set while icon slot is darkened
    static inline bool isDark(u32 slot) { return (s_dark[slot >> 5] & (1u << (slot & 31))) != 0u; }
    static inline void setDark(u32 slot, bool on)
    {
        u32 mask = 1u << (slot & 31);
        if (on) s_dark[slot >> 5] |= mask;
        else s_dark[slot >> 5] &= ~mask;
    }

    u32 tmSelectFilterRoster(u8* task, u32 count)
    {
        u32* icons = reinterpret_cast<u32*>(task + kTaskRoster);
        u32 kept = 0;
        for (u32 i = 0; i < count && i < kRosterMax; i++)
        {
            u32 icon = icons[i];
            if (icon < 64 && (tmSelectGrid[icon / 32] >> (icon % 32)) & 1)
            {
                icons[kept++] = icon;
            }
        }
        if (kept == 0)
        {
            TM_LOG("select: no roster icon in the drill's sets: grid left whole\n");
            return count;
        }
        TM_LOG("select: grid of %d icons (of %d)\n", kept, count);
        return kept;
    }

    static asm void rosterHook()
    {
        nofralloc
        mflr r0
        stwu r1, -16(r1)
        stw r0, 20(r1)
        mr r3, r30
        mr r4, r27
        lis r12, tmSelectFilterRoster@h
        ori r12, r12, tmSelectFilterRoster@l
        mtctr r12
        bctrl
        mr r27, r3
        lwz r0, 20(r1)
        mtlr r0
        addi r1, r1, 16
        mr r3, r30
        blr
    }

    // ---- native Training CSS silver pill (MenSelchrHiscore0000_TopN) ----
    //
    // In sora_menu_sel_char (RSBE01 rev 2, P+ 3.2.1):
    //  - task + 0x3FC: MuObject* silver capsule (pPlane10 = capsule,
    //    HiscoreE3 / mat 4 = baked "Max Combos" texture, bone "textN3")
    //  - task + 0x5C4: MuMsg* pill text object (slot 5 = Training numeric
    //    value; slot 1 = free in Training mode 10, attached once per pillObj
    //    for custom labels "Personal Best" / "Best Streak")
    //  - 0x800B6E08: MuObject::setObjScale(MuObject*, const Vec3f*)
    //  - 0x800B8DEC: MuMsg::attachMuObject(msg, slot, obj, bone, x0, -y0, x1, -y1, sz)
    //  - 0x800B9230: MuMsg::printf(msg, slot, fmt, ...)
    //  - 0x8068DC04: hover update call to 0x806927A0(task, slot=5, score, fmt)
    //  - 0x8068DC14: empty/Random hover call to 0x80692C48(task, slot=5)
    enum {
        kTaskPillObj = 0x3FC,
        kTaskPillMsg = 0x5C4,
        kObjScnMdl = 0x10,
        kMuMsgNumMsgs = 0x10,
        kAreaHoverIcon = 0x1B8,
        kPillLabelSlot = 1,
        kPillValueSlot = 5,
        kPillBakedLabelMat = 4
    };

    struct PillVec3 {
        float x, y, z;
    };

    typedef void (*SetObjScaleFn)(void* muObj, const PillVec3* scl);
    typedef void (*MuMsgAttachMuObjFn)(void* muMsg, u32 slot, void* muObj, const char* boneName, float xMin,
                                       float negYTop, float xMax, float negYBot, float fontSize);
    typedef void (*MuMsgPrintfFn)(void* muMsg, u32 slot, const char* fmt, ...);
    typedef void (*MuMsgSetColorFn)(void* muMsg, u32 slot, u8 r, u8 g, u8 b, u8 a);
    typedef void (*MuMsgSetU32Fn)(void* muMsg, u32 slot, u32 val);
    typedef void (*MuMsgSetSlotFn)(void* muMsg, u32 slot);
    typedef void (*PillScoreFn)(u8* task, u32 slot, u32 val, u32 fmt);
    typedef void (*PillClearFn)(u8* task, u32 slot);

    static const u32 kSetObjScale = addrs::dol::kSetObjScale;
    static const u32 kMuMsgAttachMuObject = addrs::dol::kMuMsgAttachMuObject;
    static const u32 kMuMsgPrintf = addrs::dol::kMuMsgPrintf;
    static const u32 kMuMsgSetFontColor = addrs::dol::kMuMsgSetFontColor;
    static const u32 kMuMsgSetAlignMode = addrs::dol::kMuMsgSetAlignMode;
    static const u32 kMuMsgSetFontWidthModeProp = addrs::dol::kMuMsgSetFontWidthModeProp;
    static const u32 kMuMsgSetFontType = addrs::dol::kMuMsgSetFontType;
    static const u32 kPillScoreOrig = addrs::rel::kDispHighScore;
    static const u32 kPillClearOrig = addrs::rel::kClearHighScore;

    static Patch s_pillScore = {"pill score", addrs::rel::kSelCharPillScoreAt, 0x48004B9D, 0x7FE4FB78,
                                addrs::rel::kSelCharPillScoreCtx, false, 0};
    static Patch s_pillClear = {"pill clear", addrs::rel::kSelCharPillClearAt, 0x48005035, 0x7FE4FB78,
                                addrs::rel::kSelCharPillClearCtx, false, 0};

    static s8 s_pillVis = -1; // -1 unknown, 0 hidden, 1 visible
    static u8 s_pillDrill = 0xFF;
    static u8 s_pillScen = 0xFF;
    static int s_pillIcon = -2;
    static u32 s_pillVal = 0xFFFFFFFFu;
    static bool s_pillDirty = true;
    static bool s_pillCustomLabel = false;
    static void* s_pillLabelObj = NULL;
    static void* s_pillMatObj = NULL;
    static void* s_pillFallbackObj = NULL;
    static u32 s_pillSavedMatCol = 0;

    static u32 codeAt(u32 at);
    static u8* areaAt(u8* task, int i);
    static bool setPillBakedLabelHidden(void* pillObj, bool hide);

    static bool pillCallsFound()
    {
        return codeAt(kSetObjScale) == 0x9421FFF0u && codeAt(kSetObjScale + 4) == 0x7C0802A6u
            && codeAt(kMuMsgPrintf) == 0x9421FF80u && codeAt(kMuMsgPrintf + 4) == 0x7C0802A6u;
    }

    static bool pillLabelCallsFound()
    {
        static const u32 kLwzR3Off0C = 0x8063000Cu; // lwz r3, 0x0C(r3)
        return codeAt(kMuMsgAttachMuObject) == 0x9421FFA0u && codeAt(kMuMsgAttachMuObject + 4) == 0x7C0802A6u
            && codeAt(kMuMsgSetFontColor) == 0x1C040048u && codeAt(kMuMsgSetFontColor + 4) == kLwzR3Off0C
            && codeAt(kMuMsgSetAlignMode) == 0x1C840048u && codeAt(kMuMsgSetAlignMode + 4) == kLwzR3Off0C
            && codeAt(kMuMsgSetFontWidthModeProp) == 0x1C840048u
            && codeAt(kMuMsgSetFontWidthModeProp + 4) == kLwzR3Off0C
            && codeAt(kMuMsgSetFontType) == 0x1C840048u && codeAt(kMuMsgSetFontType + 4) == kLwzR3Off0C;
    }

    static bool ensurePillLabelSlot(void* pillMsg, void* pillObj)
    {
        if (s_pillLabelObj == pillObj)
        {
            return true;
        }
        if (!pillLabelCallsFound() || game::wordAt(pillMsg, kMuMsgNumMsgs) <= kPillValueSlot)
        {
            return false;
        }
        // Attach free MuMsg slot 1 once per pillObj onto bone "textN3" over the
        // baked HiscoreE3 label region (X [-11.40, -3.42], Y [-0.74, +0.64]).
        reinterpret_cast<MuMsgAttachMuObjFn>(kMuMsgAttachMuObject)(
            pillMsg, kPillLabelSlot, pillObj, "textN3", -11.2f, -0.84f, -1.8f, 0.60f, 1.0f / 24.0f);
        reinterpret_cast<MuMsgSetColorFn>(kMuMsgSetFontColor)(pillMsg, kPillLabelSlot, 0x6A, 0x6A, 0x6A, 0xFF);
        reinterpret_cast<MuMsgSetU32Fn>(kMuMsgSetAlignMode)(pillMsg, kPillLabelSlot, 1u); // Align_Left
        reinterpret_cast<MuMsgSetSlotFn>(kMuMsgSetFontWidthModeProp)(pillMsg, kPillLabelSlot);
        reinterpret_cast<MuMsgSetU32Fn>(kMuMsgSetFontType)(pillMsg, kPillLabelSlot, 0u);
        s_pillLabelObj = pillObj;
        return true;
    }

    static void setPillNativeVisible(void* pillObj, bool show)
    {
        if (!isRam(pillObj) || !isRam(reinterpret_cast<void*>(game::wordAt(pillObj, kObjScnMdl))))
        {
            return;
        }
        float v = show ? 1.0f : 0.0f;
        PillVec3 scl = {v, v, v};
        reinterpret_cast<SetObjScaleFn>(kSetObjScale)(pillObj, &scl);
    }

#pragma dont_inline on
    static void applyPill(u8* task, bool force)
    {
        if (!isRam(task) || !pillCallsFound())
        {
            return;
        }
        void* pillObj = reinterpret_cast<void*>(game::wordAt(task, kTaskPillObj));
        void* pillMsg = reinterpret_cast<void*>(game::wordAt(task, kTaskPillMsg));
        if (!isRam(pillObj) || !isRam(pillMsg))
        {
            return;
        }
        const drills::Session& sess = session();
        drills::CssPillMode mode = drills::cssPillModeFor(sess.drill, sess.pendingScenario);
        u8* area0 = areaAt(task, 0);
        int icon = area0 != NULL ? static_cast<int>(game::wordAt(area0, kAreaHoverIcon)) : -1;
        int gmKind = drills::cssIconToGmKind(icon);
        u16 rawVal = (mode.visible && gmKind >= 0) ? drills::getPerCharBest(&sess, mode.slot, gmKind) : 0u;
        u32 val = (mode.visible && gmKind >= 0) ? drills::unpackBestDisplayValue(mode.slot, rawVal) : 0u;
        bool wantCustom = mode.visible && mode.slot != drills::kBestSlotMaxCombo;
        bool fallbackHit = wantCustom && s_pillFallbackObj == pillObj && s_pillVis == 0 && !s_pillCustomLabel;
        s8 wantVis = mode.visible ? 1 : 0;
        if (!force && !s_pillDirty && s_pillDrill == sess.drill && s_pillScen == sess.pendingScenario
            && s_pillIcon == icon && s_pillVal == val
            && (fallbackHit || (s_pillVis == wantVis && s_pillCustomLabel == wantCustom)))
        {
            if (s_pillCustomLabel)
            {
                setPillBakedLabelHidden(pillObj, true);
            }
            return;
        }
        MuMsgPrintfFn mprintf = reinterpret_cast<MuMsgPrintfFn>(kMuMsgPrintf);
        if (mode.visible)
        {
            bool showCapsule = true;
            if (wantCustom)
            {
                if (setPillBakedLabelHidden(pillObj, true) && ensurePillLabelSlot(pillMsg, pillObj))
                {
                    mprintf(pillMsg, kPillLabelSlot, "%s", mode.label);
                    s_pillCustomLabel = true;
                    s_pillFallbackObj = NULL;
                }
                else
                {
                    setPillBakedLabelHidden(pillObj, false);
                    if (s_pillLabelObj == pillObj)
                    {
                        mprintf(pillMsg, kPillLabelSlot, "");
                    }
                    s_pillCustomLabel = false;
                    s_pillFallbackObj = pillObj;
                    showCapsule = false;
                }
            }
            else
            {
                setPillBakedLabelHidden(pillObj, false);
                if (s_pillLabelObj == pillObj)
                {
                    mprintf(pillMsg, kPillLabelSlot, "");
                }
                s_pillCustomLabel = false;
            }
            if (showCapsule)
            {
                if (s_pillVis != 1)
                {
                    setPillNativeVisible(pillObj, true);
                    s_pillVis = 1;
                }
                if (gmKind >= 0)
                {
                    mprintf(pillMsg, kPillValueSlot, "%u", static_cast<unsigned>(val));
                }
                else
                {
                    mprintf(pillMsg, kPillValueSlot, "");
                }
            }
            else
            {
                mprintf(pillMsg, kPillValueSlot, "");
                if (s_pillVis != 0)
                {
                    setPillNativeVisible(pillObj, false);
                    s_pillVis = 0;
                }
            }
        }
        else
        {
            mprintf(pillMsg, kPillValueSlot, "");
            if (s_pillLabelObj == pillObj)
            {
                mprintf(pillMsg, kPillLabelSlot, "");
            }
            if (s_pillCustomLabel)
            {
                setPillBakedLabelHidden(pillObj, false);
                s_pillCustomLabel = false;
            }
            if (s_pillVis != 0)
            {
                setPillNativeVisible(pillObj, false);
                s_pillVis = 0;
            }
        }
        s_pillDrill = sess.drill;
        s_pillScen = sess.pendingScenario;
        s_pillIcon = icon;
        s_pillVal = val;
        s_pillDirty = false;
    }
#pragma dont_inline reset

    extern "C" void tmSelectPillScore(u8* task, u32 slot, u32 val, u32 fmt);
    extern "C" void tmSelectPillClear(u8* task, u32 slot);

    static u32 s_selCharDelta = 0;

    extern "C" void tmSelectPillScore(u8* task, u32 slot, u32 val, u32 fmt)
    {
        if (slot == kPillValueSlot)
        {
            s_pillDirty = true;
            applyPill(task, true);
            return;
        }
        reinterpret_cast<PillScoreFn>(kPillScoreOrig + s_selCharDelta)(task, slot, val, fmt);
    }

    extern "C" void tmSelectPillClear(u8* task, u32 slot)
    {
        if (slot == kPillValueSlot)
        {
            s_pillDirty = true;
            applyPill(task, true);
            return;
        }
        reinterpret_cast<PillClearFn>(kPillClearOrig + s_selCharDelta)(task, slot);
    }

    static const SelectRule* s_built = NULL; // the rule the select was built with
    static u8 s_builtSoftCpuIcon = drills::kIconEnd;
    static bool s_reopening = false;

    static u32 codeAt(u32 at)
    {
        return game::code_probe::inMem1Code(at, 4u) ? *reinterpret_cast<const u32*>(at) : 0u;
    }

    static bool put(Patch& p)
    {
        u32 at = p.at + s_selCharDelta;
        u32 ctxAt = p.contextAt + s_selCharDelta;
        if (!game::code_probe::inMem1Code(at, 4u) || !game::code_probe::inMem1Code(ctxAt, 4u)
            || codeAt(at) != p.game || codeAt(ctxAt) != p.context)
        {
            TM_LOG("select: %s at %08x holds %08x %08x, not the game's %08x %08x: left alone\n", p.what, at,
                   codeAt(at), codeAt(ctxAt), p.game, p.context);
            return false;
        }
        game::writeCode(at, p.ours);
        p.on = true;
        return true;
    }

    static void undo(Patch& p)
    {
        u32 at = p.at + s_selCharDelta;
        if (p.on && game::code_probe::inMem1Code(at, 4u) && codeAt(at) == p.ours)
        {
            game::writeCode(at, p.game);
        }
        p.on = false;
    }

    static u8* selData()
    {
        GameGlobal* g = g_GameGlobal;
        return isRam(g) && isRam(g->m_selCharData) ? reinterpret_cast<u8*>(g->m_selCharData) : NULL;
    }

    static u8* player(u8* sel, int i)
    {
        return sel + kSelPlayers + i * kPlayerSize;
    }

    static int iconOf(u8* sel, int i)
    {
        return sel[kSelIcons + 4 * i + 2];
    }

    typedef int (*GetNumCharColorFn)(int selch);
    typedef int (*SelchToGmKindFn)(int selch);

    static int numCharColors(int icon)
    {
        if (icon < 0 || icon == 40 || icon == 41 || icon >= 128)
        {
            return 0;
        }
        u32 fn = addrs::pplus::kAltCostumeCheck; // muMenu::getNumCharColor (0x800AF8D0)
        if (!game::code_probe::inMem1Code(fn, 16u))
        {
            return 0;
        }
        // Stock P+ 3.2.1 indexes 0x80585B00 (57 entries); verify its pointer slot
        // before calling so out-of-range icons never dereference NULL.
        if (codeAt(fn) == 0x3C808058u)
        {
            if (icon > 56)
            {
                return 0;
            }
            const void* entry = reinterpret_cast<const void*>(
                addrs::pplus::kCssCostumeTable + static_cast<u32>(icon) * 16u);
            if (!isRam(reinterpret_cast<const void*>(game::wordAt(entry, 8))))
            {
                return 0;
            }
        }
        int n = reinterpret_cast<GetNumCharColorFn>(fn)(icon);
        return (n > 0 && n <= 64) ? n : 0;
    }

    // Defense-in-depth: clamp every active player's gmSelCharData +0x05 costume
    // index against muMenu::getNumCharColor(icon) so scSelCharacter::initPlayerArea
    // (0x80685BE8) can never produce a blank CSS portrait card from any entry path.
    static void sanitizeCostumes(u8* sel)
    {
        if (sel == NULL || !sel[kSelHasChoice])
        {
            return;
        }
        for (int i = 0; i < 4; i++)
        {
            u8* sp = player(sel, i);
            if (sp[kPlayerState] == kStateNone)
            {
                continue;
            }
            int icon = iconOf(sel, i);
            int maxColors = numCharColors(icon);
            if (maxColors > 0 && sp[kPlayerColorFile] >= static_cast<u8>(maxColors))
            {
                TM_LOG("select: clamped P%d icon %d costume %u -> 0 (max %d)\n", i + 1, icon,
                       static_cast<unsigned>(sp[kPlayerColorFile]), maxColors);
                sp[kPlayerColorFile] = 0;
                sp[kPlayerColor] = 0;
            }
        }
    }

    // Puts player `i`'s coin on `icon` when the select is built. Changing the
    // icon resets its costume: initPlayerArea (0x80685BE8) restores +5 with no
    // bound check against the character's costume count (muMenu::getNumCharColor,
    // 0x800AF8D0), so a high alt from a character with more costumes leaves a
    // portrait blank. Keeping the same icon preserves the chosen costume.
    static void preset(u8* sel, int i, int icon)
    {
        if (!sel[kSelHasChoice] || iconOf(sel, i) != icon)
        {
            player(sel, i)[kPlayerColorFile] = 0;
            player(sel, i)[kPlayerColor] = 0;
        }
        sel[kSelIcons + 4 * i + 2] = static_cast<u8>(icon);
        int kind = drills::cssIconToGmKind(icon);
        if (kind >= 0)
        {
            player(sel, i)[kPlayerKind] = static_cast<u8>(kind);
        }
        if (i == kAreaCpu)
        {
            player(sel, i)[kPlayerState] = kStateCpu;
        }
        sel[kSelHasChoice] = 1;
    }

    // One side's set: its only icon is preset and its coin locked; with
    // several, the first is preset if the last choice is not one of them.
    // Either way the coin can only be dropped on the set's icons (a locked
    // coin too, should it reach a hand by a path the lock does not cover,
    // such as a controller connecting: 0x80689360).
    static void applySet(u8* sel, int i, const u8* set)
    {
        if (drills::anyIcon(set))
        {
            return;
        }
        int only = drills::onlyIcon(set);
        if (only != drills::kIconEnd)
        {
            preset(sel, i, only);
            tmSelectLockMask |= 1u << i;
        }
        else if (!sel[kSelHasChoice] || !drills::setHas(set, iconOf(sel, i)))
        {
            preset(sel, i, set[0]);
        }
        tmSelectAllowed[2 * i] = tmSelectAllowed[2 * i + 1] = 0;
        for (int k = 0; k < drills::kSetSize && set[k] != drills::kIconEnd; k++)
        {
            if (set[k] < 64)
            {
                tmSelectAllowed[2 * i + set[k] / 32] |= 1u << (set[k] % 32);
            }
        }
    }

    static bool restricted()
    {
        for (int i = 0; i < 4; i++)
        {
            if (tmSelectAllowed[i] != 0xFFFFFFFF)
            {
                return true;
            }
        }
        return false;
    }

    static void allowAll()
    {
        for (int i = 0; i < 4; i++)
        {
            tmSelectAllowed[i] = 0xFFFFFFFF;
        }
    }

    // A bl from the patch's site to `hook`, within the branch's 32 MB reach.
    static bool putCall(Patch& p, void (*hook)())
    {
        u32 at = p.at + s_selCharDelta;
        u32 target = reinterpret_cast<u32>(hook);
        s32 offset = static_cast<s32>(target - at);
        if (offset < -0x2000000 || offset >= 0x2000000)
        {
            TM_LOG("select: %s hook at %08x is out of reach of %08x\n", p.what, target, at);
            return false;
        }
        p.ours = 0x48000001u | (static_cast<u32>(offset) & 0x03FFFFFCu);
        return put(p);
    }

    // Both or neither.
    static bool lockHooksInstalled()
    {
        if (putCall(s_lock, lockHook) && putCall(s_recall, recallHook))
        {
            return true;
        }
        undo(s_lock);
        return false;
    }

    static bool dropHookInstalled()
    {
        if (codeAt(tmSelectDropExit) != kDropEpilogueWord)
        {
            TM_LOG("select: coin drop's exit at %08x holds %08x: left alone\n", tmSelectDropExit,
                   codeAt(tmSelectDropExit));
            return false;
        }
        return putCall(s_drop, dropHook);
    }

    static bool layoutCountsFound()
    {
        u32 base = kLayoutCounts + s_selCharDelta;
        if (!game::code_probe::inMem1Code(base, 4u * kLayouts))
        {
            return false;
        }
        for (int i = 0; i < kLayouts; i++)
        {
            if (codeAt(base + 4 * i) != kLayoutCount[i])
            {
                TM_LOG("select: layout count %d at %08x holds %08x: grid left whole\n", i, base + 4 * i,
                       codeAt(base + 4 * i));
                return false;
            }
        }
        return true;
    }

    static void setLayoutCounts(bool ours)
    {
        u32 base = kLayoutCounts + s_selCharDelta;
        if (!game::code_probe::inMem1Code(base, 4u * kLayouts))
        {
            s_layoutOn = false;
            return;
        }
        for (int i = 0; i < kLayouts - 1; i++)
        {
            game::writeCode(base + 4 * i, ours ? 0 : kLayoutCount[i]);
        }
        s_layoutOn = ours;
    }

    static void undoGrid()
    {
        undo(s_roster);
        undo(s_kindRandom);
        undo(s_padRandom);
        u32 base = kLayoutCounts + s_selCharDelta;
        if (s_layoutOn && game::code_probe::inMem1Code(base, 4u * kLayouts) && codeAt(base) == 0)
        {
            setLayoutCounts(false);
        }
        s_layoutOn = false;
        tmSelectGrid[0] = tmSelectGrid[1] = 0xFFFFFFFF;
    }

    // The grid keeps the icons some coin can take: the player's set without
    // a CPU, else the two sets together; a side that takes anyone keeps the
    // whole grid. Random is in no set, so it goes too.
    static void reduceGrid(const SelectRule* r)
    {
        if (!s_drop.on || drills::anyIcon(r->player) || (!r->solo && drills::anyIcon(r->cpu)))
        {
            return;
        }
        tmSelectGrid[0] = tmSelectAllowed[0];
        tmSelectGrid[1] = tmSelectAllowed[1];
        if (!r->solo)
        {
            tmSelectGrid[0] |= tmSelectAllowed[2];
            tmSelectGrid[1] |= tmSelectAllowed[3];
        }
        if (!layoutCountsFound() || !put(s_kindRandom) || !put(s_padRandom) || !putCall(s_roster, rosterHook))
        {
            undoGrid();
            return;
        }
        setLayoutCounts(true);
    }

    void tmSelectDropRefused()
    {
        TM_LOG("select: coin drop refused (not one of the drill's characters): sound %d\n",
               game::playMenuSound(game::kSoundError));
    }

    // Resolves the active drill from the menu session when callers pass
    // kDrillNone (0), so armed drills always shape CSS on attach and rebuild.
    static int effectiveDrill(int drill)
    {
        return drill != drills::kDrillNone ? drill : static_cast<int>(session().drill);
    }

    static void installPillHooks()
    {
        s_pillVis = -1;
        s_pillDrill = 0xFF;
        s_pillScen = 0xFF;
        s_pillIcon = -2;
        s_pillVal = 0xFFFFFFFFu;
        s_pillDirty = true;
        s_pillCustomLabel = false;
        s_pillLabelObj = NULL;
        s_pillMatObj = NULL;
        s_pillFallbackObj = NULL;
        s_pillSavedMatCol = 0;
        if (!pillCallsFound())
        {
            return;
        }
        putCall(s_pillScore, reinterpret_cast<void (*)()>(tmSelectPillScore));
        putCall(s_pillClear, reinterpret_cast<void (*)()>(tmSelectPillClear));
    }

    void attach(int drill)
    {
        s_selCharDelta = game::code_probe::moduleTextBase(addrs::rel::kModSoraMenuSelChar,
                                                          addrs::rel::kSoraMenuSelCharText)
                         - addrs::rel::kSoraMenuSelCharText;
        tmSelectDropExit = kDropExitDefault + s_selCharDelta;
        s_reopening = false;
        tmSelectLockMask = 0;
        allowAll();
        s_dark[0] = 0;
        s_dark[1] = 0;
        installPillHooks();
        int activeDrill = effectiveDrill(drill);
        s_built = drills::selectRuleOf(activeDrill);
        s_builtSoftCpuIcon = drills::kIconEnd;
        const SelectRule* r = s_built;
        u8* sel = selData();
        if (sel == NULL)
        {
            return;
        }
        if (r == NULL)
        {
            u8 softCpu = drills::defaultSoftCpuIcon(activeDrill, session().pendingScenario);
            s_builtSoftCpuIcon = softCpu;
            if (softCpu != drills::kIconEnd)
            {
                if (!sel[kSelHasChoice])
                {
                    sel[kSelIcons + 4 * kAreaHuman + 2] = 0x28;
                }
                preset(sel, kAreaCpu, softCpu);
                TM_LOG("select: soft CPU icon %d for drill %d / scenario %u (P1 icon %d)\n", softCpu, activeDrill,
                       static_cast<unsigned>(session().pendingScenario), iconOf(sel, 0));
            }
            sanitizeCostumes(sel);
            return;
        }
        applySet(sel, kAreaHuman, r->player);
        if (r->solo)
        {
            put(s_oneArea);
        }
        else
        {
            applySet(sel, kAreaCpu, r->cpu);
        }
        sanitizeCostumes(sel);
        if (tmSelectLockMask != 0 && !lockHooksInstalled())
        {
            tmSelectLockMask = 0;
        }
        if (restricted() && !dropHookInstalled())
        {
            allowAll();
        }
        if (restricted() && !putCall(s_hover, hoverHook))
        {
            // without it a refused icon would still react to the coin
            undo(s_drop);
            allowAll();
        }
        reduceGrid(r);
        TM_LOG("select: built for drill %d: %d area(s)%s, P1 icon %d, CPU icon %d, locked %x, allowed %08x%08x "
               "%08x%08x, grid %08x%08x%s\n",
               activeDrill, s_oneArea.on ? 1 : 2, r->solo && !s_oneArea.on ? " (count not changed)" : "",
               iconOf(sel, 0), iconOf(sel, 1), tmSelectLockMask, tmSelectAllowed[1], tmSelectAllowed[0],
               tmSelectAllowed[3], tmSelectAllowed[2], tmSelectGrid[1], tmSelectGrid[0], s_roster.on ? "" : " (whole)");
    }

    // Solo character-select rules still spawn a second fighter slot in Training
    // (with one area the select writes player 1 as none at 0x80684BBC-C1C), so
    // fill player 1 with P1's fighter at costume 0 as a CPU without overwriting
    // the remembered CPU CSS icon.
    static void addCpu(u8* sel)
    {
        u8* hmn = player(sel, kAreaHuman);
        u8* cpu = player(sel, kAreaCpu);
        if (cpu[kPlayerState] != kStateNone)
        {
            return;
        }
        cpu[kPlayerKind] = hmn[kPlayerKind];
        cpu[kPlayerState] = kStateCpu;
        cpu[kPlayerStocks] = hmn[kPlayerStocks];
        cpu[kPlayerColorFile] = 0;
        cpu[kPlayerColor] = 0;
        cpu[kPlayerController] = 0;
        TM_LOG("select: CPU added for the match: kind %d (P1's)\n", cpu[kPlayerKind]);
    }

    // ---- the icons the held coin can't take, darkened -------------------
    //
    // Each icon is its own model (task +0x16C + 4n, a MuObject with its
    // ScnMdl at +0xC) with per-model copies of its materials' light channels
    // (MuObject asks for them at 0x800B26DC; ScnMdl +0x158, 0x28 bytes a
    // material). Its three materials draw texture times the channel colour,
    // which comes from the vertices (channel control 0x701). With lighting
    // on and no lights the colour is vertex times ambient, so a dark ambient
    // darkens the whole icon, drawn by the game under the hand and coin.
    // The icon's colour animation (MenSelchrFaceI_TopN__0, K0 only) marks
    // the channel for a reset from the model file at the next update (dirty
    // bit 8 at ScnMdl +0x140, 0x801B18FC-0x801B1EC4): a darkened icon's bit
    // is cleared every frame.
    enum {
        kSceneTask = 0x400,
        kTaskAreas = 0x44,
        kTaskRosterCount = 0x138,
        kTaskIcons = 0x16C,
        kTaskAreaCount = 0x648,
        kAreaHand = 0x1A8,
        kAreaCoin = 0x1AC,
        kAreaIndex = 0x1B0,
        kAreaPlayerKind = 0x1B4,
        kAreaCharKind = 0x1B8,
        kAreaCharColorNo = 0x1BC,
        kAreaNameId = 0x1C8,
        kAreaControllerNo = 0x1DC,
        kAreaControllerKind = 0x1E0,
        kHandCoin = 0xA0,
        kHandMode = 0xA4,
        kHandBButtonCnt = 0xC8,
        kCoinHand = 0x10,
        kCoinArea = 0x14, // BrawlHeaders mu_selchar_coin.h
        kObjectModel = 0xC,
        kModelDirty = 0x140,
        kChanMaterial = 0x4,
        kChanAmbient = 0x8, // channel 0: flag, material, ambient, control, alpha control
        kChanControl = 0xC,
        kLightingOn = 0x2,
        kDirtyChan = 0x8,
        kMaterials = 4
    };
    static const u32 kDarkAmbient = 0x4C4C4C00; // alpha kept

    // nw4r::g3d::ScnMdl::CopiedMatAccess: its constructor, and the copied
    // light channel's getter (0x801AFFDC: field +0x14, dirty bit 8).
    struct MatAccess {
        u32 words[13];
    };
    typedef MatAccess* (*MatAccessCtor)(MatAccess*, void* model, u32 material);
    typedef u8* (*ChanGetter)(MatAccess*, bool markDirty);
    static const u32 kMatAccessCtor = addrs::dol::kMatAccessCtor;
    static const u32 kChanGetter = addrs::dol::kChanGetter;
    static const u32 kMatAccessWords[2] = {0x9421FFE0, 0x7C0802A6};
    static const u32 kChanGetterWords[2] = {0x80A30000, 0x2C050000};

    struct Saved {
        u32 control;
        u32 ambient;
    };
    static Saved* s_saved = NULL;

    static bool tintCallsFound()
    {
        return codeAt(kMatAccessCtor) == kMatAccessWords[0] && codeAt(kMatAccessCtor + 4) == kMatAccessWords[1]
            && codeAt(kChanGetter) == kChanGetterWords[0] && codeAt(kChanGetter + 4) == kChanGetterWords[1];
    }

    // Darkens or restores the model of icon slot `slot`.
    static void tint(u8* task, u32 slot, bool dark)
    {
        if (s_saved == NULL)
        {
            if (!dark)
            {
                return;
            }
            s_saved = reinterpret_cast<Saved*>(
                storage::allocWriteBuffer(static_cast<u32>(sizeof(Saved) * kRosterMax * kMaterials)));
            if (s_saved == NULL)
            {
                return;
            }
        }
        void* object = reinterpret_cast<void*>(game::wordAt(task, kTaskIcons + 4 * slot));
        void* model = isRam(object) ? reinterpret_cast<void*>(game::wordAt(object, kObjectModel)) : NULL;
        if (!isRam(model))
        {
            return;
        }
        u32* dirty = reinterpret_cast<u32*>(game::wordAt(model, kModelDirty));
        for (u32 m = 0; m < kMaterials; m++)
        {
            MatAccess access;
            reinterpret_cast<MatAccessCtor>(kMatAccessCtor)(&access, model, m);
            u8* chan = reinterpret_cast<ChanGetter>(kChanGetter)(&access, false);
            if (!isRam(chan))
            {
                break; // no such material, or no copy of it
            }
            u32* control = reinterpret_cast<u32*>(chan + kChanControl);
            u32* ambient = reinterpret_cast<u32*>(chan + kChanAmbient);
            Saved& saved = s_saved[slot * kMaterials + m];
            if (dark)
            {
                if (!isDark(slot))
                {
                    saved.control = *control;
                    saved.ambient = *ambient;
                }
                *control = saved.control | kLightingOn;
                *ambient = kDarkAmbient | (saved.ambient & 0xFF);
                if (isRam(dirty))
                {
                    dirty[m] &= ~kDirtyChan;
                }
            }
            else if (isDark(slot))
            {
                *control = saved.control;
                *ambient = saved.ambient;
            }
        }
        setDark(slot, dark);
    }

    // Hides or restores the baked "Max Combos" label polygon (HiscoreE3,
    // material index 4) on Brawl's native silver pill capsule while leaving
    // the capsule mesh (pPlane10, material 1) intact under the CSS hand/coin.
    static bool setPillBakedLabelHidden(void* pillObj, bool hide)
    {
        if (!hide && s_pillMatObj != pillObj)
        {
            return true;
        }
        if (!isRam(pillObj) || !tintCallsFound())
        {
            return false;
        }
        void* model = reinterpret_cast<void*>(game::wordAt(pillObj, kObjScnMdl));
        if (!isRam(model))
        {
            return false;
        }
        MatAccess access;
        reinterpret_cast<MatAccessCtor>(kMatAccessCtor)(&access, model, kPillBakedLabelMat);
        u8* chan = reinterpret_cast<ChanGetter>(kChanGetter)(&access, false);
        if (!isRam(chan))
        {
            return false;
        }
        u32* matCol = reinterpret_cast<u32*>(chan + kChanMaterial);
        if (s_pillMatObj != pillObj)
        {
            s_pillSavedMatCol = *matCol;
            s_pillMatObj = pillObj;
        }
        *matCol = hide ? (s_pillSavedMatCol & 0xFFFFFF00u) : s_pillSavedMatCol;
        u32* dirty = reinterpret_cast<u32*>(game::wordAt(model, kModelDirty));
        if (isRam(dirty))
        {
            dirty[kPillBakedLabelMat] &= ~kDirtyChan;
        }
        return true;
    }

    static bool allowed(int area, int icon)
    {
        if (area < 0 || area > 1 || icon < 0 || icon > 63)
        {
            return true;
        }
        return (tmSelectAllowed[2 * area + icon / 32] >> (icon % 32)) & 1;
    }

    static u8* areaAt(u8* task, int i)
    {
        u8* area = reinterpret_cast<u8*>(game::wordAt(task, kTaskAreas + 4 * i));
        return isRam(area) ? area : NULL;
    }

    void refreshPill()
    {
        s_pillDirty = true;
    }

    void update()
    {
        gfSceneManager* m = gfSceneManager::getInstance();
        if (!isRam(m) || !isRam(m->m_currentScene) || !training::selectRunning())
        {
            return;
        }
        u8* task = reinterpret_cast<u8*>(game::wordAt(m->m_currentScene, kSceneTask));
        if (!isRam(task))
        {
            return;
        }
        applyPill(task, false);
        if (!s_hover.on || !tintCallsFound())
        {
            return;
        }
        // the held coin's area; none held: nothing dark
        int idx = -1;
        u8* area = areaAt(task, 0);
        u8* hand = area != NULL ? reinterpret_cast<u8*>(game::wordAt(area, kAreaHand)) : NULL;
        u8* coin = isRam(hand) ? reinterpret_cast<u8*>(game::wordAt(hand, kHandCoin)) : NULL;
        u8* owner = isRam(coin) ? reinterpret_cast<u8*>(game::wordAt(coin, kCoinArea)) : NULL;
        if (isRam(owner))
        {
            idx = static_cast<int>(game::wordAt(owner, kAreaIndex));
        }
        u32 count = game::wordAt(task, kTaskRosterCount);
        for (u32 i = 0; i < count && i < kRosterMax; i++)
        {
            int icon = static_cast<int>(game::wordAt(task, kTaskRoster + 4 * i));
            bool dark = idx >= 0 && !allowed(idx, icon);
            if (dark || isDark(i))
            {
                tint(task, i, dark);
            }
        }
    }

    void detach(bool toStageSelect)
    {
        static Patch* const kPatches[7] = {
            &s_pillScore, &s_pillClear, &s_oneArea, &s_lock, &s_recall, &s_drop, &s_hover
        };
        for (u32 i = 0; i < 7; i++)
        {
            undo(*kPatches[i]);
        }
        s_pillVis = -1;
        s_pillCustomLabel = false;
        s_pillLabelObj = NULL;
        s_pillMatObj = NULL;
        s_pillFallbackObj = NULL;
        s_pillSavedMatCol = 0;
        s_pillDirty = true;
        undoGrid();
        tmSelectLockMask = 0;
        allowAll();
        u8* sel = selData();
        if (toStageSelect && !s_reopening && s_built != NULL && s_built->solo && sel != NULL)
        {
            addCpu(sel);
        }
        s_built = NULL;
        s_builtSoftCpuIcon = drills::kIconEnd;
        s_reopening = false;
        u8* savedBuf = reinterpret_cast<u8*>(s_saved);
        storage::freeWriteBuffer(savedBuf, storage::kOk);
        s_saved = NULL;
    }

    bool needsRebuild(int drill)
    {
        int activeDrill = effectiveDrill(drill);
        const SelectRule* r = drills::selectRuleOf(activeDrill);
        if (r != s_built)
        {
            return true;
        }
        u8 softCpu = (r == NULL)
                         ? drills::defaultSoftCpuIcon(activeDrill, session().pendingScenario)
                         : static_cast<u8>(drills::kIconEnd);
        return softCpu != s_builtSoftCpuIcon;
    }

    struct Word {
        u32 address;
        u32 value;
        bool ptr;
    };
    // sqTraining::setNext (0x806F1510): state 3 opens the select
    // (setNextScene scSelctCharacter, mode byte 10) and moves to state 4.
    static const Word kReopenPath[] = {
        {addrs::rel::kSqTrainingJmpState3, addrs::rel::kSqTrainingState3, true}, // jump table, state 3
        {addrs::rel::kSqTrainingLiR25, 0x3B200004, false},                       // li r25,4
        {addrs::rel::kSqTrainingNextState4, 0x932F0008, false}                   // stw r25,0x8(r15)     next state 4
    };

    int humanControllerPort(int setPort, u32 setType)
    {
        gfSceneManager* m = gfSceneManager::getInstance();
        u8* task = (isRam(m) && isRam(m->m_currentScene))
                       ? reinterpret_cast<u8*>(game::wordAt(m->m_currentScene, kSceneTask))
                       : NULL;
        if (!isRam(task) || game::wordAt(task, kTaskAreaCount) == 0u)
        {
            return -1;
        }
        u8* area = areaAt(task, 0);
        if (area == NULL || game::wordAt(area, 0) == 2u)
        {
            return -1;
        }
        s32 ctrl = static_cast<s32>(game::wordAt(area, kAreaControllerNo));
        if (setPort < 0)
        {
            return (ctrl >= 0 && ctrl < iface::kPadCount) ? static_cast<int>(ctrl) : -1;
        }
        if (setPort >= iface::kPadCount)
        {
            return -1;
        }
        training::setControllingPort(setPort);
        if (ctrl == setPort)
        {
            return -1;
        }
        *reinterpret_cast<s32*>(area + kAreaControllerNo) = static_cast<s32>(setPort);
        *reinterpret_cast<u32*>(area + kAreaControllerKind) = setType;
        return setPort;
    }

    const char* reopen()
    {
        u32 sceneDelta = game::code_probe::moduleTextBase(addrs::rel::kModSoraScene, addrs::rel::kSoraSceneText)
                         - addrs::rel::kSoraSceneText;
        for (u32 i = 0; i < sizeof(kReopenPath) / sizeof(kReopenPath[0]); i++)
        {
            u32 addr = kReopenPath[i].address + sceneDelta;
            u32 want = kReopenPath[i].ptr ? (kReopenPath[i].value + sceneDelta) : kReopenPath[i].value;
            if (!game::code_probe::inMem1Code(addr, 4u) || codeAt(addr) != want)
            {
                return "sqTraining is not the expected code";
            }
        }
        if (!training::selectRunning())
        {
            return "the character select is not running";
        }
        // Flush live muSelCharPlayerArea selections (icon, kind, costume index, tag)
        // back to gmSelCharData before tearing down scSelCharacter so L+R mode
        // switches never discard unsaved CSS edits or reload stale +0x05 bytes.
        gfSceneManager* m = gfSceneManager::getInstance();
        u8* sel = selData();
        u8* task = (isRam(m) && isRam(m->m_currentScene))
                       ? reinterpret_cast<u8*>(game::wordAt(m->m_currentScene, kSceneTask))
                       : NULL;
        if (sel != NULL && isRam(task))
        {
            bool hadChoice = (sel[kSelHasChoice] != 0);
            u32 areaCount = game::wordAt(task, kTaskAreaCount);
            if (areaCount > 2u)
            {
                areaCount = 2u;
            }
            bool flushedAny = false;
            for (u32 i = 0; i < areaCount; i++)
            {
                u8* area = areaAt(task, static_cast<int>(i));
                if (area == NULL || game::wordAt(area, 0) == 2u)
                {
                    continue;
                }
                int icon = static_cast<int>(game::wordAt(area, kAreaCharKind));
                if (icon < 0 || icon >= 128 || icon == 40)
                {
                    continue;
                }
                u8* sp = player(sel, static_cast<int>(i));
                sel[kSelIcons + 4 * i + 2] = static_cast<u8>(icon);
                if (icon != 41)
                {
                    int gmKind = drills::cssIconToGmKind(icon);
                    if (gmKind < 0 && game::code_probe::inMem1Code(addrs::dol::kMuSelchToGmKind, 4u))
                    {
                        gmKind = reinterpret_cast<SelchToGmKindFn>(addrs::dol::kMuSelchToGmKind)(icon);
                    }
                    if (gmKind >= 0 && gmKind < 128)
                    {
                        sp[kPlayerKind] = static_cast<u8>(gmKind);
                    }
                }
                int colorNo = static_cast<int>(game::wordAt(area, kAreaCharColorNo));
                int maxColors = numCharColors(icon);
                if (colorNo < 0 || (maxColors > 0 && colorNo >= maxColors))
                {
                    colorNo = 0;
                }
                sp[kPlayerColorFile] = static_cast<u8>(colorNo);
                sp[kPlayerColor] = static_cast<u8>(colorNo);
                s32 nameId = static_cast<s32>(game::wordAt(area, kAreaNameId));
                sp[kPlayerNameId] = static_cast<u8>(nameId >= 0 && nameId < kNoNameId ? nameId : kNoNameId);
                u32 pk = game::wordAt(area, kAreaPlayerKind);
                if (!hadChoice || sp[kPlayerState] == kStateNone)
                {
                    sp[kPlayerState] = static_cast<u8>(pk == 1u ? kStateCpu : 0u);
                    if (sp[kPlayerStocks] == 0)
                    {
                        sp[kPlayerStocks] = 4;
                    }
                }
                if (pk == 0u)
                {
                    int wantPort = training::controllingPort();
                    s32 ctrl = (wantPort >= 0 && wantPort < iface::kPadCount)
                                   ? static_cast<s32>(wantPort)
                                   : static_cast<s32>(game::wordAt(area, kAreaControllerNo));
                    sp[kPlayerController] = static_cast<u8>(ctrl >= 0 && ctrl < iface::kPadCount ? ctrl + 1 : 1);
                }
                else if (!hadChoice || sp[kPlayerState] == kStateNone)
                {
                    sp[kPlayerController] = 0;
                }
                flushedAny = true;
            }
            if (flushedAny)
            {
                if (!hadChoice && areaCount < 2u)
                {
                    sel[kSelIcons + 4 * kAreaCpu + 2] = 0x28;
                    player(sel, kAreaCpu)[kPlayerState] = kStateCpu;
                }
                sel[kSelHasChoice] = 1;
            }
            sanitizeCostumes(sel);
        }
        // As training::startMatch leaves the select, with state 3 next. Exit
        // code 1: detach keeps the active session selection.
        *reinterpret_cast<u32*>(reinterpret_cast<u8*>(m->m_currentSequence) + 0x8) = 3;
        m->unk1 = 1;
        m->processStep = 2;
        s_reopening = true;
        return NULL;
    }
}
}
}
