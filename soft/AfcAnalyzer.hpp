#ifndef AFC_ANALYZER_HPP
#define AFC_ANALYZER_HPP

#include "Usart1Dma.hpp"
#include "Ad9833Dds.hpp"
#include "RotaryEncoder.hpp"
#include "AdcControls.hpp"
#include "SystemTime.hpp"
#include <cstdint>
#include <array>

/*
===============================================================================
 МОДУЛЬ ВИМІРЮВАЧА АЧХ ТА ПРОТОКОЛУ ЗВ'ЯЗКУ З ПК (AfcAnalyzer.hpp)
 Статичний C++17 драйвер (header-only) без goto, stdio та динамічної пам'яті.
===============================================================================

1. ПРОТОКОЛ ОБМІНУ (9-байтні пакети, старт-байт 0xA5, 9-й байт — CRC):
   - RX 0x01 : Задати межі качання (freqFrom: 3 байти LE, freqTo: 3 байти LE).
   - RX 0x03 : Старт качання з кроком freqStep (2 байти LE у байтах [6..7]).
   - RX 0x04 : Запит реальної напруги живлення Vdda (відповідь 0x12).
   - RX 0x07 : Зупинка качання (обробляється миттєво у перериванні прийому).
   - TX 0x11 : Пакет точки АЧХ (крок, код атенюатора, АЦП детектора, АЦП виходу).
   - TX 0x12 : Пакет напруги Vdda (мВ).

2. МЕТОДИ КЛАСУ AfcAnalyzer:
   - run()        : Запуск режиму АЧХ-метра (ініціалізує USART1+DMA та крутить цикл).
   - onBytesReceived(data, len) : Потоковий парсер пакетів із переривання DMA/IDLE.
   - calculateCrc(data, len)    : Розрахунок контрольної суми пакета.
===============================================================================
*/

class AfcAnalyzer {
private:
    static constexpr uint8_t PacketHeader = 0xA5U;
    static constexpr uint8_t PacketSize   = 9U;

    // Команди від ПК -> STM32
    static constexpr uint8_t CmdSetRange  = 0x01U;
    static constexpr uint8_t CmdStartScan = 0x03U;
    static constexpr uint8_t CmdGetVdda   = 0x04U;
    static constexpr uint8_t CmdStopScan  = 0x07U;

    // Відповіді STM32 -> ПК
    static constexpr uint8_t RespPoint    = 0x11U;
    static constexpr uint8_t RespVdda     = 0x12U;

    // Потоковий буфер прийому та синхронізації пакета
    static inline std::array<uint8_t, PacketSize> rxShiftBuf_{};
    static inline uint8_t rxCount_ = 0U;

    // Остання прийнята команда для головного циклу (volatile обов'язково для -O2!)
    static inline volatile uint8_t pendingCmd_ = 0U;
    static inline std::array<uint8_t, PacketSize> cmdPayload_{};

    // Прапорець активного сканування (скидається миттєво при отриманні CmdStopScan)
    static inline volatile bool isScanning_ = false;

    // Параметри качання частоти
    static inline uint32_t freqFrom_ = 1000U;
    static inline uint32_t freqTo_   = 100000U;
    static inline uint32_t freqStep_ = 1000U;

    static inline std::array<uint8_t, PacketSize> txBuf_{};

    // Оновлення вихідного рівня за положенням енкодера
    static void updateOutputLevel() noexcept {
        if (auto newVol = RotaryEncoder::poll()) {
            Ad9833Dds::setVolume(*newVol);
            Ad9833Dds::showVolumeOnLcd(*newVol);
        }
    }

    // Виконання одного повного циклу качання частоти
    static void executeSweepLoop() noexcept {
        uint32_t step    = 0U;
        uint32_t freqCur = freqFrom_;

        while (isScanning_) {
            Ad9833Dds::setFrequency(freqCur, Ad9833Dds::WaveType::Sine);
            SystemTime::delayUs(100);
            AdcControls::sampleAll();

            txBuf_[0] = PacketHeader;
            txBuf_[1] = RespPoint;
            txBuf_[2] = static_cast<uint8_t>(step & 0xFFU);
            txBuf_[3] = static_cast<uint8_t>((step >> 8U) & 0x3FU);

            // Кодування положення атенюатора у старші 2 біти txBuf_[3]
            switch (AdcControls::getAttenuator()) {
                case AdcControls::Attenuator::Div10:   txBuf_[3] |= 0b01000000U; break;
                case AdcControls::Attenuator::Div100:  txBuf_[3] |= 0b10000000U; break;
                case AdcControls::Attenuator::Div1000: txBuf_[3] |= 0b11000000U; break;
                case AdcControls::Attenuator::Div1:
                case AdcControls::Attenuator::Off:
                default:
                    break;
            }

            // Вихід генератора (ADC канал 4 — детектор)
            const uint16_t outGen = AdcControls::rawDetector();
            txBuf_[4] = static_cast<uint8_t>(outGen & 0xFFU);
            txBuf_[5] = static_cast<uint8_t>((outGen >> 8U) & 0xFFU);

            // Вихід досліджуваного пристрою (ADC канал 1 — вісь X)
            const uint16_t outDev = AdcControls::rawX();
            txBuf_[6] = static_cast<uint8_t>(outDev & 0xFFU);
            txBuf_[7] = static_cast<uint8_t>((outDev >> 8U) & 0xFFU);

            txBuf_[8] = calculateCrc(txBuf_.data(), 8U);

            Usart1Dma::sendBlocking(txBuf_.data(), PacketSize);

            ++step;
            freqCur += freqStep_;

            // Повернення на початок діапазону при досягненні кінцевої частоти
            if (freqCur > freqTo_) {
                step    = 0U;
                freqCur = freqFrom_;
                updateOutputLevel();
                SystemTime::delayMs(400);
            }
        }
    }

public:
    AfcAnalyzer() = delete;

 // Контрольна сума CRC-8 (Dallas/Maxim, поліном 0x8C) — ідентична програмі на ПК
    static constexpr uint8_t calculateCrc(const uint8_t* data, uint8_t len) noexcept {
        uint8_t crc = 0U;
        for (uint8_t i = 0U; i < len; ++i) {
            uint8_t byte = data[i];
            for (uint8_t bit = 8U; bit > 0U; --bit) {
                crc = (((crc ^ byte) & 0x01U) != 0U)
                    ? static_cast<uint8_t>((crc >> 1U) ^ 0x8CU)
                    : static_cast<uint8_t>(crc >> 1U);
                byte >>= 1U;
            }
        }
        return crc;
    }

    // Потоковий парсер вхідних байтів із переривання Usart1Dma
    static void onBytesReceived(const uint8_t* data, uint16_t len) noexcept {
        for (uint16_t i = 0U; i < len; ++i) {
            const uint8_t byte = data[i];

            // Чекаємо стартовий байт пакета 0xA5
            if (rxCount_ == 0U) {
                if (byte == PacketHeader) {
                    rxShiftBuf_[0] = byte;
                    rxCount_ = 1U;
                }
                continue;
            }

            rxShiftBuf_[rxCount_++] = byte;

            // Коли зібрано повний 9-байтний пакет — перевіряємо CRC
            if (rxCount_ == PacketSize) {
                if (calculateCrc(rxShiftBuf_.data(), PacketSize) == 0U) {
                    const uint8_t cmd = rxShiftBuf_[1];
                    if (cmd == CmdStopScan) {
                        // Миттєва зупинка сканування прямо з переривання
                        isScanning_ = false;
                        pendingCmd_ = 0U;
                    } else {
                        cmdPayload_ = rxShiftBuf_;
                        pendingCmd_ = cmd;
                    }
                    rxCount_ = 0U;
                } else {
                    // Помилка CRC: шукаємо наступний 0xA5 всередині накопичених байт, щоб не втратити синхронізацію
                    uint8_t shift = 1U;
                    while (shift < PacketSize && rxShiftBuf_[shift] != PacketHeader) {
                        ++shift;
                    }
                    rxCount_ = static_cast<uint8_t>(PacketSize - shift);
                    for (uint8_t k = 0U; k < rxCount_; ++k) {
                        rxShiftBuf_[k] = rxShiftBuf_[shift + k];
                    }
                }
            }
        }
    }

    // Головний цикл роботи в режимі вимірювача АЧХ
    [[noreturn]] static void run() noexcept {
        rxCount_    = 0U;
        pendingCmd_ = 0U;
        isScanning_ = false;

        Usart1Dma::init(&AfcAnalyzer::onBytesReceived);

        // Початкове оновлення рівня сигналу на виході
        Ad9833Dds::showVolumeOnLcd();

        while (true) {
            const uint8_t cmd = pendingCmd_;

            if (cmd == 0U) {
                updateOutputLevel();
            } else if (cmd == CmdSetRange) {
                freqFrom_ = static_cast<uint32_t>(cmdPayload_[2]) |
                           (static_cast<uint32_t>(cmdPayload_[3]) << 8U) |
                           (static_cast<uint32_t>(cmdPayload_[4]) << 16U);

                freqTo_   = static_cast<uint32_t>(cmdPayload_[5]) |
                           (static_cast<uint32_t>(cmdPayload_[6]) << 8U) |
                           (static_cast<uint32_t>(cmdPayload_[7]) << 16U);

                pendingCmd_ = 0U;
            } else if (cmd == CmdStartScan) {
                freqStep_   = static_cast<uint32_t>(cmdPayload_[6]) |
                             (static_cast<uint32_t>(cmdPayload_[7]) << 8U);
                if (freqStep_ == 0U) {
                    freqStep_ = 1U; // Захист від нескінченного циклу на одній частоті
                }

                pendingCmd_ = 0U;
                isScanning_ = true;
                executeSweepLoop();
            } else if (cmd == CmdGetVdda) {
                const uint32_t vdda = AdcControls::readVddaMv();
                txBuf_[0] = PacketHeader;
                txBuf_[1] = RespVdda;
                txBuf_[2] = static_cast<uint8_t>(vdda & 0xFFU);
                txBuf_[3] = static_cast<uint8_t>((vdda >> 8U) & 0xFFU);
                txBuf_[4] = static_cast<uint8_t>((vdda >> 16U) & 0xFFU);
                txBuf_[5] = static_cast<uint8_t>((vdda >> 24U) & 0xFFU);
                txBuf_[6] = 0x55U;
                txBuf_[7] = 0x55U;
                txBuf_[8] = calculateCrc(txBuf_.data(), 8U);

                Usart1Dma::sendBlocking(txBuf_.data(), PacketSize);
                pendingCmd_ = 0U;
            } else {
                pendingCmd_ = 0U;
            }
        }
    }
};

#endif // AFC_ANALYZER_HPP
