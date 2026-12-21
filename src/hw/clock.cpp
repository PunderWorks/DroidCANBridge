// clock.cpp
// The board's clock: HSI48 undivided, so SYSCLK, HCLK and PCLK all run at
// 48 MHz. STM32duino's generic C092 variant leaves SystemClock_Config()
// empty (weak), which would leave the chip on its 12 MHz reset clock.
// FDCAN takes its kernel clock from PCLK (fdcan_bus.cpp), so this is what
// the bit timing in core/can_timing.h assumes. There is no crystal on V1.0:
// see PCB/next-revision.md for what HSI48's accuracy means for CAN.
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
