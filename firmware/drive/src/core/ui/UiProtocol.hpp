#pragma once

// The LCD's state, settings table and checks as LX200 sees them (:XU, :XC, :MS). Pure: the adapter fills the snapshot,
// the Meade handlers frame the bodies with '#'. Wire formats: docs/lx200-extensions.md (keep the two in step).

#include <cstddef>
#include <cstdint>
#include "core/ui/SkyMath.hpp"
#include "core/ui/UiController.hpp"

namespace core {

// The GoTo check of the LCD's Point screen (Sun distance, minimum altitude) against the snapshot's clock and site; LX200
// :MS runs the same one. Date and time being set is the caller's lock.
TargetCheck gotoTargetCheck(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg);

// The setup locks (v0.20), one rule for the LCD and LX200. An axis counts when it is fitted as :XU shows it (RA, DEC
// always; AZ/ALT when configured; Focus while shown: the Drive's own motor, or the Link's while it reports it).
bool axisFitted(const MountSnapshot &m, uint8_t axis);
// Every counted axis has its home set since boot: Go home (LCD, :hF, :hP, :MAA) needs this alone.
bool homeReady(const MountSnapshot &m);
// GoTo, tracking and syncing need all of it; the first one missing, in this order (the :XU lock field c, s, h).
enum class SetupLock : uint8_t
{
    None,
    Clock,  // date or time not set since boot
    Site,   // no :St/:Sg or LCD site edit since boot (the stored site loads, but does not count)
    Home    // homeReady() false
};
SetupLock setupLock(const MountSnapshot &m);
// :XHP: as the LCD's Set home, only while idle, on a fitted axis (axis id 0..4, -1 = every axis).
bool setHomeAllowed(const MountSnapshot &m, int axis);

enum class GotoVerdict : uint8_t
{
    Ok,
    BelowMinAlt,
    NearSun,
    Invalid,
    NoClock,  // date or time not set since boot
    Fault,    // a driver or mount fault
    NoSite,   // v0.20: the site not set since boot
    NoHome    // v0.20: home not set on every counted axis
};

// :MS: the LCD's Point locks first (no fault, then setupLock), then gotoTargetCheck.
GotoVerdict gotoVerdict(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg);

// m15: the LCD has priority. The flag of a move started on the LCD (GoTo, Go home, an Adjust step, the driver check):
// on from start() until the mount was seen moving and then not (a GoTo ending in tracking counts as ended), or
// kLcdMoveLatchMs with no motion seen (the snapshot lags; a step can be too short to show); stop() (:Q# and the LCD's
// own STOP, core/meade/MeadeLcdGate.hpp) ends it at once.
constexpr uint32_t kLcdMoveLatchMs = 500;
struct LcdMoveLatch
{
    bool busy = false;
    bool seen = false;
    uint32_t sinceMs = 0;
    uint8_t starts = 0;  // LCD-move starts since boot, wrapping (the :XU field 22: a client's poll can miss a short one)
    void start(uint32_t nowMs)
    {
        ++starts;
        busy = true;
        seen = false;
        sinceMs = nowMs;
    }
    void stop()
    {
        busy = false;
    }
    bool update(MountState st, uint32_t nowMs);  // the flag after this state: call with every snapshot's state
};

// The Link's saved networks and update channel (:XNS, :XNC; docs/lx200-extensions.md) and the LCD's orders for them.
// :XNS: entry i of the Link's list `tag` (count entries; count 0: an empty list). Entries of a new tag start the list over;
// it counts (tag, nets, :XU field 20) once every entry up to kNetsMax has come. ssid as the parser cut it (1..20 chars).
void netListEntry(NetStatus &n, unsigned tag, unsigned count, unsigned i, bool joined, const char *ssid, uint32_t nowMs);
// :XNC: the Link's channel (0 Stable, 1 Beta). Writes the reply body: the channel the Link is to use (the LCD's pick,
// else its own), then "J<i><tag>" (tag 3 digits) when the LCD asked to join entry i of that list. Orders older than
// kNetOrderMs are dropped; the ones written are taken. cap >= 8.
size_t netReply(NetStatus &n, unsigned channel, uint32_t nowMs, char *out, size_t cap);
// The LCD's orders: join entry i of the list held, pick a channel. Ignored while the Link does not report (netsFresh).
void netJoin(NetStatus &n, uint8_t i, uint32_t nowMs);
void netPickChannel(NetStatus &n, uint8_t channel, uint32_t nowMs);

// Reply bodies without the '#'. Each returns the length written, 0 when the input names nothing (or it would not fit n).
// :XU   "<state>,<date>,<time>,<synced>,<rebooted>,<low>,<fault>,<axisFaults>,<fitted>,<target>,<tgtRa>,<tgtDec>,
//        <unsaved>,<limitRefused>,<home>,<site>,<lock>,<pmEpoch>,<stops>,<nets>,<lcd>,<lcdn>"
size_t formatUiState(char *out, size_t n, const MountSnapshot &m, bool haveTarget, int32_t tgtRa, int32_t tgtDec, bool belowMinAlt);
// :XCL  "<id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,<unit>|<label EN>|<label TR>|<choices EN>|<choices TR>|<decimals>"
size_t formatSettingRow(char *out, size_t n, uint8_t id, const UiSettings &s);
// :XCA  "<letter>,<fitted>,<stepsPerDeg>,<default index>|<s0>,<s1>,<s2>,<s3>,<s4>"
size_t formatAdjustSteps(char *out, size_t n, uint8_t axis, const MountSnapshot &m);

}  // namespace core
