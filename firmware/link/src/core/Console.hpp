#pragma once

#include <cstddef>
#include <cstdint>

// Pure parts of the USB console (net/Console, docs/wiki/Advanced-Usage.md): a line-based command console on the
// ESP32-S3's own USB port (`Serial`, never the Robin UART), for a home PC that keeps only the bridge's USB cable in and
// triggers updates from there (tools/oafe_console.py). The line reader, the command parser, the help text and the
// ring of recent log lines.
namespace bridge::console
{
enum class Kind : uint8_t
{
    Empty,         // a blank line: nothing
    Help,          // help
    Status,        // status: both boards' versions, official/custom, channel, WiFi/internet, mount state, network facts
    Channel,       // channel            (show) | channel stable|beta (set; `arg` the channel)
    UpdateCheck,   // update check: look up the channel's latest release (bridge and Robin)
    UpdateBridge,  // update bridge [--yes] [--downgrade]: install the channel's latest bridge image from GitHub
    UpdateRobin,   // update robin [--yes] [--downgrade] [--card]: the Robin's, from GitHub (or the card's image)
    UpdateAll,     // update all [--yes] [--downgrade]: both from the channel's latest release, the Drive first
    Progress,      // progress: both update jobs' phase and percent
    Log,           // log [n]: the last n log lines (default 20, at most kLogLines)
    Wifi,          // wifi | wifi list: the saved networks (names only, never a password) and the link
    WifiJoin,      // wifi join <name>: join a saved network now (`arg` the name)
    WifiAdd,       // wifi add <name> <password>: save a network (`arg` the name, `arg2` the password, "" = open)
    WifiForget,    // wifi forget|remove <name>: remove a saved network (`arg` the name)
    WifiScan,      // wifi scan: the networks in range (one scan, under the join cycle's gates)
    WifiOwn,       // wifi own [auto|on|off]: show, or set the Drive's Own WiFi setting (`n` 0 Auto, 1 On, 2 Off; -1 show)
    Ping,          // ping [host] [count]: ICMP echo from the Link's station (`hasIp`/`ip` the IPv4 target, else the gateway; `n` the count)
    TxPower,       // wifi txpower [dBm]: show, or set 2..20 dBm, runtime only (the WiFi driver may reset it when WiFi restarts; `status` shows the live value) (`n`; 0 = show); network diagnosis
    CamOff,        // cam off: stop the camera completely (esp_camera_deinit) until cam on; for network diagnosis
    CamOn,         // cam on: start it again (as POST /api/cam {"init":true})
    Reboot,        // reboot [--yes]
    Prime,         // prime: the controlling phone (stored or not, connected, a pending request; never its id)
    PrimeClear,    // prime clear: forget it, so the next phone to connect claims
    Unknown,       // not a command: "unknown command, try help"
    BadArgs,       // a known command with arguments it does not take: its usage line
};

struct Command
{
    Kind kind      = Kind::Empty;
    bool yes       = false;  // --yes: instead of the page's confirm
    bool downgrade = false;  // --downgrade: allow an image not newer than the installed one (with --yes)
    bool card      = false;  // update robin --card: the image kept on the card instead of GitHub
    int n          = 0;      // log: lines wanted; wifi txpower: dBm (0 = show)
    Kind about     = Kind::Empty;  // BadArgs: the command meant (its usage() line)
    char arg[33]   = "";     // channel name or WiFi network name (1..32 characters)
    char arg2[64]  = "";     // wifi add: the password (0..63 characters; validated by the saved-network rules, never printed)
    bool hasIp     = false;  // ping: an IPv4 address was given (ip), else the station's gateway
    uint8_t ip[4]  = {};
};

// ping's numbers: min/avg/max over the replies, loss over what was sent (the esp_ping callbacks feed it).
struct PingStats
{
    uint32_t sent = 0, got = 0, minMs = 0, maxMs = 0;
    uint64_t sumMs = 0;
    void reply(uint32_t ms);
    void lost() { ++sent; }
    // "10 sent, 9 received, 10% loss, min/avg/max 2/4/9 ms" (no times when nothing came back)
    void summary(char *out, size_t cap) const;
};

// One line without its line end: words split on spaces and tabs, case-sensitive, flags anywhere after the command.
Command parse(const char *line, size_t n);

// Zeroes n bytes in a way the compiler cannot drop (a line, a copy of it or a command may hold a password).
void wipe(void *p, size_t n);

// A network name from outside (a scan) made safe for the terminal: control bytes (below 0x20, 0x7F, C1 0x80..0x9F raw
// or as UTF-8) and broken UTF-8 become '?', valid UTF-8 stays; cut to cap - 1 bytes, never inside a sequence.
void printable(const char *in, char *out, size_t cap);

// A strict dotted IPv4 address ("203.0.113.9": four decimal numbers 0..255, nothing else); false when it is not one.
bool parseIp4(const char *s, uint8_t out[4]);

// The usage line of a command kind ("update drive [--yes] [--downgrade] [--card]"), "" for Empty/Unknown.
const char *usage(Kind k);
// Every command with one line each, then the rules (--yes, no passwords).
const char *helpText();

// Assembles lines from the bytes read: CR, LF or CRLF ends a line; backspace/DEL removes a character; other control
// bytes are dropped; a line longer than kMaxLine is dropped whole (overflow() then says so once).
class LineReader
{
  public:
    static constexpr size_t kMaxLine = 120;
    // True when c ended a non-overflowed line: line()/length() hold it until the next feed().
    bool feed(char c);
    const char *line() const { return buf_; }
    size_t length() const { return len_; }
    void scrub();  // wipes the last line (it may hold a password)
    bool overflow()
    {
        const bool o = overflowSeen_;
        overflowSeen_ = false;
        return o;
    }

  private:
    char buf_[kMaxLine + 1] = "";
    size_t len_         = 0;
    bool done_          = false;
    bool tooLong_       = false;
    bool overflowSeen_  = false;
    char last_          = 0;
};

// The recent log lines (`log [n]`): a fixed ring of kLogLines lines of at most kLogWidth characters (longer are cut),
// oldest overwritten. Not thread-safe: net/Log holds its lock around it.
constexpr size_t kLogLines = 48;
constexpr size_t kLogWidth = 120;
class LogRing
{
  public:
    // Appends text; every '\n' ends a line (a line without one waits for the rest); '\r' is dropped.
    void add(const char *text, size_t n);
    size_t count() const { return count_; }
    // Line i of the last `count()` lines, 0 = oldest; "" outside.
    const char *at(size_t i) const;

  private:
    void endLine();
    char lines_[kLogLines][kLogWidth + 1] = {};
    char part_[kLogWidth + 1]             = "";
    size_t partLen_                       = 0;
    size_t head_                          = 0;  // the next line written
    size_t count_                         = 0;
};
}  // namespace bridge::console
