/**
 * @file MeadeParserNetwork.cpp
 * @brief `:XN...` network leaves: the ESP32 bridge reports its WiFi state, the Robin shows it on the LCD.
 *
 * The bridge is a trust boundary: every value is checked strictly (digits, ranges, separators, nothing
 * after the last field) before a handler is called. A malformed M or I command replies `0`, a malformed F or C `#`, a
 * malformed S `0#`.
 */

#include "MeadeParser.hpp"
#include "MeadeParserHelpers.hpp"

namespace oat
{
namespace core
{
namespace meade
{

void handleMeadeExtraNet(MeadeResponse &r, const char *leaf, IMeadeExtraHandlers &h)
{
    if (leaf == nullptr || leaf[0] == '\0')
    {
        return;
    }
    const char *p = leaf + 1;
    switch (leaf[0])
    {
        case 'M':  // <mode>,<clients>,<rssi>
        {
            unsigned mode = 0, clients = 0, rssi = 0;

            bool ok = readUnsigned(p, 1, 3, mode) && expect(p, ',') && readUnsigned(p, 1, 9, clients) && expect(p, ',');
            if (ok)
            {
                const bool negative = expect(p, '-');
                ok                  = readUnsigned(p, 3, 127, rssi) && *p == '\0' && (negative || rssi == 0);  // "-0" is 0
            }
            if (ok)
            {
                h.onNetStatus(static_cast<uint8_t>(mode), static_cast<uint8_t>(clients), static_cast<int8_t>(-static_cast<int>(rssi)));
            }
            fillSetSuccessResponse(r, ok);
            return;
        }
        case 'I':  // a.b.c.d
        {
            uint8_t ip[4];
            bool ok = true;
            for (int i = 0; i < 4 && ok; ++i)
            {
                unsigned v = 0;
                ok         = readUnsigned(p, 3, 255, v) && (i == 3 ? *p == '\0' : expect(p, '.'));
                ip[i]      = static_cast<uint8_t>(v);
            }
            if (ok)
            {
                h.onNetIp(ip);
            }
            fillSetSuccessResponse(r, ok);
            return;
        }
        case 'N':  // SSID: the first 20 bytes, bytes outside 0x20..0x7E become '?'. f_serial already drops bytes < 0x20 and treats 0x06 as ACK, and '#' ends the command, so the bridge must replace those itself
        {
            char ssid[21];
            int n = 0;
            for (; p[n] != '\0' && n < 20; ++n)
            {
                const unsigned char c = static_cast<unsigned char>(p[n]);
                ssid[n]               = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?';
            }
            ssid[n] = '\0';
            h.onNetName(ssid);
            fillSetSuccessResponse(r, true);
            return;
        }
        case 'F':  // <pos>,<moving>: the bridge's focus motor; the reply carries the LCD's focus orders
        {
            const bool negative = expect(p, '-');
            unsigned pos = 0, moving = 0;
            const bool ok = readUnsigned(p, 8, 99999999, pos) && expect(p, ',') && readUnsigned(p, 1, 1, moving) && *p == '\0';
            char orders[12] = "";
            if (ok)
            {
                h.onNetFocus(negative ? -static_cast<long>(pos) : static_cast<long>(pos), moving == 1, orders, sizeof orders);
            }
            fillFramedTextResponse(r, orders);  // "#" alone when malformed: nothing taken
            return;
        }
        case 'S':  // <tag 3 digits><count>[<index><joined><ssid>]: one of the Link's saved networks (count 0: none)
        {
            const auto digit = [](char c) { return c >= '0' && c <= '9'; };
            bool ok = digit(p[0]) && digit(p[1]) && digit(p[2]) && digit(p[3]);
            const unsigned tag = ok ? static_cast<unsigned>((p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0')) : 0;
            const unsigned count = ok ? static_cast<unsigned>(p[3] - '0') : 0;
            char ssid[21] = "";
            unsigned index = 0;
            bool joined = false;
            if (ok && count == 0)
                ok = p[4] == '\0';
            else if (ok)
            {
                // as :XNN: the first 20 bytes, bytes outside 0x20..0x7E become '?'; an empty name is malformed
                ok = digit(p[4]) && static_cast<unsigned>(p[4] - '0') < count && (p[5] == '0' || p[5] == '1') && p[6] != '\0';
                index = ok ? static_cast<unsigned>(p[4] - '0') : 0;
                joined = ok && p[5] == '1';
                for (int k = 0; ok && p[6 + k] != '\0' && k < 20; ++k)
                {
                    const unsigned char c = static_cast<unsigned char>(p[6 + k]);
                    ssid[k] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?';
                    ssid[k + 1] = '\0';
                }
            }
            if (ok)
                h.onNetSaved(tag, count, index, joined, ssid);
            fillIntResponse(r, ok ? 1 : 0);
            return;
        }
        case 'C':  // <channel>: the Link's update channel; the reply carries the LCD's network orders
        {
            const bool ok = (p[0] == '0' || p[0] == '1') && p[1] == '\0';
            char orders[12] = "";
            if (ok)
                h.onNetChannel(static_cast<uint8_t>(p[0] - '0'), orders, sizeof orders);
            fillFramedTextResponse(r, orders);  // "#" alone when malformed: nothing taken
            return;
        }
        case 'G':
            if (leaf[1] == '\0')
            {
                fillIntResponse(r, h.onNetOwnWifi());
            }
            return;
        case 'V':  // the firmware's version, board, official/custom and loader
            if (leaf[1] == '\0')
            {
                fillFramedTextResponse(r, h.onNetFirmware());
            }
            return;
        case 'Z':  // the bridge zeroed its focus for a client: the Focus home is set (v0.20); Z0: the bridge restarted, unset
            if (leaf[1] == '\0')
            {
                h.onNetFocusZero();
                fillIntResponse(r, 1);
            }
            else if (leaf[1] == '0' && leaf[2] == '\0')
            {
                h.onNetFocusUnzero();
                fillIntResponse(r, 1);
            }
            return;
        case 'P':  // <half steps per mm * 10>: the bridge's focus scale for the LCD's Focus sizes (v0.20)
        {
            unsigned v    = 0;
            const bool ok = readUnsigned(p, 7, 9999999, v) && v > 0 && *p == '\0';
            if (ok)
            {
                h.onNetFocusScale(static_cast<long>(v));
            }
            fillIntResponse(r, ok ? 1 : 0);
            return;
        }
        case 'B':  // restart into the loader: "1#" accepted (reset after the reply), "0#" refused
            if (leaf[1] == '\0')
            {
                fillIntResponse(r, h.onNetLoader() ? 1 : 0);
            }
            return;
        default:
            return;
    }
}

}  // namespace meade
}  // namespace core
}  // namespace oat
