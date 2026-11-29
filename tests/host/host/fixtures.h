#pragma once

#include <string.h>

#include "extra/stage_geom_math.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/hud_layout.h"
#include "main/ui/osd_place.h"
#include "shared/interface.h"

namespace host {
namespace fix {
    static const char kSettingsFileA[] = "settings-a.bin";
    static const char kSettingsFileB[] = "settings-b.bin";

    inline u8* bootStorage()
    {
        tm::storage::detach();
        host::log::clear();
        u8* block = host::fakes::block();
        memset(block, 0, tm::iface::kSettingsBlockSize);
        tm::main::loadSettings(block);
        tm::storage::attach(block);
        return block;
    }

    inline void pumpStorage(int count = 4)
    {
        for (int i = 0; i < count; i++)
        {
            tm::storage::onRender(host::fakes::match());
        }
    }

    inline void closeAndFlush(int count = 4)
    {
        tm::storage::settingsMenuClosed();
        pumpStorage(count);
    }

    inline tm::storage::FileHeader* fileHeader(const char* name)
    {
        return reinterpret_cast<tm::storage::FileHeader*>(host::card::data(name));
    }

    inline const char* newestSettingsFile()
    {
        if (!host::card::has(kSettingsFileB))
        {
            return kSettingsFileA;
        }
        if (!host::card::has(kSettingsFileA))
        {
            return kSettingsFileB;
        }
        return fileHeader(kSettingsFileB)->sequence > fileHeader(kSettingsFileA)->sequence ? kSettingsFileB
                                                                                           : kSettingsFileA;
    }

    inline tm::storage::AreaEntry* findAreaEntry(const char* name, int id)
    {
        u8* file = host::card::data(name);
        tm::storage::SettingsHead* head =
            reinterpret_cast<tm::storage::SettingsHead*>(file + sizeof(tm::storage::FileHeader));
        tm::storage::AreaEntry* table = reinterpret_cast<tm::storage::AreaEntry*>(
            file + sizeof(tm::storage::FileHeader) + sizeof(tm::storage::SettingsHead));
        for (int i = 0; i < head->areaCount; i++)
        {
            if (table[i].id == id)
            {
                return &table[i];
            }
        }
        return NULL;
    }

    inline void resealFile(const char* name)
    {
        tm::storage::FileHeader* h = fileHeader(name);
        h->checksum = tm::storage::checksum(host::card::data(name) + tm::storage::kChecksumFrom,
                                            h->size - tm::storage::kChecksumFrom);
    }

    inline bool insideBox(const tm::ui::layout::Box& a, const tm::ui::layout::Box& room)
    {
        return a.x0 >= room.x0 - 0.5f && a.y0 >= room.y0 - 0.5f && a.x1 <= room.x1 + 0.5f && a.y1 <= room.y1 + 0.5f;
    }

    inline bool overlapsBox(const tm::ui::layout::Box& a, const tm::ui::layout::Box& b)
    {
        float dx = (a.x1 < b.x1 ? a.x1 : b.x1) - (a.x0 > b.x0 ? a.x0 : b.x0);
        float dy = (a.y1 < b.y1 ? a.y1 : b.y1) - (a.y0 > b.y0 ? a.y0 : b.y0);
        return dx > 0.5f && dy > 0.5f;
    }

    inline tm::ui::layout::Box osdStackBox(int position, int player, int count, bool wide, float floorY = 0.0f,
                                           int playerCount = 2)
    {
        float xs = wide ? 0.75f : 1.0f;
        tm::osd::StackPlace at = tm::osd::stackPlace(position, player, xs, floorY, 0.0f, playerCount);
        float w = tm::osd::kBoxWidth * xs;
        tm::ui::layout::Box all = tm::ui::layout::none();
        for (int slot = 0; slot < count; slot++)
        {
            float cx = at.x + slot * at.dx;
            float cy = at.y + slot * at.dy;
            tm::ui::layout::Box one = {cx - w * 0.5f, cy - tm::osd::kBoxHeight * 0.5f, cx + w * 0.5f,
                                       cy + tm::osd::kBoxHeight * 0.5f};
            all = tm::ui::layout::unite(all, one);
        }
        return all;
    }

    inline tm::extra::StageGeometry makeFdGeom()
    {
        tm::extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -246.0f;
        g.blast.right = 246.0f;
        g.blast.top = 188.0f;
        g.blast.bottom = -140.0f;
        g.blast.valid = true;
        g.floor.leftX = -85.0f;
        g.floor.rightX = 85.0f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.leftLedge.x = -85.0f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 85.0f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.hasLedges = true;
        g.platformCount = 0;
        return g;
    }

    inline tm::extra::StageGeometry makeBfGeom()
    {
        tm::extra::StageGeometry g = makeFdGeom();
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.leftLedge.x = -68.4f;
        g.rightLedge.x = 68.4f;
        g.platforms[0].leftX = -57.6f;
        g.platforms[0].rightX = -20.0f;
        g.platforms[0].y = 27.2f;
        g.platforms[0].valid = true;
        g.platforms[1].leftX = 20.0f;
        g.platforms[1].rightX = 57.6f;
        g.platforms[1].y = 27.2f;
        g.platforms[1].valid = true;
        g.platforms[2].leftX = -18.8f;
        g.platforms[2].rightX = 18.8f;
        g.platforms[2].y = 54.4f;
        g.platforms[2].valid = true;
        g.platformCount = 3;
        return g;
    }
}
}
