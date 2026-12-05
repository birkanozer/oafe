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

// :XCM3,<um>,<rate>: the text after "XCM3" (to end) as the Drive's parser reads it: ',' 1..6 digits (signed, not 0) ','
// one digit 0..3, nothing after.
bool parseFocusAngle(const char *p, const char *end, long &um, int &rate)
{
    if (p == end || *p++ != ',')
        return false;
    const bool neg = p != end && *p == '-';
    if (neg)
        ++p;
    long v = 0;
    int n  = 0;
    for (; p != end && *p >= '0' && *p <= '9'; ++p, ++n)
        v = v * 10 + (*p - '0');
    if (n == 0 || n > 6 || v == 0 || p == end || *p++ != ',' || end - p != 1 || *p < '0' || *p > '3')
        return false;
    um   = neg ? -v : v;
    rate = *p - '0';
    return true;
}
}  // namespace

int32_t focusPerMmX10(const FocusScale &s)
{
    const double v = static_cast<double>(s.turnSteps) * s.gearX100 * 10.0 / (s.mmX100 > 0 ? s.mmX100 : 1);
    return v >= 9999999.0 ? 9999999 : v < 1.5 ? 1 : static_cast<int32_t>(v + 0.5);
}

int focusLx(const char *cmd, size_t len, FocusPort &f, char *out, size_t cap)
{
    if (len < 2 || cmd[0] != ':')
        return -1;
    const size_t end = cmd[len - 1] == '#' ? len - 1 : len;  // the parser sees the text between ':' and '#'
    if (end >= 5 && std::memcmp(cmd + 1, "XCM3", 4) == 0)
    {
        long um  = 0;
        int rate = 0;
        if (!parseFocusAngle(cmd + 5, cmd + end, um, rate))
            return put(out, cap, "0#");
        const double s = static_cast<double>(um) * focusPerMmX10(f.state().scale) / 10000.0;
        const long steps = static_cast<long>(s < 0 ? s - 0.5 : s + 0.5);
        f.setRate(rate + 1);  // :F1#..:F4#
        f.moveBy(static_cast<int32_t>(steps != 0 ? steps : (um > 0 ? 1 : -1)));  // a non-zero size moves at least one
        return put(out, cap, "1#");
    }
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
    const FocusScale &k = s.scale;
    const long per      = focusPerMmX10(k);
    const int n = std::snprintf(out, cap,
                                "{\"pos\":%ld,\"moving\":%s,\"target\":%ld,\"max\":%ld,\"backlash\":%ld,\"turnSteps\":%ld,"
                                "\"gear\":%ld.%02ld,\"mmTurn\":%ld.%02ld,\"perMm\":%ld.%ld}",
                                static_cast<long>(s.pos), s.moving ? "true" : "false", static_cast<long>(s.target),
                                static_cast<long>(s.max), static_cast<long>(s.backlash), static_cast<long>(k.turnSteps),
                                static_cast<long>(k.gearX100 / 100), static_cast<long>(k.gearX100 % 100),
                                static_cast<long>(k.mmX100 / 100), static_cast<long>(k.mmX100 % 100), per / 10, per % 10);
    return n > 0 && static_cast<size_t>(n) < cap;
}

FocusRequest parseFocusPost(const char *body, size_t n)
{
    const FocusRequest bad{FocusOp::Bad, 0};
    long move = 0, to = 0, bl = 0, turn = 0;
    double gear = 0, mm = 0;
    bool stop = false, zero = false;
    bool hasMove, hasTo, hasStop, hasZero, hasBl, hasTurn, hasGear, hasMm;
    if (!jsonFlatInt(body, n, "move", move, hasMove) || !jsonFlatInt(body, n, "to", to, hasTo) ||
        !jsonFlatBool(body, n, "stop", stop, hasStop) || !jsonFlatBool(body, n, "zero", zero, hasZero) ||
        !jsonFlatInt(body, n, "backlash", bl, hasBl) || !jsonFlatInt(body, n, "turnSteps", turn, hasTurn) ||
        !jsonFlatDecimal(body, n, "gear", gear, hasGear) || !jsonFlatDecimal(body, n, "mmTurn", mm, hasMm))
        return bad;
    if (hasTurn || hasGear || hasMm)  // the mm settings, any of the three, nothing else
    {
        FocusRequest r{FocusOp::Scale, 0};
        const long g = static_cast<long>(gear * 100 + 0.5), m = static_cast<long>(mm * 100 + 0.5);
        if (hasMove || hasTo || hasStop || hasZero || hasBl || (hasTurn && (turn < 1 || turn > 100000)) ||
            (hasGear && (g < 1 || g > 100000)) || (hasMm && (m < 1 || m > 100000)))
            return bad;
        r.turnSteps = hasTurn ? static_cast<int32_t>(turn) : -1;
        r.gearX100  = hasGear ? static_cast<int32_t>(g) : -1;
        r.mmX100    = hasMm ? static_cast<int32_t>(m) : -1;
        return r;
    }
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
        case FocusOp::Scale:
        {
            FocusScale s = f.state().scale;
            if (r.turnSteps > 0)
                s.turnSteps = r.turnSteps;
            if (r.gearX100 > 0)
                s.gearX100 = r.gearX100;
            if (r.mmX100 > 0)
                s.mmX100 = r.mmX100;
            f.setScale(s);
            break;
        }
        case FocusOp::Bad:
            break;
    }
}
}  // namespace bridge
