#pragma once

#include <cstddef>
#include <cstdint>

// Splits a client's byte stream into LX200 commands (`:...#`, at most 31 characters) and the lone ACK byte 0x06.
// One framer per client. Bytes outside a command are dropped, and so are control bytes inside one: the Robin drops
// them too, except 0x06, which it takes for an ACK and answers with a character the arbiter does not expect.
// Bytes above 0x7E are dropped as well: no LX200 command carries one, and the controller's loader frames start with
// 0xA5 (docs/loader-protocol.md), so no client can put a loader frame on the Robin's UART inside a command.
// Spaces inside a command are dropped too (R13): the Robin's parser strips them, so `:X NM#` or `: Q#` must reach the
// arbiter as the `:XNM#` / `:Q#` the Robin will act on. Its one exception, `:XNN` payloads, never comes from a client.
// Header-only: the callbacks are templates, so nothing needs a .cpp.
namespace bridge
{
class Lx200Framer
{
  public:
    static constexpr size_t kMax = 31;

    // Calls onCommand(const char *cmd, size_t len) per complete command and onRefuse() once per over-long one;
    // after a refusal everything up to and including the next '#' is dropped (as the firmware does), 0x06 and ':' too.
    template <class OnCmd, class OnRefuse> void feed(const uint8_t *p, size_t n, OnCmd onCommand, OnRefuse onRefuse)
    {
        for (size_t i = 0; i < n; ++i)
        {
            const uint8_t b = p[i];
            if (discarding_)
            {
                discarding_ = b != '#';
                continue;
            }
            if (len_ == 0)
            {
                if (b == 0x06)
                    onCommand("\x06", 1);
                else if (b == ':')
                    buf_[len_++] = ':';
                continue;  // anything else before a colon (CR, LF, stray '#') is dropped
            }
            if (b <= ' ' || b > 0x7E)
                continue;
            if (len_ == kMax)  // full without a '#': this byte makes it 32 or more
            {
                len_        = 0;
                discarding_ = b != '#';
                onRefuse();
                continue;
            }
            buf_[len_++] = static_cast<char>(b);
            if (b == '#')
            {
                const size_t done = len_;
                len_              = 0;
                buf_[done]        = '\0';
                onCommand(buf_, done);
            }
        }
    }

  private:
    char buf_[kMax + 1] = {};  // one spare for the NUL after a command
    size_t len_         = 0;   // 0 = outside a command
    bool discarding_    = false;
};

// A raw LX200 TCP stream starts with ':' (a command), '#' (some apps clear the line first), 0x06 (ACK query) or 'K'
// (Stellarium Mobile Plus opens with the Celestron probe "Ka"; the framer drops it unanswered, and no HTTP method starts
// with K). Anything else, such as an HTTP request line from a web page's fetch() to port 4030 (cross-protocol forgery, which
// would put a command from the page's body on the mount), closes the connection before any byte is framed.
inline bool lx200StreamStartOk(uint8_t first)
{
    return first == ':' || first == '#' || first == 0x06 || first == 'K';
}
}  // namespace bridge
