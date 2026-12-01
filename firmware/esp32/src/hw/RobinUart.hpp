#pragma once

#include <Arduino.h>

#include <atomic>

#include "core/Arbiter.hpp"

namespace bridge
{
// The Robin's USART2 on an ESP32-S3 UART (pins and baud in BridgeConfig.hpp). Loop task only, except while a controller
// update owns it (hw/RobinUpdate): then write() and read() do nothing and only the update's task uses raw*().
class RobinUart : public RobinPort
{
  public:
    RobinUart();
    void begin();
    void write(const char *p, size_t n) override;
    size_t read(uint8_t *buf, size_t cap);  // what has arrived, at most cap bytes; 0 = nothing

    // The controller update: set by the loop (the :XNB# reply), cleared by the update's task when it is done.
    static void own(bool on) { owned_ = on; }
    static bool owned() { return owned_; }
    void rawWrite(const uint8_t *p, size_t n);
    size_t rawRead(uint8_t *buf, size_t cap);
    void rawFlushInput();

  private:
    HardwareSerial serial_;
    static inline std::atomic<bool> owned_{false};
};

RobinUart &robinUart();  // the one instance (main.cpp)
}  // namespace bridge
