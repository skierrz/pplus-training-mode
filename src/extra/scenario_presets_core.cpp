// Host-test translation unit for pure scenario presets core logic.
// On Wii (MWCC), src/extra/scenario_presets.cpp includes all five .inl
// fragments into a single translation unit so MWCC pools constants and avoids
// multi-TU trampoline and code-size overhead.
#ifndef __MWERKS__
#include "extra/scenario_presets_core.inl"
#include "extra/scenario_presets_step.inl"
#include "extra/scenario_presets_cpu.inl"
#endif
