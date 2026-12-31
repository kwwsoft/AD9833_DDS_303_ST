#ifndef SYSTEM_TIME_HPP
#define SYSTEM_TIME_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include <cstdint>

/*
===============================================================================
 МОДУЛЬ СИСТЕМНОГО ЧАСУ ТА ПРОГРАМНИХ ТАЙМЕРІВ (SystemTime.hpp)
 Адаптовано під STM32F303CCT6 (Cortex-M4, до 72 МГц).
 Базується на SysTick (1 мс) та апаратному лічильнику тактів ядра DWT->CYCCNT.
===============================================================================
*/

/*
===============================================================================
 МОДУЛЬ СИСТЕМНОГО ЧАСУ ТА ПРОГРАМНИХ ТАЙМЕРІВ (SystemTime.hpp)
 Базується на SysTick (1 мс) та апаратному лічильнику тактів ядра DWT->CYCCNT.
 Автоматично адаптується під поточну частоту ядра HCLK (STM32F303, до 72 МГц).
===============================================================================

1. КЛАС SystemTime (статичні методи):
   - init()         : Ініціалізація SysTick (1 мс) та запуск лічильника DWT->CYCCNT.
                      Викликати в main() одразу після налаштування тактування.
   - onTick()       : Інкремент мілісекунд. Викликати ТІЛЬКИ всередині SysTick_Handler().
   - millis()       : Поточний час у мс від старту (переповнення через ~49.7 діб).
   - micros()       : Поточний час у мкс від старту (переповнення кожні ~59.65 с).
   - cycles()       : Поточне значення 32-бітного лічильника тактів CPU (1 тік = 13.89 нс при 72 МГц).
   - cyclesPerUs()  : Кількість тактів ядра в 1 мікросекунді (наприклад, 72).
   - delayMs(ms)    : Блокуюча затримка в мс (використовувати лише при ініціалізації!).
   - delayUs(us)    : Високоточна блокуюча затримка в мкс (без витрати таймерів, до 50 с).

2. КЛАС SoftTimer (неблокуючий таймер у мілісекундах) та SoftTimerUs (у мікросекундах):
   - SoftTimer(t)   : Створення таймера з інтервалом t та автозапуском (або autoStart = false).
   - start(t) / start() : Запуск з новим інтервалом або перезапуск зі старим.
   - stop()         : Зупинка таймера.
   - isRunning()    : Перевірка, чи активний таймер зараз.
   - isExpired()    : Режим "Будильник" (одноразове спрацювання, після чого зупиняється).
   - isPeriodElapsed(): Режим "Метроном" (періодичне спрацювання без накопичення похибки фази).
===============================================================================
*/

class SystemTime {
private:
    static inline volatile uint32_t ticksMs_ = 0;
    static inline uint32_t cyclesPerUs_ = 72;

public:
    // Налаштування SysTick на 1 мс та апаратного лічильника тактів DWT
    static void init() noexcept {
        RCC_ClocksTypeDef clocks;
        RCC_GetClocksFreq(&clocks);

        cyclesPerUs_ = clocks.HCLK_Frequency / 1000000UL;
        if (cyclesPerUs_ == 0) {
            cyclesPerUs_ = 72;
        }

        // Вмикаємо апаратний лічильник циклів ядра DWT->CYCCNT
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        __DSB();
        __ISB();
        DWT->CYCCNT = 0;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

        // SysTick_Config налаштовує таймер, вмикає переривання і запускає лічильник
        SysTick_Config(clocks.HCLK_Frequency / 1000UL);
    }

    // Викликається виключно з SysTick_Handler()
    static inline void onTick() noexcept {
        ticksMs_ = ticksMs_ + 1;
    }

    // Повертає час у мілісекундах від старту системи
    static inline uint32_t millis() noexcept {
        return ticksMs_;
    }

    // Повертає поточне значення лічильника тактів ядра (1 тік = 13.89 нс при 72 МГц)
    static inline uint32_t cycles() noexcept {
        return DWT->CYCCNT;
    }

    // Повертає множник тактів на 1 мікросекунду
    static inline uint32_t cyclesPerUs() noexcept {
        return cyclesPerUs_;
    }

    // Повертає час у мікросекундах (переповнюється кожні ~59.65 с при 72 МГц)
    static inline uint32_t micros() noexcept {
        return DWT->CYCCNT / cyclesPerUs_;
    }

    // Блокуюча затримка в мілісекундах (лише для ініціалізації на старті)
    static void delayMs(uint32_t ms) noexcept {
        uint32_t start = millis();
        while ((millis() - start) < ms) {
            __NOP();
        }
    }

    // Високоточна блокуюча затримка в мікросекундах (до ~50 с)
    static void delayUs(uint32_t us) noexcept {
        uint32_t startCycles = DWT->CYCCNT;
        uint32_t targetCycles = us * cyclesPerUs_;
        if (targetCycles > 12U) {
            targetCycles -= 12U;
        }
        while ((DWT->CYCCNT - startCycles) < targetCycles) {
            __NOP();
        }
    }
};

// Неблокуючий програмний таймер для мілісекунд
class SoftTimer {
private:
    uint32_t startMs_ = 0;
    uint32_t intervalMs_ = 0;
    bool isRunning_ = false;

public:
    constexpr SoftTimer() noexcept = default;

    explicit SoftTimer(uint32_t intervalMs, bool autoStart = true) noexcept
        : intervalMs_(intervalMs) {
        if (autoStart) {
            start();
        }
    }

    void start(uint32_t intervalMs) noexcept {
        intervalMs_ = intervalMs;
        startMs_ = SystemTime::millis();
        isRunning_ = true;
    }

    void start() noexcept {
        startMs_ = SystemTime::millis();
        isRunning_ = true;
    }

    void stop() noexcept {
        isRunning_ = false;
    }

    bool isRunning() const noexcept {
        return isRunning_;
    }

    // Одноразове спрацювання
    bool isExpired() noexcept {
        if (!isRunning_) return false;
        if ((SystemTime::millis() - startMs_) >= intervalMs_) {
            isRunning_ = false;
            return true;
        }
        return false;
    }

    // Періодичне спрацювання без накопичення похибки фази
    bool isPeriodElapsed() noexcept {
        if (!isRunning_) return false;
        uint32_t now = SystemTime::millis();
        if ((now - startMs_) >= intervalMs_) {
            startMs_ += intervalMs_;
            return true;
        }
        return false;
    }
};

// Неблокуючий програмний таймер для мікросекунд на базі DWT->CYCCNT
class SoftTimerUs {
private:
    uint32_t startCycles_ = 0;
    uint32_t intervalCycles_ = 0;
    bool isRunning_ = false;

public:
    constexpr SoftTimerUs() noexcept = default;

    explicit SoftTimerUs(uint32_t intervalUs, bool autoStart = true) noexcept
        : intervalCycles_(intervalUs * SystemTime::cyclesPerUs()) {
        if (autoStart) {
            start();
        }
    }

    void start(uint32_t intervalUs) noexcept {
        intervalCycles_ = intervalUs * SystemTime::cyclesPerUs();
        startCycles_ = SystemTime::cycles();
        isRunning_ = true;
    }

    void start() noexcept {
        startCycles_ = SystemTime::cycles();
        isRunning_ = true;
    }

    void stop() noexcept {
        isRunning_ = false;
    }

    bool isRunning() const noexcept {
        return isRunning_;
    }

    bool isExpired() noexcept {
        if (!isRunning_) return false;
        if ((SystemTime::cycles() - startCycles_) >= intervalCycles_) {
            isRunning_ = false;
            return true;
        }
        return false;
    }

    bool isPeriodElapsed() noexcept {
        if (!isRunning_) return false;
        uint32_t now = SystemTime::cycles();
        if ((now - startCycles_) >= intervalCycles_) {
            startCycles_ += intervalCycles_;
            return true;
        }
        return false;
    }
};

#endif // SYSTEM_TIME_HPP
