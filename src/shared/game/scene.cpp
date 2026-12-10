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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    gfSceneManager* sceneMgr()
    {
        gfSceneManager* m = gfSceneManager::getInstance();
        return isRam(m) ? m : NULL;
    }

    static const char* nameOr(const char* name)
    {
        return isRam(name) ? name : "?";
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    gfScene* currentScene()
    {
        gfSceneManager* m = sceneMgr();
        gfScene* s = m != NULL ? m->m_currentScene : NULL;
        return isRam(s) ? s : NULL;
    }

    const char* sceneName()
    {
        gfScene* scene = currentScene();
        return nameOr(scene != NULL ? scene->m_sceneName : NULL);
    }

    const char* sequenceName()
    {
        gfSceneManager* m = sceneMgr();
        gfSequence* seq = m != NULL ? m->m_currentSequence : NULL;
        return nameOr(isRam(seq) ? seq->m_sequenceName : NULL);
    }

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    bool sceneIs(const gfScene* scene, const char* name)
    {
        return isRam(scene) && isRam(scene->m_sceneName) && strcmp(scene->m_sceneName, name) == 0;
    }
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
