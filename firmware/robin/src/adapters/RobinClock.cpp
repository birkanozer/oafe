#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

// F103 OAFE boards (Robin E3, SKR Mini E3): 8 MHz crystal. Other MCUs keep their variant's clock.
#if defined(ARDUINO_ARCH_STM32) && OAFE_STM32 && defined(STM32F1xx)

    #include "stm32_def.h"  // HAL RCC and Error_Handler without Arduino.h (its Interrupts.h trips -Wshadow)
    #include "RobinClock.hpp"

// The core's own SystemClock_Config (variants/.../generic_clock.c) is WEAK and runs the PLL from the internal HSI, which
// gives 64 MHz although F_CPU says 72. This strong definition replaces it: 8 MHz HSE crystal * 9 = 72 MHz when the
// crystal starts, otherwise exactly the core's HSI clock, so a board without a working crystal still boots.
//
// Everything else follows the clock by itself: HAL_RCC_ClockConfig re-arms SysTick and updates SystemCoreClock;
// HardwareTimer (stepper TIM6, SoftwareSerial TIM7, tone TIM4) and the UART baud divisors read the PCLK frequencies;
// delayMicroseconds and the LCD DWT delays use SystemCoreClock. Flash needs 2 wait states from 48 MHz up (both clocks).
// PCLK1 = HCLK / 2 (36 MHz, the 36 MHz limit), PCLK2 = HCLK. The ADC clock (PCLK2 / 6, 12 MHz, limit 14 MHz) is set here
// because the core leaves it to SystemClock_Config on F1 and the reset value /2 is out of spec at either clock.
extern "C"
{
volatile uint8_t robinClockPath = ROBIN_CLOCK_HSI_PLL_64MHZ;
}

namespace
{
bool startClock(bool hse)
{
    RCC_OscInitTypeDef osc = {};
    if (hse)
    {
        osc.OscillatorType   = RCC_OSCILLATORTYPE_HSE;
        osc.HSEState         = RCC_HSE_ON;  // HAL waits HSE_STARTUP_TIMEOUT (100 ms) for HSERDY, then returns HAL_TIMEOUT
        osc.HSEPredivValue   = RCC_HSE_PREDIV_DIV1;
        osc.PLL.PLLState     = RCC_PLL_ON;
        osc.PLL.PLLSource    = RCC_PLLSOURCE_HSE;
        osc.PLL.PLLMUL       = RCC_PLL_MUL9;
    }
    else
    {
        osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
        osc.HSIState            = RCC_HSI_ON;
        osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        osc.PLL.PLLState        = RCC_PLL_ON;
        osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI_DIV2;
        osc.PLL.PLLMUL          = RCC_PLL_MUL16;
    }
    if (HAL_RCC_OscConfig(&osc) != HAL_OK)
        return false;

    RCC_ClkInitTypeDef clk = {};
    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    return HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) == HAL_OK;
}
}  // namespace

extern "C" void SystemClock_Config(void)
{
    if (startClock(true))
        robinClockPath = ROBIN_CLOCK_HSE_PLL_72MHZ;
    else
    {
        // No crystal (or no clean start): the system still runs on the HSI (the PLL is never selected before it locks).
        __HAL_RCC_HSE_CONFIG(RCC_HSE_OFF);
        if (!startClock(false))
            Error_Handler();  // as the core's own function does
    }

    RCC_PeriphCLKInitTypeDef periph = {};
    periph.PeriphClockSelection     = RCC_PERIPHCLK_ADC;
    periph.AdcClockSelection        = RCC_ADCPCLK2_DIV6;
    #if defined(USBCON)
    // Native USB (SKR Mini E3): 72 MHz / 1.5 = 48 MHz. On the HSI fallback (64 MHz) USB cannot enumerate.
    periph.PeriphClockSelection |= RCC_PERIPHCLK_USB;
    periph.UsbClockSelection = RCC_USBCLKSOURCE_PLL_DIV1_5;
    #endif
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK)
        Error_Handler();
}

#endif
