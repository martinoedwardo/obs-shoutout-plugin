#pragma once

// util/base.h provides the low-level blog() logging function.
// This is safe to include in any translation unit.
#include <util/base.h>

#define PLUGIN_NAME "obs-shoutout-manager"

// Overridden by the build system (-DPLUGIN_VERSION=...) so release builds
// stamp the real tag into the OBS log.
#ifndef PLUGIN_VERSION
#define PLUGIN_VERSION "dev"
#endif

// plog() - plugin log - wraps OBS blog() with plugin name prefix
// Usage: plog(LOG_INFO, "message %s", str);
#define plog(level, msg, ...) \
    blog(level, "[" PLUGIN_NAME "] " msg, ##__VA_ARGS__)
