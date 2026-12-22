#pragma once

// OAC m15: Motus's LCD has priority. While a move started on the LCD runs (core::LcdMoveLatch), the gate in
// MeadeCommandProcessor::processCommand answers LX200 moves with their canned refusal, before dispatch, on every port.
// Lists and replies: plans/m15-lcd-priority/design.md, docs/lx200-extensions.md.

#include <stdint.h>
#include "core/ui/UiProtocol.hpp"

namespace oat
{
namespace core
{
namespace meade
{
// What a command is to the gate, from parseMeadeCommand's family and payload. A refuse-list: anything not named passes,
// so a new STOP form is never caught. Stop: :Q# alone passes and ends the LCD move's priority at once; every other STOP
// form (:Qe/w/n/s/a, :Qq, :XSQ, :XSM0, :XSX0/:XSY0) passes and acts, even when it cuts an axis of the LCD's move (a
// swallowed STOP is worse), and leaves the flag to the motion rule (a jog's release never hands control back by itself).
enum class LcdGate : uint8_t
{
    Pass,
    Stop,
    Goto,      // :MS
    Zero,      // :MX<axis>, :MT1, :MAA, :MHR, :MHD
    ZeroHash,  // :XCM, :XCR, :XKS
    Silent     // :Me/w/n/s, guide pulses, :MAZ, :MAL, :hF, :hP, :FM, :F+, :F-, :XSX, :XSY (not speed 0), :XSM1
};
LcdGate lcdGate(char family, const char *payload);
// The refusal for a refused class, in the command's own reply shape ("1LCD in use#", "0", "0#", ""); nullptr: it passes.
const char *lcdGateReply(LcdGate g);
// The gate on a whole command: the latch updated with the mount's state now; while it is set, the refusal (nullptr:
// dispatch the command), and :Q# stops the latch.
const char *lcdGateRun(::core::LcdMoveLatch &latch, ::core::MountState st, uint32_t nowMs, const char *cmd);

}  // namespace meade
}  // namespace core
}  // namespace oat
