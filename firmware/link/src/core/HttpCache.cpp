#include "core/HttpCache.hpp"

#include <cstring>

namespace bridge
{
bool etagMatches(const char *h, const char *etag)
{
    if (!h || !etag || !*etag)
        return false;
    const size_t n = std::strlen(etag);
    const char *p  = h;
    while (*p)
    {
        while (*p == ' ' || *p == '\t' || *p == ',')
            ++p;
        if (!*p)
            break;
        const char *e = p;
        while (*e && *e != ',')
            ++e;
        const char *end = e;  // trim trailing blanks
        while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
            --end;
        const char *tag = p;
        if (end - tag >= 2 && tag[0] == 'W' && tag[1] == '/')
            tag += 2;
        const size_t len = static_cast<size_t>(end - tag);
        if ((len == 1 && *tag == '*') || (len == n && std::strncmp(tag, etag, n) == 0))
            return true;
        p = e;
    }
    return false;
}
}  // namespace bridge
