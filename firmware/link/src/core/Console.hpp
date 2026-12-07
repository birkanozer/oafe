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
    Wifi,          // wifi: the saved networks (names only, never a password) and the link
    WifiJoin,      // wifi join <name>: join a saved network now (`arg` the name)
    TxPower,       // wifi txpower [dBm]: show, or set 2..20 dBm, runtime only (the WiFi driver may reset it when WiFi restarts; `status` shows the live value) (`n`; 0 = show); network diagnosis
    CamOff,        // cam off: stop the camera completely (esp_camera_deinit) until cam on; for network diagnosis
    CamOn,         // cam on: start it again (as POST /api/cam {"init":true})
    Reboot,        // reboot [--yes]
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
};

// One line without its line end: words split on spaces and tabs, case-sensitive, flags anywhere after the command.
Command parse(const char *line, size_t n);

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
