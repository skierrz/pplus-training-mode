#include "extra/theme_ini.h"

#include "extra/theme_ini_core.h"
#include "main/storage/file_io.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    namespace {
        enum ThemeLoadState {
            kThemeIdle = 0,
            kThemeDraining = 1,
            kThemeReading = 2,
            kThemeDone = 3
        };

        // Trivially-destructible global Job + read state (mirrors settings_file.cpp
        // so module unload never destroys an in-flight gfFileIOHandle).
        storage::Job s_job;
        u8* s_buf = NULL;
        u32 s_size = 0u;
        int s_state = kThemeIdle;
        const char* s_path = NULL;

        bool startRead(const char* relPath)
        {
            int sz = storage::fileSize(relPath);
            if (sz <= 0 || sz > kThemeIniMaxBytes)
            {
                return false;
            }
            u32 len = static_cast<u32>(sz);
            u8* buf = storage::allocReadBuffer(storage::padded(len));
            if (buf == NULL)
            {
                return false;
            }
            if (!s_job.read(relPath, buf, len))
            {
                storage::freeReadBuffer(buf, storage::kOk, 0);
                return false;
            }
            s_buf = buf;
            s_size = len;
            s_path = relPath;
            s_state = kThemeReading;
            return true;
        }
    }

    void themeIniAttach()
    {
        ui::resetCustomMenuPalette();
        s_size = 0u;
        s_path = NULL;
        if (s_job.busy())
        {
            int res = storage::kOk;
            int status = 0;
            if (!s_job.poll(res, status))
            {
                s_state = kThemeDraining;
                return;
            }
            if (s_buf != NULL)
            {
                storage::freeReadBuffer(s_buf, res, status);
            }
        }
        s_buf = NULL;
        s_state = kThemeIdle;
        if (!storage::cardInserted())
        {
            s_state = kThemeDone;
            return;
        }
        if (!startRead("themes/custom.ini") && !startRead("theme.ini"))
        {
            s_state = kThemeDone;
        }
    }

    void themeIniStep()
    {
        if (s_state == kThemeDraining)
        {
            int res = storage::kOk;
            int status = 0;
            if (!s_job.poll(res, status))
            {
                return;
            }
            if (s_buf != NULL)
            {
                storage::freeReadBuffer(s_buf, res, status);
            }
            s_size = 0u;
            s_path = NULL;
            s_state = kThemeIdle;
            if (!storage::cardInserted() || (!startRead("themes/custom.ini") && !startRead("theme.ini")))
            {
                s_state = kThemeDone;
            }
            return;
        }
        if (s_state != kThemeReading)
        {
            return;
        }
        int res = storage::kOk;
        int status = 0;
        if (!s_job.poll(res, status))
        {
            return;
        }
        bool applied = false;
        if (res == storage::kOk && s_buf != NULL && s_size > 0u)
        {
            ThemeIniResult parsed;
            if (themeIniParse(reinterpret_cast<const char*>(s_buf), s_size, parsed))
            {
                ui::setCustomMenuPalette(parsed.palette);
                TM_LOG("theme: loaded %s (%s, %u keys)\n", s_path != NULL ? s_path : "custom.ini", parsed.name,
                       parsed.keysApplied);
                applied = true;
            }
        }
        if (s_buf != NULL)
        {
            storage::freeReadBuffer(s_buf, res, status);
            s_buf = NULL;
        }
        const char* failedPath = s_path;
        s_size = 0u;
        s_path = NULL;
        if (!applied && failedPath != NULL && strcmp(failedPath, "themes/custom.ini") == 0 && storage::cardInserted()
            && startRead("theme.ini"))
        {
            return;
        }
        s_state = kThemeDone;
    }

    void themeIniDetach()
    {
        if ((s_state == kThemeReading || s_state == kThemeDraining) && s_job.busy())
        {
            int status = 0;
            int res = s_job.wait(1000, status);
            if (res != storage::kBusy)
            {
                if (s_buf != NULL)
                {
                    storage::freeReadBuffer(s_buf, res, status);
                }
            }
            else
            {
                s_buf = NULL;
            }
        }
        else if (s_buf != NULL)
        {
            storage::freeReadBuffer(s_buf, storage::kOk, 0);
        }
        s_size = 0u;
        s_state = kThemeIdle;
        ui::resetCustomMenuPalette();
    }
}
}
