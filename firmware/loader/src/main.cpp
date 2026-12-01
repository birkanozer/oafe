// OAFE loader for the STM32F103 controllers (docs/loader-protocol.md). Runs first after every reset:
//   1. HSE 8 MHz x9 = 72 MHz when the crystal starts (an accurate UART on a cold night), else the internal 8 MHz.
//   2. Reads and clears the update request the app leaves in backup registers DR1/DR2 before its reset (:XNB#).
//   3. Checks the app (header, vectors). An app written by ST-Link (marker as built) gets one CRC pass and is committed;
//      one written over the UART is committed only by COMMIT with a valid release signature (docs/loader-protocol.md).
//   4. Valid app, no request: listens BOOT_WINDOW_MS for the bridge's HELLO on USART2, then starts the app. A request,
//      or a HELLO: serves the bridge; after IDLE_MS without a frame it starts the app again if one is valid. No valid
//      app: serves the bridge until there is one.
// The loader never writes below the app base (the core refuses it) and never speaks first on the UART.
#include <cstddef>
#include <cstdint>

#include "LoaderDevice.hpp"
#include "OafeReleaseKey.hpp"
#include "stm32f1.hpp"

using namespace stm32;
using namespace oafe;
using namespace oafe::ldr;

namespace
{
#if OAFE_LOADER_BOARD == 3001  // MKS Robin E3 v1.1: STM32F103RCT6, bridge on USART2 PA2 (TX) / PA3 (RX), 8 MHz crystal
// The top 2 KB page is kept out of the app area (START refuses an image reaching it): STM32duino's EEPROM emulation,
// the settings fallback without the AT24C32, must never share flash with the app (docs/loader-protocol.md). Same numbers: ldscript_oafe_app.ld, tools/robin_image.py BOARDS, firmware/esp32 RobinFw kBoards.
constexpr Layout kLayout{0x08000000u, 256u * 1024u, 0x08004000u, 2048u, 3001, kReleasePubKey, 2048u};
#else
    #error "OAFE_LOADER_BOARD: no layout for this board (docs/loader-protocol.md)"
#endif
constexpr const char *kVersion   = "1.0.0";  // the loader's own version (HELLO), not the firmware's
constexpr uint32_t kBaud         = 115200;   // the bridge link's baud (firmware/esp32 OAFE_ROBIN_BAUD)
constexpr uint32_t BOOT_WINDOW_MS = 300;
constexpr uint32_t IDLE_MS       = 30000;
constexpr uint16_t kReqMagic1    = 0x4F41;   // "OA" in BKP DR1
constexpr uint16_t kReqMagic2    = 0x5544;   // "UD" in BKP DR2: the app asked for an update

uint32_t pclk1 = 8000000u;
uint32_t msNow = 0;

void clocks()
{
    RCC_CR |= RCC_CR_HSEON;
    for (uint32_t i = 0; i < 200000u && !(RCC_CR & RCC_CR_HSERDY); ++i)
    {
    }
    if (!(RCC_CR & RCC_CR_HSERDY))
    {
        RCC_CR &= ~RCC_CR_HSEON;  // no crystal: stay on HSI 8 MHz
        SYST_RVR = 8000u - 1u;
        return;
    }
    FLASH_ACR = FLASH_ACR_72MHZ;
    RCC_CFGR  = RCC_CFGR_PLLSRC_HSE | RCC_CFGR_PLLMUL9 | RCC_CFGR_PPRE1_DIV2;
    RCC_CR |= RCC_CR_PLLON;
    while (!(RCC_CR & RCC_CR_PLLRDY))
    {
    }
    RCC_CFGR = (RCC_CFGR & ~RCC_CFGR_SW_MASK) | RCC_CFGR_SW_PLL;
    while ((RCC_CFGR & RCC_CFGR_SWS_MASK) != RCC_CFGR_SWS_PLL)
    {
    }
    pclk1    = 36000000u;
    SYST_RVR = 72000u - 1u;
}

// Back to the reset clock tree, as the app's SystemInit expects to find it.
void clocksOff()
{
    RCC_CFGR &= ~RCC_CFGR_SW_MASK;  // HSI
    while (RCC_CFGR & RCC_CFGR_SWS_MASK)
    {
    }
    RCC_CR &= ~(RCC_CR_PLLON | RCC_CR_HSEON);
    RCC_CFGR  = 0;
    FLASH_ACR = FLASH_ACR_RESET;
}

void tickMs()
{
    if (SYST_CSR & SYST_COUNTFLAG)  // reading clears it; a long flash operation only makes timeouts longer
        ++msNow;
}

bool takeRequest()
{
    RCC_APB1ENR |= RCC_APB1_PWR | RCC_APB1_BKP;
    const bool asked = (BKP_DR1 & 0xFFFFu) == kReqMagic1 && (BKP_DR2 & 0xFFFFu) == kReqMagic2;
    if (asked)
    {
        PWR_CR |= PWR_CR_DBP;
        BKP_DR1 = 0;
        BKP_DR2 = 0;
        PWR_CR &= ~PWR_CR_DBP;
    }
    RCC_APB1ENR &= ~(RCC_APB1_PWR | RCC_APB1_BKP);
    return asked;
}

void uartInit()
{
    RCC_APB2ENR |= RCC_APB2_IOPA | RCC_APB2_AFIO;
    RCC_APB1ENR |= RCC_APB1_USART2;
    // PA2 TX: alternate push-pull 50 MHz (0xB); PA3 RX: input with pull-up (0x8, ODR3 = 1), quiet without a bridge.
    GPIOA_CRL = (GPIOA_CRL & ~0xFF00u) | 0x8B00u;
    GPIOA_ODR |= 1u << 3;
    USART2_BRR = (pclk1 + kBaud / 2) / kBaud;
    USART2_CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

void uartOff()
{
    RCC_APB1RSTR |= RCC_APB1_USART2;
    RCC_APB1RSTR &= ~RCC_APB1_USART2;
    RCC_APB2RSTR |= RCC_APB2_IOPA | RCC_APB2_AFIO;
    RCC_APB2RSTR &= ~(RCC_APB2_IOPA | RCC_APB2_AFIO);
    RCC_APB1ENR &= ~RCC_APB1_USART2;
    RCC_APB2ENR &= ~(RCC_APB2_IOPA | RCC_APB2_AFIO);
}

bool uartRead(uint8_t &b)
{
    const uint32_t sr = USART2_SR;
    if (!(sr & (USART_SR_RXNE | USART_SR_ORE)))
        return false;
    b = static_cast<uint8_t>(USART2_DR);  // SR then DR also clears an overrun (a lost byte: the bridge retries)
    return (sr & USART_SR_RXNE) != 0;
}

void uartWrite(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        while (!(USART2_SR & USART_SR_TXE))
        {
        }
        USART2_DR = p[i];
    }
    while (!(USART2_SR & USART_SR_TC))
    {
    }
}

// The STM32F1 flash controller (PM0075): 2 KB pages, halfword programming. Code runs from flash: the CPU stalls while
// an erase or a program runs, so nothing else happens meanwhile (the protocol never sends during one).
struct StmFlash : Flash
{
    static void unlock()
    {
        if (FLASH_CR & FLASH_CR_LOCK)
        {
            FLASH_KEYR = FLASH_KEY1;
            FLASH_KEYR = FLASH_KEY2;
        }
    }
    static bool done()
    {
        while (FLASH_SR & FLASH_SR_BSY)
        {
        }
        const bool ok = !(FLASH_SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR));
        FLASH_SR      = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
        return ok;
    }
    bool erasePage(uint32_t addr) override
    {
        if (addr < kLayout.appBase || addr >= kLayout.flashBase + kLayout.flashSize)
            return false;  // belt and braces: the core never asks for it
        unlock();
        done();
        FLASH_CR |= FLASH_CR_PER;
        FLASH_AR = addr;
        FLASH_CR |= FLASH_CR_STRT;
        const bool ok = done();
        FLASH_CR &= ~FLASH_CR_PER;
        for (uint32_t a = addr; ok && a < addr + kLayout.pageSize; a += 4)
            if (*reinterpret_cast<const volatile uint32_t *>(a) != 0xFFFFFFFFu)
                return false;
        return ok;
    }
    bool program(uint32_t addr, const uint8_t *p, size_t n) override
    {
        if (addr < kLayout.appBase || addr + n > kLayout.flashBase + kLayout.flashSize)
            return false;
        unlock();
        done();
        bool ok = true;
        for (size_t i = 0; ok && i < n; i += 2)
        {
            if (p[i] == 0xFF && p[i + 1] == 0xFF)
                continue;  // the halfword is erased already
            FLASH_CR |= FLASH_CR_PG;
            *reinterpret_cast<volatile uint16_t *>(addr + i) = static_cast<uint16_t>(p[i] | (p[i + 1] << 8));
            ok = done();
            FLASH_CR &= ~FLASH_CR_PG;
        }
        return ok;
    }
    void read(uint32_t addr, uint8_t *out, size_t n) const override
    {
        for (size_t i = 0; i < n; ++i)
            out[i] = *reinterpret_cast<const volatile uint8_t *>(addr + i);
    }
};

[[noreturn]] void startApp()
{
    FLASH_CR |= FLASH_CR_LOCK;
    SYST_CSR = 0;
    uartOff();
    clocksOff();
    const uint32_t sp = *reinterpret_cast<const volatile uint32_t *>(kLayout.appBase);
    const uint32_t pc = *reinterpret_cast<const volatile uint32_t *>(kLayout.appBase + 4);
    SCB_VTOR          = kLayout.appBase;
    __asm volatile("msr msp, %0\n\tbx %1\n" : : "r"(sp), "r"(pc) : "memory");
    for (;;)
    {
    }
}
}  // namespace

int main()
{
    clocks();
    SYST_CVR = 0;
    SYST_CSR = SYST_CLKSOURCE | SYST_ENABLE;
    const bool requested = takeRequest();
    if (requested)
        RCC_CSR |= RCC_CSR_RMVF;  // a planned reset: the app must not report it as an unplanned one
    StmFlash flash;
    AppState app = checkApp(flash, kLayout);
    if (app == AppState::Verified)  // an app flashed alone (ST-Link) with a good CRC: commit it once
        app = commitApp(flash, kLayout) ? AppState::Committed : AppState::Invalid;
    uartInit();
    const Reason why = requested ? Reason::Requested : app != AppState::Committed ? Reason::NoApp : Reason::Sync;
    Device dev(flash, kLayout, kVersion, why);
    uint8_t out[Device::kReplyMax];
    uint32_t lastFrame = 0;
    for (;;)
    {
        tickMs();
        uint8_t b;
        if (uartRead(b))
        {
            if (const size_t n = dev.feed(b, out, sizeof out))
            {
                uartWrite(out, n);
                lastFrame = msNow;
                if (dev.bootNow())
                    startApp();
            }
        }
        const bool serving = requested || dev.talked() || app != AppState::Committed;
        if (!serving && msNow >= BOOT_WINDOW_MS)
            startApp();
        // Nobody talks any more: boot a committed app (an update that never started, or one committed without its
        // BOOT). A Pending one (written over the UART, no valid signature yet) never boots.
        if (serving && msNow - lastFrame >= IDLE_MS)
        {
            lastFrame = msNow;
            if (checkApp(flash, kLayout) == AppState::Committed)
                startApp();
        }
    }
}

// ---- startup ----
extern "C"
{
    extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
    extern void (*__init_array_start[])();
    extern void (*__init_array_end[])();
    void __cxa_pure_virtual()
    {
        for (;;)
        {
        }
    }
    [[noreturn]] void Reset_Handler()
    {
        for (uint32_t *s = &_sidata, *d = &_sdata; d < &_edata;)
            *d++ = *s++;
        for (uint32_t *d = &_sbss; d < &_ebss;)
            *d++ = 0;
        for (auto f = __init_array_start; f < __init_array_end; ++f)
            (*f)();
        main();
        for (;;)
        {
        }
    }
    void Default_Handler()
    {
        for (;;)
        {
        }
    }
    // Core exceptions only: the loader enables no interrupt.
    __attribute__((section(".isr_vector"), used)) void (*const kVectors[16])() = {
        reinterpret_cast<void (*)()>(&_estack), Reset_Handler, Default_Handler, Default_Handler, Default_Handler,
        Default_Handler, Default_Handler, nullptr, nullptr, nullptr, nullptr, Default_Handler, Default_Handler, nullptr,
        Default_Handler, Default_Handler};
    // At 0x08000040, right after the vectors (the linker script places it): firmware/robin's upload check
    // (scripts/oafe_image.py) reads it over the ST-Link before it writes an app alone behind the loader.
    __attribute__((section(".oafe_loader_id"), used)) const char kLoaderId[8] = {'O', 'A', 'F', 'E', 'L', 'D', 'R', '1'};
}
