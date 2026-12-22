#include "core/ReplyShape.hpp"

#include <cstdlib>
#include <cstring>

namespace iris
{
namespace
{
// Keys are the command text after ':' and include the '#' when the firmware takes no suffix ("GR#" is exact, "Sr" is a
// prefix: it takes a payload). The longest matching key wins. Sorted for reading; lookup is a linear scan.
// Comments cite MeadeProtocol.hpp (hpp:line) and the parser source where the code differs from the doc.
// Flags: kMove = the handler starts or keeps motion of an axis (focus, homing and tracking included), so a STOP drops it
// from the queues (R15); kStop = the STOP class; kSpeed = motion only when the value after the key is not zero (R17).
// Handler lines: Movement = MeadeParserMovement.cpp, Focus = MeadeParserFocus.cpp, Home = MeadeParserHome.cpp,
// Extra = MeadeParserExtra.cpp, MCP = MeadeCommandProcessor.cpp.
constexpr uint8_t kMove  = 1;
constexpr uint8_t kStop  = 2;
constexpr uint8_t kSpeed = 4;

struct Entry
{
    const char *key;
    Shape shape;
    uint8_t flags = 0;
};

constexpr Entry kTable[] = {
    {"CM", Shape::Hash},        // hpp:28 "NONE#"; MeadeParserSyncControl.cpp:21,25 any other :C is "FAIL#"
    {"D#", Shape::Hash},        // hpp:42 "|#" or " #"
    // Focus.cpp:28-36: a digit 1..4 not followed by the end falls through to the switch (:F1+# moves), and the switch
    // (39-73) looks at one character only (:F+x# moves): any other :F spelling may move.
    {"F", Shape::Unknown, kMove},
    {"F+#", Shape::None, kMove},  // hpp:1160; Focus.cpp:39 -> MCP:844 focusContinuousMove
    {"F-#", Shape::None, kMove},  // hpp:1168; Focus.cpp:42 -> MCP:852
    {"F1#", Shape::None},       // hpp:1176 :Fn# n = 1..4; Focus.cpp:28-36 speed only
    {"F2#", Shape::None},       // hpp:1176
    {"F3#", Shape::None},       // hpp:1176
    {"F4#", Shape::None},       // hpp:1176
    {"FB#", Shape::OneChar},    // hpp:1218 "0" idle, "1" moving
    {"FF#", Shape::None},       // hpp:1192; Focus.cpp:49 speed only
    {"FM", Shape::None, kMove}, // Focus.cpp:45-48 -> MCP:860 focusMoveBy, not in the hpp
    {"FP", Shape::OneChar},     // hpp:1208 "1"; silent when the focuser is off (Focus.cpp:58-66), costs one 3 s reply cap.
                                // Not motion: MCP:907 -> Mount.cpp:2481-2484 only sets the position counter
    {"FQ#", Shape::None},       // hpp:1227; Focus.cpp:70 stops the focuser
    {"FS#", Shape::None},       // hpp:1184; Focus.cpp:52 speed only
    {"Fp#", Shape::Hash},       // hpp:1200 "nnn#"
    {"GC#", Shape::Hash},       // hpp:196 "MM/DD/YY#"
    {"GD#", Shape::Hash},       // hpp:105 "sDD*MM'SS#"
    {"GG#", Shape::Hash},       // hpp:165 "sHH#"
    {"GIG#", Shape::Hash},      // hpp:253 "1#" / "0#"
    {"GIS#", Shape::Hash},      // hpp:239
    {"GIT#", Shape::Hash},      // hpp:246
    {"GL#", Shape::Hash},       // hpp:186 "HH:MM:SS#"
    {"GM#", Shape::Hash},       // hpp:206 site name 1
    {"GN#", Shape::Hash},       // hpp:212
    {"GO#", Shape::Hash},       // hpp:218
    {"GP#", Shape::Hash},       // hpp:224
    {"GR#", Shape::Hash},       // hpp:126 "HH:MM:SS#"
    {"GT#", Shape::Hash},       // hpp:230 "60.0#"
    {"GVN#", Shape::Hash},      // hpp:88
    {"GVP#", Shape::Hash},      // hpp:81
    {"GX#", Shape::Hash},       // hpp:260 mount status string
    {"Ga#", Shape::Hash},       // hpp:176
    {"Gc#", Shape::Hash},       // hpp:159 "24#"
    {"Gd#", Shape::Hash},       // hpp:94
    {"Gg#", Shape::Hash},       // hpp:146 "sDDD*MM#"
    {"Gr#", Shape::Hash},       // hpp:116
    {"Gt#", Shape::Hash},       // hpp:136 "sDD*MM#"
    {"I", Shape::None},         // hpp:15 "nothing" (MeadeParserInit.cpp:17)
    // Movement.cpp:29 consumes the 'S' even when the end does not follow, so :MSe# reaches the slew switch (182-198) and
    // slews east: any other :M spelling may move.
    {"M", Shape::Unknown, kMove},
    {"MAA", Shape::OneChar, kMove},    // hpp:545 :MAAH# "1"; Movement.cpp:37-44 -> MCP:972 moveAZALTToHome
    {"MAL", Shape::None, kMove},       // hpp:563 nothing; Movement.cpp:53-58 -> MCP:988 moveBy ALT
    {"MAZ", Shape::None, kMove},       // hpp:553 nothing; Movement.cpp:46-51 -> MCP:978 moveBy AZ
    {"MG", Shape::None, kMove},        // hpp:460 says "1"; Movement.cpp:139-143 sends nothing on success -> MCP:967 guidePulse;
                                       // malformed answers "0" (145): localReply() keeps those off the wire
    {"MHD", Shape::OneChar, kMove},    // hpp:524; Movement.cpp:84-100 -> MCP:1058 findHomeByHallSensor
    {"MHR", Shape::OneChar, kMove},    // hpp:503; Movement.cpp:66-82 -> MCP:1041
    {"MS#", Shape::GotoReply, kMove},  // hpp:449 "0", or "1<reason>#" when the LCD's GoTo checks refuse it (always '1',
                                       // never Meade's '2'); Movement.cpp:27-55 -> MCP onStartSlewToTarget
    {"MT", Shape::OneChar},            // hpp:471 "1"; :MT0# Movement.cpp:115-121 stops tracking, other "0" (122)
    {"MT1", Shape::OneChar, kMove},    // Movement.cpp:108-114 -> MCP:957 startSlewing(TRACKING)
    {"MX", Shape::OneChar, kMove},     // hpp:492 "1" scheduled, else "0"; Movement.cpp:150-179 -> MCP:1018 moveStepperBy
    {"Me", Shape::None, kMove},        // hpp:481 :Mc# nothing; Movement.cpp:182-198 -> MCP:998-1016 startSlewing
    {"Mg", Shape::None, kMove},        // as MG
    {"Mn", Shape::None, kMove},        // as Me
    {"Ms", Shape::None, kMove},        // as Me
    {"Mw", Shape::None, kMove},        // as Me
    {"Q", Shape::None},                // hpp:617-641 every :Q... is silent (MeadeParserQuit.cpp:17)
    {"Q#", Shape::None, kStop},        // MeadeParserQuit.cpp:23-27 onStopAll
    {"Qe#", Shape::None, kStop},       // MeadeParserQuit.cpp:41
    {"Qn#", Shape::None, kStop},       // MeadeParserQuit.cpp:47
    {"Qs#", Shape::None, kStop},       // MeadeParserQuit.cpp:50
    {"Qw#", Shape::None, kStop},       // MeadeParserQuit.cpp:44
    {"R", Shape::None},         // hpp:438 nothing (MeadeParserSlewRate.cpp:38)
    {"SC", Shape::DateReply},   // hpp:373 "0" or "1Updating Planetary Data#" + 30 spaces + "#" (MeadeParserSet.cpp:188-203)
    {"SG", Shape::OneChar},     // hpp:346
    {"SH", Shape::OneChar},     // hpp:388 :SHhh:mm#, :SHP# (400), :SHL (408)
    {"SL", Shape::OneChar},     // hpp:361 "1"
    {"SY", Shape::OneChar},     // hpp:420
    {"Sd", Shape::OneChar},     // hpp:290
    {"Sg", Shape::OneChar},     // hpp:330
    {"Sr", Shape::OneChar},     // hpp:304
    {"St", Shape::OneChar},     // hpp:317
    {"XC", Shape::Hash},        // :XCN :XCL :XCG :XCS :XCA settings table; MeadeParserUi.cpp: every reply, unknown leaf
                                // included, ends with '#' (docs/lx200-extensions.md). Not motion: a Supply set is refused
                                // while moving. :XCD<id># (v0.20) reads a driver check result, "#" on a v0.19 Motus:
                                // covered here, no row of its own. :XCI<id># (v0.20) the angle step sizes, "#" on a v0.19
                                // Motus: covered here too
    {"XCM", Shape::Hash, kMove},  // :XCM<id>,<size>,<rate># move by an angle (v0.20, MeadeParserUi.cpp): "1#" taken, "0#"
                                  // refused or malformed, "#" on a v0.19 Motus. Motion: a STOP drops it, guiding ends at it;
                                  // :XCM3,... (Focus) Iris answers itself (core/FocusApi) when it drives the focus
    {"XCR", Shape::Hash, kMove},  // :XCR<id><+|-><rate># AZ/ALT hold run start (v0.20, MeadeParserUi.cpp): "1#" started,
                                  // "0#" refused, "#" on a v0.19 Motus. Motion; Arbiter::drop ends a client's run with the
                                  // silent :XSQ<id># (the "XS" row: every :XS is silent, a v0.19 Motus ignores it too)
    {"XD", Shape::None, kMove}, // hpp:686 drift alignment, returns nothing; Extra.cpp:377-381 -> MCP:450 slews when
                                // SUPPORT_DRIFT_ALIGNMENT == 1
    {"XH", Shape::Hash},        // :XHC/:XHS<raSec>,<decArcSec># set home from a plate solve (OAC, MeadeParserUi.cpp):
                                // "<result>,<raShift>,<decShift>#", any :XH... ends with '#'. Not motion: moves the
                                // step counters, no motor
    {"XHP", Shape::Hash},       // :XHP<id># / :XHPA# set home per axis (v0.20, MeadeParserUi.cpp): "1#" done, "0#" refused
                                // or malformed. Not motion: zeroes counters (Iris's focus zero is queued, as the LCD's)
    {"XK", Shape::Hash},        // :XKR# :XKP<R|D><+|-># :XKB# the load check's result, a leg's profile, "save as baseline" (m20,
                                // docs/lx200-extensions.md): not motion. "#" with no driver UART; an older Motus is silent (one
                                // reply cap: hw/Solve asks twice at most)
    {"XKS", Shape::Hash, kMove},  // :XKS<1|2|3># load check start: "1#" / "0#" refused. RA and DEC turn a few degrees and back
    {"XL", Shape::Hash},        // hpp:707-767 upstream's digital level, never built on the OAC boards: every :XL... gets
                                // "0#" (Extra.cpp handleExtraLevelLeaf, no USE_GYRO_LEVEL). OAC's own level leaves
                                // (:XLGS, :XLH, :XLA, :XLR, :XLD, :XLC) were removed in v0.19: nothing here moves
    {"XNF", Shape::Hash},       // :XNF<pos>,<m># focus to Motus, "[S][Z]<n>#" LCD focus moves back (OAC, MeadeParserNetwork.cpp)
    {"XNI", Shape::OneChar},    // hpp:665 "1" or "0"
    {"XNM", Shape::OneChar},    // hpp:655 "1" or "0"
    {"XNN", Shape::OneChar},    // hpp:671 "1"
    {"XNS", Shape::Hash},       // :XNS<tag><count>[<index><joined><ssid>]# a saved network for the LCD: "1#", "0#" malformed;
                                // only to a Motus whose :XU# has field 20 (MeadeParserNetwork.cpp). Iris only
    {"XNC", Shape::Hash},       // :XNC<channel># the update channel: "<channel>[J<index><tag>]#" the LCD's orders back,
                                // "#" malformed; only to a Motus whose :XU# has field 20. Iris only
    {"XNV#", Shape::Hash},      // "0.16.0,3001,O,1#" firmware info (OAC, MeadeParserNetwork.cpp); Iris only
    {"XNB#", Shape::Hash},      // "1#" restart into the OAC loader / "0#" refused (OAC); Iris's updater only
    {"XNP", Shape::Hash},       // :XNP<n># Iris's focus half steps per mm * 10 (v0.20, MeadeParserNetwork.cpp): "1#",
                                // "0#" malformed; sent only to a Motus whose :XU# has the lock field. Iris only
    {"XNZ#", Shape::Hash},      // "1#" Iris zeroed its focus for a client: Motus's Focus home flag (v0.20,
                                // MeadeParserNetwork.cpp); a v0.19 Motus is silent (one reply cap): Iris never waits on it
    {"XNZ0#", Shape::Hash},     // "1#" Iris restarted: Motus's Focus home flag goes (MeadeParserNetwork.cpp); sent
                                // only to a Motus whose :XU# has the STOP count (field 19), once per Iris boot. Iris only
    {"XP", Shape::Hash},        // :XPR# :XPT :XPA :XPC# :XPG# the pointing model (v0.22, MeadeParserExtra.cpp): every
                                // reply ends with '#' ("1#"/"0#", the raw read, the state). Not motion: a model only
                                // changes where later GoTos go and what the readings say
    {"XS", Shape::None},        // hpp:987-1156 every :XS... set is silent (MeadeParserExtra.cpp:184)
    {"XSM1", Shape::None, kMove},  // Extra.cpp:264-267 -> MCP:653 setManualSlewMode: only '1' runs RA/DEC at the manual
                                   // speeds (Mount.cpp:1986, 3265-3268); any other :XSM ends the slew (Mount.cpp:1994-2003),
                                   // only while armed or manual (ManualSlewGate::leaveNeeded). Arbiter::drop writes :XSM0#
                                   // for the client whose :XSM1# armed it last
    {"XSX", Shape::None, kSpeed},  // Extra.cpp:269-272 -> MCP:657 setSpeed(RA), runs in manual mode (Mount.cpp:3265-3268);
                                   // 0 halts the axis dead; a STOP ramps it down (Mount::stepManualRamp). Arbiter::drop
                                   // ends a client's slew with :Qe# (RA) / :Qn# (DEC). Ignored unless :XSM1# armed it and
                                   // no GoTo, home, park or MoveSteps owns RA/DEC; each of those disarms (a new
                                   // :XSM1# is needed, core::ManualSlewGate)
    {"XSY", Shape::None, kSpeed},  // Extra.cpp:274-277 -> MCP:661 setSpeed(DEC), as XSX
    {"XU", Shape::Hash},        // :XU# UI state; MeadeParserUi.cpp: any :XU... ends with '#' (docs/lx200-extensions.md)
    {"gT", Shape::OneChar},     // hpp:54,66 "1" or "0"
    {"hF#", Shape::None, kMove},  // hpp:586; Home.cpp:27-29 -> MCP:410 startSlewingToHome
    {"hP#", Shape::None, kMove},  // hpp:576; Home.cpp:24-26 -> MCP:398-407 OAE: slew to home
                                  // (hU# is not motion on this board: MCP:415-420 does nothing)
    {"hU#", Shape::OneChar},    // hpp:598 "1"
    {"hZ#", Shape::OneChar},    // hpp:606 "1"
};
// ponytail: every other :X... (XG, XFR, XNG, unknown) is Hash by the rule in replyShape, not listed; a leaf the firmware
// ignores costs one 3 s reply cap (Arbiter::kReplyCapMs). Upgrade: list it here if a silent one ever shows up.

bool equals(const char *cmd, size_t len, const char *lit)
{
    return len == std::strlen(lit) && std::memcmp(cmd, lit, len) == 0;
}

// A key ending in '#' takes no suffix, so it matches only the whole command.
const Entry *lookup(const char *cmd, size_t len)
{
    if (len < 2 || cmd[0] != ':')
        return nullptr;
    const char *body  = cmd + 1;
    const size_t n    = len - 1;
    const Entry *best = nullptr;
    size_t bestLen    = 0;
    for (const Entry &e : kTable)
    {
        const size_t k = std::strlen(e.key);
        if (k > bestLen && (e.key[k - 1] == '#' ? k == n : k <= n) && std::memcmp(body, e.key, k) == 0)
        {
            best    = &e;
            bestLen = k;
        }
    }
    return best;
}

bool flagged(const char *cmd, size_t len, uint8_t flag)
{
    const Entry *e = lookup(cmd, len);
    return e && (e->flags & flag);
}
}  // namespace

Shape replyShape(const char *cmd, size_t len)
{
    if (len == 1 && cmd[0] == 0x06)
        return Shape::Ack;
    if (const Entry *e = lookup(cmd, len))
        return e->shape;
    // design section 9: an :X the table does not know replies with text
    return len >= 2 && cmd[0] == ':' && cmd[1] == 'X' ? Shape::Hash : Shape::Unknown;
}

bool isStop(const char *cmd, size_t len)
{
    return flagged(cmd, len, kStop);
}

bool isMotion(const char *cmd, size_t len)
{
    const Entry *e = lookup(cmd, len);
    if (!e || !(e->flags & (kMove | kSpeed)))
        return false;
    if (e->flags & kMove)
        return true;
    // R17: read the value as the firmware does (strtod, Extra.cpp:271, 276); the command is not NUL-terminated.
    char v[32]     = {};
    const size_t k = 1 + std::strlen(e->key);  // lookup() guarantees k <= len
    std::memcpy(v, cmd + k, len - k < sizeof v - 1 ? len - k : sizeof v - 1);
    return std::strtod(v, nullptr) != 0;
}

const char *localReply(const char *cmd, size_t len)
{
    // :MG/:Mg: one direction character (any: not n/s/w means East) and exactly four digits, else the firmware answers
    // "0" (Movement.cpp:127-146). ":MG#" would even read past the payload's end (Cursor::match of the NUL advances).
    if (len >= 3 && cmd[0] == ':' && cmd[1] == 'M' && (cmd[2] == 'G' || cmd[2] == 'g'))
    {
        bool ok = len == 9 && cmd[8] == '#';
        for (size_t i = 4; ok && i < 8; ++i)
            ok = cmd[i] >= '0' && cmd[i] <= '9';
        return ok ? nullptr : "0";
    }
    return nullptr;
}

bool isTargetSet(const char *cmd, size_t len)
{
    return len >= 3 && cmd[0] == ':' && cmd[1] == 'S' && (cmd[2] == 'r' || cmd[2] == 'd');
}

bool endsTarget(const char *cmd, size_t len)
{
    return equals(cmd, len, ":MS#") || equals(cmd, len, ":CM#");
}

size_t replyShapeRows()
{
    return sizeof(kTable) / sizeof(kTable[0]);
}

const char *replyShapeKey(size_t i)
{
    return i < replyShapeRows() ? kTable[i].key : nullptr;
}
}  // namespace iris
