// version.h
// The firmware version, reported in GetNodeInfo through the app descriptor.
// Bump it here for every release.
#pragma once

// The node name, in the app descriptor and the bootloader's GetNodeInfo.
#define DCB_BOARD_NAME "com.punderworks.droidcanbridge"

#define FIRMWARE_MAJOR 0
#define FIRMWARE_MINOR 3
#define FIRMWARE_PATCH 1

// The board revisions this firmware runs on: V1.0 and V1.1 (hardware major
// 1, minor 0 to 1). The board reports its own minor version at run time:
// 1 when the HSE crystal starts (only V1.1 has one), else 0
// (core/can_timing.h, boardHwMinor). Images before 0.4.0 cover only 1.0, so
// a V1.1 board refuses them over CAN; the web installer doesn't check.
#define HW_MAJOR 1
#define HW_MINOR_MIN 0
#define HW_MINOR_MAX 1

// The git commit, from scripts/firmware/git_version.py (0 when unknown).
#if __has_include("dcb_git.h")
#include "dcb_git.h"
#endif
#ifndef DCB_VCS_COMMIT
#define DCB_VCS_COMMIT 0
#endif
