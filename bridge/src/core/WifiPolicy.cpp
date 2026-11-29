#include "core/WifiPolicy.hpp"

#include <cstring>

namespace bridge
{
bool validApPass(const char *pass)
{
    if (!pass) return false;
    size_t n = std::strlen(pass);
    for (size_t i = 0; i < n; ++i)
    {
        const unsigned char b = static_cast<unsigned char>(pass[i]);
        if (b < 0x20 || b > 0x7E) return false;  // WPA2: printable ASCII only
    }
    return n >= 8 && n <= 63;
}

bool validStaCreds(const char *ssid, const char *pass)
{
    if (!ssid || !pass) return false;
    size_t s = std::strlen(ssid);
    return s >= 1 && s <= 32 && (pass[0] == '\0' || validApPass(pass));
}

WifiAction WifiPolicy::step(const WifiInputs &in)
{
    if (!started_)
    {
        started_ = true;
        own_     = in.ownWifi;
        sinceMs_ = in.nowMs;
    }
    staConnected_ = in.staConnected;
    if (in.ownWifi != own_)
    {
        own_     = in.ownWifi;
        sinceMs_ = in.nowMs;
    }
    if (in.staConnected) sinceMs_ = in.nowMs;

    if (own_ == OwnWifi::Off && apOn_)
    {
        apOn_ = false;
        return WifiAction::StopAp;
    }
    if (!in.haveCreds && staOn_)  // the last saved network was removed
    {
        staOn_ = false;
        return WifiAction::StopSta;
    }
    if (in.haveCreds && !staOn_)
    {
        staOn_   = true;
        sinceMs_ = in.nowMs;
        return WifiAction::StartSta;
    }
    bool wantAp = own_ == OwnWifi::On || (own_ == OwnWifi::Auto && (!in.haveCreds || in.nowMs - sinceMs_ >= kStaTimeoutMs));
    if (wantAp && !apOn_)
    {
        apOn_ = true;
        return WifiAction::StartAp;
    }
    return WifiAction::None;
}

Mode WifiPolicy::mode() const
{
    if (apOn_) return Mode::OwnWifi;
    if (!staOn_) return Mode::Off;
    return staConnected_ ? Mode::Hotspot : Mode::Connecting;
}

JoinAction JoinCycle::drop(uint32_t nowMs)
{
    state_   = State::Next;
    sinceMs_ = nowMs;
    return JoinAction::Drop;
}

JoinAction JoinCycle::step(const JoinInputs &in)
{
    if (dropNow_)
    {
        dropNow_ = false;
        return drop(in.nowMs);
    }
    switch (state_)
    {
        case State::Linked:
            if (in.linked)
                return JoinAction::None;
            n_       = 0;  // a lost link starts a whole round, scan first
            scanNow_ = true;
            return drop(in.nowMs);  // also stops the driver reconnecting on its own
        case State::Trying:
            if (in.linked)
            {
                state_ = State::Linked;
                return JoinAction::None;
            }
            if (!failed_ && in.nowMs - sinceMs_ < cfg::kJoinTimeoutMs)
                return JoinAction::None;
            failed_ = false;
            ++k_;
            return drop(in.nowMs);
        case State::Scanning:
            if (!in.moving)
                return JoinAction::None;  // scanned() moves on
            state_   = State::Idle;  // retried once the mount is quiet again
            scanNow_ = true;
            return JoinAction::StopScan;
        case State::Next:
            // The disconnect is async; until the driver settles a connect or scan would fail. Bounded: a missed
            // event must not stall the cycle (a refused connect ends its try, a failed scan waits for the gap).
            if (in.busy && in.nowMs - sinceMs_ < cfg::kWifiSettleMs)
                return JoinAction::None;
            if (k_ < n_ && in.quiet)
            {
                state_   = State::Trying;
                sinceMs_ = in.nowMs;
                failed_  = false;
                return JoinAction::Try;
            }
            n_     = 0;  // round over (or the mount got busy)
            state_ = State::Idle;
            break;
        case State::Idle: break;
    }
    if (in.linked)  // a late link from the driver's own retry
    {
        state_ = State::Linked;
        return JoinAction::None;
    }
    // ponytail: quiet/moving only know "a motion command in the last 5 s"; a long GoTo or a slew from the LCD can still
    // be moving, and a scan would delay a phone's STOP by up to kScanChanMs. So no periodic rounds while the access
    // point has clients: a scan then starts only at boot, after a lost link or a list edit, or to redo an aborted one.
    // Upgrade path: the Robin's real slewing state (backlog), then periodic rounds under clients too.
    if (!in.quiet || !(scanNow_ || (!in.apClients && in.nowMs - scanMs_ >= cfg::kScanRetryMs)))
        return JoinAction::None;
    scanNow_ = false;
    scanMs_  = in.nowMs;
    state_   = State::Scanning;
    return JoinAction::Scan;
}

void JoinCycle::scanned(const uint8_t *order, uint8_t n)
{
    if (state_ != State::Scanning)
        return;
    n_ = n > cfg::kMaxSavedNets ? cfg::kMaxSavedNets : n;
    for (uint8_t i = 0; i < n_; ++i) order_[i] = order[i];
    k_     = 0;
    state_ = State::Next;  // the first try starts on the next step, if the mount is quiet
}

void JoinCycle::tryFailed()
{
    if (state_ == State::Trying)
        failed_ = true;
}

void JoinCycle::listChanged()
{
    n_ = 0;
}

void JoinCycle::restart()
{
    listChanged();
    if (state_ != State::Scanning)
        scanNow_ = true;
    if (state_ == State::Trying || state_ == State::Linked)
        dropNow_ = true;
}
}  // namespace bridge
