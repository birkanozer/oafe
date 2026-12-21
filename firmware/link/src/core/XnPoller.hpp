#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// The bridge's own `:XN` polls to the Robin (docs/architecture.md section 6). Builders return the command length,
// or 0 when `cap` is too small; nothing partial is promised in that case.
namespace bridge
{
enum class Mode : uint8_t { Off = 0, Hotspot = 1, OwnWifi = 2, Connecting = 3 };
enum class OwnWifi : uint8_t { Auto = 0, On = 1, Off = 2 };

// ipv4 is Arduino's IPAddress as uint32_t: first octet in the lowest byte (192.168.4.1 -> 0x0104A8C0).
struct NetState
{
    Mode mode;
    uint8_t clients;
    int8_t rssi;
    uint32_t ipv4;
    char ssid[33];
    // For :XNS / :XNC (the Drive's LCD lists them): the saved networks in list order, the one the station holds
    // (-1 none) and the update channel (0 Stable, 1 Beta; main.cpp sets it). Never the passwords.
    uint8_t saved;
    int8_t joined;
    char savedSsid[cfg::kMaxSavedNets][33];
    uint8_t channel;
};

size_t buildXnm(const NetState &s, char *out, size_t cap);  // ":XNM2,1,0#"
size_t buildXni(uint32_t ip, char *out, size_t cap);        // ":XNI192.168.4.1#"
size_t buildXnn(const char *ssid, char *out, size_t cap);   // ":XNN<ssid>#", at most 20 chars, bytes outside 0x20..0x7E and '#' become '?'
bool parseXng(const char *reply, size_t n, OwnWifi &out);   // "0#" "1#" "2#"

// :XNS<tag><count>[<index><joined><ssid>]# hands the Drive one saved network (names cut and cleaned as :XNN's, an empty
// list as ":XNS<tag>0#"); tag (0..999, XnPoller::netsTag) names the whole list with its joined flags. :XNC<channel># reports the
// update channel; its reply carries the LCD's orders: "<channel>[J<index><tag>]#", the channel the Link is to use and a
// join of entry index of list tag (docs/lx200-extensions.md).
uint32_t netsHash(const NetState &s);  // FNV-1a over the names, their order and the joined entry
size_t buildXns(const NetState &s, unsigned tag, uint8_t index, char *out, size_t cap);  // 0: index past the list (count 0 takes 0)
size_t buildXnc(uint8_t channel, char *out, size_t cap);
struct NetOrders
{
    uint8_t channel;
    int8_t join;  // -1 none
    int16_t tag;
};
bool parseXnc(const char *reply, size_t n, NetOrders &out);  // false: malformed or "#" (do nothing)
constexpr int kNoNetsField = -2;  // :XU# without field 20: the Drive takes no :XNS / :XNC

// :XNF<pos>,<moving># reports the focus motor to the Robin (LCD Adjust page); the reply carries the LCD's focus moves
// queued since the last poll: [S][Z]<n># = stop first (S), then set zero (Z), then move by n half steps (n may be 0),
// e.g. "0#", "-120#", "S0#", "SZ40#". "#" alone: the Robin refused a malformed poll, nothing taken.
struct FocusOrders
{
    bool stop;
    bool zero;
    int32_t move;
};
size_t buildXnf(int32_t pos, bool moving, char *out, size_t cap);  // ":XNF50000,0#"; pos clamped to -99999999..99999999
bool parseXnf(const char *reply, size_t n, FocusOrders &out);     // false: malformed or "#" (do nothing)

// :XU# (docs/lx200-extensions.md): the Robin's UI state. Only the first field is read, the motion state 0..7; false for
// "#" alone (a firmware without the LCD UI) or anything malformed.
bool parseXuState(const char *reply, size_t n, uint8_t &state);

// Is the mount moving, from the Robin's own :XU state: Slewing (GoTo), Jogging (jog, step move, manual slew, driver
// check), Parking or Homing (home). Tracking is not moving. The last moving state holds until a fresh
// reply says otherwise or no reply came for cfg::kXuStaleMs (a Robin gone or deaf while decelerating, a firmware
// without :XU): without a Robin nothing moves. Gates phone updates, their reboot and WiFi scans (main.cpp).
class RobinMotion
{
  public:
    void onState(uint8_t state, uint32_t nowMs);
    bool moving(uint32_t nowMs) const;

  private:
    bool moving_ = false;
    uint32_t ms_ = 0;
};

// The Drive's STOPs the Link did not write itself (the LCD's STOP, the RA tracking limit, a client on the Drive's USB),
// from :XU# field 19 (stops, 0..255 wrapping) against how many :Q# the arbiter wrote (Arbiter::driveQ: every client's
// and the Link's own halts, which end their runs anyway). count only grows; a run snapshots it at its start and every
// :XU# it reads compares (hw/Solve). A :Q# shows in the reply after it or the one after that; one still unmatched
// then is forgotten (a :Q# the Drive missed must not hide a later LCD STOP). An older Drive (stops -1) never counts:
// its runs keep the tracking-state gates. The first reply after none (boot, a Drive without the field, two bad replies in
// a row; one garbled reply keeps it) is the baseline; a Drive reset (the count back to 0) counts as STOPs, the safe side.
class DriveStops
{
  public:
    void onXu(int stops, uint32_t qWritten);
    uint32_t count() const { return count_; }

  private:
    uint32_t count_ = 0;
    int last_       = -1;
    uint32_t q_     = 0;
    uint32_t prev_  = 0;  // :Q# from before the last reply, still unmatched (carried once)
    bool bad_       = false;  // the last reply had no count: one keeps the baseline, two in a row reset it
};

// One command slot every 250 ms, rotating M, I, N, G: M and G every second, I and N only when changed or every 10 s.
class XnPoller
{
  public:
    // Writes the due command to `out` and returns its length, or 0 when nothing is due.
    size_t next(const NetState &s, uint32_t nowMs, char *out, size_t cap);
    // The :XNF poll, on its own period ahead of the rotation; 0 when not due or backing off. The period is chosen at
    // each call: cfg::kXnFocusPollMs while moving (motor or autofocus run) or for cfg::kXnFocusBusyMs after an order,
    // else cfg::kXnFocusIdleMs (a run that starts just after an idle poll is reported at the fast period, and so is
    // its end).
    size_t nextFocus(int32_t pos, bool moving, uint32_t nowMs, char *out, size_t cap);
    // The last :XNF got no reply. After cfg::kXnFocusMisses in a row (a Robin without it costs a reply cap per poll)
    // the poll pauses cfg::kXnFocusBackoffMs; a single lost reply does not stall the LCD's focus.
    void focusUnanswered(uint32_t nowMs);
    // A reply came; order: it carried one (S, Z or a non-zero move).
    void focusAnswered(bool order, uint32_t nowMs)
    {
        fMisses_ = 0;
        if (order)
        {
            fOrder_   = true;
            fOrderMs_ = nowMs;
        }
    }
    // The :XU# poll, every cfg::kXuPollMs ahead of the rotation (after :XNF); 0 when not due or backing off. Unanswered
    // cfg::kXuMisses times in a row (no Robin: each costs a reply cap) it pauses cfg::kXuBackoffMs.
    size_t nextUi(uint32_t nowMs, char *out, size_t cap);
    void uiUnanswered(uint32_t nowMs);
    // A reply came. wantPos: a page subscribes to the mnt push, so :GR# and :GD# follow (nextPos), at most once per
    // half poll period (a uiNow burst adds none; the next regular poll, a little early, still does).
    void uiAnswered(bool wantPos, uint32_t nowMs);
    // RA and DEC for the mnt push: ":GR#", then ":GD#" after an answered :XU# (uiAnswered); 0 otherwise. They follow
    // the :XU# answers, so a deaf Drive (or the :XU# backoff) costs no reply cap for them.
    size_t nextPos(char *out, size_t cap);
    // The list's tag: a counter (mod 1000) bumped whenever netsHash(s) changes, so two lists never share a tag until 1000
    // changes later; seedTag() starts it somewhere else each Link boot (a Drive may still hold the last boot's tag).
    unsigned netsTag(const NetState &s);
    void seedTag(unsigned t) { tag_ = t % 1000; }
    // :XNC every cfg::kXnPollPeriodMs, and while the Drive's list (its :XU# field 20, driveNets) is not netsTag(s) the
    // :XNS entries in turn, one per quarter period. Only to a Drive with the field (kNoNetsField: nothing).
    size_t nextNets(const NetState &s, uint32_t nowMs, char *out, size_t cap);
    void driveNets(int tag) { driveTag_ = tag; }  // from each answered :XU#: field 20, -1 '-', kNoNetsField none
    uint8_t channelSent() const { return cSent_; }  // in the last :XNC: a reply that differs is the LCD's pick
    // Someone needs the mount state now (main.cpp: a guide pulse, the clock push, the solver's RA turn):
    // the next nextUi() sends at once, past the period and a backoff.
    void uiNow() { uNow_ = true; }

  private:
    bool uStarted_  = false;
    bool uNow_      = false;
    uint32_t uMs_   = 0;
    uint32_t uWait_ = 0;
    uint8_t uMisses_ = 0;
    uint8_t pNext_  = 0;  // 1: :GR# due, 2: :GD# due, 0: none
    bool pStarted_  = false;
    uint32_t pMs_   = 0;  // the answer that last started a pair
    bool fStarted_  = false;
    uint32_t fMs_   = 0;
    bool fBackoff_  = false;  // the next :XNF waits cfg::kXnFocusBackoffMs
    bool fMoving_   = false;  // the moving flag of the last :XNF sent
    uint8_t fMisses_ = 0;     // :XNF polls unanswered in a row
    bool fOrder_    = false;
    uint32_t fOrderMs_ = 0;   // the last reply that carried an order
    int driveTag_   = kNoNetsField;
    bool hashed_    = false;
    uint32_t hash_  = 0;
    unsigned tag_   = 0;
    bool cStarted_  = false;
    uint32_t cMs_   = 0;
    uint8_t cSent_  = 0;
    bool sStarted_  = false;
    uint32_t sMs_   = 0;
    uint8_t sIdx_   = 0;  // the next :XNS entry
    bool started_   = false;
    uint8_t slot_   = 0;  // 0 M, 1 I, 2 N, 3 G
    uint32_t tickMs_ = 0;
    bool sentI_     = false;
    bool sentN_     = false;
    uint32_t lastIpMs_  = 0;
    uint32_t lastSsidMs_ = 0;
    uint32_t lastIp_    = 0;
    char lastSsid_[33]  = {};
};
}  // namespace bridge
