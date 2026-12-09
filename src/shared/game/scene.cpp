#include "shared/game/scene.h"

#include <gf/gf_scene.h>
#include <gm/gm_global.h>
#include <string.h>

#include "shared/game/mem.h"

namespace tm {
namespace game {
    // gmGlobalModeMelee+0x8: the game mode in the top six bits; 0xD is Training.
    enum {
        kModeMeleeGameMode = 0x8,
        kGameModeTraining = 0xD
    };

#if defined(__MWERKS__) && !defined(TM_MODULE_STUB)
#pragma dont_inline on
#endif
    static gfSceneManager* sceneMgr()
    {
        gfSceneManager* m = gfSceneManager::getInstance();
        return isRam(m) ? m : NULL;
    }

    static const char* nameOr(const char* name)
    {
        return isRam(name) ? name : "?";
    }
#if defined(__MWERKS__) && !defined(TM_MODULE_STUB)
#pragma dont_inline reset
#endif

    gfScene* currentScene()
    {
        gfSceneManager* m = sceneMgr();
        return (m != NULL && isRam(m->m_currentScene)) ? m->m_currentScene : NULL;
    }

    const char* sceneName()
    {
        gfScene* scene = currentScene();
        return scene != NULL ? nameOr(scene->m_sceneName) : "?";
    }

    const char* sequenceName()
    {
        gfSceneManager* m = sceneMgr();
        return (m != NULL && isRam(m->m_currentSequence)) ? nameOr(m->m_currentSequence->m_sequenceName) : "?";
    }

    bool sceneIs(const gfScene* scene, const char* name)
    {
        return isRam(scene) && isRam(scene->m_sceneName) && strcmp(scene->m_sceneName, name) == 0;
    }

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    bool sequenceIs(const char* name)
    {
        return strcmp(sequenceName(), name) == 0;
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    bool inTraining()
    {
        return sequenceIs("sqTraining");
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    bool trainingGameMode()
    {
        if (!isRam(g_GameGlobal) || !isRam(g_GameGlobal->m_modeMelee))
        {
            return false;
        }
        return (byteAt(g_GameGlobal->m_modeMelee, kModeMeleeGameMode) >> 2) == kGameModeTraining;
    }
#endif
}
}
