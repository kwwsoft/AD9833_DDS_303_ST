#include "stm32f30x.h"
#include "ClockConfig.hpp"
#include "SystemTime.hpp"
#include "SoftSpiBus.hpp"
#include "Hd44780Lcd.hpp"
#include "Ad9833Dds.hpp"
#include "RotaryEncoder.hpp"
#include "AdcControls.hpp"
#include "Usart1Dma.hpp"
#include "AfcAnalyzer.hpp"

#include <cstdint>
#include <array>
#include <string_view>

// ============================================================================
// Константи та налаштування за замовчуванням
// ============================================================================
constexpr std::string_view kGeneratorTitle = "AD9833 Generator";
constexpr std::string_view kBrandTitle     = "KWWSoft  (c)2026";

constexpr uint32_t kMaxFreqHz     = 12'500'000U; // Максимальна частота AD9833 (12.5 МГц)
constexpr uint32_t kDefaultFreqHz = 465'000U;    // Проміжна частота 465 кГц
constexpr auto     kDefaultWave   = Ad9833Dds::WaveType::Sine;
constexpr uint8_t  kDefaultVolume = 202U;        // ~900 мВ RMS (79%)

constexpr uint8_t  kCursorWavePos = 13U;         // Позиція вибору форми сигналу на LCD

// Таблиця обвідної для амплітудної модуляції (~1000 Гц при кроці 50 мкс)
constexpr std::array<uint8_t, 17> kAmModulationTable = {
    100, 118, 134, 150, 164, 176, 186, 198, 200,
    198, 186, 176, 164, 150, 134, 118, 100
};

// ============================================================================
// Допоміжні функції керування частотою та формою сигналу
// ============================================================================

// Вага розряду частоти залежно від позиції курсора на дисплеї "00.465.000"
constexpr uint32_t getDigitWeight(uint8_t pos) noexcept {
    switch (pos) {
        case 9: return 1U;
        case 8: return 10U;
        case 7: return 100U;
        case 5: return 1'000U;
        case 4: return 10'000U;
        case 3: return 100'000U;
        case 1: return 1'000'000U;
        case 0: return 10'000'000U;
        default: return 0U;
    }
}

// Циклічне перемикання форми вихідного сигналу (SIN -> SQR -> TRI -> SIN)
static void cycleWaveType() noexcept {
    using Wave = Ad9833Dds::WaveType;
    Wave nextWave = Wave::Sine;

    switch (Ad9833Dds::waveType()) {
        case Wave::Sine:     nextWave = Wave::Square;   break;
        case Wave::Square:   nextWave = Wave::Triangle; break;
        case Wave::Triangle:
        case Wave::Reset:
        default:             nextWave = Wave::Sine;     break;
    }

    Ad9833Dds::setWaveType(nextWave);
    Ad9833Dds::showWaveTypeOnLcd(nextWave);
}

// Оновлення частоти на синтезаторі та на дисплеї зі збереженням позиції курсора
static void applyAndShowFrequency(uint32_t newFreqHz, uint8_t cursorPos) noexcept {
    Ad9833Dds::setFrequency(newFreqHz, Ad9833Dds::waveType());
    Ad9833Dds::showFrequencyOnLcd(newFreqHz);
    Hd44780Lcd::setPos(0, cursorPos);
}

// ============================================================================
// Головна точка входу
// ============================================================================
int main() {
    // 1. Тактування (72 МГц HSE з авто-резервуванням на 64 МГц HSI) та системний час
    ClockConfig::init72MHzWithFallback();
    SystemTime::init();

    // 2. Ініціалізація периферії та драйверів
    SoftSpiBus::init();
    Hd44780Lcd::init();

    // Заставка при ввімкненні
    Hd44780Lcd::print(0, 0, kGeneratorTitle);
    Hd44780Lcd::print(1, 0, kBrandTitle);
    SystemTime::delayMs(1000);

    Ad9833Dds::init();
    RotaryEncoder::init(kDefaultVolume);
    AdcControls::init();
		AdcControls::sampleAll();

    // Встановлення початкових параметрів генератора
    Ad9833Dds::setVolume(kDefaultVolume);
    Ad9833Dds::setFrequency(kDefaultFreqHz, kDefaultWave);

    // 3. Перевірка входу в режим АЧХ-метра (якщо на старті затиснута кнопка джойстика PA5)
    if (AdcControls::isJoyButtonRawDown()) {
        Hd44780Lcd::clear();
        Hd44780Lcd::print(0, 0, "AFC Mode Ready");
        AfcAnalyzer::run(); // Нескінченний цикл роботи з ПК
    }

    // 4. Підготовка основного екрана режиму генератора
    Hd44780Lcd::clear();
    Ad9833Dds::showFrequencyOnLcd();
    Ad9833Dds::showWaveTypeOnLcd();
    Ad9833Dds::showVolumeOnLcd();

    uint8_t cursorPos    = 5U;    // Початкова позиція курсора (одиниці кГц)
    bool    amModulation = false; // Прапорець амплітудної модуляції 1 кГц

    Hd44780Lcd::setPos(0, cursorPos);
    Hd44780Lcd::setCursor(Hd44780Lcd::CursorMode::Blink);

    // Неблокуючий таймер оновлення вимірювання вихідної напруги (кожні 800 мс)
    SoftTimer voltageUpdateTimer(800);

    // ========================================================================
    // Головний робочий цикл генератора
    // ========================================================================
    while (true) {
        // 1. Кнопка джойстика (PA5) -> швидке перемикання форми сигналу
        if (AdcControls::isJoyButtonClicked()) {
            cycleWaveType();
            Hd44780Lcd::setPos(0, cursorPos);
        }

        // 2. Кнопка енкодера (PB0) -> ввімкнення / вимкнення АМ-модуляції 1 кГц
        if (RotaryEncoder::isButtonClicked()) {
            amModulation = !amModulation;
            if (amModulation) {
                Hd44780Lcd::printChar(1, 0, 'M');
            } else {
                Hd44780Lcd::printChar(1, 0, ' ');
                // Відновлюємо постійний рівень виходу за положенням енкодера
                Ad9833Dds::setVolume(RotaryEncoder::currentValue());
                Ad9833Dds::showVolumeOnLcd();
            }
            Hd44780Lcd::setPos(0, cursorPos);
        }

        // 3. Поворот енкодера -> регулювання амплітуди вихідного сигналу
        if (auto newVol = RotaryEncoder::poll()) {
            Ad9833Dds::setVolume(*newVol);
            Ad9833Dds::showVolumeOnLcd(*newVol);
            Hd44780Lcd::setPos(0, cursorPos);
        }

        // 4. Опитування джойстика (навігація по розрядах та зміна частоти/форми)
        switch (AdcControls::pollJoystick()) {
            case AdcControls::JoyState::Left:
                if (cursorPos > 0U) {
                    --cursorPos;
                    if (cursorPos == 12U) {
                        cursorPos = 9U;
                    }
                    if (cursorPos == 6U || cursorPos == 2U) {
                        --cursorPos;
                    }
                }
                Hd44780Lcd::setPos(0, cursorPos);
                break;

            case AdcControls::JoyState::Right:
                if (cursorPos < kCursorWavePos) {
                    ++cursorPos;
                    if (cursorPos == 10U) {
                        cursorPos = kCursorWavePos;
                    }
                    if (cursorPos == 6U || cursorPos == 2U) {
                        ++cursorPos;
                    }
                }
                Hd44780Lcd::setPos(0, cursorPos);
                break;

            case AdcControls::JoyState::Up:
                if (cursorPos == kCursorWavePos) {
                    cycleWaveType();
                    Hd44780Lcd::setPos(0, cursorPos);
                } else {
                    const uint32_t weight  = getDigitWeight(cursorPos);
                    const uint32_t curFreq = Ad9833Dds::frequency();
                    if ((curFreq + weight) <= kMaxFreqHz) {
                        applyAndShowFrequency(curFreq + weight, cursorPos);
                    }
                }
                break;

            case AdcControls::JoyState::Down:
                if (cursorPos != kCursorWavePos) {
                    uint32_t curFreq = Ad9833Dds::frequency();
                    uint32_t weight  = getDigitWeight(cursorPos);

                    if (curFreq > weight) {
                        applyAndShowFrequency(curFreq - weight, cursorPos);
                    } else if (curFreq > 1U) {
                        // Якщо поточний розряд більший за залишок частоти — зміщуємо курсор вправо до меншого розряду
                        while (cursorPos < 9U) {
                            ++cursorPos;
                            if (cursorPos == 6U || cursorPos == 2U) {
                                ++cursorPos;
                            }
                            weight = getDigitWeight(cursorPos);
                            if (curFreq > weight) {
                                applyAndShowFrequency(curFreq - weight, cursorPos);
                                break;
                            }
                        }
                    }
                }
                break;

            case AdcControls::JoyState::Error:
            case AdcControls::JoyState::None:
            default:
                break;
        }

        // 5. Періодичне вимірювання та виведення реальної напруги на виході (коли вимкнена АМ)
        if (!amModulation && voltageUpdateTimer.isPeriodElapsed()) {
            const auto voltStr = AdcControls::formatVoltageString();
            Hd44780Lcd::print(1, 5, std::string_view(voltStr.data(), voltStr.size()));
            Hd44780Lcd::setPos(0, cursorPos);
        }

        // 6. Генерація обвідної амплітудної модуляції (~1000 Гц), якщо увімкнена
        if (amModulation) {
            for (uint8_t sample : kAmModulationTable) {
                Ad9833Dds::setVolume(sample);
                SystemTime::delayUs(50);
            }
        }
    }
}

// ============================================================================
// Обробник помилок assert_param (для SPL у режимі відладки)
// ============================================================================
#ifdef USE_FULL_ASSERT
extern "C" void assert_failed(uint8_t* file, uint32_t line) {
    (void)file;
    (void)line;
    __asm volatile("bkpt #0");
    while (true) {}
}
#endif
