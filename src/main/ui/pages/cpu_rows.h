#pragma once

#include "main/cpu/actions.h"
#include "main/ui/pages/pages.h"

// Rows of the CPU and Tech pages that apply only while CPU Control is Lab.
namespace tm {
namespace ui {
namespace pages {
    bool cpuLabControl();

    enum {
        kCounterGroundSize = cpu::kGroundActionCount,
        kCounterAirSize = cpu::kAirActionCount,
        kCounterShieldSize = cpu::kShieldActionCount
    };
#ifdef __MWERKS__
    extern const char* kTdiLabels;
    extern const char* kCounterGround;
    extern const char* kCounterAir;
    extern const char* kCounterShield;
#else
    TM_LABELS_EXTERN_DECL(kTdiLabels, cpu::kTdiCount);
    extern const char* kCounterGround[kCounterGroundSize];
    extern const char* kCounterShield[kCounterShieldSize];
    TM_LABELS_EXTERN_DECL(kCounterAir, kCounterAirSize);
#endif
    // Enables/disables fighter-specific DJC/Float counter labels for the active CPU.
    bool counterLabels();
    // Primes P_COUNTER_POOL to open on `cat` (Air / Shield) when entered from
    // a Scenarios jump row; cleared on consumption or when visiting CPU Counters.
    void primePoolCategory(u8 cat);
    void clearPoolCategoryPrime(u8 matchCat);
    u8 primedPoolCategory();
}
}
}

#define TM_CPU_TOGGLE(name, f, def) \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f), TM_FIELD(f), 0, 1, def, name, NULL, NULL, ::tm::ui::pages::cpuLabControl)
#define TM_CPU_INT(name, f, lo, hi, def, format)                                                        \
    TM_ROW(::tm::ui::kKindInt, TM_HALF(f) | TM_SIGNED(lo), TM_FIELD(f), lo, hi, def, name, format, NULL, \
           ::tm::ui::pages::cpuLabControl)
#define TM_CPU_CHOICE(name, f, labels, def)                                                                   \
    TM_ROW(::tm::ui::kKindChoice, TM_HALF(f), TM_FIELD(f), 0, TM_COUNT(labels) - 1, def, name, labels, NULL, \
           ::tm::ui::pages::cpuLabControl)
#define TM_CPU_CHOICE_P(name, f, labels, count, def)                                                                   \
    TM_ROW(::tm::ui::kKindChoice, TM_HALF(f), TM_FIELD(f), TM_CHOICE_LO, (count) - 1, def, name, labels, NULL, \
           ::tm::ui::pages::cpuLabControl)
