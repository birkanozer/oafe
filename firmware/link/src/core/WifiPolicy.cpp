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
        bootMs_  = in.nowMs;
    }
    if (in.staConnected && !staConnected_) linkedSinceMs_ = in.nowMs;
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
    // Auto prefers the hotspot: linked for a full timeout (a marginal hotspot must not bounce the phone), and with the
    // mount at rest and nothing running that a phone on the access point is using, the access point goes down.
    if (own_ == OwnWifi::Auto && in.staConnected && apOn_ && !in.busy && in.nowMs - linkedSinceMs_ >= kStaTimeoutMs)
    {
        apOn_ = false;
        return WifiAction::StopAp;
    }
    // At boot the Drive's Own WiFi choice is not known yet (the Link assumes On): no access point until its first answer,
    // or the wait is over (no Drive: On). Saved networks start above, meanwhile.
    if (!in.ownKnown && in.nowMs - bootMs_ < cfg::kOwnWifiWaitMs)
        return WifiAction::None;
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

bool JoinCycle::backedOff(uint8_t i, uint32_t nowMs) const
{
    return fails_[i] >= cfg::kAutoJoinMaxFails && nowMs - failMs_[i] < cfg::kAutoJoinBackoffMs;
}

JoinAction JoinCycle::step(const JoinInputs &in)
{
    // The cycle is rebuilt at StartSta: the first-scan wait counts from its first step, or from the access point's start.
    // A join would move the access point off its clients' channel. Not so in Auto, where the join ends the access point,
    // unless the mount moves: that phone's jog or STOP must not lose its channel. Work under Auto's access point with a
    // phone on it (a session, a download) ends a running scan or try too (cut), but leaves the scan gap alone.
    const bool held = in.apUp && in.apClients && (!in.autoAp || in.moving);
    const bool cut  = held || (in.apUp && in.apClients && in.autoAp && in.work);
    if (!started_ || (in.apUp && !apUp_) || held)
    {
        emptyMs_     = in.nowMs;
        scannedIdle_ = false;
    }
    started_ = true;
    apUp_    = in.apUp;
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
                fails_[order_[k_]] = 0;
                state_             = State::Linked;
                return JoinAction::None;
            }
            if (cut)  // a phone joined the access point (or moves, or works): give its channel back, not a failure
            {
                n_ = 0;
                return drop(in.nowMs);
            }
            if (!failed_ && in.nowMs - sinceMs_ < cfg::kJoinTimeoutMs)
                return JoinAction::None;
            if (!failed_ && in.apUp && k_ < n_)  // a timed-out join counts (k_ < n_: the list did not change meanwhile)
            {
                const uint8_t i = order_[k_];
                if (fails_[i] < 0xFF)
                    ++fails_[i];
                failMs_[i] = in.nowMs;
            }
            failed_ = false;
            ++k_;
            return drop(in.nowMs);
        case State::Scanning:
            if (!in.moving && !cut)
                return JoinAction::None;  // scanned() moves on
            state_ = State::Idle;  // retried once the mount is quiet again (and the access point empty)
            if (in.moving || held)
                scanNow_ = true;  // work (a phone browsing Files flickers it) keeps the scan gap
            return JoinAction::StopScan;
        case State::Next:
            // The disconnect is async; until the driver settles a connect or scan would fail. Bounded: a missed
            // event must not stall the cycle (a refused connect ends its try, a failed scan waits for the gap).
            if (in.busy && in.nowMs - sinceMs_ < cfg::kWifiSettleMs)
                return JoinAction::None;
            while (in.apUp && k_ < n_ && backedOff(order_[k_], in.nowMs))
                ++k_;
            if (k_ < n_ && in.quiet && !cut)
            {
                state_   = State::Trying;
                sinceMs_ = in.nowMs;
                failed_  = false;
                return JoinAction::Try;
            }
            n_     = 0;  // round over (or the mount got busy, or a phone joined the access point)
            state_ = State::Idle;
            break;
        case State::Idle: break;
    }
    if (in.linked)  // a late link from the driver's own retry
    {
        state_ = State::Linked;
        return JoinAction::None;
    }
    if (!in.quiet)
        return JoinAction::None;
    // quiet and moving carry the Drive's own motion state (:XU#), the Link's runs and the focus (main.cpp), so a scan or
    // try starts only with nothing moving, and any move ends it at once (Scanning, Trying above): a phone's STOP has
    // nothing to wait for. A scan drops frames while off the phone's channel (up to kScanChanMs a burst, 13 bursts): a
    // command sent then (the move's own start included) waits for a TCP retransmit (~0.2-1 s, estimate, bench item).
    // shortcut: a move started on the Drive's LCD shows only in the next :XU# (up to kXuPollMs); a phone's STOP in that
    // window can still meet a scan. Upgrade: a Drive push of its motion state.
    const bool due = in.apUp ? !held && in.nowMs - emptyMs_ >= cfg::kAutoJoinFirstMs &&
                                   (scanNow_ || !scannedIdle_ || in.nowMs - scanMs_ >= cfg::kAutoJoinScanMs)
                             : scanNow_ || in.nowMs - scanMs_ >= cfg::kScanRetryMs;
    if (!due)
        return JoinAction::None;
    scanNow_     = false;
    scannedIdle_ = true;
    scanMs_      = in.nowMs;
    state_       = State::Scanning;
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
    for (uint8_t i = 0; i < cfg::kMaxSavedNets; ++i)  // indexes shift, and an edited pass deserves a fresh try
        fails_[i] = 0;
}

JoinPhase JoinCycle::phase() const
{
    if (state_ == State::Scanning)
        return JoinPhase::Scanning;
    return state_ == State::Trying || (state_ == State::Next && k_ < n_) ? JoinPhase::Joining : JoinPhase::Idle;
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
