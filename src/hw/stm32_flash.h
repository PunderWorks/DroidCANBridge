// stm32_flash.h
// The STM32C092's flash as a FlashDriver (core/app_flash_sink.h): page
// erase and double-word programming through the HAL. No logic of its own.
#pragma once

#include "core/app_flash_sink.h"

namespace dcb {

class Stm32Flash : public FlashDriver {
public:
  bool erasePage(uint32_t page) override;
  bool program(uint32_t address, const uint8_t *dword) override;
  const uint8_t *appRegion() const override;
};

}  // namespace dcb
