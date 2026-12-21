#include "core/Console.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge::console
{
namespace
{
constexpr size_t kMaxWords = 6;
constexpr long kMaxPing    = 30;

struct Words
{
    char text[LineReader::kMaxLine + 1];
    const char *w[kMaxWords];
    size_t n = 0;
    bool tooMany = false;
    ~Words() { wipe(text, sizeof text); }  // the line may hold a password
};

void split(const char *line, size_t len, Words &out)
{
    if (len > LineReader::kMaxLine)
        len = LineReader::kMaxLine;
    std::memcpy(out.text, line, len);
    out.text[len] = '\0';
    char *p = out.text;
    while (*p)
    {
        while (*p == ' ' || *p == '\t')
            *p++ = '\0';
        if (!*p)
            break;
        if (out.n == kMaxWords)
        {
            out.tooMany = true;
            break;
        }
        out.w[out.n++] = p;
        while (*p && *p != ' ' && *p != '\t')
            ++p;
    }
}

bool is(const char *a, const char *b)
{
    return std::strcmp(a, b) == 0;
}

// Flags allowed for an update / reboot command; false on anything else.
bool flags(const Words &w, size_t from, Command &c, bool allowDown, bool allowCard)
{
    for (size_t i = from; i < w.n; ++i)
    {
        if (is(w.w[i], "--yes"))
            c.yes = true;
        else if (allowDown && is(w.w[i], "--downgrade"))
            c.downgrade = true;
        else if (allowCard && is(w.w[i], "--card"))
            c.card = true;
        else
            return false;
    }
    return true;
}

// The rest of the line after word `wi`, trailing blanks cut, as a name of 1..32 bytes (a name may hold spaces).
bool restName(const Words &w, size_t wi, const char *line, size_t n, Command &c)
{
    const char *rest = line + (w.w[wi] - w.text);
    size_t len       = n - static_cast<size_t>(w.w[wi] - w.text);
    while (len > 0 && (rest[len - 1] == ' ' || rest[len - 1] == '\t'))
        --len;
    if (len >= 2 && rest[0] == '"' && rest[len - 1] == '"')  // one pair of quotes, as `wifi add` takes them
    {
        ++rest;
        len -= 2;
    }
    if (len == 0 || len >= sizeof(c.arg))
        return false;
    std::memcpy(c.arg, rest, len);
    c.arg[len] = '\0';
    return true;
}

// The next argument of `wifi add`: "quoted" (spaces kept, no escapes: a name or password with a double quote cannot be
// typed here, use the page) or a bare word. False: an unterminated quote, text glued to a closing quote, or too long.
bool nextArg(const char *&p, const char *end, char *out, size_t cap)
{
    while (p < end && (*p == ' ' || *p == '\t'))
        ++p;
    if (p == end)
        return false;
    const char *a = p, *b;
    if (*p == '"')
    {
        ++a;
        b = a;
        while (b < end && *b != '"')
            ++b;
        if (b == end)
            return false;
        p = b + 1;
        if (p < end && *p != ' ' && *p != '\t')
            return false;
    }
    else
    {
        b = a;
        while (b < end && *b != ' ' && *b != '\t')
            ++b;
        p = b;
    }
    const size_t len = static_cast<size_t>(b - a);
    if (len >= cap)
        return false;
    std::memcpy(out, a, len);
    out[len] = '\0';
    return true;
}

Command bad(Kind k)
{
    Command c;
    c.kind  = Kind::BadArgs;
    c.about = k;
    return c;
}
}  // namespace

Command parse(const char *line, size_t n)
{
    Words w;
    split(line ? line : "", line ? n : 0, w);
    Command c;
    if (w.n == 0)
        return c;
    const char *cmd = w.w[0];
    if (w.n >= 2 && is(cmd, "wifi") && is(w.w[1], "add"))  // before the word limit: quoted names hold spaces
    {
        const char *p   = w.w[1] + 3 - w.text + line;
        const char *end = line + (n < LineReader::kMaxLine ? n : LineReader::kMaxLine);
        c.kind          = Kind::WifiAdd;
        if (!nextArg(p, end, c.arg, sizeof c.arg) || !c.arg[0] || !nextArg(p, end, c.arg2, sizeof c.arg2))
            return bad(Kind::WifiAdd);
        while (p < end && (*p == ' ' || *p == '\t'))
            ++p;
        return p == end ? c : bad(Kind::WifiAdd);
    }
    if (w.tooMany)
    {
        c.kind = Kind::Unknown;
        return c;
    }
    if (is(cmd, "help") || is(cmd, "?"))
    {
        if (w.n != 1)
            return bad(Kind::Help);
        c.kind = Kind::Help;
        return c;
    }
    if (is(cmd, "status") || is(cmd, "progress"))
    {
        const Kind k = is(cmd, "status") ? Kind::Status : Kind::Progress;
        if (w.n != 1)
            return bad(k);
        c.kind = k;
        return c;
    }
    if (is(cmd, "channel"))
    {
        if (w.n == 1)
        {
            c.kind = Kind::Channel;
            return c;
        }
        if (w.n == 2 && (is(w.w[1], "stable") || is(w.w[1], "beta")))
        {
            c.kind = Kind::Channel;
            std::strcpy(c.arg, w.w[1]);
            return c;
        }
        return bad(Kind::Channel);
    }
    if (is(cmd, "update"))
    {
        if (w.n >= 2 && is(w.w[1], "check"))
        {
            if (w.n != 2)
                return bad(Kind::UpdateCheck);
            c.kind = Kind::UpdateCheck;
            return c;
        }
        if (w.n >= 2 && (is(w.w[1], "link") || is(w.w[1], "bridge")))  // "bridge": the name up to v0.16
        {
            if (!flags(w, 2, c, true, false))
                return bad(Kind::UpdateBridge);
            c.kind = Kind::UpdateBridge;
            return c;
        }
        if (w.n >= 2 && (is(w.w[1], "drive") || is(w.w[1], "robin")))  // "robin": the name up to v0.16
        {
            if (!flags(w, 2, c, true, true))
                return bad(Kind::UpdateRobin);
            c.kind = Kind::UpdateRobin;
            return c;
        }
        if (w.n >= 2 && is(w.w[1], "all"))
        {
            if (!flags(w, 2, c, true, false))
                return bad(Kind::UpdateAll);
            c.kind = Kind::UpdateAll;
            return c;
        }
        return bad(Kind::UpdateCheck);
    }
    if (is(cmd, "log"))
    {
        c.n = 20;
        if (w.n == 2)
        {
            char *e  = nullptr;
            long v   = std::strtol(w.w[1], &e, 10);
            if (*e || v < 1)
                return bad(Kind::Log);
            c.n = static_cast<int>(v > static_cast<long>(kLogLines) ? static_cast<long>(kLogLines) : v);
        }
        else if (w.n != 1)
            return bad(Kind::Log);
        c.kind = Kind::Log;
        return c;
    }
    if (is(cmd, "wifi"))
    {
        if (w.n == 1 || (w.n == 2 && is(w.w[1], "list")))
        {
            c.kind = Kind::Wifi;
            return c;
        }
        if (w.n == 2 && is(w.w[1], "scan"))
        {
            c.kind = Kind::WifiScan;
            return c;
        }
        if (is(w.w[1], "own"))
        {
            static const char *const kOwn[] = {"auto", "on", "off"};  // the Drive's values 0, 1, 2
            c.kind = Kind::WifiOwn;
            c.n    = -1;
            for (int i = 0; i < 3 && w.n == 3; ++i)
                if (is(w.w[2], kOwn[i]))
                    c.n = i;
            return w.n == 2 || (w.n == 3 && c.n >= 0) ? c : bad(Kind::WifiOwn);
        }
        if (is(w.w[1], "txpower"))
        {
            if (w.n == 2)
            {
                c.kind = Kind::TxPower;
                return c;
            }
            char *e      = nullptr;
            const long v = w.n == 3 ? std::strtol(w.w[2], &e, 10) : 0;
            if (w.n != 3 || *e || v < 2 || v > 20)
                return bad(Kind::TxPower);
            c.n    = static_cast<int>(v);
            c.kind = Kind::TxPower;
            return c;
        }
        // "wifi join|forget|remove <name>": a name with spaces is the rest of the line
        if (w.n >= 3 && (is(w.w[1], "join") || is(w.w[1], "forget") || is(w.w[1], "remove")))
        {
            const bool join = is(w.w[1], "join");
            c.kind          = join ? Kind::WifiJoin : Kind::WifiForget;
            return restName(w, 2, line, n, c) ? c : bad(c.kind);
        }
        return bad(Kind::Wifi);
    }
    if (is(cmd, "ping"))  // ping [host] [count]; a lone number is the count
    {
        c.kind   = Kind::Ping;
        c.n      = 10;
        size_t i = 1;
        if (i < w.n && parseIp4(w.w[i], c.ip))  // a hostname is no IPv4 address: it falls to the count check below
        {
            c.hasIp = true;
            ++i;
        }
        if (i < w.n)
        {
            char *e      = nullptr;
            const long v = std::strtol(w.w[i], &e, 10);
            if (*e || v < 1 || v > kMaxPing || w.n != i + 1)
                return bad(Kind::Ping);
            c.n = static_cast<int>(v);
        }
        return c;
    }
    if (is(cmd, "cam"))
    {
        if (w.n == 2 && (is(w.w[1], "off") || is(w.w[1], "on")))
        {
            c.kind = is(w.w[1], "off") ? Kind::CamOff : Kind::CamOn;
            return c;
        }
        return bad(Kind::CamOff);
    }
    if (is(cmd, "prime"))
    {
        if (w.n == 1 || (w.n == 2 && is(w.w[1], "clear")))
        {
            c.kind = w.n == 1 ? Kind::Prime : Kind::PrimeClear;
            return c;
        }
        return bad(Kind::Prime);
    }
    if (is(cmd, "reboot"))
    {
        if (!flags(w, 1, c, false, false))
            return bad(Kind::Reboot);
        c.kind = Kind::Reboot;
        return c;
    }
    c.kind = Kind::Unknown;
    return c;
}

const char *usage(Kind k)
{
    switch (k)
    {
        case Kind::Help: return "help";
        case Kind::Status: return "status";
        case Kind::Channel: return "channel [stable|beta]";
        case Kind::UpdateCheck:
            return "update check | update all [--yes] [--downgrade] | update link [--yes] [--downgrade] | update drive [--yes] [--downgrade] [--card]";
        case Kind::UpdateBridge: return "update link [--yes] [--downgrade]";
        case Kind::UpdateRobin: return "update drive [--yes] [--downgrade] [--card]";
        case Kind::UpdateAll: return "update all [--yes] [--downgrade]";
        case Kind::Progress: return "progress";
        case Kind::Log: return "log [n]";
        case Kind::Wifi:
            return "wifi [list] | wifi scan | wifi join <name> | wifi add <name> <password> | wifi remove <name> | wifi own "
                   "[auto|on|off] | wifi txpower [2..20]";
        case Kind::WifiJoin: return "wifi join <saved network name>";
        case Kind::WifiScan: return "wifi scan";
        case Kind::WifiOwn: return "wifi own [auto|on|off]";
        case Kind::WifiAdd: return "wifi add <name> <password>  (\"quotes\" around a name or password with spaces; \"\" = open network)";
        case Kind::WifiForget: return "wifi remove <saved network name>  (or wifi forget)";
        case Kind::Ping: return "ping [IPv4 address] [count 1..30]";
        case Kind::TxPower: return "wifi txpower [2..20]";
        case Kind::CamOff:
        case Kind::CamOn: return "cam off | cam on";
        case Kind::Reboot: return "reboot [--yes]";
        case Kind::Prime:
        case Kind::PrimeClear: return "prime | prime clear";
        default: return "";
    }
}

const char *helpText()
{
    return "OAFE Link USB console. Commands:\n"
           "  help                         this list\n"
           "  status                       versions, channel, WiFi and network facts, WebSocket clients, mount, memory\n"
           "  channel [stable|beta]        show or set the update channel\n"
           "  update check                 look up the channel's latest release (Link and Drive)\n"
           "  update all [--yes] [--downgrade]\n"
           "                               both from the channel's latest release: the Drive first, then the Link\n"
           "  update link [--yes] [--downgrade]\n"
           "                               install the channel's latest OAFE Link image from GitHub\n"
           "  update drive [--yes] [--downgrade] [--card]\n"
           "                               install the OAFE Drive image from GitHub (or the one on the card)\n"
           "  progress                     both update jobs: phase and percent\n"
           "  log [n]                      the last n log lines (default 20)\n"
           "  wifi [list]                  saved networks and the link (no passwords)\n"
           "  wifi scan                    the networks in range (a few seconds; not while the mount moves or a phone is\n"
           "                               on the Link's own WiFi)\n"
           "  wifi join <name>             join a saved network now (it goes first in the list)\n"
           "  wifi add <name> <password>   save a network (\"quotes\" for spaces; \"\" = open); the password is never shown\n"
           "  wifi remove <name>           remove a saved network (also: wifi forget)\n"
           "  wifi own [auto|on|off]       show or set Own WiFi (the Drive's setting, as on its LCD)\n"
           "  ping [IPv4] [count]          ICMP echo from the Link's station (default: the gateway, 10)\n"
           "  wifi txpower [2..20]         show or set the radio's transmit power in dBm (network diagnosis)\n"
           "  cam off | cam on             stop the camera completely / start it again (network diagnosis)\n"
           "  prime | prime clear          the controlling phone / forget it (the next phone to connect takes it)\n"
           "  reboot [--yes]               restart the Link\n"
           "Without --yes an install or reboot only says what it would do. The same gates as the phone page apply:\n"
           "nothing installs while the mount moves or tracks, or a session, solve, guiding or autofocus runs.\n";
}

void printable(const char *in, char *out, size_t cap)
{
    if (cap == 0)
        return;
    size_t o = 0;
    const auto put = [&](char c) {
        if (o + 1 < cap)
            out[o++] = c;
    };
    for (size_t i = 0; in && in[i];)
    {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        // A UTF-8 sequence is kept whole when it is valid and no C1 control (U+0080..U+009F, as C2 80..C2 9F);
        // every other byte below 0x20, 0x7F and 0x80..0xFF on its own becomes '?' (raw C1 bytes included).
        const size_t len = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 ? (c <= 0xEF ? 3 : 0) : c >= 0xC2 ? 2 : 0;
        bool ok = len > 0 && !(c == 0xC2 && static_cast<unsigned char>(in[i + 1]) < 0xA0);
        for (size_t k = 1; ok && k < len; ++k)
            ok = (static_cast<unsigned char>(in[i + k]) & 0xC0) == 0x80;
        if (ok && o + len < cap)
        {
            for (size_t k = 0; k < len; ++k)
                put(in[i + k]);
            i += len;
            continue;
        }
        if (ok)  // a sequence that no longer fits: stop rather than cut it
            break;
        put(c < 0x20 || c >= 0x7F ? '?' : static_cast<char>(c));
        ++i;
    }
    out[o] = '\0';
}

bool parseIp4(const char *s, uint8_t out[4])
{
    for (int i = 0; i < 4; ++i)
    {
        if (*s < '0' || *s > '9')
            return false;
        unsigned v = 0;
        int digits = 0;
        for (; *s >= '0' && *s <= '9'; ++s, ++digits)
            v = v * 10 + static_cast<unsigned>(*s - '0');
        if (digits > 3 || v > 255 || (i < 3 ? *s++ != '.' : *s != '\0'))
            return false;
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}

void PingStats::reply(uint32_t ms)
{
    ++sent;
    minMs = got == 0 || ms < minMs ? ms : minMs;
    maxMs = ms > maxMs ? ms : maxMs;
    sumMs += ms;
    ++got;
}

void PingStats::summary(char *out, size_t cap) const
{
    const unsigned loss = sent ? static_cast<unsigned>((sent - got) * 100 / sent) : 0;
    int n = std::snprintf(out, cap, "%u sent, %u received, %u%% loss", static_cast<unsigned>(sent), static_cast<unsigned>(got), loss);
    if (got && n > 0 && static_cast<size_t>(n) < cap)
        std::snprintf(out + n, cap - n, ", min/avg/max %u/%u/%u ms", static_cast<unsigned>(minMs),
                      static_cast<unsigned>(sumMs / got), static_cast<unsigned>(maxMs));
}

void wipe(void *p, size_t n)
{
    volatile unsigned char *v = static_cast<volatile unsigned char *>(p);
    while (n--)
        *v++ = 0;
}

void LineReader::scrub()
{
    wipe(buf_, sizeof buf_);
    len_ = 0;
}

bool LineReader::feed(char c)
{
    if (done_)  // the last line was handed out: start a new one
    {
        len_  = 0;
        done_ = false;
        buf_[0] = '\0';
    }
    const char prev = last_;
    last_           = c;
    if (c == '\r' || c == '\n')
    {
        if (c == '\n' && prev == '\r')
            return false;  // CRLF: the CR ended the line
        const bool ok = !tooLong_;
        if (tooLong_)
            overflowSeen_ = true;
        tooLong_ = false;
        buf_[ok ? len_ : 0] = '\0';
        if (!ok)
            len_ = 0;
        done_ = true;
        return ok;
    }
    if (c == '\b' || c == 0x7F)
    {
        if (len_ > 0 && !tooLong_)
            buf_[--len_] = '\0';
        return false;
    }
    if (static_cast<unsigned char>(c) < 0x20)
        return false;
    if (len_ >= kMaxLine)
    {
        tooLong_ = true;
        return false;
    }
    buf_[len_++] = c;
    buf_[len_]   = '\0';
    return false;
}

void LogRing::endLine()
{
    std::memcpy(lines_[head_], part_, partLen_);
    lines_[head_][partLen_] = '\0';
    head_                   = (head_ + 1) % kLogLines;
    if (count_ < kLogLines)
        ++count_;
    partLen_  = 0;
    part_[0]  = '\0';
}

void LogRing::add(const char *text, size_t n)
{
    for (size_t i = 0; text && i < n; ++i)
    {
        const char c = text[i];
        if (c == '\n')
            endLine();
        else if (c != '\r' && partLen_ < kLogWidth)
            part_[partLen_++] = c;
    }
}

const char *LogRing::at(size_t i) const
{
    if (i >= count_)
        return "";
    return lines_[(head_ + kLogLines - count_ + i) % kLogLines];
}
}  // namespace bridge::console
