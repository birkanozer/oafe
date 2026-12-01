#include "core/FocusApi.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"

namespace bridge
{
namespace
{
int put(char *out, size_t cap, const char *s)
{
    const size_t n = std::strlen(s);
    if (n >= cap)
        return 0;
    std::memcpy(out, s, n + 1);
    return static_cast<int>(n);
}

// strtol on the payload as the firmware reads it (MeadeParserFocus.cpp: strtol(c.remaining(), nullptr, 10)), clamped to
// int32 (long is 32-bit on both chips; the host's may be wider).
int32_t number(const char *p, size_t n)
{
    char v[32] = {};
    std::memcpy(v, p, n < sizeof(v) - 1 ? n : sizeof(v) - 1);
    const long x = std::strtol(v, nullptr, 10);
    return x > 2147483647L ? 2147483647 : (x < -2147483647L - 1 ? -2147483647 - 1 : static_cast<int32_t>(x));
}
}  // namespace

int focusLx(const char *cmd, size_t len, FocusPort &f, char *out, size_t cap)
{
    if (len < 2 || cmd[0] != ':')
        return -1;
    const size_t end = cmd[len - 1] == '#' ? len - 1 : len;  // the parser sees the text between ':' and '#'
    // :MXf<n># moves the focus by n and answers "1" (MeadeParserMovement.cpp, the 'f' axis).
    if (end >= 4 && cmd[1] == 'M' && cmd[2] == 'X' && cmd[3] == 'f')
    {
        f.moveBy(number(cmd + 4, end - 4));
        return put(out, cap, "1");
    }
    if (cmd[1] != 'F')
        return -1;
    const char *s = cmd + 2;  // the suffix after 'F'
    const size_t n = end - 2;
    if (n == 0)
        return 0;
    size_t i = 0;
    if (s[0] >= '1' && s[0] <= '4')  // :F1#..:F4# speed; a digit followed by more falls through to the switch
    {
        if (n == 1)
        {
            f.setRate(s[0] - '0');
            return 0;
        }
        i = 1;
    }
    switch (s[i])
    {
        case '+':
            f.run(-1);  // in: FOCUS_BACKWARD (Mount.hpp)
            return 0;
        case '-':
            f.run(1);  // out: FOCUS_FORWARD
            return 0;
        case 'M':
            f.moveBy(number(s + i + 1, n - i - 1));
            return 0;
        case 'F':
            f.setRate(4);
            return 0;
        case 'S':
            f.setRate(1);
            return 0;
        case 'p':
        {
            char v[16];
            std::snprintf(v, sizeof(v), "%ld#", static_cast<long>(f.state().pos));
            return put(out, cap, v);
        }
        case 'P':  // the focuser is always fitted here
            f.setPosition(number(s + i + 1, n - i - 1));
            return put(out, cap, "1");
        case 'B':
            return put(out, cap, f.state().moving ? "1" : "0");
        case 'Q':
            f.stop();
            return 0;
        default:
            return 0;
    }
}

bool focusStatusJson(const FocusState &s, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "{\"pos\":%ld,\"moving\":%s,\"target\":%ld,\"max\":%ld,\"backlash\":%ld}",
                                static_cast<long>(s.pos), s.moving ? "true" : "false", static_cast<long>(s.target),
                                static_cast<long>(s.max), static_cast<long>(s.backlash));
    return n > 0 && static_cast<size_t>(n) < cap;
}

FocusRequest parseFocusPost(const char *body, size_t n)
{
    const FocusRequest bad{FocusOp::Bad, 0};
    long move = 0, to = 0, bl = 0;
    bool stop = false, zero = false;
    bool hasMove, hasTo, hasStop, hasZero, hasBl;
    if (!jsonFlatInt(body, n, "move", move, hasMove) || !jsonFlatInt(body, n, "to", to, hasTo) ||
        !jsonFlatBool(body, n, "stop", stop, hasStop) || !jsonFlatBool(body, n, "zero", zero, hasZero) ||
        !jsonFlatInt(body, n, "backlash", bl, hasBl))
        return bad;
    if (hasMove + hasTo + hasStop + hasZero + hasBl != 1)
        return bad;
    if (hasBl)
        return bl >= 0 && bl <= cfg::kFocusBacklashMax ? FocusRequest{FocusOp::Backlash, static_cast<int32_t>(bl)} : bad;
    if (hasMove)
        return {FocusOp::Move, static_cast<int32_t>(move)};
    if (hasTo)
        return {FocusOp::To, static_cast<int32_t>(to)};
    if (hasStop)
        return stop ? FocusRequest{FocusOp::Stop, 0} : bad;
    return zero ? FocusRequest{FocusOp::Zero, 0} : bad;
}

void applyFocus(const FocusRequest &r, FocusPort &f)
{
    switch (r.op)
    {
        case FocusOp::Move:
            f.moveBy(r.value);
            break;
        case FocusOp::To:
            f.moveTo(r.value);
            break;
        case FocusOp::Stop:
            f.stop();
            break;
        case FocusOp::Zero:
            f.setPosition(0);
            break;
        case FocusOp::Backlash:
            f.setBacklash(r.value);
            break;
        case FocusOp::Bad:
            break;
    }
}
}  // namespace bridge
