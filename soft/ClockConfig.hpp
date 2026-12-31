#ifndef CLOCK_CONFIG_HPP
#define CLOCK_CONFIG_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_flash.h"
#include <cstdint>

/*
===============================================================================
 ћќƒ”Ћ№ ¬≤ƒћќ¬ќ—“≤… ќ√ќ “ј “”¬јЌЌя —»—“≈ћ» (ClockConfig.hpp)
 јдаптовано п≥д STM32F303CCT6 (Cortex-M4, до 72 ћ√ц).
 Ќалаштуванн€ 72 ћ√ц в≥д зовн≥шнього кварцу 8 ћ√ц (HSE) з авто-переходом на
 64 ћ√ц в≥д внутр≥шнього генератора (HSI) при старт≥ або збоњ кварцу "на льоту".
===============================================================================

1.  ќЌ‘≤√”–ј÷≤я Ў»Ќ “ј FLASH:
   - SYSCLK / AHB / APB2 : 72 ћ√ц (HSE) або 64 ћ√ц (HSI).
   - APB1 (TIM2..4, I2C, UART2..3): 36 ћ√ц (HSE) або 32 ћ√ц (HSI).
   - Flash Latency       : 2 цикли оч≥куванн€ (FLASH_Latency_2) + Prefetch Buffer.

2. —“ј“”—» ƒ∆≈–≈Ћј “ј “”¬јЌЌя (enum class ClockSourceStatus):
   - Hse72MHz            : Ўтатний режим роботи в≥д зовн≥шнього кварцу 8 ћ√ц -> 72 ћ√ц.
   - Hsi64MHzFallback    :  варц не запустивс€ при старт≥ Ч система працюЇ на 64 ћ√ц HSI.
   - Hsi64MHzCssFault    :  варц в≥дмовив п≥д час роботи Ч спрацював CSS, система
                           авар≥йно в≥дновлена на 64 ћ√ц HSI.

3. ћ≈“ќƒ»  Ћј—” ClockConfig:
   - init72MHzWithFallback() : √оловна ≥н≥ц≥ал≥зац≥€ тактуванн€ (викликати першою в main()).
                               јктивуЇ апаратний Clock Security System (CSS).
   - handleCssFailure()      : ќбробник в≥дмови кварцу. ¬икликати всередин≥ NMI_Handler()!
                               —кидаЇ прапорець CSS ≥ переводить PLL на 64 ћ√ц HSI.
   - status()                : ѕовертаЇ поточний стан джерела тактуванн€ (ClockSourceStatus).
===============================================================================
*/

enum class ClockSourceStatus {
    Hse72MHz,         // Ќормальна робота в≥д зовн≥шнього кварцу 8 ћ√ц -> 72 ћ√ц
    Hsi64MHzFallback, // јвар≥йний старт в≥д внутр≥шнього HSI -> 64 ћ√ц (кварц не запустивс€)
    Hsi64MHzCssFault  // јвар≥йне перемиканн€ на HSI 64 ћ√ц п≥д час роботи (кварц в≥дваливс€ в польот≥!)
};

class ClockConfig {
private:
    static inline volatile ClockSourceStatus currentStatus_ = ClockSourceStatus::Hsi64MHzFallback;

    static void configureFlashLatency() noexcept {
        FLASH_PrefetchBufferCmd(ENABLE);
        FLASH_SetLatency(FLASH_Latency_2); // 2 цикли оч≥куванн€ дл€ 48..72 ћ√ц
    }

    static void configureBusDividers() noexcept {
        RCC_HCLKConfig(RCC_SYSCLK_Div1);   // AHB  = SYSCLK (72 або 64 ћ√ц)
        RCC_PCLK2Config(RCC_HCLK_Div1);    // APB2 = HCLK   (72 або 64 ћ√ц)
        RCC_PCLK1Config(RCC_HCLK_Div2);    // APB1 = HCLK/2 (36 або 32 ћ√ц)
    }

    // ¬нутр≥шн≥й пом≥чник дл€ запуску PLL в≥д HSI (64 ћ√ц)
    static void switchToHsi64MHz() noexcept {
        // Ќа момент виклику €дро вже апаратно працюЇ на чистому HSI (8 ћ√ц)
        RCC_HSEConfig(RCC_HSE_OFF);
        RCC_PLLCmd(DISABLE);
        while (RCC_GetFlagStatus(RCC_FLAG_PLLRDY) != RESET) {
            __NOP();
        }

        configureFlashLatency();
        configureBusDividers();

        // HSI/2 (4 ћ√ц) * 16 = 64 ћ√ц
        RCC_PLLConfig(RCC_PLLSource_HSI_Div2, RCC_PLLMul_16);
        RCC_PLLCmd(ENABLE);
        while (RCC_GetFlagStatus(RCC_FLAG_PLLRDY) == RESET) {
            __NOP();
        }

        RCC_SYSCLKConfig(RCC_SYSCLKSource_PLLCLK);
        while (RCC_GetSYSCLKSource() != 0x08) {
            __NOP();
        }

        SystemCoreClockUpdate();
    }

public:
    static ClockSourceStatus init72MHzWithFallback() noexcept {
        RCC_DeInit();

        RCC_HSEConfig(RCC_HSE_ON);
        ErrorStatus hseStatus = RCC_WaitForHSEStartUp();

        if (hseStatus == SUCCESS) {
            configureFlashLatency();
            configureBusDividers();

            // ” STM32F303 джерелом HSE дл€ PLL Ї PREDIV1 (за замовчуванн€м д≥лить на 1: 8 ћ√ц * 9 = 72 ћ√ц)
            RCC_PREDIV1Config(RCC_PREDIV1_Div1);
            RCC_PLLConfig(RCC_PLLSource_PREDIV1, RCC_PLLMul_9);
            RCC_PLLCmd(ENABLE);
            while (RCC_GetFlagStatus(RCC_FLAG_PLLRDY) == RESET) {
                __NOP();
            }

            RCC_SYSCLKConfig(RCC_SYSCLKSource_PLLCLK);
            while (RCC_GetSYSCLKSource() != 0x08) {
                __NOP();
            }

            SystemCoreClockUpdate();
            currentStatus_ = ClockSourceStatus::Hse72MHz;

            // ¬микаЇмо апаратний мон≥торинг кварцу (CSS)
            RCC_ClockSecuritySystemCmd(ENABLE);
        } else {
            switchToHsi64MHz();
            currentStatus_ = ClockSourceStatus::Hsi64MHzFallback;
        }

        return currentStatus_;
    }

    // ¬икликаЇтьс€ з NMI_Handler при апаратному збоњ кварцу п≥д час роботи!
    static void handleCssFailure() noexcept {
        // 1. ќбов'€зково скидаЇмо прапорець перериванн€ CSS, ≥накше NMI викликатиметьс€ в≥чно
        RCC_ClearITPendingBit(RCC_IT_CSS);

        // 2. ¬имикаЇмо мон≥торинг несправного HSE
        RCC_ClockSecuritySystemCmd(DISABLE);

        // 3. ¬≥дновлюЇмо високу частоту (64 ћ√ц) в≥д внутр≥шнього генератора HSI
        switchToHsi64MHz();

        // 4. ‘≥ксуЇмо статус авар≥њ дл€ основноњ програми
        currentStatus_ = ClockSourceStatus::Hsi64MHzCssFault;
    }

    static ClockSourceStatus status() noexcept {
        return currentStatus_;
    }
};

#endif // CLOCK_CONFIG_HPP
