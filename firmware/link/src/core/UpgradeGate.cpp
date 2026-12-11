#include "core/UpgradeGate.hpp"

#include <cstring>

#include "core/Prime.hpp"

namespace bridge
{
namespace
{
bool isTokenChar(char c)  // RFC 9110 tchar
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c != '\0' && std::strchr("!#$%&'*+-.^_`|~", c));
}

bool startsWithNoCase(const char *s, size_t len, const char *word)
{
    const size_t n = std::strlen(word);
    if (len < n)
        return false;
    for (size_t i = 0; i < n; ++i)
    {
        char c = s[i];
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        if (c != word[i])
            return false;
    }
    return true;
}
}  // namespace

void UpgradeGate::reset()
{
    *this = UpgradeGate{};
}

void UpgradeGate::feed(const char *p, size_t n)
{
    for (size_t i = 0; i < n && !done_; ++i)
    {
        const char b = p[i];
        if (cr_)
        {
            cr_ = false;
            endLine();  // a CR ends the line for the server's parser even without its LF
            if (b == '\n')
                continue;
            origin_ = Origin::Unreadable;  // bare CR: framing a browser never sends
            if (done_)
                return;
        }
        if (b == '\r')
            cr_ = true;
        else if (b == '\n')
            endLine();  // bare LF is accepted by the server's parser too
        else if (len_ < kLine - 1)
            line_[len_++] = b;
        else
            overflow_ = true;
    }
}

void UpgradeGate::endLine()
{
    const size_t len  = len_;
    const bool over   = overflow_;
    len_              = 0;
    overflow_         = false;
    if (first_)
    {
        first_ = false;
        ws_    = !over && len > 7 && std::memcmp(line_, "GET /ws", 7) == 0 && (line_[7] == ' ' || line_[7] == '?');
        if (ws_)
            prime::queryId(line_, len, id_);
        return;
    }
    if (len == 0 && !over)
    {
        done_ = true;
        return;
    }
    if (line_[0] == ' ' || line_[0] == '\t')  // obs-fold continuation of the previous header
    {
        if (lastOrigin_)
            origin_ = Origin::Unreadable;
        return;
    }
    lastOrigin_ = startsWithNoCase(line_, len, "origin") && (len == 6 || !isTokenChar(line_[6]));
    if (!lastOrigin_)
        return;
    if (over || len == 6 || line_[6] != ':' || origin_ != Origin::Absent)  // too long, "Origin :", or a second Origin
    {
        origin_ = Origin::Unreadable;
        return;
    }
    size_t a = 7;
    size_t e = len;
    while (a < e && (line_[a] == ' ' || line_[a] == '\t'))
        ++a;
    while (e > a && (line_[e - 1] == ' ' || line_[e - 1] == '\t'))
        --e;
    for (size_t i = a; i < e; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(line_[i]);
        if (c < 0x20 || c == 0x7F)  // a NUL or control byte would cut or bend the comparison
        {
            origin_ = Origin::Unreadable;
            return;
        }
    }
    std::memcpy(value_, line_ + a, e - a);
    value_[e - a] = '\0';
    origin_       = Origin::Present;
}
}  // namespace bridge
