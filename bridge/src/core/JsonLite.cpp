#include "core/JsonLite.hpp"

#include <cstdio>
#include <cstring>

namespace bridge
{
namespace
{
struct Cursor
{
    const char *p;
    const char *e;

    void ws()
    {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            ++p;
    }
    bool eat(char c)
    {
        ws();
        if (p < e && *p == c)
        {
            ++p;
            return true;
        }
        return false;
    }
};

int hex(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Parses a string at the cursor (opening quote included). With out == nullptr it only validates. Surrogate escapes
// (\uD800-\uDFFF) are refused: nothing the API takes needs characters outside the BMP.
bool readString(Cursor &c, char *out, size_t cap)
{
    if (!c.eat('"'))
        return false;
    size_t n = 0;
    auto put = [&](char ch) {
        if (out == nullptr)
            return true;
        if (n + 1 >= cap)
            return false;
        out[n++] = ch;
        return true;
    };
    while (c.p < c.e)
    {
        const unsigned char b = static_cast<unsigned char>(*c.p++);
        if (b == '"')
        {
            if (out)
                out[n] = '\0';
            return true;
        }
        if (b < 0x20)
            return false;  // raw control bytes are not allowed in JSON strings
        if (b != '\\')
        {
            if (!put(static_cast<char>(b)))
                return false;
            continue;
        }
        if (c.p >= c.e)
            return false;
        static const char kEsc[]   = "\"\\/bfnrt";
        static const char kPlain[] = "\"\\/\b\f\n\r\t";
        const char esc             = *c.p++;
        const char *simple         = esc != '\0' ? std::strchr(kEsc, esc) : nullptr;
        if (simple)
        {
            if (!put(kPlain[simple - kEsc]))
                return false;
            continue;
        }
        if (esc != 'u' || c.e - c.p < 4)
            return false;
        unsigned cp = 0;
        for (int i = 0; i < 4; ++i)
        {
            const int h = hex(*c.p++);
            if (h < 0)
                return false;
            cp = cp << 4 | static_cast<unsigned>(h);
        }
        if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        bool ok;
        if (cp < 0x80)
            ok = put(static_cast<char>(cp));
        else if (cp < 0x800)
            ok = put(static_cast<char>(0xC0 | (cp >> 6))) &&put(static_cast<char>(0x80 | (cp & 0x3F)));
        else
            ok = put(static_cast<char>(0xE0 | (cp >> 12))) &&put(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))) &&
                 put(static_cast<char>(0x80 | (cp & 0x3F)));
        if (!ok)
            return false;
    }
    return false;  // no closing quote
}

// A number, true, false or null: checked loosely (its characters), since its value is never used.
bool skipScalar(Cursor &c)
{
    c.ws();
    const char *start = c.p;
    while (c.p < c.e && *c.p != '\0' && std::strchr("0123456789+-.eEtruefalsn", *c.p))
        ++c.p;
    const size_t len = static_cast<size_t>(c.p - start);
    if (len == 0)
        return false;
    if ((start[0] >= 'a' && start[0] <= 'z'))
        return (len == 4 && (std::memcmp(start, "true", 4) == 0 || std::memcmp(start, "null", 4) == 0)) ||
               (len == 5 && std::memcmp(start, "false", 5) == 0);
    return true;
}
}  // namespace

bool jsonFlatString(const char *json, size_t n, const char *key, char *out, size_t cap, bool &found)
{
    found = false;
    if (json == nullptr || key == nullptr || out == nullptr || cap == 0)
        return false;
    Cursor c{json, json + n};
    if (!c.eat('{'))
        return false;
    if (!c.eat('}'))
    {
        for (;;)
        {
            char name[32];
            bool fits = true;
            {
                Cursor probe = c;  // a key longer than `name` cannot be `key`: validate it, then skip it
                if (!readString(probe, name, sizeof(name)))
                {
                    fits = false;
                    if (!readString(c, nullptr, 0))
                        return false;
                }
                else
                    c = probe;
            }
            if (!c.eat(':'))
                return false;
            c.ws();
            const bool mine = fits && std::strcmp(name, key) == 0;
            if (mine && found)
                return false;  // duplicate key: which one counts is ambiguous
            if (c.p < c.e && *c.p == '"')
            {
                if (!readString(c, mine ? out : nullptr, cap))
                    return false;
                found = found || mine;
            }
            else if (mine || !skipScalar(c))
                return false;  // the key's value must be a string; objects and arrays are not taken anywhere
            if (c.eat('}'))
                break;
            if (!c.eat(','))
                return false;
        }
    }
    c.ws();
    return c.p == c.e;
}

bool jsonEscape(const char *in, char *out, size_t cap)
{
    if (in == nullptr || out == nullptr || cap == 0)
        return false;
    size_t n = 0;
    for (; *in; ++in)
    {
        const unsigned char b = static_cast<unsigned char>(*in);
        char tmp[8];
        size_t len = 1;
        if (b == '"' || b == '\\')
        {
            tmp[0] = '\\';
            tmp[1] = static_cast<char>(b);
            len    = 2;
        }
        else if (b < 0x20)
            len = static_cast<size_t>(std::snprintf(tmp, sizeof(tmp), "\\u%04x", b));
        else
            tmp[0] = static_cast<char>(b);
        if (n + len >= cap)
            return false;
        std::memcpy(out + n, tmp, len);
        n += len;
    }
    out[n] = '\0';
    return true;
}

namespace
{
// Walks a flat object like jsonFlatString, but copies the raw scalar token (number, true, false, null) of `key`; a
// string value there is refused.
bool flatScalar(const char *json, size_t n, const char *key, char *out, size_t cap, bool &found)
{
    found = false;
    if (json == nullptr || key == nullptr)
        return false;
    Cursor c{json, json + n};
    if (!c.eat('{'))
        return false;
    if (!c.eat('}'))
    {
        for (;;)
        {
            char name[32];
            bool fits    = true;
            Cursor probe = c;  // a key longer than `name` cannot be `key`: validate it, then skip it
            if (!readString(probe, name, sizeof(name)))
            {
                fits = false;
                if (!readString(c, nullptr, 0))
                    return false;
            }
            else
                c = probe;
            if (!c.eat(':'))
                return false;
            c.ws();
            const bool mine = fits && std::strcmp(name, key) == 0;
            if (mine && found)
                return false;  // duplicate key
            if (c.p < c.e && *c.p == '"')
            {
                if (mine || !readString(c, nullptr, 0))
                    return false;
            }
            else
            {
                const char *start = c.p;
                if (!skipScalar(c))
                    return false;
                if (mine)
                {
                    const size_t len = static_cast<size_t>(c.p - start);
                    if (len >= cap)
                        return false;
                    std::memcpy(out, start, len);
                    out[len] = '\0';
                    found    = true;
                }
            }
            if (c.eat('}'))
                break;
            if (!c.eat(','))
                return false;
        }
    }
    c.ws();
    return c.p == c.e;
}
}  // namespace

bool jsonFlatInt(const char *json, size_t n, const char *key, long &out, bool &found)
{
    char tok[16];
    if (!flatScalar(json, n, key, tok, sizeof(tok), found))
        return false;
    if (!found)
        return true;
    const char *p       = tok + (tok[0] == '-');
    const size_t digits = std::strlen(p);
    if (digits == 0 || digits > 9 || std::strspn(p, "0123456789") != digits)
        return false;
    long v = 0;
    for (; *p; ++p)
        v = v * 10 + (*p - '0');
    out = tok[0] == '-' ? -v : v;
    return true;
}

bool jsonFlatDecimal(const char *json, size_t n, const char *key, double &out, bool &found)
{
    char tok[20];
    if (!flatScalar(json, n, key, tok, sizeof(tok), found))
        return false;
    if (!found)
        return true;
    const char *p     = tok + (tok[0] == '-');
    const size_t whole = std::strspn(p, "0123456789");
    if (whole == 0 || whole > 6)
        return false;
    double v = 0;
    for (size_t i = 0; i < whole; ++i)
        v = v * 10 + (p[i] - '0');
    p += whole;
    if (*p == '.')
    {
        ++p;
        const size_t frac = std::strspn(p, "0123456789");
        if (frac == 0 || frac > 6)
            return false;
        double scale = 1;
        for (size_t i = 0; i < frac; ++i)
        {
            scale /= 10;
            v += (p[i] - '0') * scale;
        }
        p += frac;
    }
    if (*p != '\0')
        return false;
    out = tok[0] == '-' ? -v : v;
    return true;
}

bool jsonFlatBool(const char *json, size_t n, const char *key, bool &out, bool &found)
{
    char tok[8];
    if (!flatScalar(json, n, key, tok, sizeof(tok), found))
        return false;
    if (!found)
        return true;
    if (std::strcmp(tok, "true") == 0)
        out = true;
    else if (std::strcmp(tok, "false") == 0)
        out = false;
    else
        return false;
    return true;
}
}  // namespace bridge
