#pragma once

#include <stdint.h>

// Which oscillator the MKS Robin E3 booted on (set once by SystemClock_Config, see RobinClock.cpp).
enum RobinClockPath : uint8_t
{
    ROBIN_CLOCK_HSI_PLL_64MHZ = 0,  // no crystal or it did not start: 8 MHz HSI / 2 * 16 (the core's stock clock)
    ROBIN_CLOCK_HSE_PLL_72MHZ = 1   // 8 MHz crystal * 9
};

extern "C" volatile uint8_t robinClockPath;
