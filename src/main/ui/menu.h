#pragma once

#include <types.h>

#include "main/ui/scratch_layout.h"
#include "shared/version.h"

// Table-driven lab menu engine. Options are constant records grouped into
// pages; every value lives in one byte or halfword of a caller-owned settings
// struct at the option's offset. Static storage only.
namespace tm {
namespace ui {
    enum OptionKind {
        kKindMenu,   // A opens page `max`
        kKindChoice, // value 0..max, shown as labels[value]; clamps
        kKindInt,    // value min..max, shown with `data` as a printf format; clamps
        kKindToggle, // value 0/1, shown as Off/On
        kKindFunc,   // A calls onChange; `data`, if set, is shown as its value
        kKindInfo    // read-only; `data`, if set, is shown as its value
    };

    enum OptionFlag {
        kFlagHalf = 0x1,        // the value is a halfword (else a byte)
        kFlagSigned = 0x2,      // the value is signed
        kFlagUnavailable = 0x4, // not built yet: grey, shows `def`, never changes
        kFlagHidden = 0x8,      // with no name: not drawn, and the cursor skips it
        kFlagBit = 0x10,        // single-bit toggle in a byte; `min` holds the bitmask
        // The value is not a setting: `offset` is into menuScratch(), bytes
        // a page fills and reads itself (an editor's copy of other data).
        kFlagScratch = 0x20,
        // Omit the row when its enabled() predicate returns false, unless
        // g_showInactiveRows is true (compacts Stage & Cast to active rows).
        kFlagHideWhenDisabled = 0x40,
        // Shown only in Top Tabs mode; omitted in Category Rail mode where
        // the action is already pinned in the left rail utility section.
        kFlagTabsOnly = 0x80
    };

    u8* menuScratch();
    extern bool g_showInactiveRows;
#ifdef __MWERKS__
    // Bit 0: active CPU fighter has DJC; bit 1: active CPU fighter has Float.
    extern u8 g_counterAvailMask;
#define TM_DJC_LABEL "\003"
#define TM_FLOAT_LABEL "\004"
#endif

    // A choice label starting with this character is listed but not built yet:
    // drawn grey, without the marker.
#define TM_UNAVAILABLE_LABEL "\001"

    struct Option {
        u8 kind;    // OptionKind
        u8 flags;   // OptionFlag bits
        u16 offset; // byte offset of the value in the settings struct
#ifdef __MWERKS__
        u8 min;     // s8 when kFlagSigned, u8 bitmask when kFlagBit
        s8 def;     // default value (also what a row not built yet shows)
        s16 max;    // INT: largest value; CHOICE: count - 1; MENU: page id
        const char* name;
#else
        s16 min;
        s16 max;    // INT: largest value; CHOICE: count - 1; MENU: page id
        s16 def;    // default value (also what a row not built yet shows)
        u16 reserved;
        const char* name;
        const char* desc;   // unused in match (descriptions live in extra/menu_descriptions.cpp)
#endif
        const void* data;   // CHOICE: const char* const* labels; INT: format; FUNC/INFO: value text
        void (*onChange)(); // after the value changed, or when A runs a FUNC
        bool (*enabled)();  // NULL: always; false: grey and skipped by the cursor
    };
#ifdef __MWERKS__
    TM_STATIC_ASSERT(sizeof(Option) == 24, tm_option_is_24_bytes);
#else
    TM_STATIC_ASSERT(sizeof(Option) == 32, tm_option_is_32_bytes);
#endif

    struct Page {
        const char* title;
        const Option* options;
        u8 count;
        u8 reserved[3];
    };

    // Directional input after key repeat, plus the face buttons this frame.
    struct MenuInput {
        int up; // steps to move this frame (0 or 1)
        int down;
        int left;
        int right;
        bool a, b;
        bool prevCat, nextCat; // L / R category or tab switch
        bool resetOpt;         // 1-tap reset highlighted option (or 2-tap rail category)
        bool resetPage;        // 2-tap reset current page to defaults
        bool upHeld;           // true while Up direction is held (post-wrap repeat detent)
        bool downHeld;         // true while Down direction is held (post-wrap repeat detent)
        bool fastStep;         // R-hold coarse +/-10 stepping on wide kKindInt rows (span >= 30)
        s8 pageStep;           // C-Stick Up (-1) / Down (+1) 5-row page jump
    };

    // Pinned left-rail utility action (Category Rail bottom section).
    struct MenuAction {
        const char* name;
        const char* label; // optional confirm label (e.g. lab::g_resetLabel)
        void (*onSelect)();
    };

    struct MenuDef {
        const Page* const* pages;
        u8 pageCount;
        // Base of the settings struct the offsets point into.
        u8* (*values)();
        // Optional top-level categories and rail utilities (0/NULL for plain menus).
        u8 categoryCount;
        const u8* categoryPages;
        const char* const* tabLabels;
        u8 utilityCount;
        const MenuAction* utilities;
    };

    enum { kMaxDepth = 6, kMaxPages = 48 };

    struct MenuState {
        u8 depth;
        u8 stack[kMaxDepth];  // page ids, [0] is the top page
        u8 cursor[kMaxPages]; // highlighted row per page (raw option index)
        u8 scroll[kMaxPages]; // first visible row per page (visible ordinal)
        u8 category;          // active top-level category (0..categoryCount-1)
        u8 railCursor;        // highlighted Category Rail item (0..cats+utils-1)
        bool railFocus;       // true while Category Rail holds focus
        bool openStart;       // true when opened with Start (else Z in Pause)
        u8 controllerType;    // gfPadType::PadType of the active owner
        // 0 = idle; else (pageId + 1) | (0x80 if armed via resetOpt on rail).
        u8 resetConfirmPage;
        // Last committed top-level category (reopened directly in Content focus).
        u8 committedCategory;
    };

    // Skip rows marked kFlagUnavailable during cursor navigation.
    enum { kSkipUnavailableRows = 1 };

    // Policy-agnostic runtime filter applied to the Lab menu without changing
    // MenuDef, Page, Option, or gen_page_strings.py layouts. NULL = full Home Lab.
    struct MenuScope {
        // Two 32-bit masks (pages 0..31 in Lo, 32..63 in Hi; avoids 64-bit shift
        // helper __shr2u on 32-bit PowerPC): hide any kKindMenu link to `pageId`.
        u32 hiddenPagesLo;
        u32 hiddenPagesHi;
        // Optional row predicate consulted inside hidden() on the active page.
        bool (*hideOption)(u8 pageId, const Option& o);
        // Optional 20-bit mask of permitted OSDs (0 = all 20 OSDs allowed).
        u32 allowedOsdMask;
        // Optional Start -> Z footer badge label and callback (closes menu first).
        const char* zActionLabel;
        void (*onZAction)();
        // Optional description override (`pageId == 0xFF` for Sidebar rail items).
        const char* (*optionDesc)(u8 pageId, u8 row, const Option* o);
        // Optional callback to disarm custom utility confirmation labels on move/close.
        void (*clearCustomConfirm)();
        // Optional post-reset hook invoked after Y: Reset Page completes.
        void (*onPageReset)(u8 pageId);
        // Present target-scoped display choices (Input Viewer, Hitboxes, Heatmap,
        // Grab Boxes, Fighter Models, PSA Debugger, Frame Meter) as P1-only Off/On
        // without clobbering Home Lab's CPU bit.
        bool soloP1Values;
        // Suppress Brawl Training jump (Z shortcut and [Z] Brawl Training footer badge).
        bool hideBrawlTraining;
        // Suppress auto-appended Credits utility at the bottom of the left rail.
        bool hideCredits;
        // Suppress global Reset Settings utility (Sidebar rail & Top Tabs Lab row).
        bool hideResetSettings;
        // Edit/read Layer-1 global OSDs directly without per-drill delta masking.
        bool directGlobalOsds;
        // Suppress live D-Pad Down -> Frame Advance shortcut while active.
        bool blockDpadDownFa;
    };

    inline void menuScopeHidePage(MenuScope& sc, u8 pageId)
    {
        if (pageId < 32)
        {
            sc.hiddenPagesLo |= (1u << pageId);
        }
        else if (pageId < 64)
        {
            sc.hiddenPagesHi |= (1u << (pageId - 32));
        }
    }

    void setMenuScope(const MenuScope* scope);
    const MenuScope* menuScope();
    // Computes Top-Tab widths spanning `488 px` across `categoryCount` (1..7)
    // categories; preserves exact 7-tab Home Lab widths when all 7 standard tabs show.
    void computeTabWidths(const MenuDef& def, float* outWidths);

    void menuReset(const MenuDef& def, MenuState& state);

    // Applies one frame of input. Returns false if B was pressed on the top
    // page (the caller decides whether that closes the menu).
    bool menuStep(const MenuDef& def, MenuState& state, const MenuInput& in);
    // Ensures focus is inside the last committed category's options pane (never
    // stranded on the left rail or an unconfirmed hover/utility row on reopen).
    void menuEnsurePaneFocus(const MenuDef& def, MenuState& state);

#ifndef __MWERKS__
    // Rewinds to the top page, then opens `path` (page ids below the top)
    // through its rows; false, changing nothing, if a row on the way is
    // disabled. Used by host tests only.
    bool menuJump(const MenuDef& def, MenuState& state, const u8* path, int count);
#endif

    // Draws the menu in the 2D pass (inside gfx::begin()/end()).
    void menuDraw(const MenuDef& def, MenuState& state);
    // Triggers 8f open settle (open=true) or 4f fast non-blocking exit (open=false).
    void menuAnim(bool open);
    void menuDrawClosing();

    // The row whose function A is running (for rows that share one).
    int activeRow();

    // Asks the game for one of its menu sounds (game::MenuSound,
    // shared/game/menu_sound.h) and logs the id. Only menuStep sounds (a move
    // or value change, a page or function, B leaving a page, A on an
    // unavailable row), not menuJump or the value setters, so only a button
    // press does. Silent while g_menuQuiet is set (Frame Decrement's replay).
    void menuSound(int id);
    // Plays a crisp 1-shot full-volume audio cue audition from a row's onChange
    // callback and suppresses the duplicate kSoundMove tick for that step.
    void auditionAudioCue(int soundId = 0);
    void auditionAudioCueStyled(int soundId, float vol, int autoStopFrames = 0);
    extern bool g_menuQuiet;

    // The page shown and the option under the cursor (NULL on an empty page).
    int currentPage(const MenuState& state);
    const Option* currentOption(const MenuDef& def, const MenuState& state);

    bool hasValue(const Option& o);
    int optionValue(const MenuDef& def, const Option& o);
    void setOptionValue(const MenuDef& def, const Option& o, int value);
    // Clamps every stored value of every page into its option's range.
    void clampAll(const MenuDef& def);
    // Sets every stored value of every page to its option's default.
    void defaultAll(const MenuDef& def);
    // Sets one stored non-scratch option to its default (preserving sibling
    // bits on kFlagBit). Returns true if the option was stored and reset.
    bool defaultOption(const MenuDef& def, const Option& o);
    // Sets every stored non-scratch option on `pageId` to its default.
    // Returns false if `pageId` is out of range.
    bool defaultPage(const MenuDef& def, int pageId);
    // Sets every stored non-scratch option whose storage bytes fall inside
    // `[offset, offset + size)` to its default.
    void defaultRange(const MenuDef& def, u16 offset, u16 size);
}
}
