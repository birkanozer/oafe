#pragma once

#include <cstdint>

// The few STM32F10x registers the loader touches, from RM0008 (STM32F101/102/103/105/107 reference manual): memory map
// (section 3.3), RCC (7.3), GPIO (9.2), BKP (6.4), PWR (5.4), USART (27.6), flash interface (PM0075). Written out here so
// the loader needs no framework package.
namespace stm32
{
// A register by address; macros, not references: a reference to an address would be bound at run time by a static
// initializer (about 1 KB of code).
#define OAFE_REG(addr) (*reinterpret_cast<volatile uint32_t *>(addr))

// RCC
constexpr uint32_t kRcc        = 0x40021000u;
#define RCC_CR OAFE_REG(kRcc + 0x00)
#define RCC_CFGR OAFE_REG(kRcc + 0x04)
#define RCC_APB2RSTR OAFE_REG(kRcc + 0x0C)
#define RCC_APB1RSTR OAFE_REG(kRcc + 0x10)
#define RCC_APB2ENR OAFE_REG(kRcc + 0x18)
#define RCC_APB1ENR OAFE_REG(kRcc + 0x1C)
#define RCC_CSR OAFE_REG(kRcc + 0x24)
constexpr uint32_t RCC_CR_HSEON  = 1u << 16;
constexpr uint32_t RCC_CR_HSERDY = 1u << 17;
constexpr uint32_t RCC_CR_PLLON  = 1u << 24;
constexpr uint32_t RCC_CR_PLLRDY = 1u << 25;
constexpr uint32_t RCC_CFGR_SW_MASK  = 3u;
constexpr uint32_t RCC_CFGR_SW_PLL   = 2u;
constexpr uint32_t RCC_CFGR_SWS_MASK = 3u << 2;
constexpr uint32_t RCC_CFGR_SWS_PLL  = 2u << 2;
constexpr uint32_t RCC_CFGR_PPRE1_DIV2 = 4u << 8;
constexpr uint32_t RCC_CFGR_PLLSRC_HSE = 1u << 16;
constexpr uint32_t RCC_CFGR_PLLMUL9    = 7u << 18;
constexpr uint32_t RCC_APB2_AFIO  = 1u << 0;
constexpr uint32_t RCC_APB2_IOPA  = 1u << 2;
constexpr uint32_t RCC_APB1_USART2 = 1u << 17;
constexpr uint32_t RCC_APB1_BKP   = 1u << 27;
constexpr uint32_t RCC_APB1_PWR   = 1u << 28;
constexpr uint32_t RCC_CSR_RMVF   = 1u << 24;

// GPIOA
constexpr uint32_t kGpioA = 0x40010800u;
#define GPIOA_CRL OAFE_REG(kGpioA + 0x00)
#define GPIOA_ODR OAFE_REG(kGpioA + 0x0C)

// PWR / BKP (backup registers are 16 bits wide, in 32-bit slots; DR1 at +0x04)
#define PWR_CR OAFE_REG(0x40007000u)
constexpr uint32_t PWR_CR_DBP     = 1u << 8;
#define BKP_DR1 OAFE_REG(0x40006C04u)
#define BKP_DR2 OAFE_REG(0x40006C08u)

// USART2
constexpr uint32_t kUsart2 = 0x40004400u;
#define USART2_SR OAFE_REG(kUsart2 + 0x00)
#define USART2_DR OAFE_REG(kUsart2 + 0x04)
#define USART2_BRR OAFE_REG(kUsart2 + 0x08)
#define USART2_CR1 OAFE_REG(kUsart2 + 0x0C)
constexpr uint32_t USART_SR_ORE  = 1u << 3;
constexpr uint32_t USART_SR_RXNE = 1u << 5;
constexpr uint32_t USART_SR_TC   = 1u << 6;
constexpr uint32_t USART_SR_TXE  = 1u << 7;
constexpr uint32_t USART_CR1_RE  = 1u << 2;
constexpr uint32_t USART_CR1_TE  = 1u << 3;
constexpr uint32_t USART_CR1_UE  = 1u << 13;

// Flash interface
constexpr uint32_t kFlash = 0x40022000u;
#define FLASH_ACR OAFE_REG(kFlash + 0x00)
#define FLASH_KEYR OAFE_REG(kFlash + 0x04)
#define FLASH_SR OAFE_REG(kFlash + 0x0C)
#define FLASH_CR OAFE_REG(kFlash + 0x10)
#define FLASH_AR OAFE_REG(kFlash + 0x14)
constexpr uint32_t FLASH_ACR_RESET   = 0x30u;               // prefetch on, zero wait states
constexpr uint32_t FLASH_ACR_72MHZ   = 0x10u | 2u;           // prefetch on, two wait states
constexpr uint32_t FLASH_SR_BSY      = 1u << 0;
constexpr uint32_t FLASH_SR_PGERR    = 1u << 2;
constexpr uint32_t FLASH_SR_WRPRTERR = 1u << 4;
constexpr uint32_t FLASH_SR_EOP      = 1u << 5;
constexpr uint32_t FLASH_CR_PG       = 1u << 0;
constexpr uint32_t FLASH_CR_PER      = 1u << 1;
constexpr uint32_t FLASH_CR_STRT     = 1u << 6;
constexpr uint32_t FLASH_CR_LOCK     = 1u << 7;
constexpr uint32_t FLASH_KEY1        = 0x45670123u;
constexpr uint32_t FLASH_KEY2        = 0xCDEF89ABu;

// Cortex-M3 system control
#define SYST_CSR OAFE_REG(0xE000E010u)
#define SYST_RVR OAFE_REG(0xE000E014u)
#define SYST_CVR OAFE_REG(0xE000E018u)
constexpr uint32_t SYST_ENABLE     = 1u << 0;
constexpr uint32_t SYST_CLKSOURCE  = 1u << 2;
constexpr uint32_t SYST_COUNTFLAG  = 1u << 16;
#define SCB_VTOR OAFE_REG(0xE000ED08u)
}  // namespace stm32
