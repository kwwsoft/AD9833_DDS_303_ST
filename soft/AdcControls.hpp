#ifndef ADC_CONTROLS_HPP
#define ADC_CONTROLS_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_gpio.h"
#include "stm32f30x_adc.h"
#include "SystemTime.hpp"
#include <cstdint>
#include <array>
#include <string_view>

/*
===============================================================================
 МОДУЛЬ АЦП: ДЖОЙСТИК, АТЕНЮАТОР ТА ДЕТЕКТОР АЧХ-МІРА (AdcControls.hpp)
 Статичний C++17 драйвер (header-only) без використання sprintf та купи.
===============================================================================

1. РОЗПІНОВКА (Порт GPIOA):
   - PA0 (ADC1_IN1) : Вісь X джойстика (або зовнішній сигнал АЧХ)
   - PA1 (ADC1_IN2) : Вісь Y джойстика (або зовнішній сигнал АЧХ)
   - PA2 (ADC1_IN3) : Положення перемикача атенюатора (0, 1:1, 1:10, 1:100, 1:1000)
   - PA3 (ADC1_IN4) : Вихід детектора рівня (внутрішнього або зовнішнього V_det)
   - PA5 (GPIO_IN)  : Кнопка джойстика J_B (активний низький рівень, Pull-Up)

2. ПЕРЕЛІКИ СТАНІВ (enum class):
   - JoyState   : None, Left, Right, Up, Down, Error (утримання > 5 с)
   - Attenuator : Off (0), Div1 (1), Div10 (10), Div100 (100), Div1000 (1000)

3. ОСНОВНІ МЕТОДИ КЛАСУ AdcControls:
   - init()                 : Ініціалізація GPIO, ADC1 (калібрування + 4 інжектовані канали).
   - sampleAll()            : Запуск інжектованого перетворення всіх 4 каналів.
   - readVddaMv()           : Вимірювання реальної напруги живлення Vdda (мВ) по Vrefint.
   - pollJoystick()         : Опитування джойстика (очікує відпускання, таймаут 5 с -> Error).
   - getAttenuator()        : Визначення поточного коефіцієнта атенюатора (Attenuator).
   - formatVoltageString()  : Розрахунок напруги з урахуванням калібрувальних прямих та
                              формування 6-символьного рядка (" 900mV", " 465uV", " OFF  ").
   - isJoyButtonClicked()   : Подія натискання кнопки джойстика PA5 з антидребезгом (30 мс).
   - rawX() / rawY() / rawAtt() / rawDetector() : Доступ до останніх сирих значень АЦП (0..4095).
===============================================================================
*/

/*

 Опитування джойстика:
switch (AdcControls::pollJoystick()) {
case AdcControls::JoyState::Left:  break;
    case AdcControls::JoyState::Right:  break;
    case AdcControls::JoyState::Up:     break;
    case AdcControls::JoyState::Down:   break;
    case AdcControls::JoyState::Error:  Попередження про залипання  break;
    case AdcControls::JoyState::None:  break;
}

// Виведення напруги виходу з урахуванням атенюатора на LCD (наприклад, у позицію 1, 0):
auto voltStr = AdcControls::formatVoltageString();
Hd44780Lcd::print(1, 0, std::string_view(voltStr.data(), voltStr.size()));

*/

class AdcControls {
public:
    enum class JoyState : uint8_t {
        None  = 0x00,
        Left  = 0x01,
        Right = 0x02,
        Up    = 0x04,
        Down  = 0x08,
        Error = 0xFF
    };

    enum class Attenuator : uint16_t {
        Off     = 0U,
        Div1    = 1U,
        Div10   = 10U,
        Div100  = 100U,
        Div1000 = 1000U
    };

private:
    // Заводська адреса калібрування внутрішнього опорного джерела Vrefint (при 3.3 В, 30°C)
    static constexpr uintptr_t VrefintCalAddr = 0x1FFFF7BAUL;

    // Піни GPIOA
    static inline GPIO_TypeDef* const Port = GPIOA;
    static constexpr uint16_t PinAdcJoyX   = GPIO_Pin_0;
    static constexpr uint16_t PinAdcJoyY   = GPIO_Pin_1;
    static constexpr uint16_t PinAdcAtt    = GPIO_Pin_2;
    static constexpr uint16_t PinAdcDet    = GPIO_Pin_3;
    static constexpr uint16_t PinJoyBtn    = GPIO_Pin_5;

    // Пороги спрацювання джойстика та таймаути
    static constexpr uint16_t JoyCenterLow     = 1900U;
    static constexpr uint16_t JoyCenterHigh    = 2300U;
    static constexpr uint16_t JoyThresholdLow  = 500U;
    static constexpr uint16_t JoyThresholdHigh = 3600U;
    static constexpr uint32_t JoyHoldTimeoutMs = 5000U;
    static constexpr uint32_t BtnDebounceMs    = 30U;

    // Внутрішній стан останніх вимірювань (заміна глобальних v_x, v_y, v_att, v_out_adc)
    static inline uint16_t rawX_        = 2048U;
    static inline uint16_t rawY_        = 2048U;
    static inline uint16_t rawAtt_      = 4095U;
    static inline uint16_t rawDetector_ = 0U;
    static inline JoyState joyState_    = JoyState::None;

    // Стан антидребезгу кнопки джойстика PA5
    static inline bool     btnStableState_  = false;
    static inline bool     btnLastRawState_ = false;
    static inline uint32_t btnLastChangeMs_ = 0U;

		//static inline bool wasCentered_ = false;


    // Допоміжний форматувальник 4-значного числа з вирівнюванням праворуч та суфіксом ("mV" / "uV")
    static constexpr std::array<char, 6> formatValueWithUnit(uint32_t val, char unitPrefix) noexcept {
        std::array<char, 6> buf = {' ', ' ', ' ', '0', unitPrefix, 'V'};
        if (val > 9999U) {
            val = 9999U; // Захист від виходу за межі 4 знакових позицій дисплея
        }
        int pos = 3;
        do {
            buf[static_cast<size_t>(pos--)] = static_cast<char>('0' + (val % 10U));
            val /= 10U;
        } while (val > 0U && pos >= 0);
        return buf;
    }

public:
    AdcControls() = delete;

    // Геттери сирих значень АЦП (0..4095)
    static uint16_t rawX() noexcept        { return rawX_; }
    static uint16_t rawY() noexcept        { return rawY_; }
    static uint16_t rawAtt() noexcept      { return rawAtt_; }
    static uint16_t rawDetector() noexcept { return rawDetector_; }
    static JoyState joyState() noexcept    { return joyState_; }

    static void init() noexcept {
        GPIO_InitTypeDef port{};
        ADC_InitTypeDef adcInit{};
        ADC_CommonInitTypeDef adcCommon{};
        ADC_InjectedInitTypeDef adcInjec{};

        // 1. Налаштування аналогових входів PA0..PA3 та кнопки PA5
        RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOA, ENABLE);

        port.GPIO_Pin   = PinAdcJoyX | PinAdcJoyY | PinAdcAtt | PinAdcDet;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_AN;
        port.GPIO_OType = GPIO_OType_OD;
        port.GPIO_PuPd  = GPIO_PuPd_NOPULL;
        GPIO_Init(Port, &port);

        port.GPIO_Pin   = PinJoyBtn;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_IN;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(Port, &port);

        // 2. Тактування модуля ADC12
        RCC_AHBPeriphClockCmd(RCC_AHBPeriph_ADC12, ENABLE);
        RCC_ADCCLKConfig(RCC_ADC12PLLCLK_Div2);

        // 3. Ввімкнення внутрішнього регулятора напруги АЦП (обов'язково для STM32F3 перед калібруванням)
        ADC_VoltageRegulatorCmd(ADC1, ENABLE);
        SystemTime::delayUs(30);

        // 4. Апаратне калібрування Single-Ended
        ADC_SelectCalibrationMode(ADC1, ADC_CalibrationMode_Single);
        ADC_StartCalibration(ADC1);
        while (ADC_GetCalibrationStatus(ADC1) != RESET) {
            __NOP();
        }

        // 5. Загальні налаштування ADC12
        adcCommon.ADC_Mode             = ADC_Mode_Independent;
        adcCommon.ADC_Clock            = ADC_Clock_AsynClkMode;
        adcCommon.ADC_DMAAccessMode    = ADC_DMAAccessMode_Disabled;
        adcCommon.ADC_DMAMode          = ADC_DMAMode_OneShot;
        adcCommon.ADC_TwoSamplingDelay = 0;
        ADC_CommonInit(ADC1, &adcCommon);

        // 6. Налаштування регулярного каналу (використовується для зчитування Vrefint)
        ADC_StructInit(&adcInit);
        adcInit.ADC_Resolution            = ADC_Resolution_12b;
        adcInit.ADC_DataAlign             = ADC_DataAlign_Right;
        adcInit.ADC_ContinuousConvMode    = ADC_ContinuousConvMode_Disable;
        adcInit.ADC_ExternalTrigEventEdge = ADC_ExternalTrigEventEdge_None;
        adcInit.ADC_OverrunMode           = ADC_OverrunMode_Disable;
        adcInit.ADC_NbrOfRegChannel       = 1;
        ADC_Init(ADC1, &adcInit);

        ADC_VrefintCmd(ADC1, ENABLE);

        // 7. Налаштування групи з 4 інжектованих каналів (PA0..PA3)
        ADC_InjectedStructInit(&adcInjec);
        adcInjec.ADC_ExternalTrigInjecConvEvent = ADC_ExternalTrigConvEvent_0;
        adcInjec.ADC_ExternalTrigInjecEventEdge = ADC_ExternalTrigEventEdge_None;
        adcInjec.ADC_InjecSequence1             = ADC_InjectedChannel_1;
        adcInjec.ADC_InjecSequence2             = ADC_InjectedChannel_2;
        adcInjec.ADC_InjecSequence3             = ADC_InjectedChannel_3;
        adcInjec.ADC_InjecSequence4             = ADC_InjectedChannel_4;
        adcInjec.ADC_NbrOfInjecChannel          = 4;
        ADC_InjectedInit(ADC1, &adcInjec);

        ADC_InjectedChannelSampleTimeConfig(ADC1, ADC_InjectedChannel_1, ADC_SampleTime_61Cycles5);
        ADC_InjectedChannelSampleTimeConfig(ADC1, ADC_InjectedChannel_2, ADC_SampleTime_61Cycles5);
        ADC_InjectedChannelSampleTimeConfig(ADC1, ADC_InjectedChannel_3, ADC_SampleTime_61Cycles5);
        ADC_InjectedChannelSampleTimeConfig(ADC1, ADC_InjectedChannel_4, ADC_SampleTime_61Cycles5);

        ADC_AutoInjectedConvCmd(ADC1, ENABLE);

        // 8. Запуск ADC1 та очікування готовності
        ADC_Cmd(ADC1, ENABLE);
        while (!ADC_GetFlagStatus(ADC1, ADC_FLAG_RDY)) {
            __NOP();
        }
    }

    // Запуск перетворення та оновлення всіх 4 каналів (PA0..PA3)
    static void sampleAll() noexcept {
        ADC_StartInjectedConversion(ADC1);
        while (!ADC_GetFlagStatus(ADC1, ADC_FLAG_JEOC)) {
            __NOP();
        }
        rawX_        = ADC_GetInjectedConversionValue(ADC1, ADC_InjectedChannel_1);
        rawY_        = ADC_GetInjectedConversionValue(ADC1, ADC_InjectedChannel_2);
        rawAtt_      = ADC_GetInjectedConversionValue(ADC1, ADC_InjectedChannel_3);
        rawDetector_ = ADC_GetInjectedConversionValue(ADC1, ADC_InjectedChannel_4);
    }

    // Вимірювання реальної напруги живлення Vdda в мілівольтах по внутрішньому Vrefint
    static uint32_t readVddaMv() noexcept {
        uint32_t sumVref = 0U;
        ADC_RegularChannelConfig(ADC1, ADC_Channel_Vrefint, 1, ADC_SampleTime_601Cycles5);
        for (uint8_t i = 0; i < 8U; ++i) {
            ADC_StartConversion(ADC1);
            while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET) {
                __NOP();
            }
            sumVref += ADC_GetConversionValue(ADC1);
        }
        const uint32_t vrefData = sumVref / 8U;
        if (vrefData == 0U) {
            return 3300U;
        }
        const uint16_t vrefCal = *reinterpret_cast<const uint16_t*>(VrefintCalAddr);
				return (3300UL * static_cast<uint32_t>(vrefCal)) / vrefData;
		}

		// Опитування джойстика з очікуванням відпускання та захистом від затискання (> 5 сек)
		static JoyState pollJoystick() noexcept {
			sampleAll();
			const bool inCenterX = (rawX_ > JoyCenterLow) && (rawX_ < JoyCenterHigh);
			const bool inCenterY = (rawY_ > JoyCenterLow) && (rawY_ < JoyCenterHigh);
			// Якщо раніше зафіксовано залипання — чекаємо повернення обох осей у центр
			if (joyState_ == JoyState::Error) {
				if (!inCenterX || !inCenterY) {
					return JoyState::Error;
				}
				joyState_ = JoyState::None;
				return JoyState::None;
			}
			if (inCenterX && inCenterY) {
				joyState_ = JoyState::None;
				return JoyState::None;
			}
			const uint32_t startMs = SystemTime::millis();
			// Ліворуч (X < 500)
			if (rawX_ < JoyThresholdLow) {
				while (rawX_ < JoyCenterLow) {
					sampleAll();
					if ((SystemTime::millis() - startMs) > JoyHoldTimeoutMs) {
						joyState_ = JoyState::Error;
						return JoyState::Error;
					}
				}
				joyState_ = JoyState::None;
				return JoyState::Left;
			}
			// Вниз (Y < 500)
			if (rawY_ < JoyThresholdLow) {
				while (rawY_ < JoyCenterLow) {
					sampleAll();
					if ((SystemTime::millis() - startMs) > JoyHoldTimeoutMs) {
						joyState_ = JoyState::Error;
						return JoyState::Error;
					}
				}
				joyState_ = JoyState::None;
				return JoyState::Down;
			}
			// Праворуч (X > 3600)
			if (rawX_ > JoyThresholdHigh) {
				while (rawX_ > JoyCenterHigh) {
					sampleAll();
					if ((SystemTime::millis() - startMs) > JoyHoldTimeoutMs) {
						joyState_ = JoyState::Error;
						return JoyState::Error;
					}
				}
				joyState_ = JoyState::None;
				return JoyState::Right;
			}
			// Вгору (Y > 3600)
			if (rawY_ > JoyThresholdHigh) {
				while (rawY_ > JoyCenterHigh) {
					sampleAll();
					if ((SystemTime::millis() - startMs) > JoyHoldTimeoutMs) {
						joyState_ = JoyState::Error;
						return JoyState::Error;
					}
				}
				joyState_ = JoyState::None;
				return JoyState::Up;
			}
			return JoyState::None;
		}

		// Визначення положення перемикача атенюатора (PA2)
		static Attenuator getAttenuator() noexcept {
			if (rawAtt_ > 3750U) return Attenuator::Off;
			if (rawAtt_ > 3000U) return Attenuator::Div1000;
			if (rawAtt_ > 2100U) return Attenuator::Div100;
			if (rawAtt_ > 1300U) return Attenuator::Div10;
			return Attenuator::Div1;
		}
    // Розрахунок каліброваної напруги на виході та формування рядка (6 символів, напр. " 900mV")
    static std::array<char, 6> formatVoltageString() noexcept {
        const uint32_t vddaMv = readVddaMv();
        const uint32_t vDetMv = (vddaMv * static_cast<uint32_t>(rawDetector_)) / 4095U;
        switch (getAttenuator()) {
            case Attenuator::Div1: {
                // 1:1 — вивід у мілівольтах
                const uint32_t v1 = static_cast<uint32_t>(static_cast<float>(vDetMv) * 0.7922f + 64.9754f);
                return formatValueWithUnit(v1, 'm');
            }
            case Attenuator::Div10: {
                // 1:10 — вище 9 мВ у мілівольтах, нижче — у мікровольтах
                const float vScaled = (static_cast<float>(vDetMv) / 10.0f) * 0.7312f + 5.3487f;
                const uint32_t v1 = static_cast<uint32_t>(vScaled * 10.0f);
                if (v1 > 99U) {
                    return formatValueWithUnit(v1 / 10U, 'm');
                }
                return formatValueWithUnit(v1 * 100U, 'u');
            }
            case Attenuator::Div100: {
                // 1:100 — вище 9 мВ у мілівольтах, нижче — у мікровольтах
                const float vScaled = (static_cast<float>(vDetMv) / 100.0f) * 0.702f + 0.413f;
                const uint32_t v1 = static_cast<uint32_t>(vScaled * 100.0f);
                if (v1 > 990U) {
                    return formatValueWithUnit(v1 / 100U, 'm');
                }
                return formatValueWithUnit(v1 * 10U, 'u');
            }
            case Attenuator::Div1000: {
                // 1:1000 — все у мікровольтах
                const uint32_t v1 = static_cast<uint32_t>(static_cast<float>(vDetMv) * 0.7922f + 64.9754f);
                return formatValueWithUnit(v1, 'u');
            }
            case Attenuator::Off:
            default:
                return {' ', 'O', 'F', 'F', ' ', ' '};
        }
    }


		// Миттєвий фізичний стан кнопки джойстика PA5 (true = натиснута)
		static bool isJoyButtonRawDown() noexcept {
			return (Port->IDR & PinJoyBtn) == 0U;
		}

		// Подія кліку кнопки джойстика PA5 з неблокуючим антидребезгом (30 мс)
		static bool isJoyButtonClicked() noexcept {
			const bool rawDown = isJoyButtonRawDown();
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
#endif // ADC_CONTROLS_HPP