#ifndef ROTARY_ENCODER_HPP
#define ROTARY_ENCODER_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_gpio.h"
#include "stm32f30x_tim.h"
#include "SystemTime.hpp"
#include <cstdint>
#include <optional>

/*
===============================================================================
 МОДУЛЬ КВАДРАТУРНОГО ЕНКОДЕРА ТА КНОПКИ (RotaryEncoder.hpp)
 Статичний C++17 драйвер (header-only) із динамічним прискоренням (акселерацією):
 повільне обертання -> крок 1, швидке обертання -> крок 10.
===============================================================================
*/

class RotaryEncoder {
public:
    static constexpr uint32_t NoChange = 0xFFFFU;
    static constexpr uint8_t  MinValue = 0U;
    static constexpr uint8_t  MaxValue = 255U;

private:
    static inline TIM_TypeDef* const Timer       = TIM3;
    static constexpr uint32_t RccTimerPeriph     = RCC_APB1Periph_TIM3;

    static inline GPIO_TypeDef* const EncPort    = GPIOA;
    static constexpr uint32_t RccEncPortPeriph   = RCC_AHBPeriph_GPIOA;
    static constexpr uint16_t PinPhaseA          = GPIO_Pin_6;
    static constexpr uint16_t PinPhaseB          = GPIO_Pin_7;

    static inline GPIO_TypeDef* const BtnPort    = GPIOB;
    static constexpr uint32_t RccBtnPortPeriph   = RCC_AHBPeriph_GPIOB;
    static constexpr uint16_t PinButton          = GPIO_Pin_0;

    static constexpr uint16_t CenterCount        = 32768U;
    static constexpr int16_t  PulsesPerStep      = 2;

    // Налаштування прискорення (акселерації)
    static constexpr uint32_t FastTurnThresholdMs = 15U; // Якщо між кліками менше 15 мс -> швидке обертання
    static constexpr int16_t  FastMultiplier      = 10;  // Множник кроку при швидкому обертанні

    static constexpr uint32_t BtnDebounceMs       = 30U;

    // Внутрішній стан енкодера
    static inline uint8_t  currentVal_            = 0U;
    static inline int16_t  pulseAccum_            = 0;
    static inline uint32_t lastStepMs_            = 0U;
    static inline int8_t   lastDirection_         = 0;

    // Антидребезг кнопки
    static inline bool     btnStableState_        = false;
    static inline bool     btnLastRawState_       = false;
    static inline uint32_t btnLastChangeMs_       = 0U;

public:
    RotaryEncoder() = delete;

    static void init(uint8_t initialValue = 0U) noexcept {
        GPIO_InitTypeDef port{};
        TIM_TimeBaseInitTypeDef timBase{};
        TIM_ICInitTypeDef timIc{};

        RCC_AHBPeriphClockCmd(RccEncPortPeriph, ENABLE);
        port.GPIO_Pin   = PinPhaseA | PinPhaseB;
        port.GPIO_Speed = GPIO_Speed_2MHz;
        port.GPIO_Mode  = GPIO_Mode_AF;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(EncPort, &port);

        GPIO_PinAFConfig(EncPort, GPIO_PinSource6, GPIO_AF_2);
        GPIO_PinAFConfig(EncPort, GPIO_PinSource7, GPIO_AF_2);

        RCC_AHBPeriphClockCmd(RccBtnPortPeriph, ENABLE);
        port.GPIO_Pin   = PinButton;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_IN;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(BtnPort, &port);

        RCC_APB1PeriphClockCmd(RccTimerPeriph, ENABLE);
        TIM_TimeBaseStructInit(&timBase);
        timBase.TIM_ClockDivision     = TIM_CKD_DIV4;
        timBase.TIM_CounterMode       = TIM_CounterMode_Up;
        timBase.TIM_Period            = 0xFFFFU;
        timBase.TIM_Prescaler         = 0U;
        timBase.TIM_RepetitionCounter = 0U;
        TIM_TimeBaseInit(Timer, &timBase);

        TIM_EncoderInterfaceConfig(
            Timer,
            TIM_EncoderMode_TI12,
            TIM_ICPolarity_Rising,
            TIM_ICPolarity_Rising
        );

        TIM_ICStructInit(&timIc);
        timIc.TIM_ICFilter  = 0x0FU;
        timIc.TIM_Channel   = TIM_Channel_1;
        TIM_ICInit(Timer, &timIc);

        timIc.TIM_Channel   = TIM_Channel_2;
        TIM_ICInit(Timer, &timIc);

        TIM_SetCounter(Timer, CenterCount);
        TIM_Cmd(Timer, ENABLE);

        set(initialValue);
    }

    static void set(uint8_t value) noexcept {
        currentVal_    = value;
        pulseAccum_    = 0;
        lastDirection_ = 0;
        TIM_SetCounter(Timer, CenterCount);
    }

    static uint32_t get() noexcept {
        const uint16_t rawCnt = static_cast<uint16_t>(TIM_GetCounter(Timer));
        const int16_t delta   = static_cast<int16_t>(rawCnt - CenterCount);

        if (delta == 0) {
            return NoChange;
        }

        TIM_SetCounter(Timer, CenterCount);
        pulseAccum_ = static_cast<int16_t>(pulseAccum_ + delta);

        int16_t steps = static_cast<int16_t>(pulseAccum_ / PulsesPerStep);
        if (steps == 0) {
            return NoChange;
        }

        pulseAccum_ = static_cast<int16_t>(pulseAccum_ % PulsesPerStep);

        const uint32_t now     = SystemTime::millis();
        const uint32_t elapsed = now - lastStepMs_;
        const int8_t   dir     = (steps > 0) ? 1 : -1;

        // Прискорення спрацьовує, якщо крутимо в той самий бік і швидше за поріг FastTurnThresholdMs
        if ((dir == lastDirection_) && (elapsed < FastTurnThresholdMs)) {
            steps = static_cast<int16_t>(steps * FastMultiplier);
        }

        lastStepMs_    = now;
        lastDirection_ = dir;

        int16_t nextVal = static_cast<int16_t>(currentVal_) + steps;
        if (nextVal < MinValue) {
            nextVal = MinValue;
        } else if (nextVal > MaxValue) {
            nextVal = MaxValue;
        }

        if (static_cast<uint8_t>(nextVal) == currentVal_) {
            return NoChange;
        }

        currentVal_ = static_cast<uint8_t>(nextVal);
        return currentVal_;
    }

    static std::optional<uint8_t> poll() noexcept {
        const uint32_t val = get();
        if (val == NoChange) {
            return std::nullopt;
        }
        return static_cast<uint8_t>(val);
    }

    static uint8_t currentValue() noexcept {
        return currentVal_;
    }

    static bool isButtonRawDown() noexcept {
        return (BtnPort->IDR & PinButton) == 0U;
    }

    static bool isButtonClicked() noexcept {
        const bool rawDown = isButtonRawDown();
        const uint32_t now = SystemTime::millis();

        if (rawDown != btnLastRawState_) {
            btnLastRawState_ = rawDown;
            btnLastChangeMs_ = now;
        }

        if ((now - btnLastChangeMs_) >= BtnDebounceMs) {
            if (rawDown != btnStableState_) {
                btnStableState_ = rawDown;
                if (btnStableState_) {
                    return true;
                }
            }
        }
        return false;
    }
};

#endif // ROTARY_ENCODER_HPP
