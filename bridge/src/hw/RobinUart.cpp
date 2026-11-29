#include "hw/RobinUart.hpp"

#include "BridgeConfig.hpp"

namespace bridge
{
RobinUart::RobinUart() : serial_(cfg::kRobinUartNum) {}

void RobinUart::begin()
{
    serial_.begin(cfg::kRobinBaud, SERIAL_8N1, cfg::kRobinRxPin, cfg::kRobinTxPin);
}

void RobinUart::write(const char *p, size_t n)
{
    serial_.write(reinterpret_cast<const uint8_t *>(p), n);  // <= 31 bytes: fits the 128-byte TX FIFO, no long block
}

size_t RobinUart::read(uint8_t *buf, size_t cap)
{
    const int avail = serial_.available();
    if (avail <= 0)
        return 0;
    return serial_.read(buf, static_cast<size_t>(avail) < cap ? static_cast<size_t>(avail) : cap);
}
}  // namespace bridge
