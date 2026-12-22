#include "MeadeLcdGate.hpp"
#include "MeadeParserHelpers.hpp"

#include <string.h>

namespace oat
{
namespace core
{
namespace meade
{
// Mirrors the family dispatchers' matching (MeadeParserMovement, Home, Focus, Ui, Extra); test_lcd_gate.cpp runs both.
LcdGate lcdGate(char family, const char *p)
{
    switch (family)
    {
        case 'Q':  // :Q# (stop all) ends the LCD move's priority; the other :Q forms only pass (a STOP always acts)
            return p[0] == '\0' ? LcdGate::Stop : LcdGate::Pass;
        case 'X':
            // A manual RA/DEC speed starts a run; speed 0 (read as the handler reads it) is its STOP and passes, as :XSM does.
            if (p[0] == 'S' && (p[1] == 'X' || p[1] == 'Y'))
                return parseDecimal(p + 2) != 0.0f ? LcdGate::Silent : LcdGate::Pass;
            if (p[0] == 'S' && p[1] == 'M' && p[2] == '1')  // arming a manual run would stop the LCD's move: a start, not a STOP
                return LcdGate::Silent;
            return (p[0] == 'C' && (p[1] == 'M' || p[1] == 'R')) || (p[0] == 'K' && p[1] == 'S') ? LcdGate::ZeroHash : LcdGate::Pass;
        case 'h':
            return (p[0] == 'F' || p[0] == 'P') && p[1] == '\0' ? LcdGate::Silent : LcdGate::Pass;
        case 'F':
            if (p[0] >= '1' && p[0] <= '4')  // a speed digit; alone it is the whole command
                ++p;
            return p[0] == '+' || p[0] == '-' || p[0] == 'M' ? LcdGate::Silent : LcdGate::Pass;
        case 'M':
            if (p[0] == 'S')
            {
                if (p[1] == '\0')
                    return LcdGate::Goto;
                ++p;  // the parser skips an 'S' that is not :MS and goes on
            }
            switch (p[0])
            {
                case 'A':
                    return p[1] == 'A' ? LcdGate::Zero : (p[1] == 'Z' || p[1] == 'L') ? LcdGate::Silent : LcdGate::Pass;
                case 'H':
                    return p[1] == 'R' || p[1] == 'D' ? LcdGate::Zero : LcdGate::Pass;
                case 'T':
                    return p[1] == '1' ? LcdGate::Zero : LcdGate::Pass;
                case 'X':
                    return p[1] != '\0' && strchr("rdzlf", p[1]) ? LcdGate::Zero : LcdGate::Pass;
                case 'G':
                case 'g':
                case 'e':
                case 'w':
                case 'n':
                case 's':
                    return LcdGate::Silent;
                default:
                    return LcdGate::Pass;
            }
        default:
            return LcdGate::Pass;
    }
}

const char *lcdGateReply(LcdGate g)
{
    switch (g)
    {
        case LcdGate::Goto:
            return "1LCD in use#";
        case LcdGate::Zero:
            return "0";
        case LcdGate::ZeroHash:
            return "0#";
        case LcdGate::Silent:
            return "";
        default:
            return nullptr;
    }
}

const char *lcdGateRun(::core::LcdMoveLatch &latch, ::core::MountState st, uint32_t nowMs, const char *cmd)
{
    MeadeParseResult p;
    if (!latch.update(st, nowMs) || !parseMeadeCommand(cmd, p))
        return nullptr;
    const LcdGate g = lcdGate(p.family, p.payload.c_str());
    if (g == LcdGate::Stop)
        latch.stop();
    return lcdGateReply(g);
}

}  // namespace meade
}  // namespace core
}  // namespace oat
