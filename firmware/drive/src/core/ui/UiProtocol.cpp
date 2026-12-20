#include "core/ui/UiProtocol.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include "core/CalendarMath.hpp"

namespace core {

namespace {

// snprintf onto the end of out; false (and out cut back) once it no longer fits.
__attribute__((format(printf, 4, 5))) bool append(char *out, size_t n, size_t &len, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(out + len, n - len, fmt, ap);
    va_end(ap);
    if (w < 0 || static_cast<size_t>(w) >= n - len)
    {
        out[len] = '\0';
        return false;
    }
    len += static_cast<size_t>(w);
    return true;
}

bool axisFault(const MountSnapshot &m, uint8_t a)
{
    switch (a)
    {
        case 0:
            return m.faultCode == 1;
        case 1:
            return m.faultCode == 2;
        case 2:
            return m.azFault;
        case 3:
            return m.focusFault;
        default:
            return m.altFault;
    }
}

}  // namespace

bool axisFitted(const MountSnapshot &m, uint8_t a)
{
    return a < 2 || (a == 2 && m.hasAz) || (a == 3 && m.hasFocus) || (a == 4 && m.hasAlt);
}

bool homeReady(const MountSnapshot &m)
{
    for (uint8_t a = 0; a < 5; ++a)
        if (axisFitted(m, a) && !(m.homeSet & (1u << a)))
            return false;
    return true;
}

SetupLock setupLock(const MountSnapshot &m)
{
    if (!m.dateSet || !m.timeSet)
        return SetupLock::Clock;
    if (!m.siteSet)
        return SetupLock::Site;
    return homeReady(m) ? SetupLock::None : SetupLock::Home;
}

bool setHomeAllowed(const MountSnapshot &m, int axis)
{
    return m.state == MountState::Idle && (axis == -1 || (axis >= 0 && axis < 5 && axisFitted(m, static_cast<uint8_t>(axis))));
}

TargetCheck gotoTargetCheck(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg)
{
    const CalendarDate utc = localToUtcDate({m.year, m.month, m.day}, m.localSeconds, m.utcOffsetHours);
    const int32_t utcSec = ((m.localSeconds - m.utcOffsetHours * 3600) % 86400 + 86400) % 86400;
    return checkTarget(raSec / 3600.0f, decArcSec / 3600.0f, m.lstSeconds / 3600.0f, m.latArcSec / 3600.0f, static_cast<float>(minAltDeg),
                       utc.year, utc.month, utc.day, utcSec / 3600.0f);
}

GotoVerdict gotoVerdict(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg)
{
    if (m.faultCode != 0 || m.state == MountState::Fault)
        return GotoVerdict::Fault;
    switch (setupLock(m))
    {
        case SetupLock::Clock:
            return GotoVerdict::NoClock;
        case SetupLock::Site:
            return GotoVerdict::NoSite;
        case SetupLock::Home:
            return GotoVerdict::NoHome;
        default:
            break;
    }
    switch (gotoTargetCheck(m, raSec, decArcSec, minAltDeg))
    {
        case TargetCheck::Ok:
            return GotoVerdict::Ok;
        case TargetCheck::BelowHorizon:
            return GotoVerdict::BelowMinAlt;
        case TargetCheck::NearSun:
            return GotoVerdict::NearSun;
        default:
            return GotoVerdict::Invalid;
    }
}

size_t formatUiState(char *out, size_t n, const MountSnapshot &m, bool haveTarget, int32_t tgtRa, int32_t tgtDec, bool belowMinAlt)
{
    if (n == 0)
        return 0;
    char faults[6], fitted[6], home[6];
    for (uint8_t a = 0; a < 5; ++a)
    {
        faults[a] = axisFault(m, a) ? '1' : '0';
        fitted[a] = axisFitted(m, a) ? '1' : '0';
        home[a] = !axisFitted(m, a) ? '-' : (m.homeSet & (1u << a)) ? '1' : '0';
    }
    faults[5] = fitted[5] = home[5] = '\0';
    if (!haveTarget)
        tgtRa = tgtDec = 0;
    size_t len = 0;
    out[0] = '\0';
    return append(out,
                  n,
                  len,
                  "%u,%d,%d,%d,%d,%d,%u,%s,%s,%d,%ld,%ld,%d,%u,%s,%d,%c,%u",
                  static_cast<unsigned>(m.state),
                  m.dateSet,
                  m.timeSet,
                  m.synced,
                  m.rebooted,
                  belowMinAlt,
                  static_cast<unsigned>(m.faultCode),
                  faults,
                  fitted,
                  haveTarget,
                  static_cast<long>(tgtRa),
                  static_cast<long>(tgtDec),
                  m.unsaved,
                  static_cast<unsigned>(m.limitRefused),
                  home,
                  m.siteSet,
                  "0csh"[static_cast<uint8_t>(setupLock(m))],
                  static_cast<unsigned>(m.pmEpoch))
               ? len
               : 0;
}

size_t formatSettingRow(char *out, size_t n, uint8_t id, const UiSettings &s)
{
    if (n == 0 || id >= static_cast<uint8_t>(SettingId::Count))
        return 0;
    const SettingId sid = static_cast<SettingId>(id);
    const SettingRow &r = settingRow(sid);
    static const char kType[] = {'E', 'I', 'B'};  // SettingType order
    // A Motors row's label names its motor ("RA Current"): the phone lists them on one page.
    static const TextId kAxis[] = {TextId::LabelRa, TextId::LabelDec, TextId::LabelAz, TextId::Count, TextId::LabelAlt};
    const char *axis = r.axis < 5 ? uiText(kAxis[r.axis], Lang::EN) : "";
    const char *sep = *axis ? " " : "";
    size_t len = 0;
    out[0] = '\0';
    bool ok = append(out, n, len, "%u,%c,%d,%d,%d,%d,%c,%s,%s|%s%s%s|%s%s%s", static_cast<unsigned>(id), kType[static_cast<uint8_t>(r.type)],
                     r.min, r.max, r.def, s.get(sid), "SNLMS"[static_cast<uint8_t>(r.group)], r.key, r.unit, axis, sep,
                     uiText(r.label, Lang::EN), axis, sep, uiText(r.label, Lang::TR));
    static const Lang kLangs[] = {Lang::EN, Lang::TR};
    for (const Lang lang : kLangs)
    {
        ok = ok && append(out, n, len, "|");
        for (int v = r.min; ok && r.type != SettingType::Int && v <= r.max; ++v)
            ok = append(out, n, len, "%s%s", v == r.min ? "" : "/", settingChoice(sid, v, lang));
    }
    ok = ok && append(out, n, len, "|%u", static_cast<unsigned>(r.decimals));  // appended field: value = digits / 10^decimals
    return ok ? len : 0;
}

size_t formatAdjustSteps(char *out, size_t n, uint8_t axis, const MountSnapshot &m)
{
    if (n == 0 || axis >= kAdjustAxes)
        return 0;
    // One decimal with integer maths (no float printf on the board).
    const float spd = std::isfinite(m.stepsPerDeg[axis]) ? m.stepsPerDeg[axis] : 0.0f;
    const long tenths = lroundf(spd * 10.0f), mag = tenths < 0 ? -tenths : tenths;
    size_t len = 0;
    out[0] = '\0';
    bool ok = append(out, n, len, "%c,%d,%s%ld.%ld,%u|", kAdjustLetters[axis], axisFitted(m, axis), tenths < 0 ? "-" : "", mag / 10,
                     mag % 10, static_cast<unsigned>(kAdjustDefaultSize));
    for (uint8_t i = 0; ok && i < kAdjustSizes; ++i)
        ok = append(out, n, len, "%s%ld", i ? "," : "", static_cast<long>(kAdjustSteps[axis][i]));
    return ok ? len : 0;
}

}  // namespace core
