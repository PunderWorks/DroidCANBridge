// version.h
// The firmware version, reported in GetNodeInfo through the app descriptor.
// Bump it here for every release.
#pragma once

// The node name, in the app descriptor and the bootloader's GetNodeInfo.
#define DCB_BOARD_NAME "com.punderworks.droidcanbridge"

#define FIRMWARE_MAJOR 0
#define FIRMWARE_MINOR 2
#define FIRMWARE_PATCH 0

// The board revisions this firmware runs on: V1.0 (hardware major 1, minor
// 0 to 0).
#define HW_MAJOR 1
#define HW_MINOR_MIN 0
#define HW_MINOR_MAX 0
#define HW_MINOR 0  // the board this image reports itself as

// The git commit, from scripts/firmware/git_version.py (0 when unknown).
#if __has_include("dcb_git.h")
#include "dcb_git.h"
#endif
#ifndef DCB_VCS_COMMIT
#define DCB_VCS_COMMIT 0
#endif
