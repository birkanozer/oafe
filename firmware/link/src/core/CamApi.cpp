#include "core/CamApi.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "core/JsonLite.hpp"
#include "core/OriginCheck.hpp"

namespace bridge
{
const CamFramesize kCamFramesize[kCamFramesizes] = {
    {"96X96", 96, 96},     {"QQVGA", 160, 120},  {"128X128", 128, 128}, {"QCIF", 176, 144},   {"HQVGA", 240, 176},
    {"240X240", 240, 240}, {"QVGA", 320, 240},   {"320X320", 320, 320}, {"CIF", 400, 296},    {"HVGA", 480, 320},
    {"VGA", 640, 480},     {"SVGA", 800, 600},   {"XGA", 1024, 768},    {"HD", 1280, 720},    {"SXGA", 1280, 1024},
    {"UXGA", 1600, 1200},  {"FHD", 1920, 1080},  {"P_HD", 720, 1280},   {"P_3MP", 864, 1536}, {"QXGA", 2048, 1536},
    {"QHD", 2560, 1440},   {"WQXGA", 2560, 1600}, {"P_FHD", 1080, 1920}, {"QSXGA", 2560, 1920}, {"5MP", 2592, 1944},
};

int camFramesizeIndex(const char *name)
{
    for (int i = 0; name && i < kCamFramesizes; ++i)
        if (std::strcmp(kCamFramesize[i].name, name) == 0)
            return i;
    return -1;
}

namespace
{
const char *b(bool v)
{
    return v ? "true" : "false";
}

int clampSize(int i)
{
    return i < 0 ? 0 : i >= kCamFramesizes ? kCamFramesizes - 1 : i;
}

// Appends with snprintf; `n` stays past `cap` once something did not fit.
struct Out
{
    char *p;
    size_t cap;
    size_t n = 0;

    template <typename... A> void add(const char *fmt, A... a)
    {
        const int r = std::snprintf(n < cap ? p + n : nullptr, n < cap ? cap - n : 0, fmt, a...);
        n += r > 0 ? static_cast<size_t>(r) : cap;
    }
    bool ok() const
    {
        return n < cap;
    }
};
}  // namespace

bool camStatusJson(const CamStatus &s, uint16_t streamPort, char *out, size_t cap)
{
    if (out == nullptr || cap == 0)
        return false;
    Out o{out, cap};
    const char *state = s.state == CamState::Ready ? "ready" : s.state == CamState::Starting ? "starting" : "failed";
    o.add("{\"ok\":%s,\"state\":\"%s\"", b(s.state == CamState::Ready), state);
    if (s.state == CamState::Failed && s.error)
        o.add(",\"error\":\"%s\"", s.error);
    if (s.state == CamState::Ready)
    {
        const CamFramesize &f = kCamFramesize[clampSize(s.framesize)];
        const int max         = clampSize(s.maxFramesize);
        o.add(",\"sensor\":\"%s\",\"framesize\":\"%s\",\"width\":%u,\"height\":%u,\"maxFramesize\":\"%s\",\"sizes\":[",
              s.sensor ? s.sensor : "", f.name, static_cast<unsigned>(f.width), static_cast<unsigned>(f.height),
              kCamFramesize[max].name);
        for (int i = 0; i <= max; ++i)
            o.add(i ? ",\"%s\"" : "\"%s\"", kCamFramesize[i].name);
        o.add("],\"quality\":%d,\"aec\":%s,\"exposure\":%d,\"exposureMax\":%d,\"agc\":%s,\"gain\":%d,\"gainMax\":%d,"
              "\"vflip\":%s,\"hmirror\":%s",
              s.quality, b(s.aec), s.exposure, s.exposureMax, b(s.agc), s.gain, s.gainMax, b(s.vflip), b(s.hmirror));
    }
    o.add(",\"streamPort\":%u", static_cast<unsigned>(streamPort));
    if (s.state == CamState::Ready)
        o.add(",\"viewer\":%s,\"fps\":%u", b(s.viewer), static_cast<unsigned>(s.fps));
    o.add(",\"ntc\":{\"on\":%s,\"b\":%ld,\"r25\":%ld,\"rf\":%ld,\"c\":", b(s.ntcOn), std::lround(s.ntc.b),
          std::lround(s.ntc.r25), std::lround(s.ntc.rFixed));
    if (s.ntcOn && s.ntcHave)
        o.add("%.1f}", static_cast<double>(s.ntcC));
    else
        o.add("%s", "null}");
    o.add("%s", "}");
    return o.ok();
}

bool camTouchesCamera(const CamSettings &c)
{
    return c.init || c.hasFramesize || c.hasQuality || c.hasAec || c.hasExposure || c.hasAgc || c.hasGain || c.hasVflip ||
           c.hasHmirror;
}

void camMerge(CamSettings &into, const CamSettings &from)
{
    into.init = into.init || from.init;
#define OAFE_MERGE(has, field)       \
    if (from.has)                   \
    {                               \
        into.has   = true;          \
        into.field = from.field;    \
    }
    OAFE_MERGE(hasFramesize, framesize)
    OAFE_MERGE(hasQuality, quality)
    OAFE_MERGE(hasAec, aec)
    OAFE_MERGE(hasExposure, exposure)
    OAFE_MERGE(hasAgc, agc)
    OAFE_MERGE(hasGain, gain)
    OAFE_MERGE(hasVflip, vflip)
    OAFE_MERGE(hasHmirror, hmirror)
#undef OAFE_MERGE
}

// The "ntc" object of a POST: `sub` is its text, and `flat` the body with that object replaced by 0, which the flat
// parser skips. False: bad. Any other spelling of the key stays a nested object and the flat parser refuses the body.
static bool splitNtc(const char *body, size_t n, char *flat, size_t cap, size_t &flatN, std::string_view &sub)
{
    const std::string_view v(body, n);
    const size_t at = v.find("\"ntc\"");
    if (at == std::string_view::npos)
        return true;
    size_t open = at + 5;
    auto skip   = [&](char c) {  // spaces, then c
        while (open < n && body[open] == ' ')
            ++open;
        return open < n && body[open] == c && ++open;
    };
    if (!skip(':') || !skip('{'))
        return true;  // "ntc" as a string value, or a non-object: the flat parser judges it
    --open;           // the '{'
    const size_t close = v.find('}', open);
    if (close == std::string_view::npos || n >= cap)
        return false;
    sub = v.substr(open, close - open + 1);
    std::memcpy(flat, body, open);
    flat[open] = '0';
    std::memcpy(flat + open + 1, body + close + 1, n - close - 1);
    flatN = open + 1 + n - close - 1;
    return true;
}

CamPostVerdict camPostVerdict(const char *body, size_t n, const CamLimits &lim, CamSettings &out)
{
    out = CamSettings{};
    char flat[256];  // hw/Cam's kMaxBody
    size_t flatN = n;
    std::string_view sub;
    if (!splitNtc(body, n, flat, sizeof(flat), flatN, sub))
        return CamPostVerdict::BadRequest;
    const char *fb = sub.data() ? flat : body;
    n              = flatN;
    char size[12];
    long quality = 0, exposure = 0, gain = 0;
    bool init = false, hasInit = false;
    const bool parsed = jsonFlatString(fb, n, "framesize", size, sizeof(size), out.hasFramesize) &&
                        jsonFlatInt(fb, n, "quality", quality, out.hasQuality) &&
                        jsonFlatBool(fb, n, "aec", out.aec, out.hasAec) &&
                        jsonFlatInt(fb, n, "exposure", exposure, out.hasExposure) &&
                        jsonFlatBool(fb, n, "agc", out.agc, out.hasAgc) &&
                        jsonFlatInt(fb, n, "gain", gain, out.hasGain) &&
                        jsonFlatBool(fb, n, "vflip", out.vflip, out.hasVflip) &&
                        jsonFlatBool(fb, n, "hmirror", out.hmirror, out.hasHmirror) &&
                        jsonFlatBool(fb, n, "init", init, hasInit);
    if (!parsed)
        return CamPostVerdict::BadRequest;
    const int camSettings = out.hasFramesize + out.hasQuality + out.hasAec + out.hasExposure + out.hasAgc + out.hasGain +
                            out.hasVflip + out.hasHmirror;
    if (sub.data())
    {
        bool hasOn = false, hasB = false, hasR = false, hasF = false;
        long nb = 0, nr = 0, nf = 0;
        out.ntcOn = lim.ntcOn;
        out.ntc   = lim.ntc;
        if (!jsonFlatBool(sub.data(), sub.size(), "on", out.ntcOn, hasOn) ||
            !jsonFlatInt(sub.data(), sub.size(), "b", nb, hasB) || !jsonFlatInt(sub.data(), sub.size(), "r25", nr, hasR) ||
            !jsonFlatInt(sub.data(), sub.size(), "rf", nf, hasF))
            return CamPostVerdict::BadRequest;
        out.hasNtc = hasOn || hasB || hasR || hasF;
        if (hasB)
            out.ntc.b = static_cast<float>(nb);
        if (hasR)
            out.ntc.r25 = static_cast<float>(nr);
        if (hasF)
            out.ntc.rFixed = static_cast<float>(nf);
        if (out.hasNtc && !ntcCfgValid(out.ntc))
            return CamPostVerdict::BadRequest;
    }
    const int settings = camSettings + out.hasNtc;
    if (hasInit)
    {
        if (!init || settings)
            return CamPostVerdict::BadRequest;
        out.init = true;
        return CamPostVerdict::Apply;
    }
    if (settings == 0)
        return CamPostVerdict::BadRequest;
    if (camSettings && !lim.ready)
        return CamPostVerdict::NoCamera;
    if (out.hasFramesize)
    {
        out.framesize = camFramesizeIndex(size);
        if (out.framesize < 0 || out.framesize > lim.maxFramesize)
            return CamPostVerdict::BadRequest;
    }
    if ((out.hasQuality && (quality < kCamQualityMin || quality > kCamQualityMax)) ||
        (out.hasExposure && (exposure < 0 || exposure > kCamExposureMax)) ||
        (out.hasGain && (gain < 0 || gain > lim.gainMax)))
        return CamPostVerdict::BadRequest;
    out.quality  = static_cast<int>(quality);
    out.exposure = static_cast<int>(exposure);
    out.gain     = static_cast<int>(gain);
    return CamPostVerdict::Apply;
}

namespace
{
bool startsWithNoCase(const char *p, const char *e, const char *prefix)
{
    for (; *prefix; ++p, ++prefix)
        if (p >= e || std::tolower(static_cast<unsigned char>(*p)) != *prefix)
            return false;
    return true;
}
}  // namespace

StreamRequest streamRequestVerdict(const char *req, size_t n, uint32_t staIp, uint32_t apIp, uint16_t port)
{
    if (req == nullptr)
        return StreamRequest::Incomplete;
    const char *e   = req + n;
    const char *end = nullptr;
    for (const char *p = req; p + 4 <= e; ++p)
        if (std::memcmp(p, "\r\n\r\n", 4) == 0)
        {
            end = p + 2;  // keeps the last header line's CRLF
            break;
        }
    if (end == nullptr)
        return StreamRequest::Incomplete;
    if (end - req < 4 || std::memcmp(req, "GET ", 4) != 0)
        return StreamRequest::BadRequest;
    const char *path = req + 4;
    const char *sp   = path;
    while (sp < end && *sp != ' ' && *sp != '\r')
        ++sp;
    static constexpr char kPath[] = "/stream";
    const size_t len              = static_cast<size_t>(sp - path);
    const size_t want             = sizeof(kPath) - 1;
    if (len < want || std::memcmp(path, kPath, want) != 0 || (len > want && path[want] != '?'))
        return StreamRequest::NotFound;

    // The first Host header, if any.
    const char *line = static_cast<const char *>(std::memchr(path, '\n', static_cast<size_t>(end - path)));
    while (line && ++line < end)
    {
        const char *eol = static_cast<const char *>(std::memchr(line, '\n', static_cast<size_t>(end - line)));
        if (eol == nullptr)
            break;
        if (startsWithNoCase(line, eol, "host:"))
        {
            const char *v = line + 5;
            const char *w = eol;  // trims the CR and surrounding blanks
            while (v < w && (*v == ' ' || *v == '\t'))
                ++v;
            while (w > v && (w[-1] == '\r' || w[-1] == ' ' || w[-1] == '\t'))
                --w;
            char host[96];
            const size_t hl = static_cast<size_t>(w - v);
            if (hl >= sizeof(host))
                return StreamRequest::Forbidden;
            std::memcpy(host, v, hl);
            host[hl] = '\0';
            return hostAllowed(host, staIp, apIp, port) ? StreamRequest::Ok : StreamRequest::Forbidden;
        }
        line = eol;
    }
    return hostAllowed(nullptr, staIp, apIp, port) ? StreamRequest::Ok : StreamRequest::Forbidden;
}
}  // namespace bridge
