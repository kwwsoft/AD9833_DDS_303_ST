#ifndef STM32F30X_IT_HPP
#define STM32F30X_IT_HPP

#include "stm32f30x.h"

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// Обробники системних винятків ядра Cortex-M4
// ============================================================================
void NMI_Handler(void) noexcept;
void HardFault_Handler(void) noexcept;
void MemManage_Handler(void) noexcept;
void BusFault_Handler(void) noexcept;
void UsageFault_Handler(void) noexcept;
void SVC_Handler(void) noexcept;
void DebugMon_Handler(void) noexcept;
void PendSV_Handler(void) noexcept;
void SysTick_Handler(void) noexcept;

// ============================================================================
// Обробники переривань периферії STM32F303 (додавати сюди за потреби)
// ============================================================================
// void TIM2_IRQHandler(void) noexcept;
// void USART1_IRQHandler(void) noexcept;

#ifdef __cplusplus
}
#endif

#endif // STM32F30X_IT_HPP
