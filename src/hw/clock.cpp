// clock.cpp -- see clock.h.
// SYSCLK: HSI48 undivided, so SYSCLK, HCLK and PCLK all run at 48 MHz.
// STM32duino's generic C092 variant leaves SystemClock_Config() empty (weak),
// which would leave the chip on its 12 MHz reset clock.
#include "hw/clock.h"

#include <Arduino.h>

extern "C" void SystemClock_Config(void) {
  RCC_OscInitTypeDef osc = {};
  RCC_ClkInitTypeDef clk = {};

  __HAL_FLASH_SET_LATENCY(FLASH_LATENCY_1);  // 1 wait state above 24 MHz

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  osc.HSIState = RCC_HSI_ON;
  osc.HSIDiv = RCC_HSI_DIV1;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) Error_Handler();

  clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
  clk.AHBCLKDivider = RCC_HCLK_DIV1;
  clk.APB1CLKDivider = RCC_APB1_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_1) != HAL_OK) Error_Handler();
}

namespace dcb {

// On packages under 48 pins the HSE always uses PC14-OSCX_IN/PC15-OSCX_OUT
// (RM0490 §8.3.13, and FLASH_OPTR bit HSE_NOT_REMAPPED, §4.7.6), so there is
// nothing to remap. HSEON takes the pins from the GPIO; clearing it gives
// them back.
bool hseStart(uint32_t timeoutMs) {
  if (READ_BIT(RCC->CR, RCC_CR_HSERDY)) return true;
  SET_BIT(RCC->CR, RCC_CR_HSEON);
  uint32_t start = HAL_GetTick();
  while (!READ_BIT(RCC->CR, RCC_CR_HSERDY)) {
    if (HAL_GetTick() - start >= timeoutMs) {
      CLEAR_BIT(RCC->CR, RCC_CR_HSEON);
      return false;
    }
  }
  // The clock detector starts once HSE is ready (RM0490 §6.2.7).
  SET_BIT(RCC->CR, RCC_CR_CSSON);
  return true;
}

}  // namespace dcb

// The clock security system's interrupt is the NMI. HSE clocks only FDCAN,
// so the core keeps running if the crystal stops, but the bus would go
// silent. Reset instead: the next boot finds no crystal and runs the bus from
// HSI48. The flag must be cleared or the NMI repeats (RM0490 §6.2.7).
extern "C" void NMI_Handler(void) {
  if (READ_BIT(RCC->CIFR, RCC_CIFR_CSSF)) {
    WRITE_REG(RCC->CICR, RCC_CICR_CSSC);
    NVIC_SystemReset();
  }
}
