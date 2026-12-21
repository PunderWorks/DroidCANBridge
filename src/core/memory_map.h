// memory_map.h
// Where everything lives in the STM32C092's flash and RAM (PunderCAN
// docs/design.md, "STM32 bridge CAN bootloader"):
//
//   0x0800_0000  32 KB   CAN bootloader (src/bootloader). Never updated over CAN.
//   0x0800_8000  222 KB  The application (src/main.cpp), with its app descriptor.
//   0x0803_F800  2 KB    Settings page (core/settings.h), read by both.
//
//   0x2000_7700  256 B   Handoff record (PunderCAN handoff.h): the application
//                        writes it, resets, and the bootloader takes it. Both
//                        images leave it out of their RAM (maximum_ram_size in
//                        platformio.ini), so a reset doesn't clear it.
//
// platformio.ini repeats these numbers for the linker: board_build.
// flash_offset and board_upload.maximum_size / maximum_ram_size.
#pragma once

#include <stdint.h>

namespace dcb {

constexpr uint32_t kFlashBase = 0x08000000;
constexpr uint32_t kFlashPageSize = 2048;
constexpr uint32_t kBootloaderSize = 0x8000;
constexpr uint32_t kAppAddress = kFlashBase + kBootloaderSize;
constexpr uint32_t kSettingsAddress = 0x0803F800;
constexpr uint32_t kAppSize = kSettingsAddress - kAppAddress;  // 227328
// The application's app descriptor sits right after its vector table (48
// words on the C092), at a fixed place so the web installer reads the
// installed version with one 80-byte read (boards/stm32c092xc.ld,
// .app_descriptor; scripts/firmware/merge_image.py checks it).
constexpr uint32_t kAppDescriptorOffset = 0xC0;
constexpr uint32_t kAppFirstPage = kBootloaderSize / kFlashPageSize;  // 16
constexpr uint32_t kSettingsPage = (kSettingsAddress - kFlashBase) / kFlashPageSize;  // 127

constexpr uint32_t kRamBase = 0x20000000;
constexpr uint32_t kRamSize = 30 * 1024;
constexpr uint32_t kHandoffSize = 256;
constexpr uint32_t kHandoffAddress = kRamBase + kRamSize - kHandoffSize;

static_assert(kAppAddress % kFlashPageSize == 0 && kSettingsAddress % kFlashPageSize == 0, "page aligned");
static_assert(kAppSize == 227328, "222 KB application");

}  // namespace dcb
