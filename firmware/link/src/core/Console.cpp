#include "core/Console.hpp"

#include <cstdlib>
#include <cstring>

namespace bridge::console
{
namespace
{
constexpr size_t kMaxWords = 6;

struct Words
{
    char text[LineReader::kMaxLine + 1];
    const char *w[kMaxWords];
    size_t n = 0;
    bool tooMany = false;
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
        if (w.n == 1)
        {
            c.kind = Kind::Wifi;
            return c;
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
        // "wifi join <name>": a name with spaces is the rest of the line after "join"
        if (w.n >= 3 && is(w.w[1], "join"))
        {
            const char *rest = line + (w.w[2] - w.text);
            size_t len       = n - static_cast<size_t>(w.w[2] - w.text);
            while (len > 0 && (rest[len - 1] == ' ' || rest[len - 1] == '\t'))
                --len;
            if (len == 0 || len >= sizeof(c.arg))
                return bad(Kind::WifiJoin);
            std::memcpy(c.arg, rest, len);
            c.arg[len] = '\0';
            c.kind     = Kind::WifiJoin;
            return c;
        }
        return bad(Kind::Wifi);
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
        case Kind::Wifi: return "wifi | wifi join <saved network name>";
        case Kind::WifiJoin: return "wifi join <saved network name>";
        case Kind::TxPower: return "wifi txpower [2..20]";
        case Kind::CamOff:
        case Kind::CamOn: return "cam off | cam on";
        case Kind::Reboot: return "reboot [--yes]";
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
           "  wifi                         saved networks and the link (no passwords)\n"
           "  wifi join <name>             join a saved network now\n"
           "  wifi txpower [2..20]         show or set the radio's transmit power in dBm (network diagnosis)\n"
           "  cam off | cam on             stop the camera completely / start it again (network diagnosis)\n"
           "  reboot [--yes]               restart the Link\n"
           "Without --yes an install or reboot only says what it would do. The same gates as the phone page apply:\n"
           "nothing installs while the mount moves or tracks, or a session, solve, guiding or autofocus runs.\n";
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
