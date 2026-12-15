#pragma once

// Single source of truth for the plugin's identity and version.
#define TM_PLUGIN_NAME "TrainingMode"
#define TM_PLUGIN_AUTHOR "skier"
#define TM_VERSION "1.0.1"
#define TM_VERSION_MAJOR 1
#define TM_VERSION_MINOR 0
#define TM_VERSION_PATCH 1
// What the screen shows, so a screenshot says which build it is: short
// enough to clear the notice and the recording bar on 4:3. TM_VERSION
// stays numeric for Syringe.
#ifdef TM_VERSION_MARK_HEADER
#include "version_mark.h"
#endif
#ifndef TM_VERSION_MARK
#define TM_VERSION_MARK "P+TM v1.0.1-dev"
#endif
#ifndef TM_NIGHTLY
#define TM_NIGHTLY 0
#endif

// C++03 compile-time assertion (MWCC 4.2 has no static_assert): an array of
// negative size fails to compile.
#ifdef __GNUC__
#define TM_STATIC_ASSERT(cond, name) typedef char name[(cond) ? 1 : -1] __attribute__((unused))
#else
#define TM_STATIC_ASSERT(cond, name) typedef char name[(cond) ? 1 : -1]
#endif

// PluginMeta::NAME and ::AUTHOR are char[20], including the terminating NUL.
TM_STATIC_ASSERT(sizeof(TM_PLUGIN_NAME) <= 20, tm_plugin_name_fits_in_PluginMeta);
TM_STATIC_ASSERT(sizeof(TM_PLUGIN_AUTHOR) <= 20, tm_plugin_author_fits_in_PluginMeta);
// Keep on-screen version watermark compact enough for 4:3 CRT margins.
TM_STATIC_ASSERT(sizeof(TM_VERSION_MARK) <= 25, tm_version_mark_fits_on_4_3);
