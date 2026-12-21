// watchdog.h
// The STM32C092's independent watchdog (IWDG): start, feed, and whether it
// caused the last reset. Register access only; the setting comes from
// core/health.h. (STM32duino's IWatchdog library does the same at 3 KB more,
// too much for the 32 KB bootloader.)
#pragma once

#include "core/health.h"

namespace dcb {

// Starts the watchdog with `w`. Once started it can't be stopped: only a
// reset does that.
void watchdogStart(WatchdogSetting w);
void watchdogFeed();

// True if the watchdog caused the last reset. With `clear`, clears every
// reset flag (the application does this; the bootloader leaves them).
bool watchdogCausedReset(bool clear);

}  // namespace dcb
