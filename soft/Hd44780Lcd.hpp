#ifndef HD44780_LCD_HPP
#define HD44780_LCD_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_gpio.h"
#include "SystemTime.hpp"
#include <cstdint>
#include <array>
#include <string_view>

/*
===============================================================================
 МОДУЛЬ СИМВОЛЬНОГО ДИСПЛЕЯ HD44780 16x2 (Hd44780Lcd.hpp)
 Статичний C++17 драйвер (4-бітний режим, header-only) без використання купи.
===============================================================================

1. РОЗПІНОВКА (Порт GPIOB):
   - PB10 : RS (0 = команда, 1 = дані)
   - PB11 : E  (строб запису по спаду)
   - PB12 : D4
   - PB13 : D5
   - PB14 : D6
   - PB15 : D7

2. КАСТОМНІ СИМВОЛИ (CustomChar, завантажуються у CGRAM 0..7):
   - Yi (0), Omega (1), Micro (2), Zhe (3), I_Ukr (4), El (5), SinUp (6), SinDown (7)

3. ОСНОВНІ МЕТОДИ КЛАСУ Hd44780Lcd:
   - init(loadCustomChars)    : Ініціалізація дисплея (опційно завантажує CGRAM).
   - clear()                  : Очищення екрана та повернення курсора в (0, 0).
   - setPos(line, pos)        : Встановлення позиції (line: 0..1, pos: 0..15).
   - print(line, pos, str)    : Виведення рядка std::string_view у вказану позицію.
   - printChar(line, pos, ch) : Виведення одного символу у вказану позицію.
   - printChar(ch)            : Виведення одного символу в поточну позицію.
   - printCustom(line, pos, c): Виведення власного символу з CGRAM.
   - setCursor(mode)          : Режим курсора (CursorMode::None / Dash / Blink).
===============================================================================
*/
/*
• Ініціалізація: Hd44780Lcd::init(); (або Hd44780Lcd::init(true); якщо потрібні символи Ї, ?, µ, ~).
• Очищення: Hd44780Lcd::clear();
• Вивід тексту: Hd44780Lcd::print(0, 0, "AD9833 DDS");
• Вивід кастомного знаку Ом: Hd44780Lcd::printCustom(1, 10, Hd44780Lcd::CustomChar::Omega);*/

class Hd44780Lcd {
public:
    enum class CursorMode : uint8_t {
        None  = 0x00,
        Dash  = 0x01,
        Blink = 0x02
    };

    enum class CustomChar : uint8_t {
        Yi      = 0, // 'Ї'
        Omega   = 1, // '?'
        Micro   = 2, // 'µ'
        Zhe     = 3, // 'Ж'
        I_Ukr   = 4, // 'И'
        El      = 5, // 'Л'
        SinUp   = 6, // верхня півхвиля синуса
        SinDown = 7  // нижня півхвиля синуса
    };

private:
    // Апаратна конфігурація (GPIOB)
    static inline GPIO_TypeDef* const Port = GPIOB;
    static constexpr uint32_t RccPortPeriph = RCC_AHBPeriph_GPIOB;

    static constexpr uint16_t PinRs = GPIO_Pin_10;
    static constexpr uint16_t PinE  = GPIO_Pin_11;
    static constexpr uint16_t PinD4 = GPIO_Pin_12;
    static constexpr uint16_t PinD5 = GPIO_Pin_13;
    static constexpr uint16_t PinD6 = GPIO_Pin_14;
    static constexpr uint16_t PinD7 = GPIO_Pin_15;

    static inline uint8_t cursorReg_ = 0x0C; // Display ON, Cursor OFF, Blink OFF

    // Таблиця користувацьких символів 5x8 (64 байти у Flash)
    static constexpr std::array<uint8_t, 64> CgramFont = {
        0x0A, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, // 0: 'Ї'
        0x0E, 0x11, 0x11, 0x11, 0x0A, 0x0A, 0x1B, 0x00, // 1: Omega
        0x00, 0x04, 0x0D, 0x0B, 0x0A, 0x08, 0x10, 0x00, // 2: Micro (µ)
        0x15, 0x15, 0x15, 0x0E, 0x15, 0x15, 0x15, 0x00, // 3: 'Ж'
        0x11, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x00, // 4: 'И'
        0x07, 0x09, 0x09, 0x09, 0x09, 0x09, 0x11, 0x00, // 5: 'Л'
        0x00, 0x04, 0x0A, 0x11, 0x11, 0x00, 0x00, 0x00, // 6: sinus up
        0x00, 0x00, 0x00, 0x01, 0x11, 0x0A, 0x0E, 0x00  // 7: sinus down
    };

    // Пряме керування виводами через BSRR / BRR
    static inline void rsLow()  noexcept { Port->BRR  = PinRs; }
    static inline void rsHigh() noexcept { Port->BSRR = PinRs; }
    static inline void eLow()   noexcept { Port->BRR  = PinE; }
    static inline void eHigh()  noexcept { Port->BSRR = PinE; }

    static inline void writeNibble(uint8_t nibble) noexcept {
        uint32_t bsrrMask = 0U;
        bsrrMask |= (nibble & 0x08U) ? PinD7 : (static_cast<uint32_t>(PinD7) << 16U);
        bsrrMask |= (nibble & 0x04U) ? PinD6 : (static_cast<uint32_t>(PinD6) << 16U);
        bsrrMask |= (nibble & 0x02U) ? PinD5 : (static_cast<uint32_t>(PinD5) << 16U);
        bsrrMask |= (nibble & 0x01U) ? PinD4 : (static_cast<uint32_t>(PinD4) << 16U);
        Port->BSRR = bsrrMask;

        eHigh();
        SystemTime::delayUs(400);
        eLow();
        SystemTime::delayUs(400);
    }

    static void sendByte(uint8_t data) noexcept {
        writeNibble(static_cast<uint8_t>(data >> 4U));
        writeNibble(static_cast<uint8_t>(data & 0x0FU));
    }

public:
    Hd44780Lcd() = delete;

    static void sendCommand(uint8_t cmd) noexcept {
        rsLow();
        SystemTime::delayMs(1);
        sendByte(cmd);
        SystemTime::delayMs(1);
    }

    static void sendData(uint8_t data) noexcept {
        rsHigh();
        SystemTime::delayMs(1);
        sendByte(data);
        SystemTime::delayMs(1);
    }

    static void init(bool loadCustomChars = false) noexcept {
        RCC_AHBPeriphClockCmd(RccPortPeriph, ENABLE);

        GPIO_InitTypeDef port{};
        port.GPIO_Pin   = PinRs | PinE | PinD4 | PinD5 | PinD6 | PinD7;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_OUT;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(Port, &port);

        Port->BRR = PinRs | PinE | PinD4 | PinD5 | PinD6 | PinD7;

        SystemTime::delayMs(20);
        sendCommand(0x03);
        SystemTime::delayMs(20);
        sendCommand(0x03);
        SystemTime::delayMs(10);
        sendCommand(0x03);
        SystemTime::delayMs(10);
        sendCommand(0x02); // Перехід у 4-бітний режим
        SystemTime::delayMs(10);

        sendCommand(0x28); // 4 біти, 2 рядки, шрифт 5x8
        SystemTime::delayMs(10);
        sendCommand(cursorReg_);
        SystemTime::delayMs(10);
        sendCommand(0x01); // Очищення дисплея
        SystemTime::delayMs(10);
        sendCommand(0x06); // Автозсув курсора вправо
        SystemTime::delayMs(10);

        clear();
        if (loadCustomChars) {
            writeCustomCodePage();
        }
    }

    static void clear() noexcept {
        sendCommand(0x01);
        SystemTime::delayMs(2);
    }

    // Швидке встановлення курсора (line: 0..1, pos: 0..15)
    static void setPos(uint8_t line, uint8_t pos) noexcept {
        const uint8_t baseAddr = (line == 0U) ? 0x80U : 0xC0U;
        sendCommand(static_cast<uint8_t>(baseAddr + (pos & 0x0FU)));
    }

    // Виведення рядка (працює з "текстом", char[], std::string_view)
    static void print(uint8_t line, uint8_t pos, std::string_view str) noexcept {
        setPos(line, pos);
        for (char ch : str) {
            sendData(static_cast<uint8_t>(ch));
        }
    }

    static void printChar(uint8_t line, uint8_t pos, char ch) noexcept {
        setPos(line, pos);
        sendData(static_cast<uint8_t>(ch));
    }

    static void printChar(char ch) noexcept {
        sendData(static_cast<uint8_t>(ch));
    }

    static void printCustom(uint8_t line, uint8_t pos, CustomChar ch) noexcept {
        setPos(line, pos);
        sendData(static_cast<uint8_t>(ch));
    }

    static void printCustom(CustomChar ch) noexcept {
        sendData(static_cast<uint8_t>(ch));
    }

    static void setEntryMode(bool cursorIncrement, bool shiftDisplay) noexcept {
        const uint8_t cmd = static_cast<uint8_t>(
            0x04U | (cursorIncrement ? 0x02U : 0x00U) | (shiftDisplay ? 0x01U : 0x00U)
        );
        sendCommand(cmd);
    }

    static void writeCustomCodePage() noexcept {
        sendCommand(0x40); // Початок CGRAM
        SystemTime::delayUs(100);
        for (uint8_t byte : CgramFont) {
            sendData(byte);
            SystemTime::delayUs(100);
        }
        SystemTime::delayUs(100);
        sendCommand(0x80); // Повернення вказівника в DDRAM (0, 0)
    }

    static void setCursor(CursorMode mode) noexcept {
        switch (mode) {
            case CursorMode::Dash:
                cursorReg_ |= 0x01U;
                cursorReg_ &= ~0x02U;
                break;
            case CursorMode::Blink:
                cursorReg_ &= ~0x01U;
                cursorReg_ |= 0x02U;
                break;
            case CursorMode::None:
            default:
                cursorReg_ &= ~0x03U;
                break;
        }
        sendCommand(cursorReg_);
    }
};

#endif // HD44780_LCD_HPP
