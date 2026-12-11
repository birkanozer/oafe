#pragma once

#include <cstddef>
#include <cstdint>

// What the Robin sends back for an LX200 command, so the arbiter knows when a reply is complete.
// Facts come from firmware/drive/src/core/meade/MeadeProtocol.hpp and the parser sources next to it.
namespace bridge
{
enum class Shape : uint8_t
{
    None,       // silent: the command is done once it is sent
    OneChar,    // '0' or '1', no terminator
    Hash,       // text up to and including '#'
    GotoReply,  // '0' or '1<msg>#'
    DateReply,  // :SC only: '0', or '1' followed by text up to the SECOND '#'
    Ack,        // 0x06 -> one character
    Unknown     // not in the table: wait for '#' or 150 ms of silence (the arbiter's rule)
};

// cmd is the full ":...#" (or the single 0x06).
Shape replyShape(const char *cmd, size_t len);
bool isStop(const char *cmd, size_t len);       // :Q# :Qe# :Qw# :Qn# :Qs#
bool isMotion(const char *cmd, size_t len);     // its handler starts or keeps motion on any axis: a STOP drops it (R15)
// The reply the firmware would give to a command the bridge answers itself instead of sending (malformed :MG/:Mg ->
// "0"), or nullptr when the command goes to the Robin.
const char *localReply(const char *cmd, size_t len);
bool isTargetSet(const char *cmd, size_t len);  // :Sr :Sd
bool endsTarget(const char *cmd, size_t len);   // :MS# :CM#
// The table's rows, for tests that must classify every command (core/Prime watchCmd): key i (text after ':'), nullptr
// past the end.
size_t replyShapeRows();
const char *replyShapeKey(size_t i);
}  // namespace bridge
