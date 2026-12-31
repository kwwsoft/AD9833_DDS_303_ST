#include "stm32f30x_it.hpp"
#include "ClockConfig.hpp"
#include "SystemTime.hpp"
#include "Usart1Dma.hpp"

extern "C" {

// ============================================================================
// Обробники системних винятків ядра Cortex-M4
// ============================================================================

void NMI_Handler(void) noexcept {
    if (RCC_GetITStatus(RCC_IT_CSS) != RESET) {
        ClockConfig::handleCssFailure();
    }
}

void HardFault_Handler(void) noexcept {
    // Зупинка відладчика при аварії (якщо підключений ST-Link / J-Link)
    __asm volatile("bkpt #0");
    // Апаратне перезавантаження в автономному режимі
    NVIC_SystemReset();
}

void MemManage_Handler(void) noexcept {
    __asm volatile("bkpt #0");
    while (true) {}
}

void BusFault_Handler(void) noexcept {
    __asm volatile("bkpt #0");
    while (true) {}
}

void UsageFault_Handler(void) noexcept {
    __asm volatile("bkpt #0");
    while (true) {}
}

void SVC_Handler(void) noexcept {
}

void DebugMon_Handler(void) noexcept {
}

void PendSV_Handler(void) noexcept {
}

void SysTick_Handler(void) noexcept {
    SystemTime::onTick();
}

void USART1_IRQHandler(void) noexcept {
    Usart1Dma::onIrq();
}

// ============================================================================
// Обробники переривань периферії STM32F303
// ============================================================================

} // extern "C"
