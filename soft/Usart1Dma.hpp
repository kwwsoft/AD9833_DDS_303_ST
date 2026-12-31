#ifndef USART1_DMA_HPP
#define USART1_DMA_HPP

#include "stm32f30x.h"
#include "stm32f30x_rcc.h"
#include "stm32f30x_gpio.h"
#include "stm32f30x_usart.h"
#include "stm32f30x_dma.h"
#include <cstdint>
#include <array>

/*
===============================================================================
 МОДУЛЬ АПАРАТНОГО USART1 З КІЛЬЦЕВИМ DMA ТА IDLE-ПЕРЕРИВАННЯМ (Usart1Dma.hpp)
 Статичний C++17 драйвер (header-only) без використання динамічної пам'яті.
===============================================================================

1. РОЗПІНОВКА ТА ПЕРИФЕРІЯ:
   - PA9  (AF7) : USART1_TX
   - PA10 (AF7) : USART1_RX
   - DMA1_Channel5 : Кільцевий прийом (Circular RX, 256 байт)
   - DMA1_Channel4 : Передача по запиту (Normal TX)
   - Швидкість     : 460800 бод (8N1)

2. ПІДКЛЮЧЕННЯ ДО ВЕКТОРІВ ПЕРЕРИВАНЬ:
   У stm32f30x_it.cpp у функції USART1_IRQHandler() викликати:
   Usart1Dma::onIrq();

3. МЕТОДИ КЛАСУ Usart1Dma:
   - init(rxCallback)    : Ініціалізація GPIO, USART1, DMA RX/TX та NVIC.
                           rxCallback має сигнатуру void(const uint8_t* data, uint16_t len).
   - onIrq()             : Обробник переривання USART1_IT_IDLE (витягує нові байти з DMA).
   - sendBlocking(data, len) : Синхронна відправка масиву байт (гарантовано чекає завершення).
   - sendDma(data, len)  : Відправка через DMA1_Channel4 (буфер має жити до кінця передачі!).
===============================================================================
*/

class Usart1Dma {
public:
    using RxCallback = void (*)(const uint8_t* data, uint16_t len) noexcept;

private:
    static constexpr uint32_t BaudRate   = 460800U;
    static constexpr uint16_t RxBufSize  = 256U;

    static inline std::array<uint8_t, RxBufSize> rxDmaBuf_{};
    static inline uint16_t rxOldPos_     = 0U;
    static inline RxCallback rxCallback_ = nullptr;

    static void initDmaRx() noexcept {
        RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
        DMA_DeInit(DMA1_Channel5);

        DMA_InitTypeDef dma{};
        dma.DMA_PeripheralBaseAddr = reinterpret_cast<uint32_t>(&USART1->RDR);
        dma.DMA_MemoryBaseAddr     = reinterpret_cast<uint32_t>(rxDmaBuf_.data());
        dma.DMA_DIR                = DMA_DIR_PeripheralSRC;
        dma.DMA_BufferSize         = RxBufSize;
        dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
        dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
        dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
        dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_Byte;
        dma.DMA_Mode               = DMA_Mode_Circular;
        dma.DMA_Priority           = DMA_Priority_High;
        dma.DMA_M2M                = DMA_M2M_Disable;

        DMA_Init(DMA1_Channel5, &dma);
        DMA_Cmd(DMA1_Channel5, ENABLE);
    }

    static void initDmaTx() noexcept {
        RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
        DMA_DeInit(DMA1_Channel4);

        DMA_InitTypeDef dma{};
        dma.DMA_PeripheralBaseAddr = reinterpret_cast<uint32_t>(&USART1->TDR);
        dma.DMA_MemoryBaseAddr     = 0U;
        dma.DMA_DIR                = DMA_DIR_PeripheralDST;
        dma.DMA_BufferSize         = 0U;
        dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
        dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
        dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
        dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_Byte;
        dma.DMA_Mode               = DMA_Mode_Normal;
        dma.DMA_Priority           = DMA_Priority_High;
        dma.DMA_M2M                = DMA_M2M_Disable;

        DMA_Init(DMA1_Channel4, &dma);
    }

public:
    Usart1Dma() = delete;

    static void init(RxCallback callback = nullptr) noexcept {
        rxCallback_ = callback;
        rxOldPos_   = 0U;

        RCC_APB2PeriphClockCmd(RCC_APB2Periph_SYSCFG | RCC_APB2Periph_USART1, ENABLE);
        RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOA, ENABLE);

        GPIO_InitTypeDef port{};
        port.GPIO_Pin   = GPIO_Pin_9 | GPIO_Pin_10;
        port.GPIO_Speed = GPIO_Speed_50MHz;
        port.GPIO_Mode  = GPIO_Mode_AF;
        port.GPIO_OType = GPIO_OType_PP;
        port.GPIO_PuPd  = GPIO_PuPd_UP;
        GPIO_Init(GPIOA, &port);

        GPIO_PinAFConfig(GPIOA, GPIO_PinSource9, GPIO_AF_7);
        GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_7);

        USART_InitTypeDef usart{};
        usart.USART_BaudRate            = BaudRate;
        usart.USART_WordLength          = USART_WordLength_8b;
        usart.USART_StopBits            = USART_StopBits_1;
        usart.USART_Parity              = USART_Parity_No;
        usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
        usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
        USART_Init(USART1, &usart);

        initDmaRx();
        initDmaTx();

        USART_ITConfig(USART1, USART_IT_IDLE, ENABLE);
        USART_DMACmd(USART1, USART_DMAReq_Rx | USART_DMAReq_Tx, ENABLE);

        NVIC_InitTypeDef nvic{};
        nvic.NVIC_IRQChannel                   = USART1_IRQn;
        nvic.NVIC_IRQChannelPreemptionPriority = 0;
        nvic.NVIC_IRQChannelSubPriority        = 2;
        nvic.NVIC_IRQChannelCmd                = ENABLE;
        NVIC_Init(&nvic);

        USART_Cmd(USART1, ENABLE);
    }

    // Викликати з USART1_IRQHandler() у stm32f30x_it.cpp
    static void onIrq() noexcept {
        if (USART_GetITStatus(USART1, USART_IT_IDLE) != RESET) {
            USART_ClearITPendingBit(USART1, USART_IT_IDLE);

            const uint16_t pos = static_cast<uint16_t>(RxBufSize - DMA_GetCurrDataCounter(DMA1_Channel5));
            if (pos != rxOldPos_) {
                if (rxCallback_ != nullptr) {
                    if (pos > rxOldPos_) {
                        rxCallback_(&rxDmaBuf_[rxOldPos_], static_cast<uint16_t>(pos - rxOldPos_));
                    } else {
                        rxCallback_(&rxDmaBuf_[rxOldPos_], static_cast<uint16_t>(RxBufSize - rxOldPos_));
                        if (pos > 0U) {
                            rxCallback_(rxDmaBuf_.data(), pos);
                        }
                    }
                }
                rxOldPos_ = pos;
            }
        }
    }

    // Блокуюча передача побайтово (безпечна для тимчасових локальних буферів)
    static void sendBlocking(const uint8_t* data, uint16_t len) noexcept {
        for (uint16_t i = 0U; i < len; ++i) {
            while ((USART1->ISR & USART_ISR_TXE) == 0U) {
                __NOP();
            }
            USART1->TDR = data[i];
        }
        while ((USART1->ISR & USART_ISR_TC) == 0U) {
            __NOP();
        }
    }

    // Передача через DMA (увага: буфер data не можна змінювати до наступного виклику!)
    static void sendDma(const uint8_t* data, uint16_t len) noexcept {
        if (len == 0U) return;

        while (DMA_GetCurrDataCounter(DMA1_Channel4) != 0U) {
            __NOP();
        }

        DMA_Cmd(DMA1_Channel4, DISABLE);
        DMA_ClearFlag(DMA1_FLAG_TC4);
        DMA1_Channel4->CNDTR = len;
        DMA1_Channel4->CMAR  = reinterpret_cast<uint32_t>(data);
        DMA_Cmd(DMA1_Channel4, ENABLE);
    }
};

#endif // USART1_DMA_HPP
