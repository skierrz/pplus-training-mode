#include "extra/char_training.h"

#include <cstdio>
#include <ft/fighter.h>
#include <ft/ft_entry.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_task.h>
#include <it/it_archive.h>
#include <it/it_manager.h>
#include <it/item.h>
#include <mt/mt_vector.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/stageobject.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/team/so_team_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#ifdef __MWERKS__
#include <so/collision/so_collision_shield_module_impl.h>
#endif
#include <string.h>

#ifdef __MWERKS__
#pragma dont_inline on
#endif
#include "extra/char_drill_snake_recovery_core.h"
#include "extra/char_drill_bomb_recovery_core.h"
#include "extra/char_drill_bowser_armor_core.h"
#include "extra/auto_fade.h"
#include "extra/char_drill_common_core.h"
#include "extra/char_drill_ganon_reflect_core.h"
#include "extra/char_drill_gnw_core.h"
#include "extra/char_drill_ic_belay_core.h"
#include "extra/char_drill_ic_handoff_core.h"
#include "extra/char_drill_lucas_magnet_core.h"
#include "extra/char_drill_luigi_misfire_core.h"
#include "extra/char_drill_pika_qac_core.h"
#include "extra/char_drill_pkt2_core.h"
#include "extra/char_drill_spacie_shorten_core.h"
#include "extra/char_drill_tether_survival_core.h"
#include "extra/char_drill_wall_recovery_core.h"
#include "extra/char_drill_yoshi_armor_core.h"
#include "extra/curated_isolation.h"
#include "extra/curated_menu.h"
#include "extra/char_drill_lucario_asc_core.h"
#include "extra/drill_practice_core.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/olimar_lab.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/pplus_collision.h"
#include "extra/stage_geom.h"
#include "extra/wolf_flash_core.h"
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/pad_inmatch.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu.h"
#include "main/ui/scratch_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"
#include "shared/game/code_probe.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/pplus_addrs.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPorts = iface::kPadCount,
#if TM_TEST_TELEMETRY
            kCharTrainDebugMagic = 0x544D4358, // "TMCX"
#endif
            // Verified P+ 3.2.1b work variable IDs:
            kVarShieldHp = 0x11000003,          // LA-Float[3]: Brawl/P+ shield HP (cpu::kShieldFloat)
            kVarHitstun = 0x10000038,           // LA-Basic[56]: hitstun frames
            kVarLedgeGrabs = 0x1000004F,        // LA-Basic[79]: P+ 5-grab counter
            kVarDisableCliffCatch = 0x12000022, // LA-Bit[34]: cliff-catch disable flag
            kRaCliffFallTimer = 0x20000000,     // RA-Basic[0]: Cliff_Wait auto-fall timer
            kRaCliffAutoFallBit = 0x22000012,   // RA-Bit[18]: Cliff_Wait auto-fall trigger
            kVarLuigiWaitGuard = 0x10000035,    // LA-Basic[53]: prevents Wait reroll of LA-Basic[91]
            kVarSnakeCypherStacks = 0x11000034, // LA-Float[52]: 0..6 diminishing Cypher height
            kVarSnakeCypherLock = 0x1200003D,   // LA-Bit[61]: Cypher lockout cleared on self-hit
            kVarPikminMaturity = 0x10000008,    // wnPikminPikmin LA-Basic[8] (0 Leaf, 1 Bud, 2 Flower)
            kKineticDamageOff = 0x7C,          // soKineticModule +0x7C ptr, +0x80 id == 4 (di_display.cpp)
            kEnergySpeedOff = 0x08,
            kCollCliffBoxOffset = 0x3C,
            kBombNoInstanceId = -1,
            kPktArticleId = 2,
            kSnakeC4ArticleId = 4,
            kOliCpuStand = 0,
            kOliCpuSurvDi = 1,
            kOliCpuRandDi = 2,
            kOliCpuShield = 3,
            kOliResetCombo = 0,
            kOliResetKo = 1,
            kOliResetManual = 2
        };

#if TM_TEST_TELEMETRY
        struct CharTrainingDebugBlock {
            u32 magic;          // +0x00: "TMCX"
            u32 frame;          // +0x04
            u8 active;          // +0x08
            u8 drillId;         // +0x09: CharDrillId
            u8 repPhase;        // +0x0A: CharDrillRepPhase
            u8 soloStandby;     // +0x0B
            u8 overlayForced;   // +0x0C
            u8 lastOutcome;     // +0x0D
            u16 streak;         // +0x0E
            u16 bestStreak;     // +0x10
            u16 attempts;       // +0x12
            u32 warpCount;      // +0x14
            u32 sfxCount;       // +0x18
            u32 bombSpawns;     // +0x1C
            s32 hmnFtKind;      // +0x20
            s32 luigiLa91;      // +0x24
            s32 luigiLa53;      // +0x28
            u8 nanaPresent;     // +0x2C
            u8 panelValid;      // +0x2D
            u8 pickerOpen;      // +0x2E
            u8 readyHover;      // +0x2F
            char panelVal0[24]; // +0x30
            char panelVal1[24]; // +0x48
        };
        TM_STATIC_ASSERT(sizeof(CharTrainingDebugBlock) == 0x60, tm_char_train_debug_block_size);
#endif

        enum CharHudWarnKind {
            kCharWarnNone = 0,
            kCharWarnFullBucket = 1,
            kCharWarnNoWall = 2,
            kCharWarnLowStamina = 3
        };

        // Compact per-rep state for the 4 drills backed by existing P+ cores
        // (Snake C4, Olimar Pikmin, Wolf Flash, Lucario ASC).
        struct SnakeDrillState {
            u8 phase;
            u8 phaseTimer;
            u8 activeSide;
            u8 sawOffstage;
            u8 lastOutcome; // 0=none, 1=c4, 2=grenade, 3=recovered, 4=sd
            u8 pad;
            u16 streak;
            u16 bestStreak;
            u32 attempts;
            u32 rng;
            SnakeRecoveryState core;
            CharDrillPanelB panelB;
        };

        struct OlimarDrillState {
            u8 phase;
            u8 phaseTimer;
            u8 inCombo;
            u8 cpuWasHit;
            u8 lastLineupCount;
            u8 lastLineupCol[4];
            u8 lastLineupMat[4];
            u8 idleAfterCombo;
            u8 comboHits;
            u8 pad;
            u16 streak;
            u16 bestStreak;
            u32 attempts;
            float comboStartDmg;
            float lastCpuDmg;
            u32 rng;
            CharDrillPanelB panelB;
        };

        struct WolfDrillState {
            u8 phase;
            u8 phaseTimer;
            u8 activeSide;
            u8 targetZone; // 0=ground, 1=air, 2=offstage
            u8 targetShorten;
            u8 holdCpuAir;
            u8 sawFlash;
            u8 sawSourspot;
            u8 finishGrace;
            u8 lastOutcome; // 0=none, 1=sweet, 2=sour, 3=miss, 4=sd
            u8 lastAngle;
            u8 lastLenPct;
            u16 streak;
            u16 bestStreak;
            u32 attempts;
            float cpuAnchorX;
            float cpuAnchorY;
            float prevCpuDmg;
            float flashStartCpuDmg;
            u32 rng;
            WolfFlashSlot slot;
            CharDrillPanelB panelB;
        };

        struct LucarioDrillState {
            u8 phase;
            u8 phaseTimer;
            u8 activeSide;
            u8 holdShield;
            u8 hasPendingReset;
            u8 lastGrade;
            u16 streak;
            u16 bestStreak;
            u32 attempts;
            u32 rng;
            AscState core;
            CharDrillPanelB panelB;
        };

        struct CharCpuPadCmd {
            u8 active;
            u8 pad[3];
            u32 buttons; // CharDrillBtnMask
            float stickX;
            float stickY;
        };

        struct CharTrainingNet {
#if TM_TEST_TELEMETRY
            CharTrainingDebugBlock debug;
#endif
            u8 active;
            u8 drillId;
            u8 drillVariant;
            u8 menuInstalled;
            u8 soloStandby;
            u8 savedOverlay;
            u8 overlayForced;
            u8 manualResetPending;
            u8 padFresh;
            u8 prevConn;
            u8 prevType[kPorts];
            u8 hudFade;
            u8 nanaRepairPending;
            u8 hasPrevProjX;
            u8 pickerOpen;
            u8 pickerFromPause;
            u8 pickerCursor;
            u8 pickerPaused;
            u8 pickerWaitNeutral;
            s8 pickerHoldDir;
            u8 pickerHoldTicks;
            u8 pickerCtrlType;
            u8 readyFrames;
            u8 readyTotalFrames;
            u8 readyAirborne;
            u8 readyHasLaunch;
            u8 warnKind;
            u8 didFirstWarp;
            u8 readyPinNana;
            u8 wasPaused;
            ui::style::ModalAnim pickerAnim;
            float readyX;
            float readyY;
            float readyLr;
            float readyNanaX;
            float readyNanaY;
            float deferredLaunchVx;
            float deferredLaunchVy;
            s16 deferredLaunchHitstun;
            u16 shortcutHintTimer;
            s32 lastHmnFtKind;
            s32 spawnedBombId;
            float prevProjX;
            u32 prevHeld[kPorts];
            u32 suppressMask[kPorts];
            u32 warpCount;
            u32 sfxCount;
            u32 bombSpawns;

            StageGeometry geom;
            game::FighterState hmnState;
            game::FighterState cpuState;
            u8 hmnAir;
            u8 hmnOop;
            u8 cpuAir;
            u8 cpuOop;
            float hmnLr;

            // Mutually exclusive per-drill state & I/O scratch (only 1 drill runs at a time).
            union {
                struct {
                    Pkt2State st;
                    Pkt2Input in;
                    Pkt2Action act;
                } pkt;
                struct {
                    BombRecoveryState st;
                    BombRecoveryInput in;
                    BombRecoveryAction act;
                } bomb;
                struct {
                    IcHandoffState st;
                    IcHandoffInput in;
                    IcHandoffAction act;
                } ic;
                struct {
                    YoshiArmorState st;
                    YoshiArmorInput in;
                    YoshiArmorAction act;
                } yoshi;
                struct {
                    LuigiMisfireState st;
                    LuigiMisfireInput in;
                    LuigiMisfireAction act;
                } luigi;
                struct {
                    SnakeDrillState st;
                    TechFrame in;
                } snake;
                OlimarDrillState olimar;
                struct {
                    WolfDrillState st;
                    WolfFlashFrameInput in;
                } wolf;
                struct {
                    LucarioDrillState st;
                    AscFrameInput in;
                } lucario;
                struct {
                    SpacieShortenState st;
                    SpacieShortenInput in;
                    SpacieShortenAction act;
                } spacie;
                struct {
                    TetherSurvivalState st;
                    TetherSurvivalInput in;
                    TetherSurvivalAction act;
                } tether;
                struct {
                    BowserArmorState st;
                    BowserArmorInput in;
                    BowserArmorAction act;
                } bowser;
                struct {
                    GanonReflectState st;
                    GanonReflectInput in;
                    GanonReflectAction act;
                } ganon;
                struct {
                    GnwBucketState st;
                    GnwBucketInput in;
                    GnwBucketAction act;
                } gnwBucket;
                struct {
                    GnwJudgeState st;
                    GnwJudgeInput in;
                    GnwJudgeAction act;
                } gnwJudge;
                struct {
                    MarioWallJumpState st;
                    MarioWallJumpInput in;
                    MarioWallJumpAction act;
                } mario;
                struct {
                    KnucklesClimbState st;
                    KnucklesClimbInput in;
                    KnucklesClimbAction act;
                } knux;
                struct {
                    IcBelayState st;
                    IcBelayInput in;
                    IcBelayAction act;
                } icBelay;
                struct {
                    LucasMagnetState st;
                    LucasMagnetInput in;
                    LucasMagnetAction act;
                } lucasMag;
                struct {
                    PikaQacState st;
                    PikaQacInput in;
                    PikaQacAction act;
                } pika;
            } u;

            // Active CPU command snapshot consumed by charTrainingCpuStep().
            CharCpuPadCmd activeCpuCmd;
            u8 cpuHoldShield;
            u8 cpuIcMashMode;
            u8 resumeFromPause;
            u8 readySkipSettle;
        };

        static CharTrainingNet s_netBuf;
        static CharTrainingNet* s_net = NULL;

        // Shared choice label tables (plain Smash English, zero slashes/jargon).
        static const char* const kSideLabels[3] = {"Left", "Right", "Random"};
        static const char* const kDjLabels[3] = {"Available", "Spent", "Random"};
        static const char* const kAutoResetLabels[2] = {"Off", "On"};
        static const char* const kDepthLabels[4] = {"Mid", "Deep", "Corner", "Random"};
        static const char* const kPktZoneLabels[5] = {"High", "Mid", "Low Corner", "Steep Low", "Random"};
        static const char* const kPktPctLabels[3] = {"0%", "60%", "100%"};
        static const char* const kSnakePctLabels[3] = {"0%", "40%", "80%"};
        static const char* const kBombPctLabels[5] = {"0%", "35%", "70%", "105%", "Random"};
        static const char* const kBombHoldLabels[2] = {"Bomb", "Empty Hand"};
        static const char* const kIcZoneLabels[3] = {"Edge Zone", "Zone Border", "Random"};
        static const char* const kIcMashLabels[3] = {"Off", "Light", "Heavy"};
        static const char* const kIcPctLabels[4] = {"0%", "40%", "80%", "Random"};
        static const char* const kYoshiAtkLabels[5] = {"Jab", "Tilt", "Aerial", "Smash", "Varied"};
        static const char* const kYoshiDelayLabels[3] = {"Off", "Varied", "Random"};
        static const char* const kYoshiPctLabels[4] = {"0%", "40%", "80%", "Near Break"};
        static const char* const kYoshiPosLabels[2] = {"Grounded", "Offstage"};
        static const char* const kYoshiResetLabels[3] = {"On Armor Tank", "After Counter", "Manual"};
        static const char* const kLuigiRateLabels[3] = {"1 in 4", "1 in 2", "Always"};
        static const char* const kLuigiModeLabels[3] = {"Store on Flash", "Store & Release", "Recovery Store"};
        static const char* const kLuigiPowerLabels[5] = {"27%", "24%", "21%", "18%", "15%"};
        static const char* const kLuigiPosLabels[2] = {"Center Stage", "Offstage"};
        static const char* const kOliMixLabels[4] = {"All 5 Colors", "No White", "Purple Heavy", "Single Color"};
        static const char* const kOliMatLabels[5] = {"Default", "Leaf", "Bud", "Flower", "Random"};
        static const char* const kOliDefLabels[4] = {"Stand", "Survival DI", "Random DI", "Shield"};
        static const char* const kOliResetLabels[3] = {"After Combo", "On KO", "Manual"};
        static const char* const kWolfZoneLabels[5] = {"Grounded", "Airborne", "Offstage", "Random", "F-Throw Confirm"};
        static const char* const kWolfDistLabels[3] = {"Shorten", "Full Flash", "Mixed"};
        static const char* const kWolfPctLabels[3] = {"40%", "75%", "110%"};
        static const char* const kWolfDiLabels[3] = {"Random", "Away", "Survival"};
        static const char* const kLucTargetLabels[3] = {"On Hit", "On Shield", "Random"};
        static const char* const kLucSphereLabels[3] = {"Empty", "Mid Charge", "Near Full"};
        static const char* const kGnwDrillLabels[2] = {"Bucket Brake", "Judge Parity"};
        static const char* const kIcDrillLabels[2] = {"Handoff Loop", "Belay Recovery"};
        static const char* const kLucasDrillLabels[2] = {"PKT2 Recovery", "Magnet Juggling"};
        static const char* const kLucasGoalLabels[3] = {"JC Cancel", "Magnet -> Air", "Magnet Chain"};
        static const char* const kLucasPctLabels[4] = {"0%", "30%", "60%", "Random"};
        static const char* const kLucasDiLabels[3] = {"None", "Survival DI", "Random DI"};
        static const char* const kSpacieTargetLabels[5] = {"Short", "Mid", "Long", "Random", "Ledge Snap"};
        static const char* const kSpaciePosLabels[3] = {"Offstage", "Grounded", "Airborne"};
        static const char* const kTetherHogLabels[3] = {"Always Hog", "Mixup", "Off"};
        static const char* const kTetherDepthLabels[3] = {"Mid", "Low", "Random"};
        static const char* const kBowserPctLabels[4] = {"0%", "50%", "90%", "Near Break"};
        static const char* const kBowserResetLabels[3] = {"On Armor Tank", "After Punish", "Manual"};
        static const char* const kGanonTimingLabels[3] = {"Steady", "Varied", "Random"};
        static const char* const kGanonDistLabels[4] = {"Close", "Mid", "Far", "Random"};
        static const char* const kGanonModeLabels[3] = {"Any Reflect", "Float Only", "Return Hit"};
        static const char* const kGnwLaunchLabels[4] = {"Mid", "Heavy", "Lethal", "Random"};
        static const char* const kGnwFillLabels[4] = {"Empty (0/3)", "Two (2/3)", "Full (3/3)", "Random"};
        static const char* const kGnwJudgeModeLabels[4] = {"All Rolls", "High (7-9)", "Nine Hunt", "Parity Read"};
        static const char* const kGnwJudgeBiasLabels[4] = {"Random", "High Bias", "Force #9", "Odd-Even Mix"};
        static const char* const kMarioDepthLabels[3] = {"Mid", "Deep", "Random"};
        static const char* const kKnuxSpawnLabels[3] = {"Glide to Wall", "Deep Wall", "Random"};
        static const char* const kBelaySplitLabels[4] = {"Near", "Edge", "Far", "Random"};

        static inline u8* charScratch()
        {
            return ui::menuScratch() + ui::kCharTrainScratchOffset;
        }

        static inline bool isSoloDrill(u8 drillId)
        {
            if (drillId <= kCharDrillNone || drillId >= kCharDrillCount)
            {
                return false;
            }
            return charDrillMeta(static_cast<CharDrillId>(drillId)).requiresCpu == 0u;
        }

        static void playDrillAudio(u8 cue)
        {
            if (cue == kCharSfxNone)
            {
                return;
            }
            if (s_net != NULL)
            {
                s_net->sfxCount++;
            }
            if (cue == kCharSfxSuccess)
            {
                autoFadeNotifyRep(true);
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillSuccessCue(main::settings().controls.drillSuccessSound);
                }
            }
            else if (cue == kCharSfxMiss)
            {
                autoFadeNotifyRep(false);
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillMissCue(main::settings().controls.drillMissSound);
                }
            }
        }

        static void recordBestStreak(u16 candidate)
        {
            if (candidate == 0u)
            {
                return;
            }
            drills::Session* sess = drills::sessionIn(main::services().settings());
            if (sess == NULL)
            {
                return;
            }
            int gmKind = drills::liveHumanGmKind();
            if (gmKind >= 0)
            {
                const u8 slot = (s_net != NULL
                                 && (s_net->drillId == kCharDrillGnwJudge || s_net->drillId == kCharDrillIcBelay
                                     || s_net->drillId == kCharDrillLucasMagnet))
                                    ? static_cast<u8>(drills::kBestSlotCharTrainingAlt)
                                    : static_cast<u8>(drills::kBestSlotCharTraining);
                drills::recordPerCharBest(sess, slot, gmKind, candidate);
            }
        }

        struct CharRowSpec {
            u8 idx;
            u8 maxVal;
            s8 defVal;
            u8 isVariant;
            const char* name;
            const char* const* labels;
            const char* desc;
        };

        struct CharDrillSpec {
            const char* tab;
            const char* title;
            const char* shortTitle;
            const char* summary;
            const char* controlCue;
            const CharRowSpec* rows;
            u8 rowCount;
        };

        static const CharRowSpec kRowsSnakeC4[] = {
            {0, 3, kBombDepthDeep, 0, "Spawn Depth", kDepthLabels, "How far offstage Snake starts each recovery rep"},
            {1, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side of the stage Snake spawns on"},
            {2, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether Snake keeps a double jump at rep start"},
            {3, 3, 0, 0, "Start %", kIcPctLabels, "Starting percent for self-hit knockback spacing"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp to a fresh offstage spot after recovering or SD"}
        };
        static const CharRowSpec kRowsOlimar[] = {
            {0, 3, 0, 0, "Pikmin Mix", kOliMixLabels, "Which Pikmin colors can appear in each shuffled lineup"},
            {1, 4, 0, 0, "Maturity", kOliMatLabels, "Maturity stage for the freshly shuffled Pikmin"},
            {2, 3, 1, 0, "CPU %", kIcPctLabels, "CPU starting percent at the start of each rep"},
            {3, 3, kOliCpuRandDi, 0, "CPU Defense", kOliDefLabels, "How the CPU defends during your Pikmin combo"},
            {4, 2, kOliResetCombo, 0, "Auto-Reset", kOliResetLabels, "When to shuffle a new Pikmin lineup and reset positions"}
        };
        static const CharRowSpec kRowsWolf[] = {
            {0, 4, 3, 0, "Target Zone", kWolfZoneLabels, "Spawn target grounded, airborne, offstage, or in grab range"},
            {1, 2, 2, 0, "Distance", kWolfDistLabels, "Choose shorten targets, full-length targets, or both"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side Wolf attacks toward on each rep"},
            {3, 2, 1, 0, "CPU %", kWolfPctLabels, "CPU starting percent for sweetspot KO practice"},
            {5, 2, 0, 0, "CPU DI", kWolfDiLabels, "CPU throw DI direction during F-Throw Confirm reps"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Roll a fresh target spot after each Wolf Flash"}
        };
        static const CharRowSpec kRowsLucario[] = {
            {0, 2, 0, 0, "Target Mode", kLucTargetLabels, "Practice Aura Sphere Cancels on hit or against shield"},
            {1, 2, 0, 0, "Aura Sphere", kLucSphereLabels, "Starting Aura Sphere charge level on each rep"},
            {2, 2, 1, 0, "CPU %", kSnakePctLabels, "CPU starting percent on each reset"},
            {3, 2, kCharSideRight, 0, "Side", kSideLabels, "Which side Lucario faces on reset"},
            {4, 1, 0, 0, "Auto-Reset", kAutoResetLabels, "Reset positions after each graded Aura Sphere Cancel"}
        };
        static const CharRowSpec kRowsLuigi[] = {
            {0, 2, kLuigiPrimeRealistic, 0, "Prime Odds", kLuigiRateLabels, "Chance Luigi's Green Missile rolls a live misfire"},
            {1, 2, kLuigiModeStoreOnFlash, 0, "Goal", kLuigiModeLabels, "Grade shield-store on flash, release, or offstage store"},
            {2, 4, 0, 0, "Misfire Damage", kLuigiPowerLabels, "Starting misfire damage tier (drops 3% per store)"},
            {3, 1, kLuigiPosCenter, 0, "Position", kLuigiPosLabels, "Start centered onstage or recovering from offstage"},
            {4, 2, kCharSideRight, 0, "Side", kSideLabels, "Which side Luigi faces onstage or spawns on offstage"},
            {5, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Re-roll misfire odds and reset after each missile"}
        };
        static const CharRowSpec kRowsIcHandoff[] = {
            {7, 1, 0, 1, "Drill", kIcDrillLabels, "Switch between Ice Climbers Handoff Loop and Belay Recovery"},
            {0, 2, kIcZoneEdge, 0, "Stage Zone", kIcZoneLabels, "Practice inside the edge throw zone or across its border"},
            {1, 2, kIcMashOff, 0, "CPU Mash & DI", kIcMashLabels, "CPU grab mash and throw DI resistance during handoffs"},
            {2, 3, kIcPct0, 0, "CPU %", kIcPctLabels, "CPU starting percent at the start of each rep"},
            {3, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which ledge side the handoff rep starts near"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Reset Popo, Nana, and CPU cleanly after drop or KO"}
        };
        static const CharRowSpec kRowsBomb[] = {
            {0, 3, kBombDepthDeep, 0, "Spawn Depth", kDepthLabels, "How far offstage Link or Toon Link starts each rep"},
            {1, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side of the stage each rep spawns on"},
            {2, 4, kBombPct35, 0, "Start %", kBombPctLabels, "Starting percent controlling bomb self-hit launch"},
            {3, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether double jump is available at rep start"},
            {4, 1, kBombStartPulled, 0, "Start Holding", kBombHoldLabels, "Spawn holding a bomb or pull mid-air"},
            {5, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp to a new offstage spot after recovering or KO"}
        };
        static const CharRowSpec kRowsPkt2[] = {
            {0, 4, kPktZoneMid, 0, "Spawn Zone", kPktZoneLabels, "Offstage pocket including steep below-ledge setups"},
            {1, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether Ness or Lucas starts with a double jump"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side of the stage each recovery starts on"},
            {3, 2, kPktPct0, 0, "Start %", kPktPctLabels, "Starting percent for recovery reps"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp to a fresh offstage pocket after ledge or SD"}
        };
        static const CharRowSpec kRowsYoshi[] = {
            {0, 4, kYoshiAtkVaried, 0, "CPU Attack", kYoshiAtkLabels, "Which attack tier the CPU swings at Yoshi"},
            {1, 2, kYoshiDelayVaried, 0, "Attack Delay", kYoshiDelayLabels, "Random wait before the CPU swings to train reaction"},
            {2, 3, kYoshiPctNearBreak, 0, "Yoshi %", kYoshiPctLabels, "Yoshi starting percent (Near Break tunes to 120 KB)"},
            {3, 1, kYoshiPosGrounded, 0, "Position", kYoshiPosLabels, "Practice grounded DJC counters or offstage armor saves"},
            {4, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side the CPU approaches Yoshi from"},
            {5, 2, kYoshiResetAfterCounter, 0, "Auto-Reset", kYoshiResetLabels, "When to warp back for the next armor counter rep"}
        };
        static const CharRowSpec kRowsSpacie[] = {
            {0, 4, kSpacieTargetRandom, 0, "Target Length", kSpacieTargetLabels, "Shorten tier to hit (or Ledge Snap for offstage sweetspots)"},
            {1, 2, kSpaciePosOffstage, 0, "Position", kSpaciePosLabels, "Practice offstage recovery, grounded, or aerial shortens"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side of the stage each shorten rep starts on"},
            {3, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether double jump is available for offstage reps"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp to a fresh setup after each shorten attempt"}
        };
        static const CharRowSpec kRowsTether[] = {
            {0, 2, kTetherHogMix, 0, "CPU Ledge Hog", kTetherHogLabels, "Whether the CPU hogs the ledge, mixes up rolls, or stays off"},
            {1, 2, kTetherDepthMid, 0, "Spawn Depth", kTetherDepthLabels, "How deep offstage ZSS or Ivysaur spawns each rep"},
            {2, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether double jump is available before tethering"},
            {3, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which ledge side each tether recovery starts near"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp back offstage after recovering or SD"}
        };
        static const CharRowSpec kRowsBowser[] = {
            {0, 4, kBowserAtkVaried, 0, "CPU Attack", kYoshiAtkLabels, "Which attack tier the CPU swings into Bowser armor"},
            {1, 2, kBowserDelayVaried, 0, "Attack Delay", kYoshiDelayLabels, "Random wait before the CPU swings to train armor timing"},
            {2, 3, kBowserPctNearTol, 0, "Bowser %", kBowserPctLabels, "Starting percent (Near Break tunes near armor tolerance)"},
            {3, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side the CPU approaches Bowser from"},
            {4, 2, kBowserResetAfterPunish, 0, "Auto-Reset", kBowserResetLabels, "When to warp back for the next armor punish rep"}
        };
        static const CharRowSpec kRowsGanon[] = {
            {0, 2, kGanonTimingVaried, 0, "Fire Timing", kGanonTimingLabels, "Cadence of CPU projectile shots for reflect timing"},
            {1, 3, kGanonDistMid, 0, "Spacing", kGanonDistLabels, "Distance between Ganondorf and the projectile shooter"},
            {2, 2, kGanonModeAny, 0, "Goal", kGanonModeLabels, "Accept any reflect, require Float into cape, or land return hit"},
            {3, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side Ganondorf defends from"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Reset spacing after each volley attempt"}
        };
        static const CharRowSpec kRowsGnwBucket[] = {
            {7, 1, 0, 1, "Drill", kGnwDrillLabels, "Switch between Bucket Brake Survival and Judge Parity"},
            {0, 3, kGnwLaunchHeavy, 0, "Launch Power", kGnwLaunchLabels, "Horizontal knockback strength toward the blastzone"},
            {1, 3, kGnwFillEmpty, 0, "Bucket Fill", kGnwFillLabels, "Bucket fill level (3/3 locks out airborne Bucket Brake)"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side blastzone Game & Watch gets launched toward"},
            {3, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Re-launch cleanly after braking or KO"}
        };
        static const CharRowSpec kRowsGnwJudge[] = {
            {7, 1, 1, 1, "Drill", kGnwDrillLabels, "Switch between Bucket Brake Survival and Judge Parity"},
            {0, 3, kGnwJudgeModeParityRead, 0, "Goal", kGnwJudgeModeLabels, "Practice all rolls, high confirms, #9 hunting, or parity reads"},
            {1, 3, kGnwBiasParityMix, 0, "Next Roll", kGnwJudgeBiasLabels, "Bias the hidden NEXT Judge roll or mix 1-dot and 2-dot odds"},
            {2, 2, kCharSideRight, 0, "Side", kSideLabels, "Which side Game & Watch faces the CPU on reset"},
            {3, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Re-roll hidden Judge state and reset after each swing"}
        };
        static const CharRowSpec kRowsMario[] = {
            {0, 2, kMarioDepthMid, 0, "Spawn Depth", kMarioDepthLabels, "How deep beside a vertical stage wall Mario spawns"},
            {1, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether Mario keeps a double jump at rep start"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side wall Mario spawns beside"},
            {3, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp back beside the wall after recovering or SD"}
        };
        static const CharRowSpec kRowsKnux[] = {
            {0, 2, kKnuxSpawnGlideWall, 0, "Start Position", kKnuxSpawnLabels, "Start far to Glide into Wall Climb or deep beside the wall"},
            {1, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether Knuckles keeps a double jump at rep start"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side wall Knuckles spawns beside"},
            {3, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp back offstage after recovering or stamina drop"}
        };
        static const CharRowSpec kRowsIcBelay[] = {
            {7, 1, 1, 1, "Drill", kIcDrillLabels, "Switch between Ice Climbers Handoff Loop and Belay Recovery"},
            {0, 3, kBelaySplitEdge, 0, "Nana Split", kBelaySplitLabels, "Nana separation distance relative to Belay link range"},
            {1, 2, kCharDjNo, 0, "Double Jump", kDjLabels, "Whether Popo keeps a double jump at rep start"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side offstage Popo and Nana spawn on"},
            {3, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp Popo and Nana back to a fresh Belay split"}
        };
        static const CharRowSpec kRowsLucasMagnet[] = {
            {7, 1, 1, 1, "Drill", kLucasDrillLabels, "Switch between Lucas PKT2 Recovery and Magnet Juggling"},
            {0, 2, kLucasGoalMagAerial, 0, "Goal", kLucasGoalLabels, "Grade Magnet Jump-Cancel, Magnet into aerial, or multi-Magnet chains"},
            {1, 3, kLucasPct30, 0, "CPU %", kLucasPctLabels, "CPU starting percent at the start of each juggle rep"},
            {2, 2, kLucasDiRandom, 0, "CPU DI", kLucasDiLabels, "How the CPU DIs out of your PSI Magnet pop-up"},
            {3, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side Lucas faces at the start of each rep"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Reset positions cleanly after each Magnet juggle"}
        };
        static const char* const kPikaSetupLabels[4] = {"Platform QAC", "Stage Cross-Up", "2-Zip Ledge", "Random"};
        static const char* const kPikaGoalLabels[3] = {"Any Cancel", "QAC -> Aerial", "QAC -> Wavedash"};
        static const CharRowSpec kRowsPikaQac[] = {
            {0, 3, kPikaSetupPlatform, 0, "Setup", kPikaSetupLabels, "Platform surface-kiss QAC, cross-up floor QAC, or offstage 2-zip ledge"},
            {1, 2, kPikaGoalAny, 0, "Goal", kPikaGoalLabels, "Require any QAC follow-up, an aerial cancel, or a wavedash cancel"},
            {2, 2, kCharSideRandom, 0, "Side", kSideLabels, "Which side of the stage Pikachu spawns on"},
            {3, 2, kCharDjYes, 0, "Double Jump", kDjLabels, "Whether Pikachu keeps a double jump in 2-Zip Ledge"},
            {4, 1, 1, 0, "Auto-Reset", kAutoResetLabels, "Warp Pikachu back to a fresh Quick Attack target after each rep"}
        };

#define TM_CD_SPEC(tab, title, sh, sum, cue, arr) \
    {tab, title, sh, sum, cue, arr, static_cast<u8>(sizeof(arr) / sizeof(arr[0]))}
        static const CharDrillSpec kCharDrillSpecs[kCharDrillCount] = {
            {"Char Drill", "Character Training", "Ready", "Character-specific drills driven by your active fighter", "D-Pad Left: Reset Rep", NULL, 0u},
            TM_CD_SPEC("Snake C4", "Snake C4 Recovery", "Snake C4", "Offstage C4 and grenade self-hit Cypher refreshes", "Drop C4 / Detonate -> Up-B", kRowsSnakeC4),
            TM_CD_SPEC("Pikmin", "Pikmin Lab", "Pikmin", "Adapt combos on a freshly shuffled Pikmin lineup each rep", "Read lineup -> Extend combo", kRowsOlimar),
            TM_CD_SPEC("Wolf Flash", "Wolf Flash", "Wolf Flash", "Angle and shorten Wolf Flash onto randomized targets", "Side-B + Stick Up/Down -> B Shorten", kRowsWolf),
            TM_CD_SPEC("Lucario ASC", "Aura Sphere Lab", "Lucario ASC", "Grade 1-frame Aura Sphere Cancel timing on hit or shield", "Hit -> Tap B -> Hold Shield (1f Cancel)", kRowsLucario),
            TM_CD_SPEC("Misfire", "Misfire Store", "Misfire", "React to Luigi's green prime flash and shield-store misfire", "Hold Side-B -> Shield on green flash", kRowsLuigi),
            TM_CD_SPEC("Handoffs", "Handoff Loop", "Handoffs", "Loop Popo and Nana handoffs across the stage edge zone", "Grab -> Throw -> Regrab with partner", kRowsIcHandoff),
            TM_CD_SPEC("Bomb", "Bomb Recovery", "Bomb Jump", "Self-hit bomb Up-B refreshes and AGT chains from offstage", "Z-Drop / AGT Bomb -> Self-Hit -> Up-B", kRowsBomb),
            TM_CD_SPEC("PKT2", "PKT2 Recovery", "PKT2", "Aim PKT2 ledge sweetspots and steep low recovery angles", "Up-B -> Loop thunder into yourself", kRowsPkt2),
            TM_CD_SPEC("DJ Armor", "DJ Armor Counter", "DJ Armor", "Tank hits with Yoshi double-jump armor and DJC counter", "Time Double Jump -> DJC Aerial counter", kRowsYoshi),
            TM_CD_SPEC("Shorten", "Side-B Shorten", "Shorten", "Hit target Side-B shorten lengths on cue", "Side-B -> Tap B on flash for target length", kRowsSpacie),
            TM_CD_SPEC("Tether", "Tether Survival", "Tether", "Recover through tether ledge-hog pops and mixups", "Tether ledge -> Survive hog pop or sweetspot", kRowsTether),
            TM_CD_SPEC("Armor", "Heavy Armor", "Heavy Armor", "Tank incoming swings with Bowser heavy armor and punish", "Time Smash / Nair / Down-B armor -> Punish", kRowsBowser),
            TM_CD_SPEC("Reflect", "Volley Reflect", "Reflect", "Reflect projectiles cleanly with Dead Man's Volley frames 3-20", "Neutral-B (or Air Float -> B) to reflect", kRowsGanon),
            TM_CD_SPEC("Bucket", "Bucket Brake", "Bucket", "Stall fall speed and cut air drift with airborne Bucket Brake", "Down-B out of hitstun to brake horizontal drift", kRowsGnwBucket),
            TM_CD_SPEC("Judge", "Judge Parity", "Judge", "Read frame-16 Judge parity dots and react to rolls", "Side-B -> Read 1-dot Odd / 2-dot Even cue", kRowsGnwJudge),
            TM_CD_SPEC("Wall Jump", "Up-B Wall Jump", "Wall Jump", "Time Mario Up-B wall jumps strictly inside frames 16-20", "Up-B beside wall -> Flick away on frames 16-20", kRowsMario),
            TM_CD_SPEC("Wall Climb", "Wall Climb", "Wall Climb", "Chain Glide into Wall Climb and manage wall stamina", "Side-B Glide into wall -> Climb -> Wall Jump", kRowsKnux),
            TM_CD_SPEC("Belay", "Belay Recovery", "Belay", "Drift close to Nana before frame 4 to link Belay", "Drift toward Nana -> Up-B in link range", kRowsIcBelay),
            TM_CD_SPEC("Magnet", "Magnet Juggling", "Magnet", "Jump-Cancel PSI Magnet into DJC aerials and juggle chains", "Down-B hit -> Jump-Cancel -> DJC Aerial", kRowsLucasMagnet),
            TM_CD_SPEC("Quick Attack", "Quick Attack Target", "QAC", "Land 1-zip surface-kiss QAC cancels and 2-zip ledge angles", "Up-B into surface -> Cancel on f1-7", kRowsPikaQac)
        };
#undef TM_CD_SPEC

        static const char* charFighterName(int ftKind)
        {
            switch (ftKind)
            {
            case kCdFtMario:      return "Mario";
            case kCdFtLink:       return "Link";
            case kCdFtYoshi:      return "Yoshi";
            case kCdFtFox:        return "Fox";
            case kCdFtPikachu:    return "Pikachu";
            case kCdFtLuigi:      return "Luigi";
            case kCdFtNess:       return "Ness";
            case kCdFtBowser:     return "Bowser";
            case kCdFtPopo:
            case kCdFtNana:       return "Ice Climbers";
            case kCdFtGnw:        return "Mr. Game & Watch";
            case kCdFtFalco:      return "Falco";
            case kCdFtGanondorf:  return "Ganondorf";
            case kCdFtZss:        return "Zero Suit Samus";
            case kCdFtOlimar:     return "Olimar";
            case kCdFtLucas:      return "Lucas";
            case kCdFtIvysaur:    return "Ivysaur";
            case kCdFtLucario:    return "Lucario";
            case kCdFtToonLink:   return "Toon Link";
            case kCdFtWolf:       return "Wolf";
            case kCdFtSnake:      return "Snake";
            case kCdFtGigaBowser: return "Giga Bowser";
            case kCdFtKnuckles:   return "Knuckles";
            default:              return "Character Training";
            }
        }

        static const CharDrillSpec& specForDrill(u8 drillId)
        {
            return drillId < kCharDrillCount ? kCharDrillSpecs[drillId] : kCharDrillSpecs[0];
        }

        static void loadDefaultScratchForDrill(u8 drillId)
        {
            u8* sc = charScratch();
            memset(sc, 0, 8u);
            const CharDrillSpec& sp = specForDrill(drillId);
            for (u8 i = 0u; i < sp.rowCount; i++)
            {
                if (sp.rows[i].idx < 8u)
                {
                    sc[sp.rows[i].idx] = static_cast<u8>(sp.rows[i].defVal);
                }
            }
        }

        static bool charTrainingCastFilter(int side, u8 gmKind)
        {
            if (side != 0)
            {
                return true; // CPU opponent stays unrestricted
            }
            switch (gmKind)
            {
            case 0x00: // Mario
            case 0x02: // Link
            case 0x04: // Zero Suit Samus
            case 0x05: // Yoshi
            case 0x07: // Fox
            case 0x08: // Pikachu
            case 0x09: // Luigi
            case 0x0B: // Ness
            case 0x0C: // Bowser
            case 0x10: // Ice Climbers
            case 0x14: // Mr. Game & Watch
            case 0x15: // Falco
            case 0x16: // Ganondorf
            case 0x1A: // Olimar
            case 0x1B: // Lucas
            case 0x22: // Ivysaur
            case 0x24: // Lucario
            case 0x28: // Toon Link
            case 0x29: // Wolf
            case 0x2A: // Snake
            case 0x2C: // Giga Bowser
            case 0x35: // Knuckles
                return true;
            default:
                return false;
            }
        }

        static void sanitizeDrillCpuAndMech(u8 drillId)
        {
            // Keep runtime CPU / fighter-mechanics overrides cleanly scoped to the
            // active fighter drill (curatedIsolation restores Home Lab on detach).
            // Preserve Layer-1 cpu.options.techTrackerOsd (mirrors curated_isolation_core.h).
            cpu::CpuOptions& co = main::settings().cpu.options;
            u8 savedTechOsd = co.techTrackerOsd;
            memset(&co, 0, sizeof(co));
            co.techTrackerOsd = savedTechOsd;
            for (int i = 0; i < 4; i++)
            {
                co.techChance[i] = 25;
                co.getupChance[i] = 25;
            }
            if (!isSoloDrill(drillId) && drillId != kCharDrillNone)
            {
                co.control = cpu::kControlLab;
                co.behavior = cpu::kBehaviorStand;
                co.recovery = cpu::kRecoveryOff;
            }
        }

        static CharDrillPanelB* activePanelB(CharTrainingNet& net);
#ifdef __MWERKS__
        static void cleanupTrackedBomb(CharTrainingNet& net);
        static void removeFighterArticleAll(const soModuleEnumeration* m, s32 articleId);

        static void cleanupDrillArticles(const CharTrainingNet& net)
        {
            if (net.drillId != kCharDrillSnakeC4 && net.drillId != kCharDrillPkt2Recovery)
            {
                return;
            }
            game::FighterRef refs[game::kMaxFighters];
            const int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            if (findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu) && haveHmn)
            {
                const s32 artId = (net.drillId == kCharDrillSnakeC4) ? kSnakeC4ArticleId : kPktArticleId;
                removeFighterArticleAll(game::fighterModules(hmnRef.fighter), artId);
            }
        }
#endif

        static void resetActiveEngine(CharTrainingNet& net, bool preservePanel)
        {
            u32 seed = game::frameCounter() ^ 0x544D4331u;
            if (seed == 0u) seed = 0x544D4331u;
            net.cpuHoldShield = 0u;
            net.cpuIcMashMode = 0u;
            net.nanaRepairPending = 0u;
            net.hasPrevProjX = 0u;
            net.prevProjX = 0.0f;
            net.readyFrames = 0u;
            net.readyTotalFrames = 0u;
            net.readyAirborne = 0u;
            net.readyHasLaunch = 0u;
            net.readyPinNana = 0u;
            net.readySkipSettle = 0u;
            net.resumeFromPause = 0u;
            net.warnKind = kCharWarnNone;
            memset(&net.activeCpuCmd, 0, sizeof(net.activeCpuCmd));
            sanitizeDrillCpuAndMech(net.drillId);
#ifdef __MWERKS__
            cleanupTrackedBomb(net);
            cleanupDrillArticles(net);
#endif

            CharDrillPanelB saved;
            bool hadSaved = false;
            if (preservePanel)
            {
                const CharDrillPanelB* curPb = activePanelB(net);
                if (curPb != NULL)
                {
                    saved = *curPb;
                    hadSaved = true;
                }
            }

            memset(&net.u, 0, sizeof(net.u));
            switch (net.drillId)
            {
            case kCharDrillSnakeC4:
                snakeRecoveryResetAll(net.u.snake.st.core);
                net.u.snake.st.phase = kRepIdle;
                net.u.snake.st.rng = seed ^ 0x534E4B31u;
                break;
            case kCharDrillOlimarPikmin:
                net.u.olimar.phase = kRepIdle;
                net.u.olimar.rng = seed ^ 0x4F4C4931u;
                break;
            case kCharDrillWolfFlash:
                wolfFlashResetSlot(net.u.wolf.st.slot);
                net.u.wolf.st.phase = kRepIdle;
                net.u.wolf.st.rng = seed ^ 0x574C4631u;
                break;
            case kCharDrillLucarioAsc:
                ascReset(net.u.lucario.st.core);
                net.u.lucario.st.phase = kRepIdle;
                net.u.lucario.st.rng = seed ^ 0x4C554331u;
                break;
            case kCharDrillLuigiMisfire:
                luigiMisfireReset(net.u.luigi.st, seed ^ 0x4C554947u);
                break;
            case kCharDrillIcHandoff:
                icHandoffReset(net.u.ic.st, seed ^ 0x4943484Fu);
                break;
            case kCharDrillBombRecovery:
                bombRecoveryReset(net.u.bomb.st, seed ^ 0x424F4D42u);
                break;
            case kCharDrillPkt2Recovery:
                pkt2Reset(net.u.pkt.st, seed ^ 0x504B5432u);
                break;
            case kCharDrillYoshiArmor:
                yoshiArmorReset(net.u.yoshi.st, seed ^ 0x594F5348u);
                break;
            case kCharDrillSpacieShorten:
                spacieShortenReset(net.u.spacie.st, seed ^ 0x53504143u);
                break;
            case kCharDrillTetherSurvival:
                tetherSurvivalReset(net.u.tether.st, seed ^ 0x54455448u);
                break;
            case kCharDrillBowserArmor:
                bowserArmorReset(net.u.bowser.st, seed ^ 0x424F5753u);
                break;
            case kCharDrillGanonReflect:
                ganonReflectReset(net.u.ganon.st, seed ^ 0x47414E4Fu);
                break;
            case kCharDrillGnwBucketBrake:
                gnwBucketReset(net.u.gnwBucket.st, seed ^ 0x474E5742u);
                break;
            case kCharDrillGnwJudge:
                gnwJudgeReset(net.u.gnwJudge.st, seed ^ 0x474E574Au);
                break;
            case kCharDrillMarioWallJump:
                marioWallJumpReset(net.u.mario.st, seed ^ 0x4D415257u);
                break;
            case kCharDrillKnucklesClimb:
                knucklesClimbReset(net.u.knux.st, seed ^ 0x4B4E5558u);
                break;
            case kCharDrillIcBelay:
                icBelayReset(net.u.icBelay.st, seed ^ 0x49434245u);
                break;
            case kCharDrillLucasMagnet:
                lucasMagnetReset(net.u.lucasMag.st, seed ^ 0x4C55434Du);
                break;
            case kCharDrillPikaQac:
                pikaQacReset(net.u.pika.st, seed ^ 0x50494B41u);
                break;
            default:
                break;
            }
            if (hadSaved)
            {
                CharDrillPanelB* dstPb = activePanelB(net);
                if (dstPb != NULL)
                {
                    *dstPb = saved;
                }
            }
        }

        static void onKnobChanged()
        {
            if (s_net != NULL && s_net->active != 0u)
            {
                s_net->manualResetPending = 1u;
            }
        }

        static void onDrillVariantChanged();

        static void onMenuRestartRun()
        {
            if (s_net != NULL && s_net->active != 0u)
            {
                s_net->manualResetPending = 1u;
            }
        }

        static void onMenuResetSettings()
        {
            if (s_net == NULL || s_net->active == 0u)
            {
                return;
            }
            ui::resetDrillOsdSlot(main::settings(), drills::kDrillCharTraining, 0u);
            loadDefaultScratchForDrill(s_net->drillId);
            resetActiveEngine(*s_net, false);
            s_net->didFirstWarp = 0u;
            s_net->manualResetPending = 1u;
            storage::notice(storage::kNoticeOk, "Drill settings reset");
        }

        static void openDrillPicker(CharTrainingNet& net, bool fromPause)
        {
            if (net.lastHmnFtKind < 0 || charDrillCountForFighter(net.lastHmnFtKind) == 0u)
            {
                return;
            }
            net.pickerOpen = 1u;
            net.pickerFromPause = fromPause ? 1u : 0u;
            net.pickerCursor = net.drillVariant < charDrillCountForFighter(net.lastHmnFtKind) ? net.drillVariant : 0u;
            net.pickerWaitNeutral = 1u;
            net.pickerHoldDir = 0;
            net.pickerHoldTicks = 0u;
            ui::style::modalAnimOpen(net.pickerAnim);
        }

        static void onMenuOpenPicker()
        {
            if (s_net == NULL || s_net->active == 0u)
            {
                return;
            }
            lab::closeMenu();
            openDrillPicker(*s_net, true);
        }

        static void setChoiceOpt(ui::Option* out, u8& n, u8 maxOpts, u8 idx, const char* name, s8 defVal, s16 maxVal,
                                 const char* const* labels, void (*onChg)() = onKnobChanged)
        {
            if (n >= maxOpts)
            {
                return;
            }
            ui::Option& o = out[n++];
            memset(&o, 0, sizeof(o));
            o.kind = ui::kKindChoice;
            o.flags = ui::kFlagScratch;
            o.offset = static_cast<u16>(ui::kCharTrainScratchOffset + idx);
            o.min = 0;
            o.def = defVal;
            o.max = maxVal;
            o.name = name;
            o.data = labels;
            o.onChange = onChg;
        }

        static void setActionOpt(ui::Option* out, u8& n, u8 maxOpts, const char* name, void (*onPress)())
        {
            if (n >= maxOpts)
            {
                return;
            }
            ui::Option& o = out[n++];
            memset(&o, 0, sizeof(o));
            o.kind = ui::kKindFunc;
            o.name = name;
            o.onChange = onPress;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static u8 populateCharMenu(ui::Option* out, u8 maxOpts, const char** outTab, const char** outTitle)
        {
            u8 d = (s_net != NULL) ? s_net->drillId : static_cast<u8>(kCharDrillNone);
            int fk = (s_net != NULL) ? s_net->lastHmnFtKind : -1;
            const CharDrillSpec& sp = specForDrill(d);
            u8 n = 0u;
            if (d == kCharDrillPkt2Recovery && fk == kCdFtLucas)
            {
                setChoiceOpt(out, n, maxOpts, 7u, "Drill", 0, 1, kLucasDrillLabels, onDrillVariantChanged);
            }
            for (u8 i = 0u; i < sp.rowCount; i++)
            {
                const CharRowSpec& r = sp.rows[i];
                setChoiceOpt(out, n, maxOpts, r.idx, r.name, r.defVal, r.maxVal, r.labels,
                             r.isVariant != 0u ? onDrillVariantChanged : onKnobChanged);
            }
            if (d != kCharDrillNone)
            {
                setActionOpt(out, n, maxOpts, "Switch Drill", onMenuOpenPicker);
            }
            if (outTab != NULL) *outTab = sp.tab;
            if (outTitle != NULL) *outTitle = sp.title;
            return n;
        }

        static const char* customCharDesc(u8 row)
        {
            u8 d = (s_net != NULL) ? s_net->drillId : static_cast<u8>(kCharDrillNone);
            int fk = (s_net != NULL) ? s_net->lastHmnFtKind : -1;
            const CharDrillSpec& sp = specForDrill(d);
            if (row == 0xFFu)
            {
                return sp.summary;
            }
            u8 idx = row;
            if (d == kCharDrillPkt2Recovery && fk == kCdFtLucas)
            {
                if (idx == 0u)
                {
                    return "Switch between Lucas PKT2 Recovery and Magnet Juggling";
                }
                idx--;
            }
            if (idx < sp.rowCount)
            {
                return sp.rows[idx].desc;
            }
            if (d != kCharDrillNone && idx == sp.rowCount)
            {
                return "Open the drill picker for this fighter";
            }
            return NULL;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        static bool customCharIsSolo()
        {
            return s_net != NULL && isSoloDrill(s_net->drillId);
        }

        static const CuratedModeCallbacks kCharMenuCb = {
            onMenuRestartRun,
            onMenuResetSettings,
            NULL,
            NULL,
            populateCharMenu,
            customCharDesc,
            customCharIsSolo
        };

        static void onDrillVariantChanged()
        {
            if (s_net == NULL || s_net->active == 0u || s_net->lastHmnFtKind < 0)
            {
                return;
            }
            u8 v = charScratch()[7] & 1u;
            CharDrillId next = charDrillForFighterVariant(s_net->lastHmnFtKind, v);
            if (next == kCharDrillNone || static_cast<u8>(next) == s_net->drillId)
            {
                return;
            }
            s_net->drillVariant = v;
            s_net->drillId = static_cast<u8>(next);
            loadDefaultScratchForDrill(s_net->drillId);
            charScratch()[7] = v;
            resetActiveEngine(*s_net, false);
            s_net->didFirstWarp = 0u;
            s_net->manualResetPending = 1u;
            curatedMenuInstall(kCurModeCharTraining, &kCharMenuCb);
            curatedMenuSyncDynamic();
        }

        static const game::Tracked* findTrackedByFighter(Fighter* f)
        {
            if (f == NULL)
            {
                return NULL;
            }
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && t->fighter == f)
                {
                    return t;
                }
            }
            return NULL;
        }

        static void copyTrackerEvents(const game::Tracked* tr, CharDrillStatusEvent* dst, u8& outCount)
        {
            outCount = 0u;
            if (tr == NULL)
            {
                return;
            }
            u8 n = tr->eventCount > kCharMaxEvents ? static_cast<u8>(kCharMaxEvents) : tr->eventCount;
            for (u8 i = 0u; i < n; i++)
            {
                dst[i].status = tr->events[i].status;
                dst[i].prev = tr->events[i].prev;
                dst[i].motionKind = tr->events[i].motionKind;
                dst[i].airborne = tr->events[i].airborne;
                dst[i].pad = 0u;
            }
            outCount = n;
        }

        static void latchWarpButtonSuppress(CharTrainingNet& net, u32 reqMask)
        {
            if (reqMask == 0u)
            {
                return;
            }
            // Suppress held face/trigger action bits on the human controller until
            // released so an input from the previous rep never leaks onto frame 1.
            for (int p = 0; p < kPorts; p++)
            {
                if ((net.prevConn & static_cast<u8>(1u << p)) != 0u)
                {
                    u32 held = net.prevHeld[p];
                    u32 keep = game::kPadStart | game::kPadDLeft | game::kPadDRight | game::kPadDUp | game::kPadDDown;
                    net.suppressMask[p] |= (held & ~keep);
                }
            }
        }

        static void finishDrillWarp(CharTrainingNet& net, u32 reqMask)
        {
            latchWarpButtonSuppress(net, reqMask);
            net.warpCount++;
        }

        static s32 workGetInt(const soModuleEnumeration* m, s32 id)
        {
            return (m != NULL && game::isRam(m->m_workManageModule)) ? m->m_workManageModule->getInt(id) : 0;
        }

        static float workGetFloat(const soModuleEnumeration* m, s32 id)
        {
            return (m != NULL && game::isRam(m->m_workManageModule)) ? m->m_workManageModule->getFloat(id) : 0.0f;
        }

        static u8 workIsFlag(const soModuleEnumeration* m, s32 id)
        {
            return (m != NULL && game::isRam(m->m_workManageModule) && m->m_workManageModule->isFlag(id)) ? 1u : 0u;
        }

        static void workSetInt(const soModuleEnumeration* m, s32 val, s32 id)
        {
            if (m != NULL && game::isRam(m->m_workManageModule)) m->m_workManageModule->setInt(val, id);
        }

        static void workSetFloat(const soModuleEnumeration* m, float val, s32 id)
        {
            if (m != NULL && game::isRam(m->m_workManageModule)) m->m_workManageModule->setFloat(val, id);
        }

        static void workSetFlag(const soModuleEnumeration* m, bool on, s32 id)
        {
            if (m != NULL && game::isRam(m->m_workManageModule))
            {
                if (on) m->m_workManageModule->onFlag(id);
                else m->m_workManageModule->offFlag(id);
            }
        }

        static void keepCpuOnLedge(const soModuleEnumeration* cm)
        {
            if (cm == NULL || !game::isRam(cm->m_workManageModule)) return;
            if (cm->m_workManageModule->getInt(kRaCliffFallTimer) < 120)
            {
                cm->m_workManageModule->setInt(180, kRaCliffFallTimer);
            }
            cm->m_workManageModule->offFlag(kRaCliffAutoFallBit);
        }

        static u32 readControllerButtons(const soModuleEnumeration* m)
        {
            if (m == NULL || !game::isRam(m->m_controllerModule))
            {
                return 0u;
            }
            return m->m_controllerModule->getButton().m_mask;
        }

        static u32 readControllerTrigger(const soModuleEnumeration* m)
        {
            if (m == NULL || !game::isRam(m->m_controllerModule))
            {
                return 0u;
            }
            return m->m_controllerModule->getTrigger().m_mask;
        }

        static s16 readMotionKind(const soModuleEnumeration* m)
        {
            if (m == NULL || !game::isRam(m->m_motionModule))
            {
                return 0;
            }
            return static_cast<s16>(m->m_motionModule->getKind());
        }

        static float readMotionFrame(const soModuleEnumeration* m)
        {
            if (m == NULL || !game::isRam(m->m_motionModule))
            {
                return 0.0f;
            }
            float f = m->m_motionModule->getFrame();
            return math::isFinitef(f) ? f : 0.0f;
        }

        static void setCpuCmd(CharTrainingNet& net, u8 active, u32 buttons, float sx, float sy)
        {
            net.activeCpuCmd.active = active;
            net.activeCpuCmd.buttons = buttons;
            net.activeCpuCmd.stickX = sx;
            net.activeCpuCmd.stickY = sy;
        }

        static void readSumSpeed(const soModuleEnumeration* m, float& outVx, float& outVy)
        {
            outVx = 0.0f;
            outVy = 0.0f;
            if (m == NULL || !game::isRam(m->m_kineticModule))
            {
                return;
            }
            Vec2f spd = m->m_kineticModule->getSumSpeed(
                soKineticEnergy::AttributeFlag(soKineticEnergy::ATTRIBUTE_MASK_ALL));
            if (math::isFinitef(spd.m_x)) outVx = spd.m_x;
            if (math::isFinitef(spd.m_y)) outVy = spd.m_y;
        }

        // Reads a specific Brawl kinetic energy slot (id 2 = Control, id 3 = Stop/PKT2).
        // Returns the slot's exact finite velocity (even when <= 0.20 u/f) so damage or
        // drift energies never contaminate low-speed Bucket Brake or frame-1 PKT2 reads.
        static void readKineticSlotSpeed(const soModuleEnumeration* m, int slotId, float& outVx, float& outVy)
        {
#ifdef __MWERKS__
            if (m != NULL && game::isRam(m->m_kineticModule) && m->m_kineticModule->isContain(slotId))
            {
                soKineticEnergy* e = m->m_kineticModule->getEnergy(slotId);
                u32 ea = reinterpret_cast<u32>(e);
                if (game::isRamSpan(ea + kEnergySpeedOff, 8u))
                {
                    const float* spd = reinterpret_cast<const float*>(ea + kEnergySpeedOff);
                    if (math::isFinitef(spd[0]) && math::isFinitef(spd[1]))
                    {
                        outVx = spd[0];
                        outVy = spd[1];
                        return;
                    }
                }
            }
#endif
            readSumSpeed(m, outVx, outVy);
        }

        static void readControlSpeed(const soModuleEnumeration* m, float& outVx, float& outVy)
        {
            readKineticSlotSpeed(m, 2, outVx, outVy);
        }

        static u32 activeAttempts(const CharTrainingNet& net)
        {
            switch (net.drillId)
            {
            case kCharDrillPkt2Recovery:    return net.u.pkt.st.attempts;
            case kCharDrillBombRecovery:    return net.u.bomb.st.attempts;
            case kCharDrillIcHandoff:       return net.u.ic.st.attempts;
            case kCharDrillYoshiArmor:      return net.u.yoshi.st.attempts;
            case kCharDrillLuigiMisfire:    return net.u.luigi.st.attempts;
            case kCharDrillSnakeC4:         return net.u.snake.st.attempts;
            case kCharDrillOlimarPikmin:    return net.u.olimar.attempts;
            case kCharDrillWolfFlash:       return net.u.wolf.st.attempts;
            case kCharDrillLucarioAsc:      return net.u.lucario.st.attempts;
            case kCharDrillSpacieShorten:   return net.u.spacie.st.attempts;
            case kCharDrillTetherSurvival:  return net.u.tether.st.attempts;
            case kCharDrillBowserArmor:     return net.u.bowser.st.attempts;
            case kCharDrillGanonReflect:    return net.u.ganon.st.attempts;
            case kCharDrillGnwBucketBrake:  return net.u.gnwBucket.st.attempts;
            case kCharDrillGnwJudge:        return net.u.gnwJudge.st.attempts;
            case kCharDrillMarioWallJump:   return net.u.mario.st.attempts;
            case kCharDrillKnucklesClimb:   return net.u.knux.st.attempts;
            case kCharDrillIcBelay:         return net.u.icBelay.st.attempts;
            case kCharDrillLucasMagnet:     return net.u.lucasMag.st.attempts;
            case kCharDrillPikaQac:         return net.u.pika.st.attempts;
            default:                        return 0u;
            }
        }

        static void startReadyBeat(CharTrainingNet& net, bool airborne, float x, float y, float lr,
                                   bool deferredLaunch = false, float lvx = 0.0f, float lvy = 0.0f,
                                   s16 lhitstun = 0)
        {
            const bool firstRep = (net.didFirstWarp == 0u);
            net.didFirstWarp = 1u;
            u8 dur = airborne ? (firstRep ? 28u : 16u) : (firstRep ? 20u : 12u);
            if (deferredLaunch)
            {
                dur = firstRep ? 24u : 14u;
            }
            net.readyFrames = dur;
            net.readyTotalFrames = dur;
            net.readyAirborne = airborne ? 1u : 0u;
            net.readyHasLaunch = deferredLaunch ? 1u : 0u;
            net.readyX = x;
            net.readyY = y;
            net.readyLr = lr;
            net.deferredLaunchVx = lvx;
            net.deferredLaunchVy = lvy;
            net.deferredLaunchHitstun = lhitstun;
        }

#ifdef __MWERKS__
        typedef s32 (*ListSizeFn)(const void*);
        typedef void** (*ListAtFn)(void*, s32);
        typedef int (*ArtGetIdFn)(void*);
        typedef bool (*ArtIsActiveFn)(void*);
        typedef void (*GenArtRemoveAllFn)(void*, s32, s32);

        static s32 listOpen(void* arr, ListAtFn& outAt)
        {
            if (!game::isRam(arr)) return 0;
            u32* vt = *reinterpret_cast<u32**>(arr);
            if (!game::isRamWord(vt, 0x14)) return 0;
            ListSizeFn szFn = reinterpret_cast<ListSizeFn>(vt[0x14 / 4]);
            outAt = reinterpret_cast<ListAtFn>(vt[0x0C / 4]);
            if (!game::isRam(reinterpret_cast<const void*>(szFn))
                || !game::isRam(reinterpret_cast<const void*>(outAt)))
            {
                return 0;
            }
            return szFn(arr);
        }

#pragma dont_inline on
        static bool readArticlePos(const soModuleEnumeration* m, int wantArtId, float& outX, float& outY)
        {
            if (m == NULL || !game::isRamWord(m->m_generateArticleManageModule, 0x2C))
            {
                return false;
            }
            void* arr = reinterpret_cast<void*>(game::wordAt(m->m_generateArticleManageModule, 0x2C));
            ListAtFn atFn = NULL;
            s32 count = listOpen(arr, atFn);
            if (count <= 0 || count > 16) return false;
            for (s32 i = 0; i < count; i++)
            {
                void** slot = atFn(arr, i);
                if (!game::isRam(slot) || !game::isRam(*slot)) continue;
                void* art = *slot;
                u32* artVt = *reinterpret_cast<u32**>(art);
                if (!game::isRamWord(artVt, 0x58)) continue;
                ArtGetIdFn idFn = reinterpret_cast<ArtGetIdFn>(artVt[0x20 / 4]);
                ArtIsActiveFn actFn = reinterpret_cast<ArtIsActiveFn>(artVt[0x58 / 4]);
                if (!game::isRam(reinterpret_cast<const void*>(idFn))
                    || !game::isRam(reinterpret_cast<const void*>(actFn))
                    || idFn(art) != wantArtId || !actFn(art))
                {
                    continue;
                }
                s32 topOff = static_cast<s32>(artVt[1]);
                if (topOff > 0 || topOff < -0x200) continue;
                StageObject* obj = reinterpret_cast<StageObject*>(reinterpret_cast<u8*>(art) + topOff);
                if (!game::isRam(obj) || !game::isRam(obj->m_moduleAccesser)) continue;
                const soModuleEnumeration* am = obj->m_moduleAccesser->m_enumerationStart;
                if (!game::isRam(am) || !game::isRam(am->m_postureModule)) continue;
                Vec3f pos = am->m_postureModule->getPos();
                if (math::isFinitef(pos.m_x) && math::isFinitef(pos.m_y))
                {
                    outX = pos.m_x;
                    outY = pos.m_y;
                    return true;
                }
            }
            return false;
        }

        static void removeFighterArticleAll(const soModuleEnumeration* m, s32 articleId)
        {
            if (m == NULL || !game::isRam(m->m_generateArticleManageModule))
            {
                return;
            }
            void* genArt = m->m_generateArticleManageModule;
            u32* vt = *reinterpret_cast<u32**>(genArt);
            if (!game::isRamWord(vt, 0x48))
            {
                return;
            }
            GenArtRemoveAllFn fn = reinterpret_cast<GenArtRemoveAllFn>(vt[0x48 / 4]);
            if (game::isRam(reinterpret_cast<const void*>(fn)))
            {
                fn(genArt, articleId, 0);
            }
        }

        static u8 readOlimarLineup(Fighter* fighter, const soModuleEnumeration* m, u8 outCol[4], u8 outMat[4])
        {
            if (!game::isRam(fighter) || !game::isRam(m) || !game::isRam(m->m_glowModule)) return 0u;
            u8* mgr = reinterpret_cast<u8*>(fighter) + kOliMgrOffset;
            if (reinterpret_cast<u8*>(m->m_glowModule) + kOliMgrFromGlowOffset != mgr || !game::isRam(mgr)) return 0u;
            u32 arrVptr = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 5u, addrs::rel::kSoraMeleeData,
                                                           kOliArrayListVptr);
            if (*reinterpret_cast<const u32*>(mgr) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOliMgrList1Offset) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOliMgrList2Offset) != arrVptr)
            {
                return 0u;
            }
            ListAtFn atFn = NULL;
            s32 n = listOpen(mgr, atFn);
            if (n > 4) n = 4;
            u8 out = 0u;
            for (s32 i = 0; i < n; i++)
            {
                void** slot = atFn(mgr, i);
                if (!game::isRam(slot) || !game::isRam(*slot)) continue;
                StageObject* obj = reinterpret_cast<StageObject*>(*slot);
                if (!game::isRam(obj) || !game::isRam(obj->m_moduleAccesser)) continue;
                const soModuleEnumeration* am = obj->m_moduleAccesser->m_enumerationStart;
                if (!game::isRam(am) || !game::isRam(am->m_workManageModule)) continue;
                s32 col = am->m_workManageModule->getInt(kOliVarPikminColor);
                s32 mat = am->m_workManageModule->getInt(kVarPikminMaturity);
                if (static_cast<u32>(col) < kOliColorCount)
                {
                    outCol[out] = static_cast<u8>(col);
                    outMat[out] = (mat >= 0 && mat <= 2) ? static_cast<u8>(mat) : 0u;
                    out++;
                }
            }
            return out;
        }

        static bool ejectHeldItemMatch(Fighter* f, BaseItem* target)
        {
            const soModuleEnumeration* fm = game::fighterModules(f);
            if (fm == NULL || !game::isRam(fm->m_itemManageModule))
            {
                return false;
            }
            soItemManageModule* im = fm->m_itemManageModule;
            u32 slot0 = 0u;
            if (!im->isHaveItem(slot0))
            {
                return false;
            }
            soItemInfo info;
            im->getHaveItemInfo(&info, slot0);
            if (info.m_item != target)
            {
                return false;
            }
            im->removeItem(slot0);
            return true;
        }

        static void cleanupTrackedBomb(CharTrainingNet& net)
        {
            if (net.spawnedBombId == kBombNoInstanceId)
            {
                return;
            }
            const s32 id = net.spawnedBombId;
            net.spawnedBombId = kBombNoInstanceId;
            itManager* mgr = itManager::getInstance();
            if (!game::isRam(mgr))
            {
                return;
            }
            BaseItem* item = mgr->getItemFromInstanceId(id);
            if (!game::isRam(item))
            {
                return;
            }
            game::FighterRef refs[game::kMaxFighters];
            const int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                if (ejectHeldItemMatch(refs[i].fighter, item) || ejectHeldItemMatch(refs[i].partner, item))
                {
                    return;
                }
            }
            mgr->removeItem(item);
        }

        // Verified P+ 3.2.1b ItemEx.asm 0x4B fighter-item archive lookup for Link Bomb (0x55)
        // and Toon Link Bomb (0x5B). NEVER spawns raw 0x55 var 0 (Double Cherry in P+ 3.2.1b).
        static bool spawnFighterBombInHand(const game::FighterRef& ref, const soModuleEnumeration* m, u8 bombKind,
                                           float x, float y, float lr)
        {
            if (s_net != NULL)
            {
                cleanupTrackedBomb(*s_net);
            }
            itManager* mgr = itManager::getInstance();
            soItemManageModule* im = (m != NULL && game::isRam(m->m_itemManageModule)) ? m->m_itemManageModule : NULL;
            if (!game::isRam(mgr) || im == NULL)
            {
                return false;
            }
            if (im->isHaveItem(0u))
            {
                u32 itemSlot = 0u;
                im->removeItem(itemSlot);
            }
            ftEntry* entry = extraEntry(ref.entryId);
            if (!game::isRam(entry) || entry->m_entryId != ref.entryId || entry->m_slotIndex < 0)
            {
                return false;
            }
            const u32 slotId = static_cast<u32>(entry->m_slotIndex);
            soArrayFixed<itArchive*>& list = mgr->m_itArchiveArrayList;
            u32 spawnVar = 0u;
            bool foundArc = false;
            for (s32 i = 0, n = list.size(); i < n; i++)
            {
                itArchive* arc = list.at(i);
                if (game::isRam(arc) && static_cast<u32>(arc->m_itKind) == 0x4Bu && arc->m_itVariation > 0xFFFFu
                    && (arc->m_itVariation >> 20) == slotId
                    && (arc->m_itVariation & 0xFFu) == static_cast<u32>(bombKind))
                {
                    spawnVar = arc->m_itVariation;
                    foundArc = true;
                    break;
                }
            }
            if (!foundArc || !mgr->isCompItemKindArchive(static_cast<itKind>(0x4B), spawnVar, false))
            {
                return false;
            }
            Vec3f pos(x, y, 0.0f);
            BaseItem* item = mgr->createItem(&pos, lr, static_cast<itKind>(0x4B), spawnVar);
            if (!game::isRam(item))
            {
                return false;
            }
            if (!im->haveItem(item, 0u, false, false))
            {
                mgr->removeItem(item);
                return false;
            }
            if (s_net != NULL)
            {
                s_net->spawnedBombId = item->m_instanceId;
                s_net->bombSpawns++;
            }
            return true;
        }

        // Freeze the tracked bomb fuse (LA-Basic[11] = 0x1000000B) during ready hover so
        // Link visibly holds his bomb from Frame 0 without losing fuse time while frozen.
        static void pinTrackedBombFuse(const CharTrainingNet& net)
        {
            if (net.spawnedBombId == kBombNoInstanceId)
            {
                return;
            }
            itManager* mgr = itManager::getInstance();
            if (!game::isRam(mgr))
            {
                return;
            }
            BaseItem* item = mgr->getItemFromInstanceId(net.spawnedBombId);
            if (!game::isRam(item) || !game::isRam(item->m_moduleAccesser))
            {
                return;
            }
            const soModuleEnumeration* m = item->m_moduleAccesser->m_enumerationStart;
            if (!game::isRam(m) || !game::isRam(m->m_workManageModule) || !game::isRam(m->m_statusModule))
            {
                return;
            }
            const s32 st = m->m_statusModule->getStatusKind();
            const s32 cur = m->m_workManageModule->getInt(0x1000000B);
            if (cur > 0 && cur < 300 && st != 0 && st != 6 && st != 7)
            {
                m->m_workManageModule->setInt(300, 0x1000000B);
            }
        }

        static Fighter* resolveIcPartner(const game::FighterRef& ref)
        {
            if (ref.partner != NULL && ref.partner != ref.fighter && game::fighterModules(ref.partner) != NULL)
            {
                return ref.partner;
            }
            ftEntry* entry = extraEntry(ref.entryId);
            if (game::isRam(entry) && entry->m_entryId == ref.entryId
                && static_cast<int>(entry->m_instances[1].m_kind) == kCdFtNana)
            {
                Fighter* sub = entry->m_instances[1].m_fighter;
                if (game::isRam(sub) && sub != ref.fighter && game::fighterModules(sub) != NULL)
                {
                    return sub;
                }
            }
            return NULL;
        }

        static bool reviveAndWarpNana(const game::FighterRef& ref, Fighter* nana, float x, float y, float lr)
        {
            if (!game::isRam(nana))
            {
                return false;
            }
            const soModuleEnumeration* pm = game::fighterModules(nana);
            int pSt = (pm != NULL && game::isRam(pm->m_statusModule)) ? game::fighterStatus(pm) : -1;
            if (pSt == game::kStatusDead)
            {
                return false; // Let Brawl's onDeadEnd finish KO cleanup into Standby first.
            }
            if (!nana->isActive())
            {
                nana->activate();
            }
            if (pSt == game::kStatusStandby || pSt < 0)
            {
                Vec3f pos(x, y, 0.0f);
                nana->start(&pos, lr, 0.0f, 1, false);
            }
            game::FighterRef pRef = ref;
            pRef.partner = nana;
            warpPartnerStanding(pRef, x, y, lr);
            return true;
        }

        static void readBowserArmor(const soModuleEnumeration* m, u8& outActive, u8& outMode, float& outTol)
        {
            outActive = 0u;
            outMode = 0u;
            outTol = 0.0f;
            if (m == NULL || !game::isRam(m->m_damageModule) || m->m_damageModule->isNull())
            {
                return;
            }
            soDamageModule* dm = m->m_damageModule;
            if (dm->isNoReactionModePerfect())
            {
                outActive = 1u;
                outMode = 1u;
                outTol = 999.0f;
                return;
            }
            const soDamageModuleImpl* impl = static_cast<const soDamageModuleImpl*>(dm);
            const u8* nr = reinterpret_cast<const u8*>(&impl->m_noReactionModule);
            if (!game::isRamSpan(reinterpret_cast<u32>(nr), static_cast<u32>(sizeof(soDamageNoReactionModule)))
                || nr[0x1C] != 0)
            {
                return;
            }
            const u32 superOn = game::wordAt(nr, 0x00);
            const u32 mode = game::wordAt(nr, 0x04);
            const float tol = *reinterpret_cast<const float*>(nr + 0x08);
            if (superOn != 0u)
            {
                outActive = 1u;
                outMode = 1u;
                outTol = 999.0f;
            }
            else if (mode != 0u)
            {
                outActive = 1u;
                outMode = static_cast<u8>(mode);
                outTol = math::isFinitef(tol) ? tol : 0.0f;
            }
        }

        static void applySyntheticLaunch(const game::FighterRef& ref, float vx, float vy, s16 hitstun)
        {
            const soModuleEnumeration* m = game::fighterModules(ref.fighter);
            if (m == NULL || !game::isRam(m->m_statusModule) || !game::isRam(m->m_workManageModule)
                || !game::isRam(ref.fighter->m_moduleAccesser))
            {
                return;
            }
            if (game::isRam(m->m_damageModule) && !m->m_damageModule->isNull())
            {
                soDamageLog* log = m->m_damageModule->getDamageLog();
                if (game::isRamSpan(reinterpret_cast<u32>(log), static_cast<u32>(sizeof(*log))))
                {
                    memset(log, 0, sizeof(*log));
                    log->m_height = 1;
                    log->m_isDamageAir = true;
                    // Keep m_reaction * 0.4 == hitstun so initStatus matches m_frame cleanly.
                    log->m_reaction = i2f(hitstun) * 2.5f;
                    log->m_level = soDamage::Level_Fly;
                    log->m_speed.m_x = vx;
                    log->m_speed.m_y = vy;
                    log->m_angle = 36.0f;
                    log->m_lr = vx >= 0.0f ? -1.0f : 1.0f;
                    log->m_frame = i2f(hitstun);
                    log->m_hitStopFrame = 0u;
                }
            }
            m->m_workManageModule->setInt(hitstun, kVarHitstun);
            m->m_statusModule->changeStatusForce(game::kStatusDamageFly, ref.fighter->m_moduleAccesser);
            // Re-stamp hitstun after changeStatusForce in case DamageFly::initStatus overwrote it.
            m->m_workManageModule->setInt(hitstun, kVarHitstun);
            if (game::isRamWord(m->m_kineticModule, kKineticDamageOff + 4u)
                && game::wordAt(m->m_kineticModule, kKineticDamageOff + 4u) == 4u)
            {
                u32 energy = game::wordAt(m->m_kineticModule, kKineticDamageOff);
                if (game::isRamSpan(energy + kEnergySpeedOff, 8u))
                {
                    float* spd = reinterpret_cast<float*>(energy + kEnergySpeedOff);
                    spd[0] = vx;
                    spd[1] = vy;
                }
            }
            // Also seed Control (id2) horizontal velocity so P+ 3.2.1b airborne 0x119
            // Bucket Brake cleanly cuts id2 Control vx to 0.60x on exit from hitstun.
            if (game::isRam(m->m_kineticModule) && m->m_kineticModule->isContain(2))
            {
                soKineticEnergy* ctrl = m->m_kineticModule->getEnergy(2);
                u32 ca = reinterpret_cast<u32>(ctrl);
                if (game::isRamSpan(ca + kEnergySpeedOff, 8u))
                {
                    float* cspd = reinterpret_cast<float*>(ca + kEnergySpeedOff);
                    cspd[0] = math::clampf(vx * 0.50f, -1.6f, 1.6f);
                    cspd[1] = 0.0f;
                }
            }
        }

        static void warpCpuToLedge(const game::FighterRef& ref, const StageGeometry& geom, u8 side)
        {
            const LedgeInfo& ledge = (side == 0u) ? geom.leftLedge : geom.rightLedge;
            const soModuleEnumeration* m = game::fighterModules(ref.fighter);
            CliffHangBox box = {-4.0f, 9.0f, 10.0f, 10.0f};
            if (m != NULL && game::isRam(m->m_groundModule) && !m->m_groundModule->isNull())
            {
                m->m_groundModule->selectCliffHangData(0, 0);
                grCollStatus* cs = m->m_groundModule->getCollStatus(0);
                if (game::isRamSpan(reinterpret_cast<u32>(cs) + kCollCliffBoxOffset, 16u))
                {
                    const float* f = reinterpret_cast<const float*>(reinterpret_cast<u32>(cs) + kCollCliffBoxOffset);
                    box.offsetX = f[0];
                    box.offsetY = f[1];
                    box.width = f[2];
                    box.height = f[3];
                }
            }
            float sx = ledge.x, sy = ledge.y;
            computeCliffSnapSpawn(ledge.x, ledge.y, ledge.dir, box, sx, sy);
            placeFalling(ref, sx, sy, 0.0f, ledge.dir, true, false);
            if (m != NULL)
            {
                if (game::isRam(m->m_workManageModule))
                {
                    m->m_workManageModule->offFlag(kVarDisableCliffCatch);
                    m->m_workManageModule->setInt(0, kVarLedgeGrabs);
                }
                if (game::isRam(m->m_groundModule) && !m->m_groundModule->isNull())
                {
                    m->m_groundModule->selectCliffHangData(0, 0);
                    m->m_groundModule->setCorrect(soGroundShapeImpl::Correct_Air, 0);
                    m->m_groundModule->setCliffCheck(soGroundShapeImpl::Cliff_Check_Always, 0);
                }
            }
        }

        struct GanonProjScanCtx {
            float hmnX;
            float hmnY;
            s32 hmnTaskId;
            s32 hmnTeamNo;
            s32 cpuTeamNo;
            bool found;
            bool ownedByHmn;
            float bestD2;
            float px;
            float py;
            float vx;
        };

        static void visitGanonWeapon(const soModuleEnumeration* m, int ownerSlot, void* user)
        {
            if (m == NULL || !game::isRam(m->m_postureModule))
            {
                return;
            }
            GanonProjScanCtx* ctx = static_cast<GanonProjScanCtx*>(user);
            Vec3f pos = m->m_postureModule->getPos();
            if (!math::isFinitef(pos.m_x) || !math::isFinitef(pos.m_y))
            {
                return;
            }
            float dx = pos.m_x - ctx->hmnX;
            float dy = pos.m_y - ctx->hmnY;
            float d2 = dx * dx + dy * dy;
            if (ctx->found && d2 >= ctx->bestD2)
            {
                return;
            }
            float vx = 0.0f;
            if (game::isRam(m->m_kineticModule))
            {
                Vec2f spd = m->m_kineticModule->getSumSpeed(
                    soKineticEnergy::AttributeFlag(soKineticEnergy::ATTRIBUTE_MASK_ALL));
                if (math::isFinitef(spd.m_x))
                {
                    vx = spd.m_x;
                }
            }
            // Weapon::reflectSettingTeam() updates m_teamModule (not m_founderTaskId), so
            // inspect m_teamModule directly to catch live team-flips on reflection.
            bool owned = (ownerSlot == 0);
            if (game::isRam(m->m_teamModule) && !m->m_teamModule->isNull())
            {
                s32 ownerId = m->m_teamModule->getTeamOwnerId();
                if (ctx->hmnTaskId >= 0 && ownerId == ctx->hmnTaskId)
                {
                    owned = true;
                }
                else
                {
                    soTeam* tmPtr = m->m_teamModule->getTeam();
                    if (game::isRam(tmPtr) && !tmPtr->isNull())
                    {
                        s32 tNo = tmPtr->getNo();
                        if (ctx->hmnTeamNo >= 0 && tNo == ctx->hmnTeamNo && tNo != ctx->cpuTeamNo)
                        {
                            owned = true;
                        }
                        else if (ctx->cpuTeamNo >= 0 && tNo == ctx->cpuTeamNo && tNo != ctx->hmnTeamNo)
                        {
                            owned = false;
                        }
                    }
                }
            }
            ctx->found = true;
            ctx->ownedByHmn = owned;
            ctx->bestD2 = d2;
            ctx->px = pos.m_x;
            ctx->py = pos.m_y;
            ctx->vx = vx;
        }

        static void readGanonProjectile(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                        const game::FighterRef& cpuRef, bool haveCpu, GanonReflectInput& in)
        {
            CollFighterSlot slots[2];
            memset(slots, 0, sizeof(slots));
            collFillFighterSlot(slots[0], hmnRef, true);
            if (haveCpu)
            {
                collFillFighterSlot(slots[1], cpuRef, true);
            }
            GanonProjScanCtx ctx;
            memset(&ctx, 0, sizeof(ctx));
            ctx.hmnX = net.hmnState.x;
            ctx.hmnY = net.hmnState.y;
            ctx.hmnTaskId = game::isRam(hmnRef.fighter) ? static_cast<s32>(hmnRef.fighter->m_taskId) : -1;
            ctx.hmnTeamNo = -1;
            ctx.cpuTeamNo = -1;
            const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
            if (hm != NULL && game::isRam(hm->m_teamModule) && !hm->m_teamModule->isNull())
            {
                soTeam* t = hm->m_teamModule->getTeam();
                if (game::isRam(t) && !t->isNull()) ctx.hmnTeamNo = t->getNo();
            }
            if (haveCpu)
            {
                const soModuleEnumeration* cm = game::fighterModules(cpuRef.fighter);
                if (cm != NULL && game::isRam(cm->m_teamModule) && !cm->m_teamModule->isNull())
                {
                    soTeam* t = cm->m_teamModule->getTeam();
                    if (game::isRam(t) && !t->isNull()) ctx.cpuTeamNo = t->getNo();
                }
            }
            collWalkCategoryTasks(gfTask::Category_Weapon, StageObject_Weapon, false, true, slots, 2,
                                  visitGanonWeapon, &ctx);
            if (!ctx.found)
            {
                collWalkCategoryTasks(gfTask::Category_Item, StageObject_Item, false, true, slots, 2,
                                      visitGanonWeapon, &ctx);
            }
            if (ctx.found)
            {
                in.projActive = 1u;
                in.projOwnedByHmn = ctx.ownedByHmn ? 1u : 0u;
                in.projX = ctx.px;
                in.projY = ctx.py;
                float vx = ctx.vx;
                if (math::absf(vx) < 0.01f && net.hasPrevProjX != 0u)
                {
                    vx = ctx.px - net.prevProjX;
                }
                in.projVx = vx;
                net.prevProjX = ctx.px;
                net.hasPrevProjX = 1u;
            }
            else
            {
                net.hasPrevProjX = 0u;
            }
        }
#pragma dont_inline reset
#endif

        // =========================================================================
        // Drill 1: Ness & Lucas PKT2 & Wall-Bonk Recovery (Solo)
        // =========================================================================
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static void stepPkt2Drill(CharTrainingNet& net, const game::FighterRef& hmnRef, const soModuleEnumeration* hm,
                                  const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            Pkt2Config cfg;
            cfg.spawnZone = sc[0];
            cfg.doubleJump = sc[1];
            cfg.side = sc[2];
            cfg.startPct = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            Pkt2Input& in = net.u.pkt.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            if (in.status == kPktStRocket)
            {
                // Verified FT_NESS.REL 0x11f5c / FT_LUCAS.REL 0x11588: energy[3] holds exact 0x11C launch velocity.
                readKineticSlotSpeed(hm, 3, in.vx, in.vy);
            }
            else
            {
                readSumSpeed(hm, in.vx, in.vy);
            }
#ifdef __MWERKS__
            float px = 0.0f, py = 0.0f;
            if (readArticlePos(hm, kPktArticleId, px, py))
            {
                in.hasPkt = 1u;
                in.pktX = px;
                in.pktY = py;
            }
#endif
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (pkt2Step(net.u.pkt.st, cfg, net.geom, in, net.u.pkt.act))
            {
                recordBestStreak(net.u.pkt.st.bestStreak);
            }
            if (net.u.pkt.act.requestWarp != 0u)
            {
                float pct = net.u.pkt.act.applyPercent != 0u ? net.u.pkt.act.targetPct : -1.0f;
                warpAirClean(hmnRef, net.u.pkt.act.warpX, net.u.pkt.act.warpY, pct, net.u.pkt.act.warpLr, true,
                             net.u.pkt.act.spendDoubleJump != 0u);
                startReadyBeat(net, true, net.u.pkt.act.warpX, net.u.pkt.act.warpY, net.u.pkt.act.warpLr);
                finishDrillWarp(net, net.u.pkt.act.requestSuppressMask);
            }
            playDrillAudio(net.u.pkt.act.sfxCue);
        }

        // =========================================================================
        // Drill 2: Link & Toon Link Bomb Self-Hit Recovery (Solo)
        // =========================================================================
        static void stepBombDrill(CharTrainingNet& net, const game::FighterRef& hmnRef, const soModuleEnumeration* hm,
                                  const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            BombRecoveryConfig cfg;
            cfg.depth = sc[0];
            cfg.side = sc[1];
            cfg.startPct = sc[2];
            cfg.doubleJump = sc[3];
            cfg.startWithBomb = sc[4];
            cfg.autoReset = sc[5];

            BombRecoveryInput& in = net.u.bomb.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.opponentDealtHit = (hmnTr != NULL && hmnTr->lastReceived.frame == frame && hmnTr->lastReceived.other >= 0)
                                      ? 1u
                                      : 0u;
            in.manualReset = net.manualResetPending;
            in.laBasic81 = workGetInt(hm, kBombVarAgtCount);
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            in.damage = net.hmnState.damage;
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (bombRecoveryStep(net.u.bomb.st, cfg, net.geom, in, net.u.bomb.act))
            {
                recordBestStreak(net.u.bomb.st.bestStreak);
            }
            if (net.u.bomb.act.requestWarp != 0u)
            {
                float pct = net.u.bomb.act.applyPercent != 0u ? net.u.bomb.act.targetPct : -1.0f;
                warpAirClean(hmnRef, net.u.bomb.act.warpX, net.u.bomb.act.warpY, pct, net.u.bomb.act.warpLr, true,
                             net.u.bomb.act.spendDoubleJump != 0u);
#ifdef __MWERKS__
                if (net.u.bomb.act.requestBombSpawn != 0u)
                {
                    spawnFighterBombInHand(hmnRef, hm, net.u.bomb.act.bombItemKind, net.u.bomb.act.warpX,
                                           net.u.bomb.act.warpY, net.u.bomb.act.warpLr);
                }
                else
                {
                    cleanupTrackedBomb(net);
                    if (hm != NULL && game::isRam(hm->m_itemManageModule) && hm->m_itemManageModule->isHaveItem(0u))
                    {
                        u32 itemSlot = 0u;
                        hm->m_itemManageModule->removeItem(itemSlot);
                    }
                }
#endif
                startReadyBeat(net, true, net.u.bomb.act.warpX, net.u.bomb.act.warpY, net.u.bomb.act.warpLr);
                finishDrillWarp(net, net.u.bomb.act.requestSuppressMask);
            }
            playDrillAudio(net.u.bomb.act.sfxCue);
        }

        // =========================================================================
        // Drill 3: Ice Climbers Handoff Zone Loop (2P)
        // =========================================================================
        static void stepIcHandoffDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                       const game::FighterRef& cpuRef, bool haveCpu, const game::Tracked* hmnTr,
                                       const game::Tracked* cpuTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            IcHandoffConfig cfg;
            cfg.stageZone = sc[0];
            cfg.cpuMashDi = sc[1];
            cfg.startPct = sc[2];
            cfg.side = sc[3];
            cfg.autoReset = sc[4];

            // Sync CPU Mash/DI (Layer-2 isolated).
            net.cpuIcMashMode = cfg.cpuMashDi;
            main::settings().cpu.options.tdi =
                (cfg.cpuMashDi == kIcMashLight)
                    ? cpu::kTdiSurvival
                    : ((cfg.cpuMashDi == kIcMashHeavy) ? cpu::kTdiRandom : cpu::kTdiNone);

            Fighter* nana = NULL;
#ifdef __MWERKS__
            nana = resolveIcPartner(hmnRef);
#else
            nana = hmnRef.partner;
#endif
            const game::Tracked* nanaTr = findTrackedByFighter(nana);
            const soModuleEnumeration* nm = (nana != NULL) ? game::fighterModules(nana) : NULL;

            IcHandoffInput& in = net.u.ic.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.popoStatus = static_cast<s16>(net.hmnState.status);
            in.popoHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.popoOutOfPlay = net.hmnOop;
            in.popoX = net.hmnState.x;
            in.popoY = net.hmnState.y;
            in.partnerMissingForever = (nana == NULL) ? 1u : 0u;
            copyTrackerEvents(hmnTr, in.popoEvents, in.popoEventCount);

            if (nana != NULL && nm != NULL)
            {
                in.hasPartner = 1u;
                in.nanaStatus = static_cast<s16>(game::fighterStatus(nm));
                in.nanaOutOfPlay = (in.nanaStatus == game::kStatusDead || in.nanaStatus == game::kStatusStandby
                                    || in.nanaStatus < 0)
                                       ? 1u
                                       : 0u;
                if (game::isRam(nm->m_postureModule))
                {
                    Vec3f np = nm->m_postureModule->getPos();
                    in.nanaX = np.m_x;
                    in.nanaY = np.m_y;
                }
                if (nanaTr != NULL)
                {
                    in.nanaHitstun = nanaTr->cur.hitstun;
                    copyTrackerEvents(nanaTr, in.nanaEvents, in.nanaEventCount);
                }
            }
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuActionable = (cpuTr != NULL && cpuTr->cur.actionable != 0u) ? 1u : 0u;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
            }
            in.manualReset = net.manualResetPending;

            if (icHandoffStep(net.u.ic.st, cfg, net.geom, in, net.u.ic.act))
            {
                recordBestStreak(net.u.ic.st.bestChain);
            }
            if (net.u.ic.act.requestNanaRepair != 0u)
            {
                net.nanaRepairPending = 1u;
            }
            if (net.u.ic.act.requestWarp != 0u)
            {
                game::FighterRef popoOnly = hmnRef;
                popoOnly.partner = NULL;
                warpGroundClean(popoOnly, net.u.ic.act.popoWarpX, net.u.ic.act.popoWarpY, 0.0f, net.u.ic.act.popoWarpLr);
#ifdef __MWERKS__
                if (nana != NULL)
                {
                    if (reviveAndWarpNana(hmnRef, nana, net.u.ic.act.nanaWarpX, net.u.ic.act.nanaWarpY, net.u.ic.act.nanaWarpLr))
                    {
                        net.nanaRepairPending = 0u;
                    }
                    else
                    {
                        net.nanaRepairPending = 1u;
                    }
                }
#endif
                if (haveCpu)
                {
                    float cpuPct = net.u.ic.act.applyCpuPercent != 0u ? net.u.ic.act.cpuTargetPct : 0.0f;
                    warpGroundClean(cpuRef, net.u.ic.act.cpuWarpX, net.u.ic.act.cpuWarpY, cpuPct, net.u.ic.act.cpuWarpLr);
                }
                finishDrillWarp(net, net.u.ic.act.requestSuppressMask);
            }
            else if (net.nanaRepairPending != 0u && nana != NULL && net.hmnAir == 0u && net.hmnOop == 0u)
            {
#ifdef __MWERKS__
                CharDrillStageBounds b;
                charDrillStageBounds(net.geom, b);
                float nx = math::clampf(net.hmnState.x - net.hmnLr * 6.0f, b.leftX + 4.0f, b.rightX - 4.0f);
                if (reviveAndWarpNana(hmnRef, nana, nx, net.hmnState.y, net.hmnLr))
                {
                    net.nanaRepairPending = 0u;
                }
#endif
            }
            playDrillAudio(net.u.ic.act.sfxCue);
        }

        // =========================================================================
        // Drill 4: Yoshi DJ Armor Counter (2P)
        // =========================================================================
        static void stepYoshiArmorDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                        const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                        const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            YoshiArmorConfig cfg;
            cfg.cpuAttack = sc[0];
            cfg.attackDelay = sc[1];
            cfg.yoshiPct = sc[2];
            cfg.position = sc[3];
            cfg.side = sc[4];
            cfg.autoReset = sc[5];

            YoshiArmorInput& in = net.u.yoshi.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnMotionKind = readMotionKind(hm);
            in.hmnHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.hmnAirborne = net.hmnAir;
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnHitDealt = (hmnTr != NULL && hmnTr->lastDealt.frame == frame && hmnTr->lastDealt.shield == 0u) ? 1u : 0u;
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.hmnDamage = net.hmnState.damage;
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuAirborne = net.cpuAir;
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
                in.cpuDamage = net.cpuState.damage;
            }
            in.manualReset = net.manualResetPending;

            if (yoshiArmorStep(net.u.yoshi.st, cfg, net.geom, in, net.u.yoshi.act))
            {
                recordBestStreak(net.u.yoshi.st.bestStreak);
            }
            setCpuCmd(net, net.u.yoshi.act.cpuCmd.active, net.u.yoshi.act.cpuCmd.buttons,
                      net.u.yoshi.act.cpuCmd.stickX, net.u.yoshi.act.cpuCmd.stickY);
            if (net.u.yoshi.act.requestWarp != 0u)
            {
                float pct = net.u.yoshi.act.applyHmnPercent != 0u ? net.u.yoshi.act.hmnTargetPct : -1.0f;
                if (net.u.yoshi.act.hmnWarpAirborne != 0u)
                {
                    warpAirClean(hmnRef, net.u.yoshi.act.hmnWarpX, net.u.yoshi.act.hmnWarpY, pct, net.u.yoshi.act.hmnWarpLr,
                                 true, false);
                    startReadyBeat(net, true, net.u.yoshi.act.hmnWarpX, net.u.yoshi.act.hmnWarpY,
                                   net.u.yoshi.act.hmnWarpLr);
                }
                else
                {
                    warpGroundClean(hmnRef, net.u.yoshi.act.hmnWarpX, net.u.yoshi.act.hmnWarpY, pct, net.u.yoshi.act.hmnWarpLr);
                    startReadyBeat(net, false, net.u.yoshi.act.hmnWarpX, net.u.yoshi.act.hmnWarpY,
                                   net.u.yoshi.act.hmnWarpLr);
                }
                if (haveCpu)
                {
                    warpGroundClean(cpuRef, net.u.yoshi.act.cpuWarpX, net.u.yoshi.act.cpuWarpY, 0.0f, net.u.yoshi.act.cpuWarpLr);
                }
                finishDrillWarp(net, net.u.yoshi.act.requestSuppressMask);
            }
            playDrillAudio(net.u.yoshi.act.sfxCue);
        }

        // =========================================================================
        // Drill 5: Luigi Misfire Store Reaction (Solo)
        // =========================================================================
        static void stepLuigiMisfireDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                          const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind,
                                          s32 frame)
        {
            const u8* sc = charScratch();
            LuigiMisfireConfig cfg;
            cfg.primeRate = sc[0];
            cfg.mode = sc[1];
            cfg.storePower = sc[2];
            cfg.position = sc[3];
            cfg.side = sc[4];
            cfg.autoReset = sc[5];

            LuigiMisfireInput& in = net.u.luigi.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.buttons = readControllerButtons(hm);
            in.triggerButtons = readControllerTrigger(hm);
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            in.laBasic91 = workGetInt(hm, kLuigiVarCount);
            in.laBasic92 = workGetInt(hm, kLuigiVarPower);
            in.laBit113 = workIsFlag(hm, kLuigiVarStored);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (luigiMisfireStep(net.u.luigi.st, cfg, net.geom, in, net.u.luigi.act))
            {
                recordBestStreak(net.u.luigi.st.bestStreak);
            }
            if (net.u.luigi.act.requestWarp != 0u)
            {
                if (net.u.luigi.act.warpAirborne != 0u)
                {
                    warpAirClean(hmnRef, net.u.luigi.act.warpX, net.u.luigi.act.warpY, 0.0f, net.u.luigi.act.warpLr, true, false);
                    startReadyBeat(net, true, net.u.luigi.act.warpX, net.u.luigi.act.warpY, net.u.luigi.act.warpLr);
                }
                else
                {
                    warpGroundClean(hmnRef, net.u.luigi.act.warpX, net.u.luigi.act.warpY, 0.0f, net.u.luigi.act.warpLr);
                }
                finishDrillWarp(net, net.u.luigi.act.requestSuppressMask);
            }
            if (net.u.luigi.act.writeWorkVars != 0u)
            {
                workSetInt(hm, net.u.luigi.act.setLaBasic91, kLuigiVarCount);
                workSetInt(hm, net.u.luigi.act.setLaBasic92, kLuigiVarPower);
                workSetFlag(hm, net.u.luigi.act.setLaBit113 != 0u, kLuigiVarStored);
                // P+ 3.2.1b Wait-reroll guard: keep Wait from overwriting LA-Basic[91].
                workSetInt(hm, 1, kVarLuigiWaitGuard);
            }
            playDrillAudio(net.u.luigi.act.sfxCue);
        }

        // =========================================================================
        // Drill 6: Snake C4 Recovery (Solo, backed by char_drill_snake_recovery_core.h)
        // =========================================================================
        static void formatSnakePanelB(SnakeDrillState& st)
        {
            char v0[kCharPanelValueBuf];
            char v1[kCharPanelValueBuf];
            char v2[kCharPanelValueBuf];
            u8 g0 = kCharGradeNeutral;
            u8 g1 = kCharGradeNeutral;
            u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

            if (st.lastOutcome == 1u)
            {
                snprintf(v0, sizeof(v0), "C4 Refresh!");
                g0 = kCharGradeEmerald;
            }
            else if (st.lastOutcome == 2u)
            {
                snprintf(v0, sizeof(v0), "Grenade!");
                g0 = kCharGradeEmerald;
            }
            else if (st.lastOutcome == 3u)
            {
                snprintf(v0, sizeof(v0), "Recovered");
                g0 = kCharGradeGold;
            }
            else if (st.lastOutcome == 4u)
            {
                snprintf(v0, sizeof(v0), "SD");
                g0 = kCharGradeRed;
            }
            else
            {
                snprintf(v0, sizeof(v0), "Ready");
            }

            if (st.core.out.refreshCount > 0u)
            {
                snprintf(v1, sizeof(v1), "x%u (%u/6)", static_cast<unsigned>(st.core.out.bestLoopChain),
                         static_cast<unsigned>(st.core.out.cypherStacks));
                g1 = kCharGradeEmerald;
            }
            else
            {
                snprintf(v1, sizeof(v1), "Decay %u/6", static_cast<unsigned>(st.core.out.cypherStacks));
            }
            charDrillFormatStreak(st.streak, st.bestStreak, v2, static_cast<int>(sizeof(v2)));
            charDrillPanelSetRow(st.panelB, 0, "Recovery", v0, g0);
            charDrillPanelSetRow(st.panelB, 1, "Cypher", v1, g1);
            charDrillPanelSetRow(st.panelB, 2, "Streak", v2, g2);
            charDrillPanelCommit(st.panelB);
        }

        static void setupSnakeRep(CharTrainingNet& net, const game::FighterRef& hmnRef)
        {
            const u8* sc = charScratch();
            SnakeDrillState& st = net.u.snake.st;
            CharDrillStageBounds b;
            charDrillStageBounds(net.geom, b);

            st.activeSide = charDrillResolveSide(sc[1], st.rng);
            u8 depth = sc[0] == kBombDepthRandom ? static_cast<u8>(charDrillRandU32(st.rng, 3u)) : sc[0];
            if (depth > 2u) depth = 1u;

            static const float kBoxes[3][4] = {
                {46.0f,  68.0f, -24.0f,   8.0f}, // Mid
                {64.0f,  92.0f, -48.0f, -18.0f}, // Deep
                {80.0f, 110.0f, -66.0f, -34.0f}  // Corner
            };
            const bool rightSide = (st.activeSide == kCharSideRight);
            const float ledgeX = rightSide ? b.rightX : b.leftX;
            const float ledgeY = rightSide ? b.rightY : b.leftY;
            const float outDir = rightSide ? 1.0f : -1.0f;
            const float avail = rightSide ? (b.blastR - ledgeX - 22.0f) : (ledgeX - b.blastL - 22.0f);
            float sx = ledgeX + outDir * 56.0f;
            if (avail >= 16.0f)
            {
                float hiD = math::minf(kBoxes[depth][1], avail);
                float loD = math::minf(kBoxes[depth][0], hiD * 0.72f);
                sx = ledgeX + outDir * charDrillRandRange(st.rng, loD, hiD);
            }
            sx = math::clampf(sx, b.blastL + 22.0f, b.blastR - 22.0f);
            float loY = math::maxf(b.blastB + 26.0f, ledgeY + kBoxes[depth][2]);
            float hiY = math::minf(b.blastT - 28.0f, ledgeY + kBoxes[depth][3]);
            if (hiY <= loY) hiY = loY + 4.0f;
            float sy = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + 26.0f, b.blastT - 28.0f);
            float pct = (sc[3] == 3u)
                            ? static_cast<float>(charDrillRandU32(st.rng, 19u) * 5u)
                            : ((sc[3] == 1u) ? 40.0f : ((sc[3] == 2u) ? 80.0f : 0.0f));
            bool spendDj = !charDrillResolveDj(sc[2], st.rng);

            snakeRecoveryResetTransient(st.core);
            st.core.out.refreshCount = 0u;
            st.core.out.lastSelfHitKind = kSnakeSelfHitNone;
            st.sawOffstage = 0u;
#ifdef __MWERKS__
            removeFighterArticleAll(game::fighterModules(hmnRef.fighter), kSnakeC4ArticleId);
#endif
            warpAirClean(hmnRef, sx, sy, pct, -outDir, true, spendDj);
            startReadyBeat(net, true, sx, sy, -outDir);
            finishDrillWarp(net, kCdBtnAllAction);
            st.phase = kRepSetup;
            st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
        }

        static void stepSnakeDrill(CharTrainingNet& net, const game::FighterRef& hmnRef, const soModuleEnumeration* hm,
                                   const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            SnakeDrillState& st = net.u.snake.st;
            charDrillPanelTick(st.panelB);
            if (ftKind != kCdFtSnake) return;

            if (net.manualResetPending != 0u || st.phase == kRepIdle)
            {
                setupSnakeRep(net, hmnRef);
                return;
            }
            if (st.phase == kRepSetup)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) st.phase = kRepActive;
                return;
            }
            if (st.phase == kRepResult)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u)
                {
                    if (sc[4] != 0u)
                    {
                        st.phase = kRepReset;
                        st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                    }
                    else
                    {
                        st.phase = kRepActive;
                        st.sawOffstage = 0u;
                        snakeRecoveryResetTransient(st.core);
                        st.core.out.refreshCount = 0u;
                        st.core.out.lastSelfHitKind = kSnakeSelfHitNone;
                    }
                }
                return;
            }
            if (st.phase == kRepReset)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) setupSnakeRep(net, hmnRef);
                return;
            }

            // kRepActive
            TechFrame& cf = net.u.snake.in;
            memset(&cf, 0, sizeof(cf));
            cf.frame = frame;
            cf.ftKind = ftKind;
            cf.status = static_cast<s16>(net.hmnState.status);
            cf.hitstun = static_cast<s16>(net.hmnState.hitstun);
            cf.airborne = net.hmnAir;
            cf.outOfPlay = net.hmnOop;
            cf.x = net.hmnState.x;
            cf.y = net.hmnState.y;
            cf.damage = net.hmnState.damage;
            cf.cypherStacks = workGetFloat(hm, kVarSnakeCypherStacks);
            cf.cypherLockout = workIsFlag(hm, kVarSnakeCypherLock);
            if (hmnTr != NULL)
            {
                u8 evN = hmnTr->eventCount > kTechMaxEvents ? static_cast<u8>(kTechMaxEvents) : hmnTr->eventCount;
                cf.eventCount = evN;
                for (u8 i = 0u; i < evN; i++)
                {
                    cf.events[i].status = hmnTr->events[i].status;
                    cf.events[i].prev = hmnTr->events[i].prev;
                }
            }

            const bool died = charDrillIsDeadOrOut(cf.status, cf.outOfPlay);
            if (died)
            {
                st.lastOutcome = 4u;
                st.attempts++;
                st.streak = 0u;
                formatSnakePanelB(st);
                playDrillAudio(kCharSfxMiss);
                st.phase = kRepResult;
                st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
                return;
            }

            bool refreshed = snakeRecoveryStep(st.core, net.geom, cf);
            const bool grabbed = charDrillIsLedgeStatus(cf.status);
            if (cf.airborne != 0u && !grabbed && !charDrillIsOnStageSafe(net.geom, cf.x, cf.y, 0u))
            {
                st.sawOffstage = 1u;
            }
            const bool landedSafe = (st.sawOffstage != 0u) && charDrillIsOnStageSafe(net.geom, cf.x, cf.y, cf.airborne)
                                    && cf.hitstun <= 0 && !charDrillIsDamageStatus(cf.status);
            if (grabbed || landedSafe)
            {
                if (st.core.out.lastSelfHitKind == kSnakeSelfHitC4 && st.core.out.refreshCount > 0u) st.lastOutcome = 1u;
                else if (st.core.out.lastSelfHitKind == kSnakeSelfHitGrenade && st.core.out.refreshCount > 0u) st.lastOutcome = 2u;
                else st.lastOutcome = 3u;
                st.attempts++;
                drillBumpStreak(st.streak, st.bestStreak);
                recordBestStreak(st.bestStreak);
                formatSnakePanelB(st);
                playDrillAudio(kCharSfxSuccess);
                st.phase = kRepResult;
                st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
            }
            else if (refreshed)
            {
                playDrillAudio(kCharSfxSuccess);
            }
        }

        // =========================================================================
        // Drill 7: Olimar Pikmin Adaptation Lab (2P, backed by olimar_lab.h)
        // =========================================================================
        static void formatOlimarPanelB(OlimarDrillState& st, bool commitHold)
        {
            static const char kColorCh[5] = {'R', 'Y', 'B', 'W', 'P'};
            char v0[kCharPanelValueBuf];
            char v1[kCharPanelValueBuf];
            char v2[kCharPanelValueBuf];

            if (st.lastLineupCount > 0u)
            {
                int pos = 0;
                for (u8 i = 0u; i < st.lastLineupCount && i < 4u && pos + 2 < kCharPanelValueBuf; i++)
                {
                    if (i > 0u) v0[pos++] = ' ';
                    u8 c = st.lastLineupCol[i] < 5u ? st.lastLineupCol[i] : 0u;
                    v0[pos++] = kColorCh[c];
                }
                v0[pos] = '\0';
            }
            else
            {
                snprintf(v0, sizeof(v0), "Plucking");
            }

            u8 g1 = kCharGradeNeutral;
            if (st.comboHits > 0u)
            {
                int dmg = math::clampFloatToS32(st.lastCpuDmg - st.comboStartDmg + 0.5f, 0, 999);
                snprintf(v1, sizeof(v1), "%u Hit +%d%%", static_cast<unsigned>(st.comboHits), dmg);
                g1 = st.comboHits >= 3u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
            }
            else
            {
                snprintf(v1, sizeof(v1), "Ready");
            }
            charDrillFormatStreak(st.streak, st.bestStreak, v2, static_cast<int>(sizeof(v2)));
            charDrillPanelSetRow(st.panelB, 0, "Lineup", v0, kCharGradeGold);
            charDrillPanelSetRow(st.panelB, 1, "Combo", v1, g1);
            charDrillPanelSetRow(st.panelB, 2, "Streak", v2,
                                 st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral));
            if (commitHold) charDrillPanelCommit(st.panelB);
            else st.panelB.valid = 1u;
        }

        static void setupOlimarRep(CharTrainingNet& net, const game::FighterRef& hmnRef, const game::FighterRef& cpuRef,
                                   bool haveCpu)
        {
            const u8* sc = charScratch();
            OlimarDrillState& st = net.u.olimar;
            CharDrillStageBounds b;
            charDrillStageBounds(net.geom, b);

            // Roll a fresh 4-Pikmin lineup matching Pikmin Mix & Maturity knobs.
            u8 lineup[4];
            s8 mat[4];
            u8 singleCol = static_cast<u8>(charDrillRandU32(st.rng, 5u));
            for (int i = 0; i < 4; i++)
            {
                if (sc[0] == 1u) // No White (R/Y/B/P)
                {
                    u8 r = static_cast<u8>(charDrillRandU32(st.rng, 4u));
                    lineup[i] = r == 3u ? static_cast<u8>(kOliColorPurple) : r;
                }
                else if (sc[0] == 2u) // Purple Heavy (2 Purples + 2 others)
                {
                    lineup[i] = (i < 2) ? static_cast<u8>(kOliColorPurple)
                                        : static_cast<u8>(charDrillRandU32(st.rng, 4u));
                }
                else if (sc[0] == 3u) // Single Color
                {
                    lineup[i] = singleCol;
                }
                else
                {
                    lineup[i] = static_cast<u8>(charDrillRandU32(st.rng, 5u));
                }
                if (sc[1] == 0u) mat[i] = -1;
                else if (sc[1] <= 3u) mat[i] = static_cast<s8>(sc[1] - 1u);
                else mat[i] = static_cast<s8>(charDrillRandU32(st.rng, 3u));
            }
            olimarLabRequestShuffledLineup(hmnRef.playerNo, lineup, mat);

            // Configure CPU defense cleanly inside curated isolation.
            cpu::CpuOptions& co = main::settings().cpu.options;
            co.control = cpu::kControlLab;
            co.behavior = (sc[3] == kOliCpuShield) ? cpu::kBehaviorShield : cpu::kBehaviorStand;
            co.recovery = cpu::kRecoveryOff;
            co.tdi = (sc[3] == kOliCpuSurvDi) ? cpu::kTdiSurvival
                                              : ((sc[3] == kOliCpuRandDi) ? cpu::kTdiRandom : cpu::kTdiNone);
            net.cpuHoldShield = (sc[3] == kOliCpuShield) ? 1u : 0u;

            float midX = 0.5f * (b.leftX + b.rightX);
            float cpuPct = icRollStartPct(sc[2], st.rng);
            warpGroundClean(hmnRef, midX - 10.0f, b.floorY, 0.0f, 1.0f);
            if (haveCpu)
            {
                warpGroundClean(cpuRef, midX + 10.0f, b.floorY, cpuPct, -1.0f);
            }
            st.inCombo = 0u;
            st.cpuWasHit = 0u;
            st.idleAfterCombo = 0u;
            st.comboHits = 0u;
            st.comboStartDmg = cpuPct;
            st.lastCpuDmg = cpuPct;
            st.lastLineupCount = 4u;
            for (int i = 0; i < 4; i++)
            {
                st.lastLineupCol[i] = lineup[i];
                st.lastLineupMat[i] = mat[i] >= 0 ? static_cast<u8>(mat[i]) : 0u;
            }
            formatOlimarPanelB(st, false);
            finishDrillWarp(net, kCdBtnAllAction);
            st.phase = kRepSetup;
            st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
        }

        static void stepOlimarDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                    const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                    const game::Tracked* cpuTr, int ftKind)
        {
            const u8* sc = charScratch();
            OlimarDrillState& st = net.u.olimar;
            charDrillPanelTick(st.panelB);
            if (ftKind != kCdFtOlimar) return;

            olimarLabApplyFighter(hmnRef.fighter, hm, net.hmnState.status, hmnRef.playerNo, false);
#ifdef __MWERKS__
            u8 cols[4], mats[4];
            u8 cnt = readOlimarLineup(hmnRef.fighter, hm, cols, mats);
            if (cnt > 0u)
            {
                st.lastLineupCount = cnt;
                for (u8 i = 0u; i < cnt; i++)
                {
                    st.lastLineupCol[i] = cols[i];
                    st.lastLineupMat[i] = mats[i];
                }
            }
#endif
            if (net.manualResetPending != 0u || st.phase == kRepIdle)
            {
                setupOlimarRep(net, hmnRef, cpuRef, haveCpu);
                return;
            }
            if (st.phase == kRepSetup)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u)
                {
                    st.phase = kRepActive;
                    st.comboStartDmg = haveCpu ? net.cpuState.damage : 0.0f;
                    st.lastCpuDmg = st.comboStartDmg;
                }
                return;
            }
            if (st.phase == kRepResult)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u)
                {
                    if (sc[4] != kOliResetManual)
                    {
                        st.phase = kRepReset;
                        st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                    }
                    else
                    {
                        st.phase = kRepActive;
                        st.inCombo = 0u;
                        st.cpuWasHit = 0u;
                        st.idleAfterCombo = 0u;
                        st.comboHits = 0u;
                    }
                }
                return;
            }
            if (st.phase == kRepReset)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) setupOlimarRep(net, hmnRef, cpuRef, haveCpu);
                return;
            }

            if (!haveCpu) return;
            if (net.cpuHoldShield != 0u)
            {
                workSetFloat(game::fighterModules(cpuRef.fighter), 60.0f, kVarShieldHp);
            }
            const bool hmnDead = charDrillIsDeadOrOut(static_cast<s16>(net.hmnState.status), net.hmnOop);
            if (hmnDead)
            {
                if (st.inCombo != 0u)
                {
                    st.attempts++;
                    st.streak = 0u;
                    formatOlimarPanelB(st, true);
                    playDrillAudio(kCharSfxMiss);
                }
                if (sc[4] == kOliResetManual)
                {
                    st.phase = kRepResult;
                    st.phaseTimer = 1u;
                }
                else
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                return;
            }
            const bool cpuDead = charDrillIsDeadOrOut(static_cast<s16>(net.cpuState.status), net.cpuOop);
            const bool cpuHitNow = (cpuTr != NULL && cpuTr->cur.hitReceived != 0u)
                                   || (net.cpuState.damage > st.lastCpuDmg + 0.1f);
            if (cpuHitNow)
            {
                if (st.inCombo == 0u)
                {
                    st.inCombo = 1u;
                    st.comboStartDmg = st.lastCpuDmg;
                    st.comboHits = 0u;
                }
                if (st.comboHits < 99u) st.comboHits++;
                st.idleAfterCombo = 0u;
                st.lastCpuDmg = net.cpuState.damage;
                formatOlimarPanelB(st, false);
            }
            else
            {
                st.lastCpuDmg = net.cpuState.damage;
            }

            if (cpuDead)
            {
                if (st.inCombo != 0u)
                {
                    st.attempts++;
                    drillBumpStreak(st.streak, st.bestStreak);
                    recordBestStreak(st.bestStreak);
                    formatOlimarPanelB(st, true);
                    playDrillAudio(kCharSfxSuccess);
                    st.phase = kRepResult;
                    st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
                }
                else if (sc[4] == kOliResetManual)
                {
                    st.phase = kRepResult;
                    st.phaseTimer = 1u;
                }
                else
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                return;
            }
            if (st.inCombo != 0u && sc[4] == kOliResetCombo)
            {
                bool cpuFree = (net.cpuState.hitstun <= 0 && !charDrillIsDamageStatus(static_cast<s16>(net.cpuState.status)));
                if (cpuFree)
                {
                    if (st.idleAfterCombo < 255u) st.idleAfterCombo++;
                    if (st.idleAfterCombo >= 30u)
                    {
                        st.attempts++;
                        if (st.comboHits >= 2u)
                        {
                            drillBumpStreak(st.streak, st.bestStreak);
                            recordBestStreak(st.bestStreak);
                            playDrillAudio(kCharSfxSuccess);
                        }
                        else
                        {
                            st.streak = 0u;
                            playDrillAudio(kCharSfxMiss);
                        }
                        formatOlimarPanelB(st, true);
                        st.phase = kRepResult;
                        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
                    }
                }
                else
                {
                    st.idleAfterCombo = 0u;
                }
            }
        }

        // =========================================================================
        // Drill 8: Wolf Flash Target & Shorten (2P, backed by wolf_flash_core.h)
        // =========================================================================
        static void formatWolfPanelB(WolfDrillState& st)
        {
            static const char* const kAng[3] = {"Up", "Mid", "Down"};
            char v0[kCharPanelValueBuf];
            char v1[kCharPanelValueBuf];
            char v2[kCharPanelValueBuf];
            u8 g0 = kCharGradeNeutral;
            u8 g1 = kCharGradeNeutral;
            u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

            if (st.lastOutcome == 1u) { snprintf(v0, sizeof(v0), "Sweetspot!"); g0 = kCharGradeEmerald; }
            else if (st.lastOutcome == 2u) { snprintf(v0, sizeof(v0), "Sourspot"); g0 = kCharGradeGold; }
            else if (st.lastOutcome == 3u) { snprintf(v0, sizeof(v0), "Missed"); g0 = kCharGradeRed; }
            else if (st.lastOutcome == 4u) { snprintf(v0, sizeof(v0), "SD"); g0 = kCharGradeRed; }
            else if (st.lastOutcome == 5u) { snprintf(v0, sizeof(v0), "Wrong Len"); g0 = kCharGradeGold; }
            else { snprintf(v0, sizeof(v0), "Ready"); }

            const char* aStr = st.lastAngle < 3u ? kAng[st.lastAngle] : "Mid";
            if (st.lastOutcome != 0u)
            {
                if (st.lastLenPct >= 90u) snprintf(v1, sizeof(v1), "%s (Full)", aStr);
                else snprintf(v1, sizeof(v1), "%s (%u%%)", aStr, static_cast<unsigned>(st.lastLenPct));
                g1 = st.lastOutcome == 1u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
            }
            else
            {
                snprintf(v1, sizeof(v1), "--");
            }
            charDrillFormatStreak(st.streak, st.bestStreak, v2, static_cast<int>(sizeof(v2)));
            charDrillPanelSetRow(st.panelB, 0, "Flash", v0, g0);
            charDrillPanelSetRow(st.panelB, 1, "Angle", v1, g1);
            charDrillPanelSetRow(st.panelB, 2, "Streak", v2, g2);
            charDrillPanelCommit(st.panelB);
        }

        static void setupWolfRep(CharTrainingNet& net, const game::FighterRef& hmnRef, const game::FighterRef& cpuRef,
                                 bool haveCpu)
        {
            const u8* sc = charScratch();
            WolfDrillState& st = net.u.wolf.st;
            CharDrillStageBounds b;
            charDrillStageBounds(net.geom, b);

            st.activeSide = charDrillResolveSide(sc[2], st.rng);
            const bool fthrowMode = (sc[0] == 4u);
            st.targetZone = fthrowMode ? 4u : ((sc[0] == 3u) ? static_cast<u8>(charDrillRandU32(st.rng, 3u)) : sc[0]);
            if (!fthrowMode && st.targetZone > 2u) st.targetZone = 1u;
            u8 shortenPick = (sc[1] == 2u) ? static_cast<u8>(charDrillRandU32(st.rng, 3u))
                                           : (sc[1] == 0u ? static_cast<u8>(charDrillRandU32(st.rng, 2u)) : 2u);
            if (st.targetZone == 0u && sc[1] != 1u && shortenPick > 1u)
            {
                // Full-length Wolf Flash rises +15.3u even on Down angle; use shorten targets for grounded reps.
                shortenPick = static_cast<u8>(charDrillRandU32(st.rng, 2u));
            }
            st.targetShorten = shortenPick;

            const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f;
            float wolfY = b.floorY;

            // Pick a guaranteed reachable Wolf Flash angle + shorten fraction!
            u8 goalAng = (st.targetZone == 0u) ? static_cast<u8>(kWolfAngleDown)
                                               : static_cast<u8>(charDrillRandU32(st.rng, 3u));
            float rawDx = 47.76f, rawDy = 21.98f;
            wolfFlashFullDelta(goalAng, rawDx, rawDy);
            float frac = (shortenPick == 0u) ? kWolfShortenFrac1 : ((shortenPick == 1u) ? kWolfShortenFrac2 : 1.0f);

            float wolfX = 0.5f * (b.leftX + b.rightX) - dir * 18.0f;
            float cpuX = 0.0f;
            float cpuY = b.floorY;
            if (fthrowMode)
            {
                wolfX = math::clampf(0.5f * (b.leftX + b.rightX) - dir * 16.0f, b.leftX + 14.0f, b.rightX - 14.0f);
                cpuX = math::clampf(wolfX + dir * 11.0f, b.leftX + 8.0f, b.rightX - 8.0f);
            }
            else if (st.targetZone == 2u)
            {
                const float ledgeX = (dir > 0.0f) ? b.rightX : b.leftX;
                const float avail = (dir > 0.0f ? b.blastR - ledgeX : ledgeX - b.blastL) - 24.0f;
                const float maxOut = math::clampf(avail, 14.0f, 30.0f);
                cpuX = math::clampf(ledgeX + dir * charDrillRandRange(st.rng, 14.0f, maxOut),
                                    b.blastL + 24.0f, b.blastR - 24.0f);
                wolfX = math::clampf(cpuX - dir * (rawDx * frac + 2.0f), b.leftX + 10.0f, b.rightX - 10.0f);
            }
            else
            {
                wolfX = math::clampf(wolfX, b.leftX + 10.0f, b.rightX - 10.0f);
                cpuX = math::clampf(wolfX + dir * (rawDx * frac + 2.0f), b.leftX + 8.0f, b.rightX - 8.0f);
            }
            if (!fthrowMode && st.targetZone != 0u)
            {
                cpuY = math::clampf(wolfY + rawDy * frac - 2.0f, b.blastB + 28.0f, b.blastT - 30.0f);
            }

            float cpuPct = (sc[3] == 0u) ? 40.0f : ((sc[3] == 2u) ? 110.0f : 75.0f);
            warpGroundClean(hmnRef, wolfX, wolfY, 0.0f, dir);
            if (haveCpu)
            {
                if (fthrowMode || st.targetZone == 0u)
                {
                    warpGroundClean(cpuRef, cpuX, cpuY, cpuPct, -dir);
                    st.holdCpuAir = 0u;
                }
                else
                {
                    warpAirClean(cpuRef, cpuX, cpuY, cpuPct, -dir, true, true);
                    st.holdCpuAir = 1u;
                }
            }
            st.cpuAnchorX = cpuX;
            st.cpuAnchorY = cpuY;
            st.prevCpuDmg = cpuPct;
            st.flashStartCpuDmg = cpuPct;
            st.sawFlash = 0u;
            st.sawSourspot = 0u;
            st.finishGrace = 0u;
            wolfFlashResetSlot(st.slot);
            finishDrillWarp(net, kCdBtnAllAction);
            st.phase = kRepSetup;
            st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
        }

        static void pinWolfCpuAnchor(const game::FighterRef& cpuRef, float x, float y)
        {
            const soModuleEnumeration* cm = game::fighterModules(cpuRef.fighter);
            if (cm != NULL && game::isRam(cm->m_postureModule))
            {
                Vec3f pos(x, y, 0.0f);
                cm->m_postureModule->setPos(&pos);
            }
            if (cm != NULL && game::isRam(cm->m_kineticModule))
            {
                cm->m_kineticModule->clearSpeedAll();
            }
        }

        static void stepWolfDrill(CharTrainingNet& net, const game::FighterRef& hmnRef, const game::FighterRef& cpuRef,
                                  bool haveCpu, const soModuleEnumeration* hm)
        {
            const u8* sc = charScratch();
            WolfDrillState& st = net.u.wolf.st;
            charDrillPanelTick(st.panelB);
            if (game::fighterKind(hmnRef.entryId, false) != kCdFtWolf) return;

            cpu::CpuOptions& co = main::settings().cpu.options;
            co.control = cpu::kControlLab;
            co.tdi = (sc[0] == 4u)
                         ? ((sc[5] == 1u) ? cpu::kTdiOutwards
                                          : ((sc[5] == 2u) ? cpu::kTdiSurvival : cpu::kTdiRandom))
                         : cpu::kTdiNone;

            if (net.manualResetPending != 0u || st.phase == kRepIdle)
            {
                setupWolfRep(net, hmnRef, cpuRef, haveCpu);
                return;
            }
            if (st.phase == kRepSetup)
            {
                // Keep airborne/offstage CPU pinned during settle so it never dips for 3 frames.
                if (haveCpu && st.holdCpuAir != 0u)
                {
                    pinWolfCpuAnchor(cpuRef, st.cpuAnchorX, st.cpuAnchorY);
                }
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) st.phase = kRepActive;
                return;
            }
            if (st.phase == kRepResult)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u)
                {
                    if (sc[4] != 0u)
                    {
                        st.phase = kRepReset;
                        st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                    }
                    else
                    {
                        st.phase = kRepActive;
                        st.sawFlash = 0u;
                        st.sawSourspot = 0u;
                        st.finishGrace = 0u;
                    }
                }
                return;
            }
            if (st.phase == kRepReset)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) setupWolfRep(net, hmnRef, cpuRef, haveCpu);
                return;
            }

            // Hold airborne/offstage CPU target smoothly at its target coordinates until hit.
            if (haveCpu && st.holdCpuAir != 0u)
            {
                bool cpuHit = (net.cpuState.hitstun > 0 || net.cpuState.damage > st.prevCpuDmg + 0.1f
                               || charDrillIsDamageStatus(static_cast<s16>(net.cpuState.status)));
                if (cpuHit)
                {
                    st.holdCpuAir = 0u;
                }
                else
                {
                    pinWolfCpuAnchor(cpuRef, st.cpuAnchorX, st.cpuAnchorY);
                }
            }

            if (charDrillIsDeadOrOut(static_cast<s16>(net.hmnState.status), net.hmnOop))
            {
                st.lastOutcome = 4u;
                st.attempts++;
                st.streak = 0u;
                formatWolfPanelB(st);
                playDrillAudio(kCharSfxMiss);
                st.phase = kRepResult;
                st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
                return;
            }
            if (haveCpu && st.sawFlash == 0u
                && charDrillIsDeadOrOut(static_cast<s16>(net.cpuState.status), net.cpuOop))
            {
                if (sc[4] != 0u)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepResult;
                    st.phaseTimer = 1u;
                }
                return;
            }

            WolfFlashFrameInput& win = net.u.wolf.in;
            memset(&win, 0, sizeof(win));
            win.valid = true;
            win.outOfPlay = net.hmnOop != 0u;
            win.status = static_cast<s16>(net.hmnState.status);
            win.x = net.hmnState.x;
            win.y = net.hmnState.y;
            win.lrSign = net.hmnLr >= 0.0f ? 1.0f : -1.0f;
            if (hm != NULL && game::isRam(hm->m_controllerModule))
            {
                win.stickY = hm->m_controllerModule->getStickY();
            }
            win.phase = workGetInt(hm, kWolfRaIntPhase);
            win.mulX = workGetFloat(hm, kWolfRaFloatMulX);
            win.mulY = workGetFloat(hm, kWolfRaFloatMulY);
            win.sweetHit = workIsFlag(hm, kWolfRaBitSweetHit) != 0u;
            if (haveCpu)
            {
                win.hasOpp = true;
                win.oppX = net.cpuState.x;
                win.oppY = net.cpuState.y;
            }

            if (win.status == kWolfFlashStatus)
            {
                if (st.sawFlash == 0u)
                {
                    st.flashStartCpuDmg = haveCpu ? net.cpuState.damage : 0.0f;
                    st.sawSourspot = 0u;
                    st.finishGrace = 0u;
                }
                st.sawFlash = 1u;
            }
            bool finished = stepWolfFlashSlot(st.slot, win);
            bool cpuDamaged = haveCpu && (net.cpuState.damage > st.prevCpuDmg + 0.1f);
            float totalFlashDmg = haveCpu ? (net.cpuState.damage - st.flashStartCpuDmg) : 0.0f;
            if (st.sawFlash != 0u && cpuDamaged && totalFlashDmg < 13.0f)
            {
                st.sawSourspot = 1u;
            }
            bool sweetNow = st.slot.ghost.hitConnected || win.sweetHit || (totalFlashDmg >= 13.0f);
            if (finished && st.finishGrace == 0u)
            {
                // SpecialAirSEnd sweetspot spans f0..f1: allow 2 grace frames unless sweet already hit.
                st.finishGrace = sweetNow ? 1u : 3u;
            }
            bool exitedFlash = (st.sawFlash != 0u && win.status != kWolfFlashStatus);
            bool commitNow = false;
            if (st.finishGrace > 0u)
            {
                if (sweetNow || exitedFlash || st.finishGrace <= 1u)
                {
                    commitNow = true;
                    st.finishGrace = 0u;
                }
                else
                {
                    st.finishGrace--;
                }
            }
            else if (exitedFlash)
            {
                commitNow = true;
            }
            if (commitNow)
            {
                st.lastAngle = st.slot.angle;
                float rawDx = 47.76f, rawDy = 21.98f;
                wolfFlashFullDelta(st.slot.angle, rawDx, rawDy);
                float fullLen = charDrillSqrtf(rawDx * rawDx + rawDy * rawDy);
                float actLen = charDrillSqrtf(st.slot.lastDx * st.slot.lastDx + st.slot.lastDy * st.slot.lastDy);
                st.lastLenPct = fullLen > 1.0f
                                    ? static_cast<u8>(math::clampFloatToS32((actLen / fullLen) * 100.0f + 0.5f, 10, 100))
                                    : 100u;
                bool sweet = sweetNow;
                bool sour = !sweet && (st.sawSourspot != 0u || cpuDamaged || totalFlashDmg > 0.1f);
                bool lenOk = (st.targetZone == 4u)
                                 ? true
                                 : ((sc[1] == 0u) ? (st.lastLenPct < 88u)
                                                  : ((sc[1] == 1u) ? (st.lastLenPct >= 85u) : true));
                st.attempts++;
                if (sweet && lenOk)
                {
                    st.lastOutcome = 1u;
                    drillBumpStreak(st.streak, st.bestStreak);
                    recordBestStreak(st.bestStreak);
                    playDrillAudio(kCharSfxSuccess);
                }
                else if (sweet && !lenOk)
                {
                    st.lastOutcome = 5u;
                    st.streak = 0u;
                    playDrillAudio(kCharSfxMiss);
                }
                else if (sour)
                {
                    st.lastOutcome = 2u;
                    st.streak = 0u;
                    playDrillAudio(kCharSfxMiss);
                }
                else
                {
                    st.lastOutcome = 3u;
                    st.streak = 0u;
                    playDrillAudio(kCharSfxMiss);
                }
                formatWolfPanelB(st);
                st.phase = kRepResult;
                st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
            }
            if (haveCpu) st.prevCpuDmg = net.cpuState.damage;
        }

        // =========================================================================
        // Drill 9: Lucario Aura Sphere Cancel Lab (2P, backed by char_drill_lucario_asc_core.h)
        // =========================================================================
        static void formatLucarioPanelB(LucarioDrillState& st)
        {
            const AscResult& r = st.core.last;
            const bool hasSaved = (r.flags & kAscFlagHasSaved) != 0u;
            const bool okGrade = (r.grade == kAscGradePerfect || r.grade == kAscGradeLate);
            const u8 savedGrade = r.framesSaved > 0
                                      ? static_cast<u8>(kCharGradeEmerald)
                                      : (r.framesSaved == 0 ? static_cast<u8>(kCharGradeGold) : static_cast<u8>(kCharGradeRed));
            char v0[kCharPanelValueBuf];
            char v1[kCharPanelValueBuf];
            char v2[kCharPanelValueBuf];
            u8 g0 = kCharGradeNeutral;

            if (r.grade == kAscGradePerfect && hasSaved)
            {
                snprintf(v0, sizeof(v0), "Saved %+df", static_cast<int>(r.framesSaved));
                g0 = savedGrade;
            }
            else
            {
                ascFormatGrade(r, v0, static_cast<int>(sizeof(v0)));
                if (v0[0] == '\0') snprintf(v0, sizeof(v0), "Ready");
                if (r.grade == kAscGradePerfect) g0 = kCharGradeEmerald;
                else if (r.grade == kAscGradeLate) g0 = kCharGradeGold;
                else if (r.grade != kAscGradeNone) g0 = kCharGradeRed;
            }

            u8 g1 = kCharGradeNeutral;
            if (r.grade == kAscGradeLate && hasSaved)
            {
                snprintf(v1, sizeof(v1), "Saved %+df", static_cast<int>(r.framesSaved));
                g1 = savedGrade;
            }
            else if (okGrade && r.bCancelDelay > 0)
            {
                snprintf(v1, sizeof(v1), "Cancel +%df", static_cast<int>(r.bCancelDelay));
                g1 = r.bCancelDelay <= 2 ? static_cast<u8>(kCharGradeEmerald)
                                         : (r.bCancelDelay <= 5 ? static_cast<u8>(kCharGradeGold) : static_cast<u8>(kCharGradeRed));
            }
            else if ((r.flags & kAscFlagHasAdvantage) != 0u)
            {
                snprintf(v1, sizeof(v1), "%+df Adv", static_cast<int>(r.frameAdvantage));
                g1 = r.frameAdvantage >= 0 ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
            }
            else if (r.holdFrames > 0)
            {
                snprintf(v1, sizeof(v1), "Hold %df", static_cast<int>(r.holdFrames));
                g1 = r.holdFrames == 1 ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
            }
            else
            {
                snprintf(v1, sizeof(v1), "--");
            }
            charDrillFormatStreak(st.streak, st.bestStreak, v2, static_cast<int>(sizeof(v2)));
            charDrillPanelSetRow(st.panelB, 0, "ASC", v0, g0);
            charDrillPanelSetRow(st.panelB, 1, "Timing", v1, g1);
            charDrillPanelSetRow(st.panelB, 2, "Streak", v2,
                                 st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral));
            charDrillPanelCommit(st.panelB);
        }

        static void setupLucarioRep(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                    const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm)
        {
            const u8* sc = charScratch();
            LucarioDrillState& st = net.u.lucario.st;
            CharDrillStageBounds b;
            charDrillStageBounds(net.geom, b);

            st.activeSide = charDrillResolveSide(sc[3], st.rng);
            const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f;
            float midX = 0.5f * (b.leftX + b.rightX);
            float hmnX = math::clampf(midX - dir * 8.0f, b.leftX + 12.0f, b.rightX - 12.0f);
            float cpuX = math::clampf(midX + dir * 8.0f, b.leftX + 12.0f, b.rightX - 12.0f);
            float cpuPct = (sc[2] == 0u) ? 0.0f : ((sc[2] == 2u) ? 80.0f : 40.0f);

            st.holdShield = (sc[0] == 1u) ? 1u : ((sc[0] == 2u) ? static_cast<u8>(charDrillNextRng(st.rng) & 1u) : 0u);
            net.cpuHoldShield = st.holdShield;

            warpGroundClean(hmnRef, hmnX, b.floorY, 0.0f, dir);
            if (haveCpu)
            {
                warpGroundClean(cpuRef, cpuX, b.floorY, cpuPct, -dir);
            }
            s32 lvl = (sc[1] == 0u) ? 0 : ((sc[1] == 1u) ? 2 : 3);
            workSetInt(hm, 0, kAscVarLaSphereFrames);
            workSetInt(hm, lvl, kAscVarLaSphereLevel);
            ascResetTransient(st.core);
            finishDrillWarp(net, kCdBtnAllAction);
            st.phase = kRepSetup;
            st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
        }

        static void stepLucarioDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                     const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                     const game::Tracked* hmnTr, const game::Tracked* cpuTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            LucarioDrillState& st = net.u.lucario.st;
            charDrillPanelTick(st.panelB);
            if (ftKind != kCdFtLucario) return;

            if (net.manualResetPending != 0u || st.phase == kRepIdle)
            {
                setupLucarioRep(net, hmnRef, cpuRef, haveCpu, hm);
                return;
            }
            if (st.phase == kRepSetup)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) st.phase = kRepActive;
                return;
            }
            if (st.phase == kRepResult)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u)
                {
                    if (sc[4] != 0u)
                    {
                        st.phase = kRepReset;
                        st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                    }
                    else
                    {
                        st.phase = kRepActive;
                    }
                }
                return;
            }
            if (st.phase == kRepReset)
            {
                if (st.phaseTimer > 0u) st.phaseTimer--;
                if (st.phaseTimer == 0u) setupLucarioRep(net, hmnRef, cpuRef, haveCpu, hm);
                return;
            }

            if (charDrillIsDeadOrOut(static_cast<s16>(net.hmnState.status), net.hmnOop)
                || (haveCpu && charDrillIsDeadOrOut(static_cast<s16>(net.cpuState.status), net.cpuOop)))
            {
                ascResetTransient(st.core);
                if (sc[4] != 0u)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepResult;
                    st.phaseTimer = 1u;
                }
                return;
            }

            // Keep CPU shield full via verified Brawl/P+ LA-Float[3] (0x11000003).
            if (haveCpu && st.holdShield != 0u)
            {
                workSetFloat(game::fighterModules(cpuRef.fighter), 60.0f, kVarShieldHp);
            }

            AscFrameInput& in = net.u.lucario.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitlag = hmnTr != NULL ? hmnTr->cur.hitlag : 0;
            in.prevHitlag = hmnTr != NULL ? hmnTr->prev.hitlag : 0;
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.actionable = (hmnTr != NULL && hmnTr->cur.actionable != 0u) ? 1u : 0u;
            in.outOfPlay = net.hmnOop;
            in.targetSlot = haveCpu ? static_cast<s8>(cpuRef.playerNo) : static_cast<s8>(-1);
            if (hmnTr != NULL && hmnTr->lastDealt.frame == frame)
            {
                in.hitDealt = hmnTr->lastDealt.shield == 0u ? 1u : 0u;
                in.shieldDealt = hmnTr->lastDealt.shield != 0u ? 1u : 0u;
                if ((in.hitDealt != 0u || in.shieldDealt != 0u) && hm != NULL && game::isRam(hm->m_motionModule))
                {
                    float rem = hm->m_motionModule->getEndFrame() - hm->m_motionModule->getFrame();
                    if (math::isFinitef(rem) && rem > 0.0f)
                    {
                        s32 remF = math::clampFloatToS32(rem + 0.999f, 1, 180);
                        in.uncancelledActFrame = frame + static_cast<s32>(in.hitlag) + remF;
                    }
                }
            }
            in.raBit33 = workIsFlag(hm, kAscVarRaCancelOpen);
            in.raBit35 = workIsFlag(hm, kAscVarRaHeldBTrap);
            in.laSphereLevel = workGetInt(hm, kAscVarLaSphereLevel);
            in.laSphereStored = workGetInt(hm, kAscVarLaSphereStored);
            in.laSphereFull = workIsFlag(hm, kAscVarLaSphereFull);
            in.buttons = readControllerButtons(hm);
            in.triggerButtons = readControllerTrigger(hm);
            if (hmnTr != NULL)
            {
                u8 evN = hmnTr->eventCount > kAscMaxEvents ? static_cast<u8>(kAscMaxEvents) : hmnTr->eventCount;
                in.eventCount = evN;
                for (u8 i = 0u; i < evN; i++)
                {
                    in.events[i].status = hmnTr->events[i].status;
                    in.events[i].prev = hmnTr->events[i].prev;
                    in.events[i].motionKind = hmnTr->events[i].motionKind;
                    in.events[i].airborne = hmnTr->events[i].airborne;
                }
            }
            if (haveCpu && cpuTr != NULL)
            {
                in.defenderCount = 1u;
                in.defenders[0].slot = static_cast<s8>(cpuRef.playerNo);
                in.defenders[0].actionable = cpuTr->cur.actionable;
                in.defenders[0].outOfPlay = net.cpuOop;
                in.defenders[0].status = cpuTr->cur.status;
                in.defenders[0].hitlag = cpuTr->cur.hitlag;
                in.defenders[0].hitstun = cpuTr->cur.hitstun;
                in.defenders[0].shieldStun = cpuTr->cur.shieldStun;
            }

            const u16 prevFlags = st.core.last.flags;
            const u8 prevPhase = st.core.phase;
            const bool stepped = ascStep(st.core, in);
            const bool savedNow = ((st.core.last.flags & kAscFlagHasSaved) != 0u && (prevFlags & kAscFlagHasSaved) == 0u);
            const bool cancelFinished = (prevPhase == kAscCancelAnim && st.core.phase != kAscCancelAnim);
            bool startResult = false;
            if (stepped || savedNow)
            {
                if (st.core.completedThisFrame != 0u)
                {
                    st.attempts++;
                    if (st.core.last.grade == kAscGradePerfect)
                    {
                        drillBumpStreak(st.streak, st.bestStreak);
                        recordBestStreak(st.bestStreak);
                        playDrillAudio(kCharSfxSuccess);
                    }
                    else
                    {
                        st.streak = 0u;
                        playDrillAudio(kCharSfxMiss);
                    }
                    startResult = (st.core.phase != kAscCancelAnim);
                }
                else
                {
                    startResult = (savedNow || cancelFinished);
                }
                formatLucarioPanelB(st);
            }
            else
            {
                startResult = cancelFinished;
            }
            if (sc[4] != 0u && startResult)
            {
                st.phase = kRepResult;
                st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
            }
        }

        // =========================================================================
        // Drill 10: Fox & Falco Side-B Shorten (Solo)
        // =========================================================================
        static void stepSpacieShortenDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                           const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind,
                                           s32 frame)
        {
            const u8* sc = charScratch();
            SpacieShortenConfig cfg;
            cfg.targetMode = sc[0];
            cfg.position = sc[1];
            cfg.side = sc[2];
            cfg.doubleJump = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            SpacieShortenInput& in = net.u.spacie.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            readSumSpeed(hm, in.vx, in.vy);
            in.raBasic0 = workGetInt(hm, kSpacieVarPhase);
            in.raBit17 = workIsFlag(hm, kSpacieVarShortenBit);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (spacieShortenStep(net.u.spacie.st, cfg, net.geom, in, net.u.spacie.act))
            {
                recordBestStreak(net.u.spacie.st.bestStreak);
            }
            if (net.u.spacie.act.requestWarp != 0u)
            {
                if (net.u.spacie.act.warpAirborne != 0u)
                {
                    warpAirClean(hmnRef, net.u.spacie.act.warpX, net.u.spacie.act.warpY, 0.0f, net.u.spacie.act.warpLr,
                                 true, net.u.spacie.act.spendDoubleJump != 0u);
                    startReadyBeat(net, true, net.u.spacie.act.warpX, net.u.spacie.act.warpY,
                                   net.u.spacie.act.warpLr);
                }
                else
                {
                    warpGroundClean(hmnRef, net.u.spacie.act.warpX, net.u.spacie.act.warpY, 0.0f,
                                    net.u.spacie.act.warpLr);
                }
                finishDrillWarp(net, net.u.spacie.act.requestSuppressMask);
            }
            playDrillAudio(net.u.spacie.act.sfxCue);
        }

        // =========================================================================
        // Drill 11: ZSS & Ivysaur Tether & Ledge-Hog Survival (2P)
        // =========================================================================
        static void stepTetherSurvivalDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                            const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                            const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            TetherSurvivalConfig cfg;
            cfg.hogMode = sc[0];
            cfg.depth = sc[1];
            cfg.doubleJump = sc[2];
            cfg.side = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            TetherSurvivalInput& in = net.u.tether.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnMotionKind = readMotionKind(hm);
            in.hmnHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.hmnAirborne = net.hmnAir;
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.laBasic62 = workGetInt(hm, kTetherVarCount);
            in.laFloat0 = workGetFloat(hm, kTetherVarLandLag);
            in.laFloat7 = workGetFloat(hm, kTetherVarHogFlag);
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
            }
            in.manualReset = net.manualResetPending;

            if (tetherSurvivalStep(net.u.tether.st, cfg, net.geom, in, net.u.tether.act))
            {
                recordBestStreak(net.u.tether.st.bestStreak);
            }
            setCpuCmd(net, net.u.tether.act.cpuCmd.active, net.u.tether.act.cpuCmd.buttons,
                      net.u.tether.act.cpuCmd.stickX, net.u.tether.act.cpuCmd.stickY);
            if (net.u.tether.act.requestWarp != 0u)
            {
                warpAirClean(hmnRef, net.u.tether.act.hmnWarpX, net.u.tether.act.hmnWarpY, 0.0f,
                             net.u.tether.act.hmnWarpLr, true, net.u.tether.act.spendDoubleJump != 0u);
                startReadyBeat(net, true, net.u.tether.act.hmnWarpX, net.u.tether.act.hmnWarpY,
                               net.u.tether.act.hmnWarpLr);
                if (net.u.tether.act.resetTetherVar != 0u)
                {
                    workSetInt(hm, 0, kTetherVarCount);
                }
                if (haveCpu)
                {
                    if (net.u.tether.act.cpuWarpToLedge != 0u)
                    {
#ifdef __MWERKS__
                        warpCpuToLedge(cpuRef, net.geom, net.u.tether.st.activeSide);
#endif
                    }
                    else
                    {
                        warpGroundClean(cpuRef, net.u.tether.act.cpuWarpX, net.u.tether.act.cpuWarpY, 0.0f,
                                        net.u.tether.act.cpuWarpLr);
                    }
                }
                finishDrillWarp(net, net.u.tether.act.requestSuppressMask);
            }
            else if (haveCpu && net.u.tether.act.cpuWarpToLedge != 0u)
            {
#ifdef __MWERKS__
                warpCpuToLedge(cpuRef, net.geom, net.u.tether.st.activeSide);
#endif
            }
            if (haveCpu && net.cpuState.status == game::kStatusCliffWait
                && net.u.tether.st.cpuHoldPhase == kTetherCpuHoldLedge)
            {
                keepCpuOnLedge(game::fighterModules(cpuRef.fighter));
            }
            playDrillAudio(net.u.tether.act.sfxCue);
        }

        // =========================================================================
        // Drill 12: Bowser & Giga Bowser Heavy Armor Punish (2P)
        // =========================================================================
        static void stepBowserArmorDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                         const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                         const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            BowserArmorConfig cfg;
            cfg.cpuAttack = sc[0];
            cfg.attackDelay = sc[1];
            cfg.bowserPct = sc[2];
            cfg.side = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            BowserArmorInput& in = net.u.bowser.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnMotionKind = readMotionKind(hm);
            in.hmnHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.hmnAirborne = net.hmnAir;
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnHitDealt = (hmnTr != NULL && hmnTr->lastDealt.frame == frame && hmnTr->lastDealt.shield == 0u) ? 1u : 0u;
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.hmnDamage = net.hmnState.damage;
#ifdef __MWERKS__
            readBowserArmor(hm, in.noReactionActive, in.noReactionMode, in.noReactionTol);
#endif
            in.laBasic91 = workGetInt(hm, kBowserVarSmashCharge);
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuAirborne = net.cpuAir;
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
                in.cpuDamage = net.cpuState.damage;
            }
            in.manualReset = net.manualResetPending;

            if (bowserArmorStep(net.u.bowser.st, cfg, net.geom, in, net.u.bowser.act))
            {
                recordBestStreak(net.u.bowser.st.bestStreak);
            }
            setCpuCmd(net, net.u.bowser.act.cpuCmd.active, net.u.bowser.act.cpuCmd.buttons,
                      net.u.bowser.act.cpuCmd.stickX, net.u.bowser.act.cpuCmd.stickY);
            if (net.u.bowser.act.requestWarp != 0u)
            {
                float pct = net.u.bowser.act.applyHmnPercent != 0u ? net.u.bowser.act.hmnTargetPct : -1.0f;
                warpGroundClean(hmnRef, net.u.bowser.act.hmnWarpX, net.u.bowser.act.hmnWarpY, pct,
                                net.u.bowser.act.hmnWarpLr);
                if (haveCpu)
                {
                    warpGroundClean(cpuRef, net.u.bowser.act.cpuWarpX, net.u.bowser.act.cpuWarpY, 0.0f,
                                    net.u.bowser.act.cpuWarpLr);
                }
                startReadyBeat(net, false, net.u.bowser.act.hmnWarpX, net.u.bowser.act.hmnWarpY,
                               net.u.bowser.act.hmnWarpLr);
                finishDrillWarp(net, net.u.bowser.act.requestSuppressMask);
            }
            playDrillAudio(net.u.bowser.act.sfxCue);
        }

        // =========================================================================
        // Drill 13: Ganondorf Dead Man's Volley Reflect (2P)
        // =========================================================================
        static void stepGanonReflectDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                          const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                          const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            GanonReflectConfig cfg;
            cfg.cpuTiming = sc[0];
            cfg.distance = sc[1];
            cfg.mode = sc[2];
            cfg.side = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            GanonReflectInput& in = net.u.ganon.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnMotionKind = readMotionKind(hm);
            in.hmnHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.hmnAirborne = net.hmnAir;
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.hmnDamage = net.hmnState.damage;
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
                in.cpuDamage = net.cpuState.damage;
            }
#ifdef __MWERKS__
            readGanonProjectile(net, hmnRef, cpuRef, haveCpu, in);
            if (hm != NULL && game::isRamSpan(reinterpret_cast<u32>(hm->m_collisionReflectorModule), 0x54u))
            {
                const soCollisionShieldModuleImpl* refl =
                    reinterpret_cast<const soCollisionShieldModuleImpl*>(hm->m_collisionReflectorModule);
                if (refl->m_collisionOccurred != 0u)
                {
                    in.reflectorTriggered = 1u;
                }
            }
#endif
            in.manualReset = net.manualResetPending;

            if (ganonReflectStep(net.u.ganon.st, cfg, net.geom, in, net.u.ganon.act))
            {
                recordBestStreak(net.u.ganon.st.bestStreak);
            }
            setCpuCmd(net, net.u.ganon.act.cpuCmd.active, net.u.ganon.act.cpuCmd.buttons,
                      net.u.ganon.act.cpuCmd.stickX, net.u.ganon.act.cpuCmd.stickY);
            if (net.u.ganon.act.requestWarp != 0u)
            {
                net.hasPrevProjX = 0u;
                warpGroundClean(hmnRef, net.u.ganon.act.hmnWarpX, net.u.ganon.act.hmnWarpY, 0.0f,
                                net.u.ganon.act.hmnWarpLr);
                if (haveCpu)
                {
                    warpGroundClean(cpuRef, net.u.ganon.act.cpuWarpX, net.u.ganon.act.cpuWarpY, 0.0f,
                                    net.u.ganon.act.cpuWarpLr);
                }
                startReadyBeat(net, false, net.u.ganon.act.hmnWarpX, net.u.ganon.act.hmnWarpY,
                               net.u.ganon.act.hmnWarpLr);
                finishDrillWarp(net, net.u.ganon.act.requestSuppressMask);
            }
            playDrillAudio(net.u.ganon.act.sfxCue);
        }

        // =========================================================================
        // Drill 14: Mr. Game & Watch Bucket Brake Survival (Solo standby)
        // =========================================================================
        static void stepGnwBucketDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                       const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            GnwBucketConfig cfg;
            cfg.launchPower = sc[0];
            cfg.bucketFill = sc[1];
            cfg.side = sc[2];
            cfg.autoReset = sc[3];

            GnwBucketInput& in = net.u.gnwBucket.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            readControlSpeed(hm, in.vx, in.vy);
            in.laFloat19 = workGetFloat(hm, kGnwVarBucketFill);
            in.laBit114 = workIsFlag(hm, kGnwVarVertFloatLock);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (gnwBucketStep(net.u.gnwBucket.st, cfg, net.geom, in, net.u.gnwBucket.act))
            {
                recordBestStreak(net.u.gnwBucket.st.bestStreak);
            }
            net.warnKind = net.u.gnwBucket.act.fullBucketWarn != 0u ? static_cast<u8>(kCharWarnFullBucket)
                                                                    : static_cast<u8>(kCharWarnNone);
            if (net.u.gnwBucket.act.requestWarp != 0u)
            {
                warpAirClean(hmnRef, net.u.gnwBucket.act.warpX, net.u.gnwBucket.act.warpY, 85.0f,
                             net.u.gnwBucket.act.warpLr, true, false);
                // Hold G&W calmly in the ready hover beat first, then fire applySyntheticLaunch cleanly.
                startReadyBeat(net, true, net.u.gnwBucket.act.warpX, net.u.gnwBucket.act.warpY,
                               net.u.gnwBucket.act.warpLr, net.u.gnwBucket.act.applyLaunchVel != 0u,
                               net.u.gnwBucket.act.launchVx, net.u.gnwBucket.act.launchVy,
                               net.u.gnwBucket.act.launchHitstun);
                finishDrillWarp(net, net.u.gnwBucket.act.requestSuppressMask);
            }
            if (net.u.gnwBucket.act.writeWorkVars != 0u)
            {
                workSetFloat(hm, net.u.gnwBucket.act.setLaFloat19, kGnwVarBucketFill);
                workSetFlag(hm, net.u.gnwBucket.act.setLaBit114 != 0u, kGnwVarVertFloatLock);
            }
            playDrillAudio(net.u.gnwBucket.act.sfxCue);
        }

        // =========================================================================
        // Drill 15: Mr. Game & Watch Judge Parity Reaction (2P)
        // =========================================================================
        static void stepGnwJudgeDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                      const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                      const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            GnwJudgeConfig cfg;
            cfg.mode = sc[0];
            cfg.rollBias = sc[1];
            cfg.side = sc[2];
            cfg.autoReset = sc[3];

            GnwJudgeInput& in = net.u.gnwJudge.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnHitDealt = (hmnTr != NULL && hmnTr->lastDealt.frame == frame && hmnTr->lastDealt.shield == 0u) ? 1u : 0u;
            in.manualReset = net.manualResetPending;
            in.buttons = readControllerButtons(hm);
            in.triggerButtons = readControllerTrigger(hm);
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.laBasic67 = workGetInt(hm, kGnwVarJudgeNext);
            in.laBasic68 = workGetInt(hm, kGnwVarJudgeCur);
            in.raBit19 = workIsFlag(hm, kGnwVarJudgeSignBit);
            in.raBit33 = workIsFlag(hm, kGnwVarJudgeDotsBit);
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
                in.cpuDamage = net.cpuState.damage;
            }

            if (gnwJudgeStep(net.u.gnwJudge.st, cfg, net.geom, in, net.u.gnwJudge.act))
            {
                recordBestStreak(net.u.gnwJudge.st.bestStreak);
            }
            if (net.u.gnwJudge.act.requestWarp != 0u)
            {
                warpGroundClean(hmnRef, net.u.gnwJudge.act.hmnWarpX, net.u.gnwJudge.act.hmnWarpY, 0.0f,
                                net.u.gnwJudge.act.hmnWarpLr);
                if (haveCpu)
                {
                    warpGroundClean(cpuRef, net.u.gnwJudge.act.cpuWarpX, net.u.gnwJudge.act.cpuWarpY, 30.0f,
                                    net.u.gnwJudge.act.cpuWarpLr);
                }
                finishDrillWarp(net, net.u.gnwJudge.act.requestSuppressMask);
            }
            if (net.u.gnwJudge.act.writeWorkVars != 0u)
            {
                workSetInt(hm, net.u.gnwJudge.act.setLaBasic67, kGnwVarJudgeNext);
                workSetInt(hm, net.u.gnwJudge.act.setLaBasic68, kGnwVarJudgeCur);
            }
            else if (net.u.gnwJudge.act.writeNextOnly != 0u)
            {
                workSetInt(hm, net.u.gnwJudge.act.setLaBasic67, kGnwVarJudgeNext);
            }
            playDrillAudio(net.u.gnwJudge.act.sfxCue);
        }

        // =========================================================================
        // Drill 16: Mario Up-B Wall Jump Recovery (Solo)
        // =========================================================================
        static void stepMarioWallJumpDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                           const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind,
                                           s32 frame)
        {
            const u8* sc = charScratch();
            MarioWallJumpConfig cfg;
            cfg.depth = sc[0];
            cfg.doubleJump = sc[1];
            cfg.side = sc[2];
            cfg.autoReset = sc[3];

            MarioWallJumpInput& in = net.u.mario.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            in.animFrame = readMotionFrame(hm);
            in.laBit113 = workIsFlag(hm, kMarioVarAirSpentBit);
            in.laBit117 = workIsFlag(hm, kMarioVarWallArmBit);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (marioWallJumpStep(net.u.mario.st, cfg, net.geom, in, net.u.mario.act))
            {
                recordBestStreak(net.u.mario.st.bestStreak);
            }
            if (net.u.mario.act.requestWarp != 0u)
            {
                warpAirClean(hmnRef, net.u.mario.act.warpX, net.u.mario.act.warpY, 0.0f, net.u.mario.act.warpLr, true,
                             net.u.mario.act.spendDoubleJump != 0u);
                if (net.u.mario.act.clearLaBit113 != 0u)
                {
                    workSetFlag(hm, false, kMarioVarAirSpentBit);
                }
                net.warnKind = net.u.mario.act.stageLacksWall != 0u ? static_cast<u8>(kCharWarnNoWall)
                                                                    : static_cast<u8>(kCharWarnNone);
                startReadyBeat(net, true, net.u.mario.act.warpX, net.u.mario.act.warpY, net.u.mario.act.warpLr);
                finishDrillWarp(net, net.u.mario.act.requestSuppressMask);
            }
            playDrillAudio(net.u.mario.act.sfxCue);
        }

        // =========================================================================
        // Drill 17: Knuckles Wall Climb Recovery (Solo)
        // =========================================================================
        static void stepKnucklesClimbDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                           const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind,
                                           s32 frame)
        {
            const u8* sc = charScratch();
            KnucklesClimbConfig cfg;
            cfg.spawnMode = sc[0];
            cfg.doubleJump = sc[1];
            cfg.side = sc[2];
            cfg.autoReset = sc[3];

            KnucklesClimbInput& in = net.u.knux.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            in.laBit70 = workIsFlag(hm, kKnuxVarClingLatch);
            in.laBasic89 = workGetInt(hm, kKnuxVarGlideLatch);
            in.raBasic2 = workGetInt(hm, kKnuxVarSubState);
            in.raBasic3 = workGetInt(hm, kKnuxVarGlideFuel);
            in.raBasic5 = workGetInt(hm, kKnuxVarStamina);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (knucklesClimbStep(net.u.knux.st, cfg, net.geom, in, net.u.knux.act))
            {
                recordBestStreak(net.u.knux.st.bestStreak);
            }
            if (net.u.knux.act.staminaWarn != 0u)
            {
                net.warnKind = kCharWarnLowStamina;
            }
            else if (net.u.knux.act.stageLacksWall != 0u)
            {
                net.warnKind = kCharWarnNoWall;
            }
            else if (net.warnKind == kCharWarnLowStamina)
            {
                net.warnKind = kCharWarnNone;
            }
            if (net.u.knux.act.requestWarp != 0u)
            {
                warpAirClean(hmnRef, net.u.knux.act.warpX, net.u.knux.act.warpY, 0.0f, net.u.knux.act.warpLr, true,
                             net.u.knux.act.spendDoubleJump != 0u);
                if (net.u.knux.act.clearLatches != 0u)
                {
                    workSetInt(hm, 0, kKnuxVarGlideLatch);
                    workSetFlag(hm, false, kKnuxVarClingLatch);
                }
                net.warnKind = net.u.knux.act.stageLacksWall != 0u ? static_cast<u8>(kCharWarnNoWall)
                                                                   : static_cast<u8>(kCharWarnNone);
                startReadyBeat(net, true, net.u.knux.act.warpX, net.u.knux.act.warpY, net.u.knux.act.warpLr);
                finishDrillWarp(net, net.u.knux.act.requestSuppressMask);
            }
            playDrillAudio(net.u.knux.act.sfxCue);
        }

        // =========================================================================
        // Drill 18: Ice Climbers Split-Nana Belay Recovery (Solo)
        // =========================================================================
        static void stepIcBelayDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                     const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            IcBelayConfig cfg;
            cfg.splitMode = sc[0];
            cfg.doubleJump = sc[1];
            cfg.side = sc[2];
            cfg.autoReset = sc[3];

            IcBelayInput& in = net.u.icBelay.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.popoStatus = static_cast<s16>(net.hmnState.status);
            in.popoHitstun = static_cast<s16>(net.hmnState.hitstun);
            in.popoAirborne = net.hmnAir;
            in.popoOutOfPlay = net.hmnOop;
            in.popoX = net.hmnState.x;
            in.popoY = net.hmnState.y;
            in.raBit16 = workIsFlag(hm, kBelayVarLinkBit);
            copyTrackerEvents(hmnTr, in.popoEvents, in.popoEventCount);

            Fighter* nana = NULL;
#ifdef __MWERKS__
            nana = resolveIcPartner(hmnRef);
#endif
            in.partnerMissingForever = (nana == NULL) ? 1u : 0u;
            if (nana != NULL)
            {
                const soModuleEnumeration* pm = game::fighterModules(nana);
                if (pm != NULL && game::isRam(pm->m_statusModule))
                {
                    int pSt = game::fighterStatus(pm);
                    in.nanaStatus = static_cast<s16>(pSt);
                    in.nanaOutOfPlay = game::outOfPlay(pSt) ? 1u : 0u;
                    in.hasPartner = (nana->isActive() && in.nanaOutOfPlay == 0u) ? 1u : 0u;
                    const game::Tracked* nanaTr = findTrackedByFighter(nana);
                    if (nanaTr != NULL)
                    {
                        in.nanaHitstun = nanaTr->cur.hitstun;
                        copyTrackerEvents(nanaTr, in.nanaEvents, in.nanaEventCount);
                    }
                    if (game::isRam(pm->m_postureModule))
                    {
                        Vec3f np = pm->m_postureModule->getPos();
                        if (math::isFinitef(np.m_x) && math::isFinitef(np.m_y))
                        {
                            in.nanaX = np.m_x;
                            in.nanaY = np.m_y;
                        }
                    }
                }
            }
            in.manualReset = net.manualResetPending;

            if (icBelayStep(net.u.icBelay.st, cfg, net.geom, in, net.u.icBelay.act))
            {
                recordBestStreak(net.u.icBelay.st.bestStreak);
            }
            if (net.u.icBelay.act.requestNanaRepair != 0u)
            {
                net.nanaRepairPending = 1u;
            }
            if (net.u.icBelay.act.requestWarp != 0u)
            {
                game::FighterRef popoOnly = hmnRef;
                popoOnly.partner = NULL;
                warpAirClean(popoOnly, net.u.icBelay.act.popoWarpX, net.u.icBelay.act.popoWarpY, 0.0f,
                             net.u.icBelay.act.popoWarpLr, true, net.u.icBelay.act.spendDoubleJump != 0u);
#ifdef __MWERKS__
                if (nana != NULL)
                {
                    if (reviveAndWarpNana(hmnRef, nana, net.u.icBelay.act.nanaWarpX, net.u.icBelay.act.nanaWarpY,
                                          net.u.icBelay.act.nanaWarpLr))
                    {
                        net.nanaRepairPending = 0u;
                    }
                    else
                    {
                        net.nanaRepairPending = 1u;
                    }
                }
#endif
                net.readyPinNana = (net.nanaRepairPending == 0u) ? 1u : 0u;
                net.readyNanaX = net.u.icBelay.act.nanaWarpX;
                net.readyNanaY = net.u.icBelay.act.nanaWarpY;
                startReadyBeat(net, true, net.u.icBelay.act.popoWarpX, net.u.icBelay.act.popoWarpY,
                               net.u.icBelay.act.popoWarpLr);
                finishDrillWarp(net, net.u.icBelay.act.requestSuppressMask);
            }
            else if (net.nanaRepairPending != 0u && nana != NULL && net.hmnOop == 0u)
            {
#ifdef __MWERKS__
                CharDrillStageBounds b;
                charDrillStageBounds(net.geom, b);
                const bool rightSide = (net.u.icBelay.st.activeSide == kCharSideRight);
                const float ledgeX = rightSide ? b.rightX : b.leftX;
                const float outward = rightSide ? 1.0f : -1.0f;
                const float nx = math::clampf(ledgeX - outward * 6.0f, b.leftX + 6.0f, b.rightX - 6.0f);
                if (reviveAndWarpNana(hmnRef, nana, nx, b.floorY, outward))
                {
                    net.nanaRepairPending = 0u;
                }
#endif
            }
            playDrillAudio(net.u.icBelay.act.sfxCue);
        }

        // =========================================================================
        // Drill 19: Lucas PSI Magnet Juggling (2P)
        // =========================================================================
        static void stepLucasMagnetDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                         const game::FighterRef& cpuRef, bool haveCpu, const soModuleEnumeration* hm,
                                         const game::Tracked* hmnTr, int ftKind, s32 frame)
        {
            const u8* sc = charScratch();
            LucasMagnetConfig cfg;
            cfg.goal = sc[0];
            cfg.cpuPct = sc[1];
            cfg.cpuDi = sc[2];
            cfg.side = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            // Keep CPU DI aligned with Tab-0 knob inside Layer-2 curated isolation.
            cpu::CpuOptions& co = main::settings().cpu.options;
            co.control = cpu::kControlLab;
            co.behavior = cpu::kBehaviorStand;
            co.recovery = cpu::kRecoveryOff;
            co.tdi = (cfg.cpuDi == kLucasDiSurvival)
                         ? cpu::kTdiSurvival
                         : ((cfg.cpuDi == kLucasDiRandom) ? cpu::kTdiRandom : cpu::kTdiNone);

            LucasMagnetInput& in = net.u.lucasMag.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.hmnStatus = static_cast<s16>(net.hmnState.status);
            in.hmnMotionKind = readMotionKind(hm);
            in.hmnHitlag = hmnTr != NULL ? hmnTr->cur.hitlag : 0;
            in.hmnAirborne = net.hmnAir;
            in.hmnOutOfPlay = net.hmnOop;
            in.hmnHitDealt = (hmnTr != NULL && hmnTr->lastDealt.frame == frame && hmnTr->lastDealt.shield == 0u) ? 1u : 0u;
            in.hmnX = net.hmnState.x;
            in.hmnY = net.hmnState.y;
            in.raBit33 = workIsFlag(hm, kLucasVarDjcBit);
            copyTrackerEvents(hmnTr, in.hmnEvents, in.hmnEventCount);
            if (haveCpu)
            {
                in.cpuStatus = static_cast<s16>(net.cpuState.status);
                in.cpuHitstun = static_cast<s16>(net.cpuState.hitstun);
                in.cpuOutOfPlay = net.cpuOop;
                in.cpuX = net.cpuState.x;
                in.cpuY = net.cpuState.y;
                in.cpuDamage = net.cpuState.damage;
            }
            in.manualReset = net.manualResetPending;

            if (lucasMagnetStep(net.u.lucasMag.st, cfg, net.geom, in, net.u.lucasMag.act))
            {
                recordBestStreak(net.u.lucasMag.st.bestStreak);
            }
            if (net.u.lucasMag.act.requestWarp != 0u)
            {
                warpGroundClean(hmnRef, net.u.lucasMag.act.hmnWarpX, net.u.lucasMag.act.hmnWarpY, 0.0f,
                                net.u.lucasMag.act.hmnWarpLr);
                if (haveCpu)
                {
                    float cpuPct = net.u.lucasMag.act.applyCpuPercent != 0u ? net.u.lucasMag.act.cpuTargetPct : 30.0f;
                    warpGroundClean(cpuRef, net.u.lucasMag.act.cpuWarpX, net.u.lucasMag.act.cpuWarpY, cpuPct,
                                    net.u.lucasMag.act.cpuWarpLr);
                }
                finishDrillWarp(net, net.u.lucasMag.act.requestSuppressMask);
            }
            playDrillAudio(net.u.lucasMag.act.sfxCue);
        }

        // =========================================================================
        // Drill 20: Pikachu Quick Attack Cancel & 2-Zip (Solo)
        // =========================================================================
        static void stepPikaQacDrill(CharTrainingNet& net, const game::FighterRef& hmnRef,
                                     const soModuleEnumeration* hm, const game::Tracked* hmnTr, int ftKind,
                                     s32 frame)
        {
            const u8* sc = charScratch();
            PikaQacConfig cfg;
            cfg.setup = sc[0];
            cfg.goal = sc[1];
            cfg.side = sc[2];
            cfg.doubleJump = sc[3];
            cfg.autoReset = sc[4];
            cfg.pad = 0u;

            PikaQacInput& in = net.u.pika.in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            in.ftKind = ftKind;
            in.status = static_cast<s16>(net.hmnState.status);
            in.motionKind = readMotionKind(hm);
            in.hitstun = static_cast<s16>(net.hmnState.hitstun);
            in.airborne = net.hmnAir;
            in.outOfPlay = net.hmnOop;
            in.manualReset = net.manualResetPending;
            in.x = net.hmnState.x;
            in.y = net.hmnState.y;
            readSumSpeed(hm, in.vx, in.vy);
            in.raBasic0 = workGetInt(hm, kPikaVarZipCount);
            in.raBit28 = workIsFlag(hm, kPikaVarQacBit);
            copyTrackerEvents(hmnTr, in.events, in.eventCount);

            if (pikaQacStep(net.u.pika.st, cfg, net.geom, in, net.u.pika.act))
            {
                recordBestStreak(net.u.pika.st.bestStreak);
            }
            if (net.u.pika.act.requestWarp != 0u)
            {
                if (net.u.pika.act.warpAirborne != 0u)
                {
                    warpAirClean(hmnRef, net.u.pika.act.warpX, net.u.pika.act.warpY, 0.0f, net.u.pika.act.warpLr,
                                 true, net.u.pika.act.spendDoubleJump != 0u);
                    startReadyBeat(net, true, net.u.pika.act.warpX, net.u.pika.act.warpY,
                                   net.u.pika.act.warpLr);
                }
                else
                {
                    warpGroundClean(hmnRef, net.u.pika.act.warpX, net.u.pika.act.warpY, 0.0f,
                                    net.u.pika.act.warpLr);
                }
                finishDrillWarp(net, net.u.pika.act.requestSuppressMask);
            }
            playDrillAudio(net.u.pika.act.sfxCue);
        }

        static CharDrillPanelB* activePanelB(CharTrainingNet& net)
        {
            switch (net.drillId)
            {
            case kCharDrillSnakeC4: return &net.u.snake.st.panelB;
            case kCharDrillOlimarPikmin: return &net.u.olimar.panelB;
            case kCharDrillWolfFlash: return &net.u.wolf.st.panelB;
            case kCharDrillLucarioAsc: return &net.u.lucario.st.panelB;
            case kCharDrillLuigiMisfire: return &net.u.luigi.st.panelB;
            case kCharDrillIcHandoff: return &net.u.ic.st.panelB;
            case kCharDrillBombRecovery: return &net.u.bomb.st.panelB;
            case kCharDrillPkt2Recovery: return &net.u.pkt.st.panelB;
            case kCharDrillYoshiArmor: return &net.u.yoshi.st.panelB;
            case kCharDrillSpacieShorten: return &net.u.spacie.st.panelB;
            case kCharDrillTetherSurvival: return &net.u.tether.st.panelB;
            case kCharDrillBowserArmor: return &net.u.bowser.st.panelB;
            case kCharDrillGanonReflect: return &net.u.ganon.st.panelB;
            case kCharDrillGnwBucketBrake: return &net.u.gnwBucket.st.panelB;
            case kCharDrillGnwJudge: return &net.u.gnwJudge.st.panelB;
            case kCharDrillMarioWallJump: return &net.u.mario.st.panelB;
            case kCharDrillKnucklesClimb: return &net.u.knux.st.panelB;
            case kCharDrillIcBelay: return &net.u.icBelay.st.panelB;
            case kCharDrillLucasMagnet: return &net.u.lucasMag.st.panelB;
            case kCharDrillPikaQac: return &net.u.pika.st.panelB;
            default: return NULL;
            }
        }

        static void activeDrillPhasePtr(CharTrainingNet& net, u8*& outPhase, u8*& outTimer, bool& outAutoResetOff)
        {
            const u8* sc = charScratch();
            outPhase = NULL;
            outTimer = NULL;
            outAutoResetOff = false;
            switch (net.drillId)
            {
            case kCharDrillSnakeC4:        outPhase = &net.u.snake.st.phase;     outTimer = &net.u.snake.st.phaseTimer;     outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillOlimarPikmin:   outPhase = &net.u.olimar.phase;       outTimer = &net.u.olimar.phaseTimer;       outAutoResetOff = (sc[4] == kOliResetManual); break;
            case kCharDrillWolfFlash:      outPhase = &net.u.wolf.st.phase;      outTimer = &net.u.wolf.st.phaseTimer;      outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillLucarioAsc:     outPhase = &net.u.lucario.st.phase;   outTimer = &net.u.lucario.st.phaseTimer;   outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillLuigiMisfire:   outPhase = &net.u.luigi.st.phase;     outTimer = &net.u.luigi.st.phaseTimer;     outAutoResetOff = (sc[5] == 0u); break;
            case kCharDrillIcHandoff:      outPhase = &net.u.ic.st.phase;        outTimer = &net.u.ic.st.phaseTimer;        outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillBombRecovery:   outPhase = &net.u.bomb.st.phase;      outTimer = &net.u.bomb.st.phaseTimer;      outAutoResetOff = (sc[5] == 0u); break;
            case kCharDrillPkt2Recovery:   outPhase = &net.u.pkt.st.phase;       outTimer = &net.u.pkt.st.phaseTimer;       outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillYoshiArmor:     outPhase = &net.u.yoshi.st.phase;     outTimer = &net.u.yoshi.st.phaseTimer;     outAutoResetOff = (sc[5] == kYoshiResetManual); break;
            case kCharDrillSpacieShorten:  outPhase = &net.u.spacie.st.phase;    outTimer = &net.u.spacie.st.phaseTimer;    outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillTetherSurvival: outPhase = &net.u.tether.st.phase;    outTimer = &net.u.tether.st.phaseTimer;    outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillBowserArmor:    outPhase = &net.u.bowser.st.phase;    outTimer = &net.u.bowser.st.phaseTimer;    outAutoResetOff = (sc[4] == kBowserResetManual); break;
            case kCharDrillGanonReflect:   outPhase = &net.u.ganon.st.phase;     outTimer = &net.u.ganon.st.phaseTimer;     outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillGnwBucketBrake: outPhase = &net.u.gnwBucket.st.phase; outTimer = &net.u.gnwBucket.st.phaseTimer; outAutoResetOff = (sc[3] == 0u); break;
            case kCharDrillGnwJudge:       outPhase = &net.u.gnwJudge.st.phase;  outTimer = &net.u.gnwJudge.st.phaseTimer;  outAutoResetOff = (sc[3] == 0u); break;
            case kCharDrillMarioWallJump:  outPhase = &net.u.mario.st.phase;     outTimer = &net.u.mario.st.phaseTimer;     outAutoResetOff = (sc[3] == 0u); break;
            case kCharDrillKnucklesClimb:  outPhase = &net.u.knux.st.phase;      outTimer = &net.u.knux.st.phaseTimer;      outAutoResetOff = (sc[3] == 0u); break;
            case kCharDrillIcBelay:        outPhase = &net.u.icBelay.st.phase;   outTimer = &net.u.icBelay.st.phaseTimer;   outAutoResetOff = (sc[3] == 0u); break;
            case kCharDrillLucasMagnet:    outPhase = &net.u.lucasMag.st.phase;  outTimer = &net.u.lucasMag.st.phaseTimer;  outAutoResetOff = (sc[4] == 0u); break;
            case kCharDrillPikaQac:        outPhase = &net.u.pika.st.phase;      outTimer = &net.u.pika.st.phaseTimer;      outAutoResetOff = (sc[4] == 0u); break;
            default: break;
            }
        }

        static void syncDebugBlock(CharTrainingNet& net, const soModuleEnumeration* hm)
        {
#if TM_TEST_TELEMETRY
            CharTrainingDebugBlock& d = net.debug;
            d.magic = kCharTrainDebugMagic;
            d.frame = game::frameCounter();
            d.active = net.active;
            d.drillId = net.drillId;
            d.soloStandby = net.soloStandby;
            d.overlayForced = net.overlayForced;
            d.warpCount = net.warpCount;
            d.sfxCount = net.sfxCount;
            d.bombSpawns = net.bombSpawns;
            d.hmnFtKind = net.lastHmnFtKind;
            d.pickerOpen = net.pickerOpen;
            d.readyHover = net.readyFrames > 0u ? 1u : 0u;
            d.luigiLa91 = -1;
            d.luigiLa53 = -1;
            if (net.drillId == kCharDrillLuigiMisfire && hm != NULL && game::isRam(hm->m_workManageModule))
            {
                d.luigiLa91 = hm->m_workManageModule->getInt(kLuigiVarCount);
                d.luigiLa53 = hm->m_workManageModule->getInt(kVarLuigiWaitGuard);
            }
            switch (net.drillId)
            {
            case kCharDrillPkt2Recovery:
                d.repPhase = net.u.pkt.st.phase; d.lastOutcome = net.u.pkt.st.lastOutcome;
                d.streak = net.u.pkt.st.streak; d.bestStreak = net.u.pkt.st.bestStreak; d.attempts = static_cast<u16>(net.u.pkt.st.attempts);
                break;
            case kCharDrillBombRecovery:
                d.repPhase = net.u.bomb.st.phase; d.lastOutcome = net.u.bomb.st.lastOutcome;
                d.streak = net.u.bomb.st.streak; d.bestStreak = net.u.bomb.st.bestStreak; d.attempts = static_cast<u16>(net.u.bomb.st.attempts);
                break;
            case kCharDrillIcHandoff:
                d.repPhase = net.u.ic.st.phase; d.lastOutcome = net.u.ic.st.lastOutcome;
                d.streak = net.u.ic.st.streak; d.bestStreak = net.u.ic.st.bestChain; d.attempts = static_cast<u16>(net.u.ic.st.attempts);
                d.nanaPresent = net.u.ic.in.hasPartner;
                break;
            case kCharDrillYoshiArmor:
                d.repPhase = net.u.yoshi.st.phase; d.lastOutcome = net.u.yoshi.st.lastOutcome;
                d.streak = net.u.yoshi.st.streak; d.bestStreak = net.u.yoshi.st.bestStreak; d.attempts = static_cast<u16>(net.u.yoshi.st.attempts);
                break;
            case kCharDrillLuigiMisfire:
                d.repPhase = net.u.luigi.st.phase; d.lastOutcome = net.u.luigi.st.lastOutcome;
                d.streak = net.u.luigi.st.streak; d.bestStreak = net.u.luigi.st.bestStreak; d.attempts = static_cast<u16>(net.u.luigi.st.attempts);
                break;
            case kCharDrillSnakeC4:
                d.repPhase = net.u.snake.st.phase; d.lastOutcome = net.u.snake.st.lastOutcome;
                d.streak = net.u.snake.st.streak; d.bestStreak = net.u.snake.st.bestStreak; d.attempts = static_cast<u16>(net.u.snake.st.attempts);
                break;
            case kCharDrillOlimarPikmin:
                d.repPhase = net.u.olimar.phase; d.lastOutcome = net.u.olimar.comboHits;
                d.streak = net.u.olimar.streak; d.bestStreak = net.u.olimar.bestStreak; d.attempts = static_cast<u16>(net.u.olimar.attempts);
                break;
            case kCharDrillWolfFlash:
                d.repPhase = net.u.wolf.st.phase; d.lastOutcome = net.u.wolf.st.lastOutcome;
                d.streak = net.u.wolf.st.streak; d.bestStreak = net.u.wolf.st.bestStreak; d.attempts = static_cast<u16>(net.u.wolf.st.attempts);
                break;
            case kCharDrillLucarioAsc:
                d.repPhase = net.u.lucario.st.phase; d.lastOutcome = net.u.lucario.st.core.last.grade;
                d.streak = net.u.lucario.st.streak; d.bestStreak = net.u.lucario.st.bestStreak; d.attempts = static_cast<u16>(net.u.lucario.st.attempts);
                break;
            case kCharDrillSpacieShorten:
                d.repPhase = net.u.spacie.st.phase; d.lastOutcome = net.u.spacie.st.lastOutcome;
                d.streak = net.u.spacie.st.streak; d.bestStreak = net.u.spacie.st.bestStreak; d.attempts = static_cast<u16>(net.u.spacie.st.attempts);
                break;
            case kCharDrillTetherSurvival:
                d.repPhase = net.u.tether.st.phase; d.lastOutcome = net.u.tether.st.lastOutcome;
                d.streak = net.u.tether.st.streak; d.bestStreak = net.u.tether.st.bestStreak; d.attempts = static_cast<u16>(net.u.tether.st.attempts);
                break;
            case kCharDrillBowserArmor:
                d.repPhase = net.u.bowser.st.phase; d.lastOutcome = net.u.bowser.st.lastOutcome;
                d.streak = net.u.bowser.st.streak; d.bestStreak = net.u.bowser.st.bestStreak; d.attempts = static_cast<u16>(net.u.bowser.st.attempts);
                break;
            case kCharDrillGanonReflect:
                d.repPhase = net.u.ganon.st.phase; d.lastOutcome = net.u.ganon.st.lastOutcome;
                d.streak = net.u.ganon.st.streak; d.bestStreak = net.u.ganon.st.bestStreak; d.attempts = static_cast<u16>(net.u.ganon.st.attempts);
                break;
            case kCharDrillGnwBucketBrake:
                d.repPhase = net.u.gnwBucket.st.phase; d.lastOutcome = net.u.gnwBucket.st.lastOutcome;
                d.streak = net.u.gnwBucket.st.streak; d.bestStreak = net.u.gnwBucket.st.bestStreak; d.attempts = static_cast<u16>(net.u.gnwBucket.st.attempts);
                break;
            case kCharDrillGnwJudge:
                d.repPhase = net.u.gnwJudge.st.phase; d.lastOutcome = net.u.gnwJudge.st.lastOutcome;
                d.streak = net.u.gnwJudge.st.streak; d.bestStreak = net.u.gnwJudge.st.bestStreak; d.attempts = static_cast<u16>(net.u.gnwJudge.st.attempts);
                break;
            case kCharDrillMarioWallJump:
                d.repPhase = net.u.mario.st.phase; d.lastOutcome = net.u.mario.st.lastOutcome;
                d.streak = net.u.mario.st.streak; d.bestStreak = net.u.mario.st.bestStreak; d.attempts = static_cast<u16>(net.u.mario.st.attempts);
                break;
            case kCharDrillKnucklesClimb:
                d.repPhase = net.u.knux.st.phase; d.lastOutcome = net.u.knux.st.lastOutcome;
                d.streak = net.u.knux.st.streak; d.bestStreak = net.u.knux.st.bestStreak; d.attempts = static_cast<u16>(net.u.knux.st.attempts);
                break;
            case kCharDrillIcBelay:
                d.repPhase = net.u.icBelay.st.phase; d.lastOutcome = net.u.icBelay.st.lastOutcome;
                d.streak = net.u.icBelay.st.streak; d.bestStreak = net.u.icBelay.st.bestStreak; d.attempts = static_cast<u16>(net.u.icBelay.st.attempts);
                d.nanaPresent = net.u.icBelay.in.hasPartner;
                break;
            case kCharDrillLucasMagnet:
                d.repPhase = net.u.lucasMag.st.phase; d.lastOutcome = net.u.lucasMag.st.lastOutcome;
                d.streak = net.u.lucasMag.st.streak; d.bestStreak = net.u.lucasMag.st.bestStreak; d.attempts = static_cast<u16>(net.u.lucasMag.st.attempts);
                break;
            case kCharDrillPikaQac:
                d.repPhase = net.u.pika.st.phase; d.lastOutcome = net.u.pika.st.lastOutcome;
                d.streak = net.u.pika.st.streak; d.bestStreak = net.u.pika.st.bestStreak; d.attempts = static_cast<u16>(net.u.pika.st.attempts);
                break;
            default:
                d.repPhase = kRepIdle;
                break;
            }
            const CharDrillPanelB* pb = activePanelB(net);
            if (pb != NULL && pb->valid != 0u)
            {
                d.panelValid = 1u;
                charDrillCopyStr(d.panelVal0, static_cast<int>(sizeof(d.panelVal0)), pb->value[0]);
                charDrillCopyStr(d.panelVal1, static_cast<int>(sizeof(d.panelVal1)), pb->value[1]);
            }
            else
            {
                d.panelValid = 0u;
                d.panelVal0[0] = '\0';
                d.panelVal1[0] = '\0';
            }
#else
            (void)net;
            (void)hm;
#endif
        }

        static void bindDrillForFighter(CharTrainingNet& net, int ftKind, bool forceReinstall, bool showPicker = true)
        {
            const bool fighterChanged = (net.lastHmnFtKind != ftKind);
            if (fighterChanged)
            {
                net.drillVariant = 0u;
            }
            CharDrillId nextDrill = charDrillForFighterVariant(ftKind, net.drillVariant);
            if (!forceReinstall && !fighterChanged && net.menuInstalled != 0u)
            {
                return;
            }
            net.lastHmnFtKind = ftKind;
            net.drillId = static_cast<u8>(nextDrill);
            loadDefaultScratchForDrill(net.drillId);
            if (charDrillCountForFighter(ftKind) > 1u)
            {
                charScratch()[7] = net.drillVariant;
            }
            resetActiveEngine(net, false);
            net.didFirstWarp = 0u;
            net.shortcutHintTimer = kShortcutHintFrames;
            net.hudFade = 0u;
            curatedMenuInstall(kCurModeCharTraining, &kCharMenuCb);
            curatedMenuSyncDynamic();
            net.menuInstalled = 1u;
            if (showPicker && nextDrill != kCharDrillNone)
            {
                openDrillPicker(net, false);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void charTrainingAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = &s_netBuf;
        s_net->lastHmnFtKind = -1;
        s_net->spawnedBombId = kBombNoInstanceId;
        s_net->padFresh = 1u;

        drills::Session* sess = drills::sessionIn(main::services().settings());
        if (sess == NULL || sess->drill != drills::kDrillCharTraining)
        {
            return;
        }

        s_net->active = 1u;
        s_net->savedOverlay = main::settings().inputViewerOpts.fighterTechOverlay;
        savestate::setModeBlocked(true);
        fighterSwapSetCastFilter(charTrainingCastFilter);
        curatedIsolationEnterRuntime(curatedMenuIsolationAllow(kCurModeCharTraining, false));
        // Auto-enable Fighter-Specific Tech visual overlay non-destructively.
        main::settings().inputViewerOpts.fighterTechOverlay = 1u;
        s_net->overlayForced = 1u;
        s_net->shortcutHintTimer = kShortcutHintFrames;
        curatedMenuInstall(kCurModeCharTraining, &kCharMenuCb);
        curatedMenuSyncDynamic();
        s_net->menuInstalled = 1u;
        syncDebugBlock(*s_net, NULL);
    }

    void charTrainingDetach()
    {
        if (s_net == NULL)
        {
            return;
        }
        if (s_net->active != 0u)
        {
            if (s_net->pickerPaused != 0u)
            {
                game::setGameplayPaused(false);
                s_net->pickerPaused = 0u;
            }
#ifdef __MWERKS__
            cleanupTrackedBomb(*s_net);
            cleanupDrillArticles(*s_net);
#endif
            savestate::setModeBlocked(false);
            fighterSwapSetCastFilter(NULL);
            if (s_net->overlayForced != 0u)
            {
                main::settings().inputViewerOpts.fighterTechOverlay = s_net->savedOverlay;
                s_net->overlayForced = 0u;
            }
            curatedMenuUninstall();
            curatedIsolationExitRuntime();
        }
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = NULL;
    }

    void charTrainingSavedView(main::Settings& out)
    {
        if (s_net != NULL && s_net->active != 0u && s_net->overlayForced != 0u)
        {
            // Keep Home Lab's clean Off default intact on SD when auto-wired here.
            out.inputViewerOpts.fighterTechOverlay = s_net->savedOverlay;
        }
    }

    void charTrainingReset()
    {
        if (s_net != NULL && s_net->active != 0u)
        {
            resetActiveEngine(*s_net, true);
            s_net->manualResetPending = 1u;
        }
    }

    void charTrainingPrepareSwap()
    {
        if (s_net != NULL && s_net->active != 0u)
        {
            if (s_net->pickerPaused != 0u)
            {
                game::setGameplayPaused(false);
                s_net->pickerPaused = 0u;
            }
            s_net->pickerOpen = 0u;
            olimarLabPrepareSwap();
            resetActiveEngine(*s_net, false);
            s_net->lastHmnFtKind = -1;
        }
    }

    void charTrainingOnFighterSwap()
    {
        if (s_net != NULL && s_net->active != 0u)
        {
            s_net->lastHmnFtKind = -1;
            s_net->manualResetPending = 1u;
        }
    }

    bool charTrainingCpuInStandby()
    {
        return s_net != NULL && s_net->active != 0u && isSoloDrill(s_net->drillId);
    }

    bool charTrainingActive()
    {
        return s_net != NULL && s_net->active != 0u;
    }

    void charTrainingOnRender(const game::MatchState& match)
    {
        if (s_net == NULL || s_net->active == 0u || !match.training || fighterSwapBusy())
        {
            return;
        }
        if (match.paused || lab::menuOpen())
        {
            s_net->wasPaused = 1u;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        if (n <= 0)
        {
            return;
        }
        if (s_net->lastHmnFtKind < 0)
        {
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu)
                {
                    int fk = game::fighterKind(refs[i].entryId, false);
                    if (fk >= 0)
                    {
                        bindDrillForFighter(*s_net, fk, true, true);
                        syncDebugBlock(*s_net, NULL);
                    }
                    break;
                }
            }
        }
        const bool wantStandby = isSoloDrill(s_net->drillId);
        if (!match.running && wantStandby)
        {
            liveGeometry(s_net->geom, false, false);
            putCpuStandby(refs, n, true, s_net->geom, false, true);
            s_net->soloStandby = 1u;
        }
        if (s_net->soloStandby != 0u)
        {
            for (int i = 0; i < n; i++)
            {
                if (refs[i].cpu)
                {
                    ui::hidePlayerDamageHud(refs[i].playerNo);
                }
            }
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void charTrainingFrame()
    {
        if (s_net == NULL || s_net->active == 0u)
        {
            return;
        }
        CharTrainingNet& net = *s_net;
        game::MatchState m = game::matchState();
        if (m.paused || lab::menuOpen())
        {
            net.wasPaused = 1u;
            return;
        }
        if (!m.running || !m.training || fighterSwapBusy() || net.pickerOpen != 0u)
        {
            return;
        }
        if (net.wasPaused != 0u)
        {
            net.wasPaused = 0u;
            memset(&net.activeCpuCmd, 0, sizeof(net.activeCpuCmd));
            latchWarpButtonSuppress(net, kCdBtnAllAction);
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        game::FighterRef hmnRef, cpuRef;
        bool haveHmn = false, haveCpu = false;
        findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu);
        if (!haveHmn)
        {
            return;
        }

        int ftKind = game::fighterKind(hmnRef.entryId, false);
        if (ftKind < 0)
        {
            return;
        }
        if (ftKind != net.lastHmnFtKind || net.menuInstalled == 0u)
        {
            bindDrillForFighter(net, ftKind, true, true);
            if (net.pickerOpen != 0u)
            {
                syncDebugBlock(net, NULL);
                return;
            }
        }

        liveGeometry(net.geom, false, false);
        const bool wantStandby = isSoloDrill(net.drillId);
        if (wantStandby)
        {
            // Keep pinning standby CPU above the camera frustum every frame (matches drill_practice_driver).
            putCpuStandby(refs, n, true, net.geom, false, true);
            net.soloStandby = 1u;
        }
        else if (net.soloStandby != 0u)
        {
            putCpuStandby(refs, n, false, net.geom, false, true);
            net.soloStandby = 0u;
        }

        if (!game::readState(hmnRef, net.hmnState))
        {
            return;
        }
        if (haveCpu && !wantStandby)
        {
            haveCpu = game::readState(cpuRef, net.cpuState);
        }

        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        const soModuleEnumeration* cm = (haveCpu && !wantStandby) ? game::fighterModules(cpuRef.fighter) : NULL;

        // Ready hover / grounded neutral-gate beat right after a warp: prevents instant
        // offstage drops and Frame-1 CPU swings, while allowing early cancel on fresh input.
        if (net.readyFrames > 0u)
        {
            if (net.manualResetPending != 0u)
            {
                net.readyFrames = 0u;
                net.readyHasLaunch = 0u;
                net.readyPinNana = 0u;
                net.readySkipSettle = 0u;
            }
            else
            {
                bool earlyCancel = false;
                const u8 elapsed = net.readyTotalFrames > net.readyFrames
                                       ? static_cast<u8>(net.readyTotalFrames - net.readyFrames)
                                       : 0u;
                if (net.readyAirborne != 0u && net.readyHasLaunch == 0u && elapsed >= 6u
                    && hm != NULL && game::isRam(hm->m_controllerModule))
                {
                    u32 trig = hm->m_controllerModule->getTrigger().m_mask;
                    float sx = hm->m_controllerModule->getStickX();
                    float sy = hm->m_controllerModule->getStickY();
                    if ((trig & kCdBtnAllAction) != 0u || math::absf(sx) > 0.45f || math::absf(sy) > 0.45f)
                    {
                        earlyCancel = true;
                    }
                }
                if (earlyCancel)
                {
                    net.readyFrames = 0u;
                    net.readyPinNana = 0u;
                    if (net.nanaRepairPending == 0u)
                    {
                        net.readySkipSettle = 1u;
                    }
                }
                else
                {
                    // Hold CPU neutral throughout both airborne and grounded ready beats.
                    setCpuCmd(net, 1u, 0u, 0.0f, 0.0f);
                    if (net.readyAirborne != 0u && hm != NULL)
                    {
                        if (game::isRam(hm->m_postureModule))
                        {
                            Vec3f pos(net.readyX, net.readyY, 0.0f);
                            hm->m_postureModule->setPos(&pos);
                        }
                        if (game::isRam(hm->m_kineticModule))
                        {
                            hm->m_kineticModule->clearSpeedAll();
                        }
#ifdef __MWERKS__
                        if (net.drillId == kCharDrillBombRecovery)
                        {
                            pinTrackedBombFuse(net);
                        }
                        if (net.readyPinNana != 0u && net.nanaRepairPending == 0u)
                        {
                            Fighter* nana = resolveIcPartner(hmnRef);
                            const soModuleEnumeration* nm =
                                (nana != NULL && nana->isActive()) ? game::fighterModules(nana) : NULL;
                            const int nSt = (nm != NULL) ? game::fighterStatus(nm) : -1;
                            if (nm != NULL && nSt != game::kStatusDead && nSt != game::kStatusStandby)
                            {
                                if (game::isRam(nm->m_postureModule))
                                {
                                    Vec3f np(net.readyNanaX, net.readyNanaY, 0.0f);
                                    nm->m_postureModule->setPos(&np);
                                }
                                if (game::isRam(nm->m_kineticModule))
                                {
                                    nm->m_kineticModule->clearSpeedAll();
                                }
                            }
                        }
#endif
                        if (net.drillId == kCharDrillTetherSurvival && haveCpu && !wantStandby
                            && net.cpuState.status == game::kStatusCliffWait)
                        {
                            keepCpuOnLedge(cm);
                        }
                    }
                    net.readyFrames--;
                    if (net.readyFrames == 0u)
                    {
                        net.readyPinNana = 0u;
                        if (net.readyHasLaunch != 0u)
                        {
                            net.readyHasLaunch = 0u;
#ifdef __MWERKS__
                            applySyntheticLaunch(hmnRef, net.deferredLaunchVx, net.deferredLaunchVy,
                                                 net.deferredLaunchHitstun);
#endif
                            net.readySkipSettle = 1u;
                        }
                        else if (net.readyAirborne != 0u && net.nanaRepairPending == 0u)
                        {
                            net.readySkipSettle = 1u;
                        }
                    }
                    syncDebugBlock(net, hm);
                    return;
                }
            }
        }

        net.hmnAir = isFighterAir(hm) ? 1u : 0u;
        net.hmnOop = game::outOfPlay(net.hmnState.status) ? 1u : 0u;
        net.hmnLr = fighterFacing(hm);
        net.cpuAir = (cm != NULL && isFighterAir(cm)) ? 1u : 0u;
        net.cpuOop = (haveCpu && !wantStandby && game::outOfPlay(net.cpuState.status)) ? 1u : 0u;

        u8* phasePtr = NULL;
        u8* timerPtr = NULL;
        bool autoResetOff = false;
        activeDrillPhasePtr(net, phasePtr, timerPtr, autoResetOff);
        if (net.readySkipSettle != 0u)
        {
            net.readySkipSettle = 0u;
            // Fast-forward only the settle timer (to 1 -> 0 on this step) so each drill's
            // own kRepSetup -> kRepActive transition runs all baseline latches cleanly.
            if (phasePtr != NULL && *phasePtr == kRepSetup && timerPtr != NULL && *timerPtr > 1u)
            {
                *timerPtr = 1u;
            }
        }
        bool nanaDead = false;
#ifdef __MWERKS__
        if (net.drillId == kCharDrillIcHandoff || net.drillId == kCharDrillIcBelay)
        {
            Fighter* nana = resolveIcPartner(hmnRef);
            const soModuleEnumeration* nm = (nana != NULL) ? game::fighterModules(nana) : NULL;
            if (nm != NULL)
            {
                // Defer only during kStatusDead so Brawl's onDeadEnd finishes into
                // kStatusStandby; reviveAndWarpNana explicitly revives from Standby.
                nanaDead = (game::fighterStatus(nm) == game::kStatusDead);
            }
        }
#endif
        const bool hmnDeadOrStandby =
            (net.hmnState.status == game::kStatusDead || net.hmnState.status == game::kStatusStandby);
        const bool cpuDeadOrStandby =
            (haveCpu && !wantStandby
             && (net.cpuState.status == game::kStatusDead || net.cpuState.status == game::kStatusStandby));
        const bool imminentWarp =
            (net.manualResetPending != 0u)
            || (phasePtr != NULL
                && (*phasePtr == kRepIdle || (*phasePtr == kRepReset && (timerPtr == NULL || *timerPtr <= 1u))));
        if (imminentWarp && (hmnDeadOrStandby || cpuDeadOrStandby || nanaDead))
        {
            if (phasePtr != NULL && *phasePtr == kRepReset && timerPtr != NULL && *timerPtr == 0u)
            {
                *timerPtr = 1u;
            }
            setCpuCmd(net, 0u, 0u, 0.0f, 0.0f);
            syncDebugBlock(net, hm);
            return;
        }
        if (net.manualResetPending == 0u && autoResetOff && phasePtr != NULL && *phasePtr == kRepResult
            && (timerPtr == NULL || *timerPtr <= 1u)
            && (net.hmnOop != 0u || nanaDead || (haveCpu && !wantStandby && net.cpuOop != 0u)))
        {
            if (timerPtr != NULL)
            {
                *timerPtr = 1u;
            }
            setCpuCmd(net, 0u, 0u, 0.0f, 0.0f);
            syncDebugBlock(net, hm);
            return;
        }

        const game::Tracked* hmnTr = findTrackedByFighter(hmnRef.fighter);
        const game::Tracked* cpuTr = (haveCpu && !wantStandby) ? findTrackedByFighter(cpuRef.fighter) : NULL;
        // Use game::trackerFrame() so frame comparisons match Tracked::lastDealt/lastReceived.frame.
        const s32 frame = game::trackerFrame();

        switch (net.drillId)
        {
        case kCharDrillPkt2Recovery:
            stepPkt2Drill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillBombRecovery:
            stepBombDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillIcHandoff:
            stepIcHandoffDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hmnTr, cpuTr, ftKind, frame);
            break;
        case kCharDrillYoshiArmor:
            stepYoshiArmorDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillLuigiMisfire:
            stepLuigiMisfireDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillSnakeC4:
            stepSnakeDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillOlimarPikmin:
            stepOlimarDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, cpuTr, ftKind);
            break;
        case kCharDrillWolfFlash:
            stepWolfDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm);
            break;
        case kCharDrillLucarioAsc:
            stepLucarioDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, cpuTr, ftKind, frame);
            break;
        case kCharDrillSpacieShorten:
            stepSpacieShortenDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillTetherSurvival:
            stepTetherSurvivalDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillBowserArmor:
            stepBowserArmorDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillGanonReflect:
            stepGanonReflectDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillGnwBucketBrake:
            stepGnwBucketDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillGnwJudge:
            stepGnwJudgeDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillMarioWallJump:
            stepMarioWallJumpDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillKnucklesClimb:
            stepKnucklesClimbDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillIcBelay:
            stepIcBelayDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillLucasMagnet:
            stepLucasMagnetDrill(net, hmnRef, cpuRef, haveCpu && !wantStandby, hm, hmnTr, ftKind, frame);
            break;
        case kCharDrillPikaQac:
            stepPikaQacDrill(net, hmnRef, hm, hmnTr, ftKind, frame);
            break;
        default:
            break;
        }

        net.manualResetPending = 0u;
        syncDebugBlock(net, hm);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        static bool pollPortPadEdge(CharTrainingNet& net, int i, const gfPadStatus& pad, u32& outCt, u32& outHeld,
                                    u32& outPressed)
        {
            const bool conn = game::padConnectedInMatch(i, pad);
            const u8 bit = static_cast<u8>(1u << i);
            const u32 ct = conn ? static_cast<u32>(pad.m_controllerType) : 0u;
            const bool same = !net.padFresh && conn && (net.prevConn & bit) != 0u && ct == net.prevType[i];
            const u32 held = conn ? pad.m_buttonsCurrentFrame.bits : 0u;
            outCt = ct;
            outHeld = held;
            outPressed = same ? (held & ~net.prevHeld[i]) : 0u;
            net.prevHeld[i] = held;
            net.prevType[i] = static_cast<u8>(ct);
            if (conn) net.prevConn |= bit;
            else net.prevConn &= static_cast<u8>(~bit);
            net.suppressMask[i] = same ? (net.suppressMask[i] & held) : 0u;
            return conn;
        }

    u32 charTrainingHook(u32 phase, gfPadStatus* pads)
    {
        if (s_net == NULL || s_net->active == 0u)
        {
            return 0u;
        }
        CharTrainingNet& net = *s_net;
        game::MatchState m = game::matchState();
        if (pads == NULL)
        {
            // Bit 1u claims the focused-drill HUD state (suppressing Lab's
            // Save/Load onboard banner and the native Training timer above
            // D-Left: Reset); bit 4u claims D-Pad L/R so side-taunts never leak.
            u32 bits = 1u | 4u;
            if (net.pickerOpen != 0u && m.running && !m.paused)
            {
                bits |= 2u; // modal up: pause savestate/storage & keep match frozen
            }
            if (charTrainingCpuInStandby())
            {
                bits |= 32u; // match main::extraCpuInStandby() (hide CPU rows/hitboxes/Place CPU)
            }
            if (net.drillId == kCharDrillSpacieShorten || net.drillId == kCharDrillWolfFlash
                || net.drillId == kCharDrillPikaQac)
            {
                bits |= 8u; // 3D target reticle pass
            }
            if (net.drillId == kCharDrillYoshiArmor || net.drillId == kCharDrillBowserArmor
                || net.drillId == kCharDrillGanonReflect || net.drillId == kCharDrillTetherSurvival
                || net.cpuHoldShield != 0u || net.cpuIcMashMode != 0u)
            {
                bits |= 128u; // preempt default CPU AI cleanly
            }
            return bits;
        }
        if (lab::menuOpen() || !m.running || !m.training || m.paused)
        {
            if (phase == iface::kPadsSystem)
            {
                memset(net.suppressMask, 0, sizeof(net.suppressMask));
                net.padFresh = 1u;
                net.prevConn = 0u;
            }
            return 0u;
        }

        // 1-Tap Drill Picker modal input & gameplay freeze (matches break_targets.cpp pattern).
        if (net.pickerOpen != 0u)
        {
            if (phase == iface::kPadsSystem)
            {
                const u8 drillCnt = net.lastHmnFtKind >= 0 ? charDrillCountForFighter(net.lastHmnFtKind) : 0u;
                int act = 0; // 1 = confirm, 2 = back
                s8 dir = 0;
                bool anyHeld = false;
                bool seededCtrl = false;
                for (int i = 0; i < kPorts; i++)
                {
                    u32 ct = 0u, held = 0u, pressed = 0u;
                    if (!pollPortPadEdge(net, i, pads[i], ct, held, pressed)) continue;
                    if (!seededCtrl)
                    {
                        net.pickerCtrlType = static_cast<u8>(ct);
                        seededCtrl = true;
                    }

                    const s8 sy = static_cast<s8>(pads[i].m_stickY);
                    if ((held & ~game::kPadStart) != 0u || sy > 44 || sy < -44)
                    {
                        anyHeld = true;
                    }
                    if (net.pickerWaitNeutral != 0u) continue;

                    if (act == 0 && (pressed & game::kPadA) != 0u)
                    {
                        act = 1;
                        net.pickerCtrlType = static_cast<u8>(ct);
                    }
                    else if (act == 0 && (pressed & game::kPadB) != 0u)
                    {
                        act = 2;
                        net.pickerCtrlType = static_cast<u8>(ct);
                    }
                    if (dir == 0 && drillCnt > 1u)
                    {
                        if ((held & game::kPadDUp) != 0u || sy > 48)
                        {
                            dir = -1;
                            net.pickerCtrlType = static_cast<u8>(ct);
                        }
                        else if ((held & game::kPadDDown) != 0u || sy < -48)
                        {
                            dir = 1;
                            net.pickerCtrlType = static_cast<u8>(ct);
                        }
                    }
                }
                net.padFresh = 0u;
                if (net.pickerWaitNeutral != 0u)
                {
                    if (!anyHeld)
                    {
                        net.pickerWaitNeutral = 0u;
                    }
                }
                else
                {
                    if (dir != 0 && drillCnt > 1u)
                    {
                        bool step = (dir != net.pickerHoldDir);
                        if (!step)
                        {
                            if (net.pickerHoldTicks < 255u) net.pickerHoldTicks++;
                            if (net.pickerHoldTicks >= ui::style::kRepeatStart
                                && ((net.pickerHoldTicks - ui::style::kRepeatStart) % ui::style::kRepeatEvery) == 0u)
                            {
                                step = true;
                            }
                        }
                        else
                        {
                            net.pickerHoldDir = dir;
                            net.pickerHoldTicks = 0u;
                        }
                        if (step)
                        {
                            int next = static_cast<int>(net.pickerCursor) + static_cast<int>(dir);
                            if (next < 0) next = static_cast<int>(drillCnt) - 1;
                            else if (next >= static_cast<int>(drillCnt)) next = 0;
                            net.pickerCursor = static_cast<u8>(next);
                            ui::menuSound(game::kSoundMove);
                        }
                    }
                    else
                    {
                        net.pickerHoldDir = 0;
                        net.pickerHoldTicks = 0u;
                    }

                    if (act == 1)
                    {
                        u8 chosen = net.pickerCursor < drillCnt ? net.pickerCursor : 0u;
                        CharDrillId nextDrill = charDrillForFighterVariant(net.lastHmnFtKind, chosen);
                        net.pickerOpen = 0u;
                        ui::style::modalAnimClose(net.pickerAnim);
                        lab::latchButtonsUntilReleased(pads);
                        if (nextDrill != kCharDrillNone && static_cast<u8>(nextDrill) != net.drillId)
                        {
                            net.drillVariant = chosen;
                            net.drillId = static_cast<u8>(nextDrill);
                            loadDefaultScratchForDrill(net.drillId);
                            if (drillCnt > 1u)
                            {
                                charScratch()[7] = chosen;
                            }
                            resetActiveEngine(net, false);
                            net.didFirstWarp = 0u;
                            curatedMenuInstall(kCurModeCharTraining, &kCharMenuCb);
                            curatedMenuSyncDynamic();
                        }
                        net.manualResetPending = 1u;
                        ui::menuSound(game::kSoundConfirm);
                    }
                    else if (act == 2)
                    {
                        net.pickerOpen = 0u;
                        ui::style::modalAnimClose(net.pickerAnim);
                        lab::latchButtonsUntilReleased(pads);
                        if (net.pickerFromPause == 0u)
                        {
                            if (net.pickerPaused != 0u)
                            {
                                game::setGameplayPaused(false);
                                net.pickerPaused = 0u;
                            }
                            ui::menuSound(game::kSoundBack);
                            lab::exitMatch();
                        }
                        else
                        {
                            ui::menuSound(game::kSoundClose);
                        }
                    }
                }
                syncDebugBlock(net, NULL);
            }
            else if (phase == iface::kPadsGame)
            {
                if (net.pickerPaused == 0u)
                {
                    game::setGameplayPaused(true);
                    net.pickerPaused = 1u;
                }
                game::trackerStepRuns(false);
            }
            for (int i = 0; i < kPorts; i++)
            {
                game::clearPadBits(pads[i], 0xFFFFFFFFu);
                pads[i].m_lTriggerAnalog = pads[i].m_rTriggerAnalog = 0;
                pads[i].m_stickX = pads[i].m_stickY = 0;
                pads[i].m_subStickX = pads[i].m_subStickY = 0;
            }
            return 1u;
        }
        else if (phase == iface::kPadsGame && net.pickerPaused != 0u)
        {
            game::setGameplayPaused(false);
            net.pickerPaused = 0u;
        }

        bool allowMinus = !lab::minusBoundToFrameAdvance(m);
        u32 consumed = 0u;
        for (int i = 0; i < kPorts; i++)
        {
            if (phase == iface::kPadsSystem)
            {
                u32 ct = 0u, held = 0u, pressed = 0u;
                bool conn = pollPortPadEdge(net, i, pads[i], ct, held, pressed);

                if (conn && !game::bareDpadBlockedByModifier(ct, held) && game::dpadModifierReady(ct, held, allowMinus))
                {
                    u32 dpadHeld = held & (game::kPadDLeft | game::kPadDRight | game::kPadDUp | game::kPadDDown);
                    if ((pressed & game::kPadDLeft) != 0u && dpadHeld == game::kPadDLeft)
                    {
                        net.manualResetPending = 1u;
                        net.suppressMask[i] |= game::kPadDLeft;
                    }
                }
            }
            if (net.suppressMask[i] != 0u)
            {
                game::clearPadBits(pads[i], net.suppressMask[i]);
                consumed = 1u;
            }
        }
        if (phase == iface::kPadsSystem)
        {
            net.padFresh = 0u;
        }
        return consumed;
    }

    bool charTrainingCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter*, cpu::Frame& out, u32)
    {
        if (s_net == NULL || s_net->active == 0u || !who.cpu || who.sub)
        {
            return false;
        }
        CharTrainingNet& net = *s_net;
        if (net.soloStandby != 0u)
        {
            memset(&out, 0, sizeof(out));
            return true;
        }
        if (net.activeCpuCmd.active != 0u)
        {
            memset(&out, 0, sizeof(out));
            u32 b = 0u;
            if ((net.activeCpuCmd.buttons & kCdBtnAttack) != 0u) b |= cpu::button::kAttack;
            if ((net.activeCpuCmd.buttons & kCdBtnSpecial) != 0u) b |= cpu::button::kSpecial;
            if ((net.activeCpuCmd.buttons & kCdBtnJump) != 0u) b |= cpu::button::kJump;
            if ((net.activeCpuCmd.buttons & kCdBtnGuard) != 0u) b |= cpu::button::kGuard;
            out.buttons = b;
            out.x = net.activeCpuCmd.stickX;
            out.y = net.activeCpuCmd.stickY;
            return true;
        }
        if (net.cpuHoldShield != 0u)
        {
            memset(&out, 0, sizeof(out));
            if (v.hitstun <= 0 && !v.air)
            {
                out.buttons = cpu::button::kGuard;
                return true;
            }
            return false;
        }
        if (net.drillId == kCharDrillIcHandoff && net.cpuIcMashMode != kIcMashOff)
        {
            if (v.status >= game::kStatusCapturePulled && v.status < game::kStatusCaptureThrown)
            {
                memset(&out, 0, sizeof(out));
                u32 f = game::frameCounter();
                u32 period = (net.cpuIcMashMode == kIcMashHeavy) ? 2u : 5u;
                if ((f % period) == 0u)
                {
                    out.buttons = cpu::button::kAttack | cpu::button::kJump;
                }
                out.x = ((f & 4u) != 0u) ? 1.0f : -1.0f;
                out.y = ((f & 2u) != 0u) ? 1.0f : -1.0f;
                return true;
            }
        }
        return false;
    }

    bool charTrainingPickerOpen()
    {
        if (s_net == NULL || s_net->active == 0u)
        {
            return false;
        }
        game::MatchState m = game::matchState();
        if (!m.running || !m.training || m.paused || lab::menuOpen())
        {
            return false;
        }
        return s_net->pickerOpen != 0u || s_net->pickerAnim.exit > 0u;
    }

    bool charTrainingWantsDraw(const game::MatchState& match)
    {
        if (s_net == NULL || s_net->active == 0u || !match.running || !match.training || match.paused || lab::menuOpen())
        {
            return false;
        }
        if (s_net->pickerOpen != 0u)
        {
            return false;
        }
        return true;
    }

    int charTrainingPlateRows(const game::MatchState& match)
    {
        if (!charTrainingWantsDraw(match))
        {
            return 0;
        }
        return (s_net->drillId == kCharDrillNone) ? 2 : static_cast<int>(kCharPanelRows);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void charTrainingDraw(const game::MatchState& match)
    {
        if (!charTrainingWantsDraw(match))
        {
            return;
        }
        CharTrainingNet& net = *s_net;
        const bool wide = gfx::widescreen();
        const u8 cbMode = ui::activeColorblindMode();

        float hudAlpha = 1.0f;
        if (game::frozen())
        {
            net.hudFade = 5u;
        }
        else if (net.hudFade < 5u)
        {
            net.hudFade++;
            hudAlpha = ui::style::easeOutCubic(i2f(net.hudFade) * 0.2f);
        }

        const CharDrillPanelB* pb = activePanelB(net);
        StatPlateRow rows[3];
        if (net.drillId == kCharDrillNone)
        {
            rows[0].label = "Fighter";
            rows[0].value = "Swap Fighter";
            rows[0].valueColor = ui::gradeColor(ui::kGradeOkay, cbMode);
            rows[1].label = "Supported";
            rows[1].value = "21 Fighters";
            rows[1].valueColor = kHudTextValue;
            drawStatPlate(rows, 2, hudViewerColumnBottom(wide), wide, hudAlpha);
        }
        else if (pb != NULL && pb->valid != 0u)
        {
            for (int i = 0; i < kCharPanelRows; i++)
            {
                rows[i].label = pb->label[i];
                rows[i].value = pb->value[i];
                if (pb->grade[i] == kCharGradeEmerald) rows[i].valueColor = ui::gradeColor(ui::kGradeGood, cbMode);
                else if (pb->grade[i] == kCharGradeGold) rows[i].valueColor = ui::gradeColor(ui::kGradeOkay, cbMode);
                else if (pb->grade[i] == kCharGradeRed) rows[i].valueColor = ui::gradeColor(ui::kGradeBad, cbMode);
                else rows[i].valueColor = kHudTextValue;
            }
            drawStatPlate(rows, kCharPanelRows, hudViewerColumnBottom(wide), wide, hudAlpha);
        }
        else
        {
            rows[0].label = "Drill";
            rows[0].value = specForDrill(net.drillId).shortTitle;
            rows[0].valueColor = kHudTextValue;
            rows[1].label = "Status";
            rows[1].value = "Ready";
            rows[1].valueColor = ui::gradeColor(ui::kGradeOkay, cbMode);
            rows[2].label = "Streak";
            rows[2].value = "0 (Best 0)";
            rows[2].valueColor = kHudTextValue;
            drawStatPlate(rows, 3, hudViewerColumnBottom(wide), wide, hudAlpha);
        }

        // Frameless open-sky Ready Beat objective cue (top-center, zero dark box).
        if (net.readyFrames > 0u && net.drillId != kCharDrillNone)
        {
            float ra = net.readyFrames < 6u ? (i2f(net.readyFrames) / 6.0f) : 1.0f;
            const CharDrillSpec& sp = specForDrill(net.drillId);
            drawOutlinedCapCenter(320.0f, 36.0f, sp.controlCue, kHudGold, ui::style::kTypeBody,
                                  ui::style::w(460.0f), ra * hudAlpha);
        }
        // Frameless open-sky stage/state alerts (zero dark box).
        else if (net.warnKind != kCharWarnNone)
        {
            const char* wMsg = NULL;
            gfx::Rgba wCol = ui::gradeColor(ui::kGradeOkay, cbMode);
            if (net.warnKind == kCharWarnFullBucket)
            {
                wMsg = "Bucket Full (3/3) - Down-B Dumps Oil";
                wCol = ui::gradeColor(ui::kGradeBad, cbMode);
            }
            else if (net.warnKind == kCharWarnNoWall)
            {
                wMsg = "No Wall on This Stage";
            }
            else if (net.warnKind == kCharWarnLowStamina)
            {
                wMsg = "Wall Stamina Low";
                wCol = ui::gradeColor(ui::kGradeBad, cbMode);
            }
            if (wMsg != NULL)
            {
                drawOutlinedCapCenter(320.0f, 36.0f, wMsg, wCol, ui::style::kTypeBody,
                                      ui::style::w(440.0f), hudAlpha);
            }
        }

        if (net.shortcutHintTimer > 0u)
        {
            if (activeAttempts(net) > 0u)
            {
                net.shortcutHintTimer = 0u;
            }
            else
            {
                drawShortcutHint(shortcutHintLabel(drills::kDrillCharTraining, 0u, 0u, true), net.shortcutHintTimer,
                                 wide);
                if (!game::frozen())
                {
                    net.shortcutHintTimer--;
                }
            }
        }
    }

    void charTrainingDrawPicker(const game::MatchState& match)
    {
        if (!charTrainingPickerOpen() || !match.running || !match.training)
        {
            return;
        }
        CharTrainingNet& net = *s_net;
        using namespace ui::style;

        float alpha = 1.0f;
        float dy = modalAnimStep(net.pickerAnim, alpha);
        if (net.pickerOpen != 0u)
        {
            dy = -dy;
        }
        if (alpha <= 0.01f)
        {
            return;
        }

        const int fk = net.lastHmnFtKind;
        const u8 cnt = fk >= 0 ? charDrillCountForFighter(fk) : 0u;
        if (cnt == 0u)
        {
            return;
        }
        const u8 sel = net.pickerCursor < cnt ? net.pickerCursor : 0u;
        const CharDrillId selId = charDrillForFighterVariant(fk, sel);
        const CharDrillSpec& selSpec = specForDrill(static_cast<u8>(selId));

        // Native P+ Takeover Modal frame (448x256 centered at y=240 inside 5% 480i CRT safe area).
        static const float kL43 = 96.0f;
        static const float kR43 = 544.0f;
        static const float kTopY = 112.0f;
        static const float kBotY = 368.0f;
        static const float kHdrBot = 149.0f;
        static const float kFootTop = 331.0f;
        static const float kRibR43 = 296.0f;

        ModalFrame mf = {kL43, kR43, kTopY, kBotY, kHdrBot, 0.0f, kFootTop, kRibR43, kLabBackdropDim};
        drawModalFrame(mf, charFighterName(fk), dy, alpha);

        // Right-aligned mode label inside header band.
        const float hdrSc = scaleForCap(kTypeMeta);
        const char* modeLbl = "Character Training";
        const float modeW = gfx::textWidth(modeLbl, hdrSc);
        gfx::text(snapPx(cx(kR43 - 16.0f) - modeW), snapPx(textYForCap(127.5f + dy, hdrSc)),
                  modeLbl, scaleAlpha(kLabMutedText, alpha), hdrSc, hdrSc);

        // Drill rows: Solo-Gold focus bar (with // ONLY on selected row) + uniform P+ slate unselected row.
        const float barL = 114.0f;
        const float barR = 526.0f;
        const float rowH = 30.0f;
        const float rowPitch = 38.0f;
        const float rowY0 = (cnt == 1u) ? 168.0f : 166.0f;
        const float targetCurY = rowY0 + i2f(sel) * rowPitch;
        const float curY = modalAnimCursor(net.pickerAnim, targetCurY);
        const float titleSc = scaleForCap(kTypeBody);

        setBarAlpha(alpha);
        for (u8 i = 0u; i < cnt; i++)
        {
            const float ry = snapPx(rowY0 + i2f(i) * rowPitch + dy);
            if (i != sel)
            {
                drawSlantBar(barL, barR, ry, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
        }
        drawGoldBar(barL, barR, snapPx(curY + dy), rowH, 10.0f, false, barR - 14.0f);
        setBarAlpha(1.0f);

        for (u8 i = 0u; i < cnt; i++)
        {
            const CharDrillId dId = charDrillForFighterVariant(fk, i);
            const CharDrillSpec& sp = specForDrill(static_cast<u8>(dId));
            const float ry = snapPx(rowY0 + i2f(i) * rowPitch + dy);
            const float capY = ry + (rowH - kTypeBody) * 0.5f;
            const gfx::Rgba ink = (i == sel) ? scaleAlpha(kLabGoldInk, alpha)
                                             : scaleAlpha(kLabWhiteText, alpha);
            drawFitText(snapPx(cx(barL + 30.0f)), snapPx(textYForCap(capY, titleSc)),
                        sp.title, ink, titleSc, w(barR - barL - 62.0f), false);
        }

        // Clean 1-line objective + 1-line control cue cleanly balanced inside modal body.
        const float infoY = (cnt == 1u) ? 222.0f : 262.0f;
        const float sumSc = scaleForCap(kTypeBody);
        const float cueSc = scaleForCap(kTypeMeta);
        drawFitText(320.0f, snapPx(textYForCap(infoY + dy, sumSc)),
                    selSpec.summary, scaleAlpha(kLabWhiteText, alpha), sumSc, w(404.0f), true);
        drawFitText(320.0f, snapPx(textYForCap(infoY + 24.0f + dy, cueSc)),
                    selSpec.controlCue, scaleAlpha(kLabDescText, alpha), cueSc, w(404.0f), true);

        // Quiet community CTA on 1-drill fighters only.
        if (cnt == 1u)
        {
            const float ctaSc = scaleForCap(8.5f);
            drawFitText(320.0f, snapPx(textYForCap(296.0f + dy, ctaSc)),
                        "More drills coming - share ideas in Discord #suggestions-feedback",
                        scaleAlpha(kLabMutedText, alpha), ctaSc, w(412.0f), true);
        }

        // Glossy Wii footer badges (zero stray X/Y/Z buttons, dynamically centered at 320.0f).
        const char* backLbl = (net.pickerFromPause != 0u) ? "Back" : "Mode Select";
        const bool isWiimote = (net.pickerCtrlType == 2u); // gfPadType::WIIMOTE
        const char* aGlyph = isWiimote ? "2" : "A";
        const char* bGlyph = isWiimote ? "1" : "B";
        const float badgeH = 16.0f;
        const float footCy = snapPx(348.5f + dy);
        FooterBadgeItem items[3];
        int itemCount = 0;
        if (cnt > 1u)
        {
            items[itemCount].glyph = "D-Pad";
            items[itemCount].label = "Choose";
            items[itemCount].theme = kBtnLight;
            items[itemCount].flags = kBadgeTightGap;
            items[itemCount].labelCol = scaleAlpha(kLabMutedText, alpha);
            itemCount++;
        }
        items[itemCount].glyph = aGlyph;
        items[itemCount].label = "Start Drill";
        items[itemCount].theme = kBtnA;
        items[itemCount].flags = kBadgeRound | kBadgeTightGap;
        items[itemCount].labelCol = scaleAlpha(kLabWhiteText, alpha);
        itemCount++;

        items[itemCount].glyph = bGlyph;
        items[itemCount].label = backLbl;
        items[itemCount].theme = kBtnB;
        items[itemCount].flags = kBadgeRound | kBadgeTightGap;
        items[itemCount].labelCol = scaleAlpha(kLabMutedText, alpha);
        itemCount++;

        const float xs = gfx::xScale();
        const float footSc = scaleForCap(kTypeMeta);
        float totalW = 0.0f;
        for (int i = 0; i < itemCount; i++)
        {
            const bool round = (items[i].flags & kBadgeRound) != 0;
            const float gwPx = gfx::textWidth(items[i].glyph, footSc);
            const float lwPx = gfx::textWidth(items[i].label, footSc);
            float bw = round ? (badgeH * xs) : (gwPx + 18.0f * xs);
            const float minW = (round ? badgeH : (badgeH + 3.0f)) * xs;
            if (bw < minW) bw = minW;
            totalW += bw + kFibTight * xs + lwPx;
            if (i + 1 < itemCount)
            {
                totalW += kFibPad * xs;
            }
        }
        const float startX = snapPx(320.0f - totalW * 0.5f);
        drawFooterBadges(startX, footCy, badgeH, items, itemCount);
    }

    void charTrainingDraw3d(const game::MatchState& match)
    {
        if (s_net == NULL || s_net->active == 0u || !match.running || !match.training
            || match.paused || lab::menuOpen() || s_net->pickerOpen != 0u)
        {
            return;
        }
        const CharTrainingNet& net = *s_net;
        float tx = 0.0f, ty = 0.0f;
        bool hasTarget = false;
        if (net.drillId == kCharDrillSpacieShorten && net.u.spacie.st.phase == kRepActive)
        {
            tx = net.u.spacie.st.targetX;
            ty = net.u.spacie.st.targetY;
            hasTarget = true;
        }
        else if (net.drillId == kCharDrillWolfFlash && net.u.wolf.st.phase == kRepActive)
        {
            tx = net.u.wolf.st.cpuAnchorX;
            ty = net.u.wolf.st.cpuAnchorY;
            hasTarget = true;
        }
        else if (net.drillId == kCharDrillPikaQac && net.u.pika.st.phase == kRepActive)
        {
            tx = net.u.pika.st.targetX;
            ty = net.u.pika.st.targetY;
            hasTarget = true;
        }
        if (!hasTarget || !math::inCoordRange(tx) || !math::inCoordRange(ty))
        {
            return;
        }

        gfCameraManager* cam = beginWorld3dPass();
        if (cam == NULL)
        {
            return;
        }
        const u8 cbMode = ui::activeColorblindMode();
        const gfx::Rgba col = ui::gradeColor(ui::kGradeOkay, cbMode);
        const float rOuter = 4.6f;
        const float rInner = 1.6f;

        // Crisp 8-segment 3D reticle diamond + crosshair (single-pass bold hue, zero ink-casing).
        gfx::lineBegin(GX_LINES, 24, 15);
        for (int i = 0; i < 8; i++)
        {
            float x0, y0, x1, y1;
            unitPoint16(i * 2, x0, y0);
            unitPoint16(((i + 1) & 7) * 2, x1, y1);
            emitLine3d(tx + x0 * rOuter, ty + y0 * rOuter, tx + x1 * rOuter, ty + y1 * rOuter, col);
        }
        emitLine3d(tx - rOuter - 2.0f, ty, tx - rInner, ty, col);
        emitLine3d(tx + rInner, ty, tx + rOuter + 2.0f, ty, col);
        emitLine3d(tx, ty - rOuter - 2.0f, tx, ty - rInner, col);
        emitLine3d(tx, ty + rInner, tx, ty + rOuter + 2.0f, col);
        GXEnd();
        endWorld3dPass(cam, false);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
