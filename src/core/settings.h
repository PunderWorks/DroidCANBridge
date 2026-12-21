// settings.h
// The settings record: who the bridge is and how its UART starts, as the web
// installer writes it into the last flash page (0x0803F800) over the FTDI
// header. installer/settings.js writes the same bytes; the two are held
// together by the same test vectors (test/test_core, installer/test).
//
// Layout v1, little-endian, 52 bytes (the installer pads the write to 64 with
// 0xFF, the erased value):
//
//   0  u32   magic   0x53424344 ("DCBS")
//   4  u8    layout  1
//   5  u8    node ID (70-99)
//   6  u8    profile (punderworks.serial PROFILE_*)
//   7  u8    format  (punderworks.serial kFormat*)
//   8  u32   baud
//  12  char  label[33], NUL-terminated, NUL-padded, printable ASCII
//  45  u8    reserved[3], 0
//  48  u32   CRC-32 (IEEE, as zlib's) of bytes 0-47
//
// The page is shared with the CAN bootloader to come (PunderCAN design.md,
// "STM32 bridge CAN bootloader"); a later layout may grow the record, but
// never moves these fields.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/bridge_config.h"

namespace dcb {

constexpr uint32_t kSettingsAddress = 0x0803F800;
constexpr uint32_t kSettingsMagic = 0x53424344;  // "DCBS"
constexpr uint8_t kSettingsLayout = 1;
constexpr size_t kSettingsSize = 52;             // the record
constexpr size_t kSettingsWriteSize = 64;        // what the installer writes

enum class SettingsStatus : uint8_t {
  kOk,
  kBlank,      // erased page: never configured
  kBadMagic,   // something else is in the page
  kBadLayout,  // a layout this firmware doesn't know
  kBadCrc,     // damaged or half-written
  kBadValue,   // well-formed but out of range (node ID, baud, format, label)
};

// "ok", "not configured", ...: for the status line.
const char *settingsStatusName(SettingsStatus s);

// Reads a record from `in` (at least kSettingsSize bytes). Only kOk fills
// `out`; anything else leaves it untouched.
SettingsStatus decodeSettings(const uint8_t *in, size_t len, BridgeConfig *out);

// Writes `c` as a record into `out` (kSettingsWriteSize bytes: the record,
// then 0xFF). False, writing nothing, if `c` wouldn't decode as kOk.
bool encodeSettings(const BridgeConfig &c, uint8_t *out, size_t len);

}  // namespace dcb
