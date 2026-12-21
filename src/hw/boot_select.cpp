// boot_select.cpp -- see boot_select.h.
#include "hw/boot_select.h"

#include <Arduino.h>

namespace dcb {

bool bootFromPin() { return (FLASH->OPTR & FLASH_OPTR_nBOOT_SEL) == 0; }

void ensureBootFromPin() {
  if (bootFromPin()) return;
  if (HAL_FLASH_Unlock() != HAL_OK) return;
  if (HAL_FLASH_OB_Unlock() == HAL_OK) {
    FLASH_OBProgramInitTypeDef ob = {};
    ob.OptionType = OPTIONBYTE_USER;   // user bits only: the HAL keeps the RDP level
    ob.USERType = OB_USER_NBOOT_SEL;   // and every user bit outside this mask
    ob.USERConfig = OB_BOOT0_FROM_PIN;
    if (HAL_FLASHEx_OBProgram(&ob) == HAL_OK) HAL_FLASH_OB_Launch();  // resets on success
    HAL_FLASH_OB_Lock();
  }
  HAL_FLASH_Lock();
}

}  // namespace dcb
