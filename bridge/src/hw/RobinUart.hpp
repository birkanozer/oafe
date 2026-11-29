#pragma once

#include <Arduino.h>

#include "core/Arbiter.hpp"

namespace bridge
{
// The Robin's USART2 on an ESP32-S3 UART (pins and baud in BridgeConfig.hpp). Loop task only.
class RobinUart : public RobinPort
{
  public:
    RobinUart();
    void begin();
    void write(const char *p, size_t n) override;
    size_t read(uint8_t *buf, size_t cap);  // what has arrived, at most cap bytes; 0 = nothing

  private:
    HardwareSerial serial_;
};
}  // namespace bridge
