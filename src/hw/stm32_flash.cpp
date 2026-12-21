// stm32_flash.cpp -- see stm32_flash.h.
#include "hw/stm32_flash.h"

#include <Arduino.h>
#include <string.h>

#include "core/memory_map.h"

namespace dcb {

bool Stm32Flash::erasePage(uint32_t page) {
  FLASH_EraseInitTypeDef erase = {};
  erase.TypeErase = FLASH_TYPEERASE_PAGES;
  erase.Page = page;
  erase.NbPages = 1;
  uint32_t failedPage = 0;
  HAL_FLASH_Unlock();
  bool ok = HAL_FLASHEx_Erase(&erase, &failedPage) == HAL_OK;
  HAL_FLASH_Lock();
  return ok;
}

bool Stm32Flash::program(uint32_t address, const uint8_t *dword) {
  uint64_t value;
  memcpy(&value, dword, sizeof(value));
  HAL_FLASH_Unlock();
  bool ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, address, value) == HAL_OK;
  HAL_FLASH_Lock();
  return ok;
}

const uint8_t *Stm32Flash::appRegion() const { return (const uint8_t *)kAppAddress; }

}  // namespace dcb
