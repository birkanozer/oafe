#pragma once

#include <cstddef>
#include <cstdint>

// The USB console (core/Console, docs/wiki/Advanced-Usage.md): line commands on the ESP32-S3's own USB port (`Serial`,
// the USB Serial/JTAG CDC; never the Robin UART). Loop task, non-blocking: poll() reads what has arrived (a bounded
// number of bytes per pass) and answers a finished line through the same calls the page's handlers use (updates,
// channel, saved networks), so the gates and refusals are the page's. Left out of the bench builds that read the port
// themselves (OAFE_SESSIONTEST, OAFE_CARDDUMP).
namespace bridge::console
{
// moving / quiet: the loop's mount state of this pass (main.cpp). own / ownKnown: the Own WiFi setting as the Link has
// it (the Drive's :XNG# answer; assumed On until one came), for wifi own.
void poll(uint32_t nowMs, bool moving, bool quiet, uint8_t own, bool ownKnown);
// wifi own <choice> asks the Drive to store it: the command for the Drive (":XCS4,<v>#", the Own WiFi row, id 4 for good:
// retired rows keep their ids), written to cmd once (its length, 0 = none), then its reply or its loss (main.cpp, as the
// Link's own commands). The Link's copy follows at the next :XNG#.
size_t nextCommand(char *cmd, size_t cap);
void onReply(const char *p, size_t n);
void noReply();
}  // namespace bridge::console
