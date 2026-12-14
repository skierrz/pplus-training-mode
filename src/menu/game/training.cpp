#include "menu/game/training.h"

#include "menu/game/training_validate.h"

#include <gf/gf_pad_system.h>
#include <gf/gf_scene.h>
#include <gm/gm_global.h>
#include <string.h>

#include "menu/session.h"

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/interface.h"

namespace tm {
namespace menu {
namespace training {
    using game::isRam;

    // sqTraining's state machine (its object +0x8), as read from sqTraining::setNext
    // (0x806F1510) on 3.2.1 and observed over Training round trips:
    // 3 opens the character select and moves to 4; 4 runs when it is left
    // (exit code 1: on to the stage select, state 5, then 6); 6 runs when the
    // stage select is left: with exit code 1 (or 3, a Stage Builder stage) it
    // calls sqTraining::setupTraining (0x806F1948), which builds the match
    // from the selection data, and goes through the memory change (state 1,
    // +0xC = 7) into the match (8).
    enum {
        kSeqState = 0x8,
        kStateCharacterSelect = 4,
        kStateStageSelectLeft = 6,
        kExitToNext = 1,
        kProcessRunning = 1,
        kProcessExit = 2
    };

    // gmSelCharData: the character select's players (gmPlayerInitData, 0x5C
    // each) from +0xB8, written when Start is pressed, not at exit (observed:
    // values written before the exit were what the match used). +0x7 and
    // the words at +0x8 + 4n (n's icon in bits 8-15) went from 0 / 0x2800 to
    // 1 / the chosen icons then; reopened, the character select puts the
    // tokens back on those icons (observed).
    enum {
        kSelHasChoice = 0x7,
        kSelIcons = 0x8,
        kSelPlayers = 0xB8,
        kPlayerSize = 0x5C,
        kPlayerKind = 0x0,
        kPlayerState = 0x1, // 0 human, 1 CPU, 3 none
        kPlayerStocks = 0x4,
        kPlayerColorFile = 0x5,
        kPlayerColor = 0x6,
        kPlayerController = 0x7, // port + 1 for a human, 0 for the CPU
        kStateHuman = 0,
        kStateCpu = 1,
        // What the character select wrote for both players in Training.
        kStocks = 4,
        // gmSelStageData: stage kind at +0x22, m_subStageKind at +0x24, and
        // Project+'s isHazardOff byte at +0x25 (0 hazards ON, 1 hazards OFF;
        // P+ Random.asm:972-1031 writes +0x25 at 0x806C9030 and copies it into
        // gmGlobalModeMelee+0x29 bit 0x20 in sqTraining::setupTraining at
        // 0x806F1A0C; P+ StageFiles.asm:1281-1287, 1538 defaults explicit stage
        // picks to 0).
        kStageKind = 0x22,
        kSubStageKind = 0x24,
        kStageHazardOff = 0x25,
        // gmSetRule+0x24: the port Training's menus follow (word).
        kRulePort = 0x24
    };

    // Project+: alternate-stage button word and My Music flag are resolved
    // dynamically through game::code_probe.

    struct Word {
        u32 address;
        u32 value;
        bool ptr;
    };
    static const Word kStartPath[] = {
        {addrs::rel::kSqTrainingLiR30, 0x3BC00001, false},                       // li r30,1
        {addrs::rel::kSqTrainingLiR14, 0x39C00007, false},                       // li r14,7
        {addrs::rel::kSqTrainingState6, 0x80110284, false},                      // lwz r0,0x284(r17)    state 6: the exit code
        {addrs::rel::kSqTrainingState6Cmp, 0x2C000002, false},                   // cmpwi r0,2
        {addrs::rel::kSqTrainingNextState1, 0x93CF0008, false},                  // stw r30,0x8(r15)     next state 1
        {addrs::rel::kSqTrainingMrR3R15, 0x7DE37B78, false},                     // mr r3,r15
        {addrs::rel::kSqTrainingNextState7, 0x91CF000C, false},                  // stw r14,0xC(r15)     then 7, the match
        {addrs::rel::kSqTrainingStbR22, 0x9ACF0010, false},                      // stb r22,0x10(r15)
        {addrs::rel::kSqTrainingBlSetup, 0x48000279, false},                     // bl setupTraining
        {addrs::rel::kSqTrainingJmpState4, addrs::rel::kSqTrainingState4, true}, // jump table, state 4
        {addrs::rel::kSqTrainingJmpState6, addrs::rel::kSqTrainingState6, true}  // jump table, state 6
    };

    static u8* at(void* base, u32 offset)
    {
        return reinterpret_cast<u8*>(base) + offset;
    }

    static u32& word(void* base, u32 offset)
    {
        return *reinterpret_cast<u32*>(at(base, offset));
    }

    bool widescreen()
    {
        GameGlobal* global = g_GameGlobal;
        if (!isRam(global) || !isRam(global->m_record))
        {
            return false;
        }
        return global->m_record->m_menuData.m_isWidescreen;
    }

    int controllingPort()
    {
        GameGlobal* global = g_GameGlobal;
        gfPadSystem* pads = g_gfPadSystem;
        if (!isRam(global) || !isRam(global->m_setRule) || !isRam(pads))
        {
            return -1;
        }
        u32 port = word(global->m_setRule, kRulePort);
        gfPadStatus status;
        if (port < iface::kPadCount)
        {
            pads->getSysPadStatus(static_cast<int>(port), &status);
            if (game::padConnected(static_cast<int>(port), status))
            {
                return static_cast<int>(port);
            }
        }
        for (int i = 0; i < iface::kPadCount; i++)
        {
            pads->getSysPadStatus(i, &status);
            if (game::padConnected(i, status))
            {
                return i;
            }
        }
        return -1;
    }

    void setControllingPort(int port)
    {
        GameGlobal* global = g_GameGlobal;
        if (port < 0 || port >= iface::kPadCount || !isRam(global) || !isRam(global->m_setRule))
        {
            return;
        }
        word(global->m_setRule, kRulePort) = static_cast<u32>(port);
    }

    static gfSceneManager* manager()
    {
        gfSceneManager* m = gfSceneManager::getInstance();
        return isRam(m) ? m : NULL;
    }

    bool selectRunning()
    {
        gfSceneManager* m = manager();
        if (m == NULL || !isRam(m->m_currentSequence) || !game::inTraining()
            || !game::sceneIs(game::currentScene(), "scSelctCharacter"))
        {
            return false;
        }
        return word(m->m_currentSequence, kSeqState) == kStateCharacterSelect && m->processStep == kProcessRunning;
    }

    int exitCode()
    {
        gfSceneManager* m = manager();
        return m != NULL ? m->unk1 : -1;
    }

    const char* checkStartPath()
    {
        u32 delta = game::code_probe::moduleTextBase(addrs::rel::kModSoraScene, addrs::rel::kSoraSceneText)
                    - addrs::rel::kSoraSceneText;
        for (u32 i = 0; i < sizeof(kStartPath) / sizeof(kStartPath[0]); i++)
        {
            u32 addr = kStartPath[i].address + delta;
            u32 want = kStartPath[i].ptr ? (kStartPath[i].value + delta) : kStartPath[i].value;
            if (!game::code_probe::inMem1Code(addr, 4u) || *reinterpret_cast<const u32*>(addr) != want)
            {
                return "sqTraining is not the expected code";
            }
        }
        return NULL;
    }

    static void writePlayer(u8* p, u8 kind, u8 state, u8 controller)
    {
        p[kPlayerKind] = kind;
        p[kPlayerState] = state;
        p[kPlayerStocks] = kStocks;
        p[kPlayerColorFile] = 0;
        p[kPlayerColor] = 0;
        p[kPlayerController] = controller;
    }

    static void writeStage(void* selStageData, u16 stage, u16 altStage, bool hazardOff = false)
    {
        u8* data = reinterpret_cast<u8*>(selStageData);
        *reinterpret_cast<u16*>(data + kStageKind) = stage;
        data[kSubStageKind] = 0;
        data[kStageHazardOff] = hazardOff ? 1 : 0;
        u32 aslAddr = game::code_probe::resolveAslButtons();
        if (aslAddr != 0u)
        {
            *reinterpret_cast<volatile u16*>(aslAddr) = altStage;
        }
    }

    const char* startMatch(const MatchSetup& setup, int port, const Looks* looks)
    {
        const char* invalid = validateMatchSetup(
            setup.p1Kind, setup.p1Icon, setup.cpuKind, setup.cpuIcon, setup.stage, looks != NULL,
            looks != NULL ? looks->p1ColorFile : 0u, looks != NULL ? looks->p1Color : 0u,
            looks != NULL ? looks->cpuColorFile : 0u, looks != NULL ? looks->cpuColor : 0u);
        if (invalid != NULL)
        {
            return invalid;
        }
        const char* why = checkStartPath();
        if (why != NULL)
        {
            return why;
        }
        if (!selectRunning())
        {
            return "the character select is not running";
        }
        u32 musicAddr = game::code_probe::resolveMusicSelectStep();
        if (musicAddr != 0u && *reinterpret_cast<const volatile u32*>(musicAddr) == 1u)
        {
            return "My Music is pending";
        }
        GameGlobal* global = g_GameGlobal;
        if (!isRam(global) || !isRam(global->m_selCharData) || !isRam(global->m_selStageData))
        {
            return "no selection data";
        }
        if (port < 0 || port >= iface::kPadCount)
        {
            port = 0;
        }
        setControllingPort(port);
        u8* sel = reinterpret_cast<u8*>(global->m_selCharData);
        writePlayer(sel + kSelPlayers, setup.p1Kind, kStateHuman, static_cast<u8>(port + 1));
        writePlayer(sel + kSelPlayers + kPlayerSize, setup.cpuKind, kStateCpu, 0);
        sel[kSelHasChoice] = 1;
        word(sel, kSelIcons) = static_cast<u32>(setup.p1Icon) << 8;
        word(sel, kSelIcons + 4) = static_cast<u32>(setup.cpuIcon) << 8;
        if (looks != NULL)
        {
            sel[kSelPlayers + kPlayerColorFile] = looks->p1ColorFile;
            sel[kSelPlayers + kPlayerColor] = looks->p1Color;
            sel[kSelPlayers + kPlayerSize + kPlayerColorFile] = looks->cpuColorFile;
            sel[kSelPlayers + kPlayerSize + kPlayerColor] = looks->cpuColor;
        }

        writeStage(global->m_selStageData, setup.stage, looks != NULL ? looks->altStage : 0,
                   looks != NULL && looks->hazardOff != 0);

        // As if the stage select had just been left with a stage: the scene
        // manager runs the character select's exit() at its next step and
        // sqTraining::setNext takes it from state 6.
        gfSceneManager* m = manager();
        word(m->m_currentSequence, kSeqState) = kStateStageSelectLeft;
        m->unk1 = kExitToNext;
        m->processStep = kProcessExit;
        return NULL;
    }

    const char* skipStageSelect(u16 stage)
    {
        const char* why = checkStartPath();
        if (why != NULL)
        {
            return why;
        }
        gfSceneManager* m = manager();
        if (m == NULL || !isRam(m->m_currentSequence) || !game::inTraining()
            || !game::sceneIs(game::currentScene(), "scSelctCharacter")
            || word(m->m_currentSequence, kSeqState) != kStateCharacterSelect || m->processStep != kProcessExit
            || m->unk1 != kExitToNext)
        {
            return "the character select is not leaving for the stage select";
        }
        u32 musicAddr = game::code_probe::resolveMusicSelectStep();
        if (musicAddr != 0u && *reinterpret_cast<const volatile u32*>(musicAddr) == 1u)
        {
            return "My Music is pending";
        }
        GameGlobal* global = g_GameGlobal;
        if (!isRam(global) || !isRam(global->m_selStageData))
        {
            return "no selection data";
        }
        writeStage(global->m_selStageData, stage, 0);
        // Same state-6 jump as startMatch: scSelChar::exit() runs next, then
        // sqTraining::setNext takes state 6 into setupTraining and the match,
        // keeping every player setting muSelCharTask::setToGlobal just wrote.
        word(m->m_currentSequence, kSeqState) = kStateStageSelectLeft;
        return NULL;
    }

    const char* openReplays(int port)
    {
        if (!selectRunning())
        {
            return "the character select is not running";
        }
        u32 musicAddr = game::code_probe::resolveMusicSelectStep();
        if (musicAddr != 0u && *reinterpret_cast<const volatile u32*>(musicAddr) == 1u)
        {
            return "My Music is pending";
        }
        gfSceneManager* m = manager();
        if (m == NULL)
        {
            return "no scene manager";
        }
        if (port < 0 || port >= iface::kPadCount)
        {
            port = 0;
        }
        setControllingPort(port);
        menu::session().pendingSequence = drills::kPendingSeqReplay;
#ifndef __MWERKS__
        m->m_nextSequence = NULL;
        for (int i = 0; i < m->m_sequenceCount && i < 50; i++)
        {
            if (isRam(m->m_sequences[i]) && isRam(m->m_sequences[i]->m_sequenceName)
                && strcmp(m->m_sequences[i]->m_sequenceName, "sqReplay") == 0)
            {
                m->m_nextSequence = m->m_sequences[i];
                break;
            }
        }
#endif
        m->m_nextScene = NULL;
        m->unk1 = 0;
        m->processStep = kProcessExit;
        return NULL;
    }
}
}
}
