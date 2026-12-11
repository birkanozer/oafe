#pragma once

#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/XnPoller.hpp"

// WiFi policy (docs/architecture.md section 6): Off = phone hotspot only, retried forever; On = own access point always
// (at boot none is raised before the Drive's first :XNG# answer, or cfg::kOwnWifiWaitMs without one, then On; saved networks join meanwhile);
// Auto = hotspot first: the own access point starts after 20 s without one, keeps looking for a saved network (JoinCycle,
// phones on it or not) and goes down again once one has stayed linked for 20 s with the mount at rest and no session, download, catalog build or update running. JoinCycle picks which saved network the station joins, and
// when (beside a running access point too: auto-join).
namespace bridge
{
struct WifiInputs
{
    bool haveCreds;  // at least one saved hotspot
    bool staConnected;
    OwnWifi ownWifi;
    bool busy;  // the mount moves or a session, download, catalog build or update runs (not main's idle): Auto keeps its access point
    uint32_t nowMs;
    bool ownKnown = true;  // the Drive has answered :XNG# (ownWifi is its choice); false: ownWifi is the On assumption
};

enum class WifiAction : uint8_t { None, StartSta, StopSta, StartAp, StopAp };

constexpr const char *kDefaultApSsid = cfg::kApSsid;
constexpr const char *kDefaultApPass = cfg::kApPassDefault;
constexpr uint32_t kStaTimeoutMs     = cfg::kStaTimeoutMs;

bool validApPass(const char *pass);                      // WPA2: 8..63 printable ASCII chars (0x20..0x7E)
bool validStaCreds(const char *ssid, const char *pass);  // ssid 1..32 chars; pass empty (open hotspot) or 8..63

class WifiPolicy
{
  public:
    // One action per call; the caller applies it and calls again, so a state change can take two calls.
    WifiAction step(const WifiInputs &in);
    // OwnWifi while the AP is up, else Hotspot when joined, Connecting while trying, Off when nothing runs.
    Mode mode() const;

  private:
    bool started_      = false;
    bool staOn_        = false;
    bool apOn_         = false;
    bool staConnected_ = false;
    uint32_t bootMs_   = 0;  // the first step: the access point waits cfg::kOwnWifiWaitMs after it for the first :XNG# answer
    OwnWifi own_       = OwnWifi::On;  // assumed until the first :XNG# answer (the Drive's own default is Auto since v0.20)
    uint32_t sinceMs_  = 0;  // STA start, last time connected, or last Own WiFi change: the 20 s count from here
    uint32_t linkedSinceMs_ = 0;  // the station's link came up (rising edge): Auto drops its access point 20 s later
};

struct JoinInputs
{
    bool linked;      // joined with an IP
    bool busy;        // the driver holds or attempts a connection: a connect or scan now fails (ESP_ERR_WIFI_STATE)
    bool quiet;       // Arbiter::quiet: no client command and no recent motion (gates starting a scan or try)
    bool moving;      // Arbiter::moved: a motion command in the quiet window (aborts a running scan)
    bool apClients;   // phones on the own access point
    bool apUp;        // the own access point runs (auto-join rules, below)
    bool autoAp;      // ... as Own WiFi Auto's fallback: clients do not hold the cycle (a join ends the access point)
    uint32_t nowMs;
    bool work = false;  // a session, download, card job, update or catalog build runs: with phones on Auto's access
                        // point a running scan or try ends (a join would cut it); the next scan waits for the gap
};

// Scan (the glue drops any association first), StopScan (abort it), Try saved network net(), Drop the connection.
enum class JoinAction : uint8_t { None, Scan, StopScan, Try, Drop };

// What the cycle does now (GET /api/info "join"): Joining from a scan's result until its round ends.
enum class JoinPhase : uint8_t { Idle, Scanning, Joining };

// Station join rounds while it runs: scan, then try the saved networks the scan saw, each for cfg::kJoinTimeoutMs,
// straight to where the scan saw it; a dropped link starts a round. Scans and tries start only while the mount is quiet;
// a scan is aborted when a motion command goes out (a phone's STOP must not wait for the radio to come back to its
// channel), not for reads, so a client polling the mount does not block scans. After a drop the next connect or scan
// waits until the driver is no longer busy, at most cfg::kWifiSettleMs.
// - Access point down (Off, Auto before its fallback): the station is the only way in. Saved networks in list order,
//   rounds cfg::kScanRetryMs apart, at once at boot, after a lost link or a list edit.
// - Access point up (auto-join): a join moves the access point to the station's channel, so nothing starts while it has
//   clients, and a client arriving aborts a running scan or try (StopScan / Drop, not counted as a failure). Not so
//   for Auto's fallback access point (autoAp): there a joined hotspot replaces the access point (WifiPolicy::step
//   stops it), so clients alone hold nothing; they hold it only while the mount or the focus moves (a jog or STOP from
//   that phone must not lose its channel: a move that starts aborts a running scan or try at once) or work runs (a
//   session, download or update: a scan or try that started before it ends then too, and the next scan waits for the
//   gap, cfg::kAutoJoinScanMs after the cut one, so work that comes and goes is scanned under at most once a gap). The scan gap below keeps a phone on it undisturbed. The first
//   scan runs cfg::kAutoJoinFirstMs after the access point came up or its last client left, then cfg::kAutoJoinScanMs
//   apart (a lost link or a list edit skips the gap). The glue hands over the strongest first above the floor
//   (SavedNets::byRssi); a network whose join timed out cfg::kAutoJoinMaxFails times in a row is skipped for
//   cfg::kAutoJoinBackoffMs after its last failure. Once joined nothing scans (no roaming).
class JoinCycle
{
  public:
    JoinAction step(const JoinInputs &in);  // one action per call, like WifiPolicy::step
    // The scan ended: list indexes of the saved networks it saw, in try order (n 0 on a failed scan).
    void scanned(const uint8_t *order, uint8_t n);
    void tryFailed();    // the connect for Try was refused: that try ends at once
    void listChanged();  // the saved list changed: forget this round's indexes and the backoff at once (the try runs out)
    // Start a round now (after a list change): drops a link or try, next scan skips the gap. A running scan carries
    // on: its result is matched against the new list.
    void restart();
    bool scanning() const { return state_ == State::Scanning; }
    bool linked() const { return state_ == State::Linked; }
    uint8_t net() const { return order_[k_]; }  // after Try: the list index to join
    JoinPhase phase() const;

  private:
    enum class State : uint8_t { Idle, Scanning, Next, Trying, Linked };
    JoinAction drop(uint32_t nowMs);
    bool backedOff(uint8_t i, uint32_t nowMs) const;

    State state_ = State::Idle;
    uint8_t order_[cfg::kMaxSavedNets]{};
    uint8_t n_      = 0;
    uint8_t k_      = 0;      // next or current entry of order_
    bool scanNow_   = true;   // the next scan skips the gap (first round, dropped link, list change)
    bool dropNow_   = false;  // restart(): the next step drops
    bool failed_    = false;  // tryFailed(): the next step ends the try
    uint32_t scanMs_  = 0;    // last scan start
    uint32_t sinceMs_ = 0;    // try start or drop
    // Auto-join (access point up)
    bool started_     = false;
    bool apUp_        = false;  // as at the last step
    bool scannedIdle_ = false;  // a scan started since the access point came up or last had clients
    uint32_t emptyMs_ = 0;      // the access point came up or last had clients
    uint8_t fails_[cfg::kMaxSavedNets]{};  // timed-out joins in a row, by list index
    uint32_t failMs_[cfg::kMaxSavedNets]{};
};
}  // namespace bridge
