/**
 * @file MeadeParserUi.cpp
 * @brief `:XU...` / `:XC...` / `:XH...` leaves: the LCD's UI state and settings table for the phone page, set home
 * from a plate solve, and set home per axis.
 *
 * Wire formats: docs/lx200-extensions.md. Every reply ends with `#`, so the bridge's arbiter ends it on
 * the terminator; numbers are checked strictly (digits, ranges, nothing after the last field).
 */

#include "MeadeParser.hpp"
#include "MeadeParserHelpers.hpp"

namespace oat
{
namespace core
{
namespace meade
{

namespace
{

// 1..maxDigits decimal digits at p, an optional '-' first when allowMinus; p moves past them.
bool readInt(const char *&p, int maxDigits, bool allowMinus, int &out)
{
    const bool negative = allowMinus && *p == '-';
    if (negative)
    {
        ++p;
    }
    int v = 0;
    int n = 0;
    while (*p >= '0' && *p <= '9')
    {
        if (++n > maxDigits)
        {
            return false;
        }
        v = v * 10 + (*p - '0');
        ++p;
    }
    if (n == 0)
    {
        return false;
    }
    out = negative ? -v : v;
    return true;
}

// The whole of p is one id 0..255.
bool readId(const char *p, uint8_t &id)
{
    int v = 0;
    if (!readInt(p, 3, false, v) || *p != '\0' || v > 255)
    {
        return false;
    }
    id = static_cast<uint8_t>(v);
    return true;
}

}  // namespace

void handleMeadeExtraUi(MeadeResponse &r, const char *suffix, IMeadeUiHandlers &h)
{
    if (suffix == nullptr)
    {
        return;
    }
    uint8_t id = 0;
    if (isExact(suffix, "U"))
    {
        fillFramedTextResponse(r, h.onUiState());
        return;
    }
    if (isExact(suffix, "CN"))
    {
        fillIntResponse(r, h.onSettingCount());
        return;
    }
    if (startsWith(suffix, "CL"))
    {
        fillFramedTextResponse(r, readId(suffix + 2, id) ? h.onSettingRow(id) : "");
        return;
    }
    if (startsWith(suffix, "CG"))
    {
        int value = 0;
        if (readId(suffix + 2, id) && h.onSettingGet(id, value))
        {
            fillIntResponse(r, value);
        }
        else
        {
            fillFramedTextResponse(r, "");
        }
        return;
    }
    if (startsWith(suffix, "CS"))  // <id>,<value>
    {
        const char *p = suffix + 2;
        int idv = 0, value = 0;
        bool ok = readInt(p, 3, false, idv) && idv <= 255 && *p == ',';
        if (ok)
        {
            ++p;
            ok = readInt(p, 4, true, value) && *p == '\0';
        }
        fillBooleanResponse(r, ok && h.onSettingSet(static_cast<uint8_t>(idv), value));
        return;
    }
    if (startsWith(suffix, "CA"))
    {
        fillFramedTextResponse(r, readId(suffix + 2, id) ? h.onAdjustSteps(id) : "");
        return;
    }
    if (startsWith(suffix, "CD"))
    {
        fillFramedTextResponse(r, readId(suffix + 2, id) ? h.onDriverResult(id) : "");
        return;
    }
    if (startsWith(suffix, "CI"))
    {
        fillFramedTextResponse(r, readId(suffix + 2, id) ? h.onAngleList(id) : "");
        return;
    }
    if (startsWith(suffix, "CR"))  // <axis id 0..4><+|-><rate 0..3>
    {
        const char *p = suffix + 2;
        const bool ok = p[0] >= '0' && p[0] <= '4' && (p[1] == '+' || p[1] == '-') && p[2] >= '0' && p[2] <= '3' && p[3] == '\0';
        fillBooleanResponse(r, ok && h.onHoldRun(static_cast<uint8_t>(p[0] - '0'), p[1] == '+' ? 1 : -1, static_cast<uint8_t>(p[2] - '0')));
        return;
    }
    if (startsWith(suffix, "CM"))  // <axis id 0..4>,<size: arc-seconds or um, 1..6 digits, signed, not 0>,<rate 0..3>
    {
        const char *p = suffix + 2;
        int axis = 0, size = 0, rate = 0;
        bool ok = readInt(p, 1, false, axis) && axis <= 4 && *p == ',';
        if (ok)
        {
            ++p;
            ok = readInt(p, 6, true, size) && size != 0 && *p == ',';
        }
        if (ok)
        {
            ++p;
            ok = readInt(p, 1, false, rate) && rate <= 3 && *p == '\0';
        }
        fillBooleanResponse(r, ok && h.onMoveAngle(static_cast<uint8_t>(axis), size, static_cast<uint8_t>(rate)));
        return;
    }
    if (startsWith(suffix, "HC") || startsWith(suffix, "HS"))  // <raSec 0..86399>,<decArcSec -324000..324000>
    {
        const char *p = suffix + 2;
        int ra = 0, dec = 0;
        bool ok = readInt(p, 5, false, ra) && ra <= 86399 && *p == ',';
        if (ok)
        {
            ++p;
            ok = readInt(p, 6, true, dec) && dec >= -324000 && dec <= 324000 && *p == '\0';
        }
        fillFramedTextResponse(r, ok ? h.onHomeFromSolve(suffix[1] == 'S', ra, dec) : "0,0,0");
        return;
    }
    if (startsWith(suffix, "HP"))  // <axis id 0..4> or A (every axis): "1#" done, "0#" refused or malformed
    {
        const char *p  = suffix + 2;
        const bool all = p[0] == 'A' && p[1] == '\0', one = p[0] >= '0' && p[0] <= '4' && p[1] == '\0';
        fillBooleanResponse(r, (all || one) && h.onSetHome(all ? -1 : p[0] - '0'));
        return;
    }
    fillFramedTextResponse(r, "");  // an unknown :XU/:XC leaf still ends with '#'
}

}  // namespace meade
}  // namespace core
}  // namespace oat
