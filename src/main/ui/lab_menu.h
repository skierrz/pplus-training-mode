#pragma once

#include "main/ui/menu.h"

// The lab menu: its pages (ui/pages/) over main::Settings.
namespace tm {
namespace ui {
    const MenuDef& labMenu();
    // Dynamically swaps the page table pointer/count inside labMenu() so extra
    // curated modes can append mode-owned pages in slots P_COUNT..kMaxPages-1.
    void setLabMenuPages(const Page* const* pages, u8 pageCount);
    // Dynamically swaps the top-level category list and left-rail utility slice
    // inside labMenu()'s fixed 32-byte MenuDef without changing its RAM address.
    void setLabMenuLayout(u8 categoryCount, const u8* categoryPages, const char* const* tabLabels, u8 utilityCount,
                          const MenuAction* utilities);
    void resetLabMenuLayout();
    void labMenuDetach();
    // Prepends Row 0 ("Stop Move CPU" / "Stop Freeze CPU" / "Stop Playback") on
    // P_GENERAL only while an override loop is active; restores exact kGeneral
    // indices 0..10 otherwise. Returns true when the stop row is active.
    bool syncStopEscapeRow();
    bool hasStopEscapeRow();

    void clampSettings();
    // Sets every setting a menu row shows to that row's default.
    void applyMenuDefaults();
    bool applyMenuDefaultOption(int pageId, int row);
    bool applyMenuDefaultPage(int pageId);
    void applyMenuDefaultRange(u16 offset, u16 size);
}
}
