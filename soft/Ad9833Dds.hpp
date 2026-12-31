#ifndef AD9833_DDS_HPP
#define AD9833_DDS_HPP

#include "SoftSpiBus.hpp"
#include "Hd44780Lcd.hpp"
#include <cstdint>
#include <array>
#include <string_view>

/*
===============================================================================
 МОДУЛЬ КЕРУВАННЯ СИНТЕЗАТОРОМ AD9833 ТА ПОТЕНЦІОМЕТРОМ MCP410xx (Ad9833Dds.hpp)
 Статичний C++17 драйвер (header-only) без використання sprintf, float та купи.
===============================================================================

1. ФОРМИ СИГНАЛУ (enum class WaveType : uint16_t):
   - Reset    (0x2100) : Скидання фази та виходу DDS у нуль.
   - Sine     (0x2000) : Синусоїдальний сигнал.
   - Triangle (0x2002) : Трикутний сигнал.
   - Square   (0x2028) : Меандр (прямокутний сигнал).

2. МЕТОДИ КЛАСУ Ad9833Dds:
   - init()                       : Скидання AD9833 при старті.
   - setFrequency(freqHz, wave)   : Встановлення частоти (1..12500000 Гц) та форми сигналу.
   - setWaveType(wave)            : Зміна тільки форми сигналу без перезапису частоти.
   - setVolume(raw0_255)          : Встановлення рівня амплітуди (0..255) у MCP410xx.
   - formatFrequency(freqHz)      : Форматування частоти у вигляд "00.465.000" (без sprintf).
   - showWaveTypeOnLcd(wave)      : Виведення "SIN" / "TRI" / "SQR" у позицію (0, 13) LCD.
   - showVolumeOnLcd(raw0_255)    : Виведення відсотків "100%" у позицію (1, 12) LCD та
                                    повернення обчисленого значення відсотків (0..100).
===============================================================================
*/

/*
// Ініціалізація
SoftSpiBus::init();
Ad9833Dds::init();

// Встановлення 465 кГц синуса
Ad9833Dds::setFrequency(465000, Ad9833Dds::WaveType::Sine);
Ad9833Dds::showWaveTypeOnLcd(Ad9833Dds::WaveType::Sine);

// Вивід частоти "00.465.000" на дисплей
auto freqStr = Ad9833Dds::formatFrequency(465000);
Hd44780Lcd::print(0, 0, std::string_view(freqStr.data(), freqStr.size()));

// Керування гучністю (0..255) та вивід відсотків
Ad9833Dds::setVolume(128);
uint8_t percent = Ad9833Dds::showVolumeOnLcd(128);

*/

class Ad9833Dds {
public:
    enum class WaveType : uint16_t {
        Reset    = 0x2100U,
        Sine     = 0x2000U,
        Triangle = 0x2002U,
        Square   = 0x2028U
    };

private:
    static constexpr uint64_t MasterClockHz   = 25'000'000ULL;
    static constexpr uint64_t PhaseAccModulo  = 268'435'456ULL; // 2^28
    static constexpr uint16_t Freq0RegMask    = 0x4000U;
    static constexpr uint16_t McpWritePot0Cmd = 0x1100U;

    // Внутрішній стан генератора (заміна глобальних змінних v_AD9833_* та v_MCP1410_*)
    static inline uint32_t currentFreqHz_  = 1000U;
    static inline WaveType currentWave_    = WaveType::Reset;
    static inline uint8_t  currentVolume_  = 0U;
    static inline uint8_t  currentPercent_ = 0U;

public:
    Ad9833Dds() = delete;

    // Геттери поточного стану
    static uint32_t frequency() noexcept     { return currentFreqHz_; }
    static WaveType waveType() noexcept      { return currentWave_; }
    static uint8_t  volume() noexcept        { return currentVolume_; }
    static uint8_t  volumePercent() noexcept { return currentPercent_; }

    static void init() noexcept {
        currentWave_ = WaveType::Reset;
        SoftSpiBus::writeAd9833(static_cast<uint16_t>(WaveType::Reset));
    }

    static void setFrequency(uint32_t freqHz, WaveType wave) noexcept {
        currentFreqHz_ = freqHz;
        currentWave_   = wave;

        const uint32_t freqReg = static_cast<uint32_t>(
            (static_cast<uint64_t>(freqHz) * PhaseAccModulo + (MasterClockHz / 2ULL)) / MasterClockHz
        );

        const uint16_t freqLsb = static_cast<uint16_t>(freqReg & 0x3FFFU);
        const uint16_t freqMsb = static_cast<uint16_t>((freqReg >> 14U) & 0x3FFFU);

        SoftSpiBus::writeAd9833(static_cast<uint16_t>(WaveType::Reset));
        SoftSpiBus::writeAd9833(static_cast<uint16_t>(Freq0RegMask | freqLsb));
        SoftSpiBus::writeAd9833(static_cast<uint16_t>(Freq0RegMask | freqMsb));
        SoftSpiBus::writeAd9833(static_cast<uint16_t>(wave));
    }

    static void setWaveType(WaveType wave) noexcept {
        currentWave_ = wave;
        SoftSpiBus::writeAd9833(static_cast<uint16_t>(wave));
    }

    static void setVolume(uint8_t value) noexcept {
        currentVolume_  = value;
        currentPercent_ = volumeToPercent(value);

        const uint16_t cmd = static_cast<uint16_t>(McpWritePot0Cmd | value);
        SoftSpiBus::writeMcp410(cmd);
    }

    static constexpr uint8_t volumeToPercent(uint8_t value) noexcept {
        return static_cast<uint8_t>((static_cast<uint32_t>(value) * 100U) / 255U);
    }

    // Форматування частоти у масив із 10 символів вигляду "00.465.000"
    static constexpr std::array<char, 10> formatFrequency(uint32_t freqHz) noexcept {
        std::array<char, 10> buf = {'0', '0', '.', '0', '0', '0', '.', '0', '0', '0'};

        uint32_t val = freqHz;
        int pos = 9;
        while (val > 0U && pos >= 0) {
            if (pos == 6 || pos == 2) {
                --pos;
            }
            buf[static_cast<size_t>(pos)] = static_cast<char>('0' + (val % 10U));
            val /= 10U;
            --pos;
        }
        return buf;
    }

    // Виведення поточної (або заданої) частоти у позицію (0, 0) LCD
    static void showFrequencyOnLcd(uint32_t freqHz = currentFreqHz_) noexcept {
        const auto buf = formatFrequency(freqHz);
        Hd44780Lcd::print(0, 0, std::string_view(buf.data(), buf.size()));
    }

    static void showWaveTypeOnLcd(WaveType wave = currentWave_) noexcept {
        std::string_view label = "   ";
        switch (wave) {
            case WaveType::Sine:     label = "SIN"; break;
            case WaveType::Triangle: label = "TRI"; break;
            case WaveType::Square:   label = "SQR"; break;
            case WaveType::Reset:    label = "OFF"; break;
        }
        Hd44780Lcd::print(0, 13, label);
    }

    static uint8_t showVolumeOnLcd(uint8_t rawVolume = currentVolume_) noexcept {
        const uint8_t percent = volumeToPercent(rawVolume);
        std::array<char, 4> buf = {' ', ' ', '0', '%'};

        if (percent >= 100U) {
            buf[0] = '1';
            buf[1] = '0';
            buf[2] = '0';
        } else if (percent >= 10U) {
            buf[1] = static_cast<char>('0' + (percent / 10U));
            buf[2] = static_cast<char>('0' + (percent % 10U));
        } else {
            buf[2] = static_cast<char>('0' + percent);
        }

        Hd44780Lcd::print(1, 12, std::string_view(buf.data(), buf.size()));
        return percent;
    }
};

#endif // AD9833_DDS_HPP
