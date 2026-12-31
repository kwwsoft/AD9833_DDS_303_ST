#ifndef SOFT_SPI_BUS_HPP
#define SOFT_SPI_BUS_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_gpio.h"
#include <cstdint>

/*
===============================================================================
 МОДУЛЬ ПРОГРАМНОГО SPI ДЛЯ AD9833 ТА MCP410xx (SoftSpiBus.hpp)
 Статичний C++17 драйвер (header-only) без використання динамічної пам'яті.
===============================================================================

1. РОЗПІНОВКА (Порт GPIOB):
   - PB3 : CLK       (лінія тактування)
   - PB4 : MCP410_CS (вибір цифрового потенціометра MCP410xx, активний 0)
   - PB5 : DAT       (лінія даних MOSI)
   - PB6 : AD9833_CS (вибір DDS-синтезатора AD9833 / FSYNC, активний 0)

2. ОСОБЛИВОСТІ РЕЖИМІВ SPI:
   - writeAd9833(word) : SPI Mode 2 (CPOL = 1, CPHA = 0) — CLK у простої HIGH,
                         фіксація біта по спаду (LOW), утримання >= 80 нс.
   - writeMcp410(word) : SPI Mode 0 (CPOL = 0, CPHA = 0) — CLK у простої LOW,
                         фіксація біта по фронту (HIGH), утримання >= 130 нс.

3. МЕТОДИ КЛАСУ SoftSpiBus:
   - init()            : Ініціалізація тактування GPIOB та налаштування виходів.
   - writeAd9833(data) : Передача 16-бітного керуючого слова в AD9833 (MSB first).
   - writeMcp410(data) : Передача 16-бітного слова команди/даних у MCP410xx (MSB first).
===============================================================================
*/

class SoftSpiBus {
private:
    // Апаратна прив'язка шини (GPIOB)
    static inline GPIO_TypeDef* const Port = GPIOB;
    static constexpr uint32_t RccPortPeriph = RCC_AHBPeriph_GPIOB;

    static constexpr uint16_t PinClk      = GPIO_Pin_3;
    static constexpr uint16_t PinMcp410Cs = GPIO_Pin_4;
    static constexpr uint16_t PinDat      = GPIO_Pin_5;
    static constexpr uint16_t PinAd9833Cs = GPIO_Pin_6;

    // Пряме керування регістрами BSRR / BRR (атомарно за 1 такт)
    static inline void ad9833CsLow()  noexcept { Port->BRR  = PinAd9833Cs; }
    static inline void ad9833CsHigh() noexcept { Port->BSRR = PinAd9833Cs; }

    static inline void mcp410CsLow()  noexcept { Port->BRR  = PinMcp410Cs; }
    static inline void mcp410CsHigh() noexcept { Port->BSRR = PinMcp410Cs; }

    static inline void clkLow()       noexcept { Port->BRR  = PinClk; }
    static inline void clkHigh()      noexcept { Port->BSRR = PinClk; }

    static inline void datLow()       noexcept { Port->BRR  = PinDat; }
    static inline void datHigh()      noexcept { Port->BSRR = PinDat; }

    // Рекурсивна розгортка точних наносекундних затримок через NOP на етапі компіляції
    template <uint32_t Count>
    static inline void delayNops() noexcept {
        if constexpr (Count > 0) {
            __asm volatile("NOP");
            delayNops<Count - 1>();
        }
    }

public:
    // Забороняємо створення екземплярів класу — тільки статичний інтерфейс
    SoftSpiBus() = delete;

    // Ініціалізація ліній програмного SPI
    static void init() noexcept {
        RCC_AHBPeriphClockCmd(RccPortPeriph, ENABLE);

        GPIO_InitTypeDef port{};
        port.GPIO_Pin   = PinClk | PinMcp410Cs | PinDat | PinAd9833Cs;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_OUT;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(Port, &port);

        // Піднімаємо обидва Chip Select (мікросхеми не вибрані)
        ad9833CsHigh();
        mcp410CsHigh();
        clkHigh();
        datHigh();
    }

    // Передача 16-бітного слова в AD9833 (SPI Mode 2: фіксація по спаду CLK)
    static void writeAd9833(uint16_t data) noexcept {
        ad9833CsHigh();
        clkHigh();
        datHigh();

        ad9833CsLow();

        for (uint16_t mask = 0x8000U; mask != 0U; mask >>= 1U) {
            if ((data & mask) == 0U) {
                datLow();
            } else {
                datHigh();
            }

            // Фіксуємо рівень по спаду тактового сигналу
            clkLow();
            // Утримання низького рівня CLK не менше 80 нс (перевірено аналізатором)
            delayNops<5>();
            clkHigh();
        }

        // Пауза перед підняттям FSYNC/CS не менше 80 нс
        delayNops<4>();

        ad9833CsHigh();
        clkHigh();
        datHigh();
    }

    // Передача 16-бітного слова в цифровий потенціометр MCP410xx (SPI Mode 0: фіксація по фронту CLK)
    static void writeMcp410(uint16_t data) noexcept {
        mcp410CsHigh();
        clkLow();
        datHigh();

        mcp410CsLow();
        delayNops<4>();

        for (uint16_t mask = 0x8000U; mask != 0U; mask >>= 1U) {
            if ((data & mask) == 0U) {
                datLow();
            } else {
                datHigh();
            }

            // Фіксуємо рівень по наростаючому фронту тактового сигналу
            clkHigh();
            // Утримання високого рівня CLK не менше 130 нс (перевірено аналізатором)
            delayNops<10>();
            clkLow();
        }

        // Пауза перед підняттям CS не менше 80 нс
        delayNops<4>();

        mcp410CsHigh();
        clkLow();
        datHigh();
    }
};

#endif // SOFT_SPI_BUS_HPP
