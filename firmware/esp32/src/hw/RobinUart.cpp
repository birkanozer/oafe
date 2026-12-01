#include "hw/RobinUart.hpp"

#include "BridgeConfig.hpp"

namespace bridge
{
RobinUart::RobinUart() : serial_(cfg::kRobinUartNum) {}

void RobinUart::begin()
{
    serial_.setRxBufferSize(1024);  // a loader reply arrives while the update's task sleeps a tick
    serial_.begin(cfg::kRobinBaud, SERIAL_8N1, cfg::kRobinRxPin, cfg::kRobinTxPin);
}

void RobinUart::write(const char *p, size_t n)
{
    // The controller is in its loader: nothing of the arbiter's may reach it, except a STOP (":Q..."), which goes out
    // even then in case an app runs after all. The loader's frame decoder skips printable ASCII, and every write is
    // one whole call, so it never lands inside an update frame.
    if (owned_ && !(n >= 2 && p[0] == ':' && p[1] == 'Q'))
        return;
    serial_.write(reinterpret_cast<const uint8_t *>(p), n);  // <= 31 bytes: fits the 128-byte TX FIFO, no long block
}

size_t RobinUart::read(uint8_t *buf, size_t cap)
{
    if (owned_)
        return 0;
    return rawRead(buf, cap);
}

void RobinUart::rawWrite(const uint8_t *p, size_t n)
{
    serial_.write(p, n);
}

size_t RobinUart::rawRead(uint8_t *buf, size_t cap)
{
    const int avail = serial_.available();
    if (avail <= 0)
        return 0;
    return serial_.read(buf, static_cast<size_t>(avail) < cap ? static_cast<size_t>(avail) : cap);
}

void RobinUart::rawFlushInput()
{
    while (serial_.available() > 0)
        serial_.read();
}
}  // namespace bridge
