#pragma once

#include <cstdint>

// The USB console (core/Console, docs/wiki/Advanced-Usage.md): line commands on the ESP32-S3's own USB port (`Serial`,
// the USB Serial/JTAG CDC; never the Robin UART). Loop task, non-blocking: poll() reads what has arrived (a bounded
// number of bytes per pass) and answers a finished line through the same calls the page's handlers use (updates,
// channel, saved networks), so the gates and refusals are the page's. Left out of the bench builds that read the port
// themselves (OAFE_SESSIONTEST, OAFE_CARDDUMP).
namespace bridge::console
{
// moving / quiet: the loop's mount state of this pass (main.cpp).
void poll(uint32_t nowMs, bool moving, bool quiet);
}  // namespace bridge::console
