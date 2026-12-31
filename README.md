# AD9833 STM32F303 Generator & AFC Meter

DDS signal generator and amplitude-frequency characteristics (AFC / sweep) meter built on **STM32F303CCT6** and **AD9833**, paired with a lightweight Windows desktop client.

## Key Features

* **Frequency Range:** `1 Hz` to `12,500,000 Hz` (1 Hz resolution, 28-bit phase accumulator)
* **Waveforms:** Sine, Square (Meander), Triangle
* **Amplitude Control:** `5 mV` to `1.2 V` RMS (~5 mV step at 1:1) via MCP410xx digital potentiometer
* **Output Attenuator:** Switchable hardware voltage divider (`1:1`, `1:10`, `1:100`, `1:1000`) with automatic range detection and calibrated readout (`mV` / `µV`)
* **Modulation:** Software Amplitude Modulation (`1000 Hz` envelope)
* **AFC Meter Mode:** High-speed frequency sweep (`460800 baud` UART + DMA + CRC-8) with real-time plotting on PC

## Controls & Operating Modes

* **Boot Mode Selection:**
  * **Normal Boot:** Starts in standalone DDS Signal Generator mode (`465.000 kHz` Sine, `~900 mV` RMS default).
  * **Hold Joystick Button (`PA5`) at Power-On:** Enters **AFC Sweep Meter** mode and waits for PC commands over UART.
* **Analog Joystick (`PA0`, `PA1`, `PA5`):**
  * **Left / Right:** Moves cursor across frequency digits (`00.465.000`) or selects the waveform field (`SIN` / `SQR` / `TRI`).
  * **Up / Down:** Increments/decrements the selected frequency digit (with automatic carry-down to lower digits) or cycles the output waveform.
  * **Joystick Button Click:** Quickly cycles the output waveform (`SIN` > `SQR` > `TRI`) from any cursor position.
* **Rotary Encoder (`PA6`, `PA7`, `PB0`):**
  * **Rotate:** Adjusts output amplitude (`0–100%`) with dynamic ?10 acceleration on fast turns.
  * **Encoder Button Click:** Toggles `1000 Hz` Amplitude Modulation (`M` indicator on LCD).

## Architecture & Tech Stack

### Firmware (`soft/`)
* **MCU:** STM32F303CCT6 (ARM Cortex-M4F @ 72 MHz with HSE/HSI Clock Security System fallback)
* **IDE & Compiler:** Keil µVision v5.37 — **ARM Compiler V6.18 (C++17)**
* **Memory Model:** **100% Static Allocation (Zero Heap)** — `new`/`delete` and `malloc`/`free` are trapped at link/runtime (`Heap_Size = 0`) for deterministic real-time execution
* **Peripherals:** STM32F30x Standard Peripheral Library (SPL), `DWT->CYCCNT` microsecond timing, DMA circular RX with IDLE interrupt, hardware quadrature encoder with dynamic acceleration

### PC Software (`soft_PC/afc/`)
* **IDE & Stack:** Microsoft Visual Studio 2026 — Native **C++ WinAPI** (no heavy GUI frameworks)

## Hardware Pinout Summary

| Peripheral | Pin(s) | Function |
| :--- | :--- | :--- |
| **AD9833 & MCP410xx** | `PB3`, `PB4`, `PB5`, `PB6` | Software SPI (`CLK`, `MCP_CS`, `DAT`, `AD9833_CS`) |
| **HD44780 LCD (16x2)** | `PB10`..`PB15` | 4-bit parallel interface (`RS`, `E`, `D4`..`D7`) |
| **Rotary Encoder** | `PA6`, `PA7`, `PB0` | `TIM3` quadrature input + AM modulation toggle button |
| **Analog Joystick & ADC** | `PA0`..`PA3`, `PA5` | Joystick X/Y, attenuator sense, detector out, mode/wave button |
| **PC Interface** | `PA9`, `PA10` | `USART1` TX/RX (`460800 baud`, DMA1 Ch4/Ch5) |

---
**(c) KWWSoft 2026**
