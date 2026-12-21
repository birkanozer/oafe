#include "net/Console.hpp"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "BridgeConfig.hpp"
#include "core/Console.hpp"
#include "core/UpdateApi.hpp"
#include "core/Version.hpp"
#include "hw/Cam.hpp"
#include "hw/CamTemp.hpp"
#include "hw/RobinUpdate.hpp"
#include "net/Files.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Prime.hpp"
#include "net/TlsMem.hpp"
#include "net/Update.hpp"
#include "net/Wifi.hpp"
#include "net/Ws.hpp"

namespace bridge::console
{
namespace
{
constexpr int kBytesPerPass = 64;  // keeps a pass short while a paste arrives
LineReader reader;
bool rebootArmed    = false;
uint32_t rebootAtMs = 0;
bool scanWaits      = false;  // wifi scan asked: poll() prints its result once it is there
int ownWant         = -1;     // wifi own <choice>: the value to send (-1 none), then ownSent until its reply
bool ownSent        = false;
uint8_t ownNow      = 1;      // the Own WiFi setting as the Link has it (poll), and whether the Drive said so
bool ownSeen        = false;
const char *const kOwnNames[] = {"Auto", "On", "Off"};

void out(const char *s)
{
    Serial.print(s);
}

void outf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void outf(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    Serial.print(b);
}

// The network facts the stalls hunt needs: both addresses, the radio channel, the station signal, the power-save mode
// (the loop task reads the driver here, as the threading rule says).
void netLine(const netview::View &v)
{
    char sta[16], ap[16], rssi[12] = "-";
    netview::dotted(v.staIp, sta, sizeof sta);
    netview::dotted(v.apIp, ap, sizeof ap);
    if (v.staIp)
        std::snprintf(rssi, sizeof rssi, "%d dBm", static_cast<int>(v.staRssi));
    int8_t q = 0;  // the driver's units: 0.25 dBm
    char tx[16] = "-";
    if (esp_wifi_get_max_tx_power(&q) == ESP_OK)
        std::snprintf(tx, sizeof tx, "%.1f dBm", q / 4.0);
    outf("net     station %s, access point %s, channel %u, rssi %s, power save %s, tx power %s\n",
         v.staIp ? sta : "-", v.apIp ? ap : "-", static_cast<unsigned>(wifi::channel()), rssi, wifi::powerSave(), tx);
    // temperatureRead() must stay in the loop task (the core's lazy sensor init is unlocked)
    outf("chip    %.1f C, up %lu s\n", temperatureRead(), static_cast<unsigned long>(millis() / 1000));
}

void status(bool moving, bool quiet)
{
    char u[320];
    update::statusText(u, sizeof u);
    std::string r;
    robinfw::statusText(r);
    const netview::View v = netview::read();
    outf("link    %s (%s), channel %s\n", kBridgeVersion, kBridgeOfficial ? "official" : "custom build",
         updapi::channelName(update::channel()));
    outf("wifi    %s%s%s, access point %s\n", v.staIp ? "joined " : "not joined", v.sta, v.staIp ? " (internet)" : "",
         v.apIp ? "up" : "down");
    netLine(v);
    const ws::Counts w = ws::counts();
    outf("ws      clients %u, kicks outbox %lu silent %lu, refused %lu\n", static_cast<unsigned>(w.clients),
         static_cast<unsigned long>(w.kickOutbox), static_cast<unsigned long>(w.kickSilent),
         static_cast<unsigned long>(w.refused));
    const camtemp::Reading ct = camtemp::read();
    if (!ct.on)
        out("camtemp off\n");
    else if (ct.have)
        outf("camtemp %.1f C (%d mV)\n", static_cast<double>(ct.celsius), ct.mv);
    else
        outf("camtemp no reading (%d mV)\n", ct.mv);
    outf("mount   %s\n", moving ? "moving" : quiet ? "quiet" : "busy (a client, a session or a job)");
    out("update  ");
    out(u);
    out("\n");
    out("drive   ");
    out(r.c_str());
    out("\n");
    char m[160];
    tlsmem::describe(m, sizeof m);  // what an HTTPS session can get (firmware/link/CLAUDE.md "Internal RAM and TLS")
    outf("memory  %s\n", m);
    if (!kBridgeOfficial)
        out("note    custom build: WiFi updates are refused; update with the installer (USB)\n");
}

// ping: esp_ping runs in its own task (2 KB stack, gone with the run). Its callbacks only count and queue; the loop task
// prints (Serial and the loop's state stay the loop's), so the console never waits on a reply. One run at a time.
constexpr uint8_t kPingQ = 16;  // replies waiting for the loop; one a second, so a stalled loop would have to lose 16 s
struct PingEv
{
    uint16_t seq;
    int32_t ms;  // -1: no reply
    uint32_t bytes;
    uint8_t ttl;
};
PingEv pingQ[kPingQ];
uint8_t pingHead = 0, pingTail = 0;  // pingTail..pingHead (modulo kPingQ, one slot kept free)
PingStats pingStats;
bool pingEnded = false;
bool pingRunning = false;
esp_ping_handle_t pingHdl = nullptr;
uint8_t pingTarget[4];
portMUX_TYPE pingLock = portMUX_INITIALIZER_UNLOCKED;

void pingEvent(esp_ping_handle_t h, bool ok)
{
    PingEv e{};
    esp_ping_get_profile(h, ESP_PING_PROF_SEQNO, &e.seq, sizeof e.seq);
    e.ms = -1;
    if (ok)
    {
        uint32_t t = 0;
        esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &t, sizeof t);
        esp_ping_get_profile(h, ESP_PING_PROF_SIZE, &e.bytes, sizeof e.bytes);
        esp_ping_get_profile(h, ESP_PING_PROF_TTL, &e.ttl, sizeof e.ttl);
        e.ms = static_cast<int32_t>(t);
    }
    portENTER_CRITICAL(&pingLock);
    if (ok)
        pingStats.reply(static_cast<uint32_t>(e.ms));
    else
        pingStats.lost();
    if (static_cast<uint8_t>((pingHead + 1) % kPingQ) != pingTail)
    {
        pingQ[pingHead] = e;
        pingHead        = (pingHead + 1) % kPingQ;
    }
    portEXIT_CRITICAL(&pingLock);
}

void pingStart(const Command &c)
{
    if (pingRunning)
        return out("ping: refused: a run is still going\n");
    // The raw socket is held for the whole run (up to a minute): not while a transfer needs the socket budget.
    if (update::running() || robinfw::busy() || files::busy())
        return out("ping: refused: an update or a file transfer runs\n");
    if (!netview::read().staIp)
        return outf("ping: refused: station not joined (wifi, wifi join <name>)\n");
    if (c.hasIp)
        std::memcpy(pingTarget, c.ip, 4);
    else
    {
        const IPAddress g = WiFi.gatewayIP();
        if (g == IPAddress(0, 0, 0, 0))
            return out("ping: refused: no gateway\n");
        for (int i = 0; i < 4; ++i)
            pingTarget[i] = g[i];
    }
    esp_ping_config_t pc = ESP_PING_DEFAULT_CONFIG();
    pc.count              = static_cast<uint32_t>(c.n);
    IP_ADDR4(&pc.target_addr, pingTarget[0], pingTarget[1], pingTarget[2], pingTarget[3]);
    esp_ping_callbacks_t cbs = {};
    cbs.on_ping_success      = [](esp_ping_handle_t h, void *) { pingEvent(h, true); };
    cbs.on_ping_timeout      = [](esp_ping_handle_t h, void *) { pingEvent(h, false); };
    cbs.on_ping_end          = [](esp_ping_handle_t, void *)
    {
        portENTER_CRITICAL(&pingLock);
        pingEnded = true;
        portEXIT_CRITICAL(&pingLock);
    };
    pingStats = PingStats{};
    pingHead = pingTail = 0;
    pingEnded           = false;
    if (esp_ping_new_session(&pc, &cbs, &pingHdl) != ESP_OK)
        return out("ping: refused: could not start (out of memory or sockets)\n");
    pingRunning = true;
    esp_ping_start(pingHdl);
    outf("ping %u.%u.%u.%u: %d x, one a second\n", pingTarget[0], pingTarget[1], pingTarget[2], pingTarget[3], c.n);
}

// Prints what the callbacks queued; after the last reply the summary, and the session is deleted (its task ends itself).
void pingPump()
{
    while (pingRunning)
    {
        PingEv e;
        bool have, ended;
        portENTER_CRITICAL(&pingLock);
        have = pingTail != pingHead;
        if (have)
        {
            e        = pingQ[pingTail];
            pingTail = (pingTail + 1) % kPingQ;
        }
        ended = pingEnded;
        portEXIT_CRITICAL(&pingLock);
        if (have)
        {
            if (e.ms < 0)
                outf("  seq=%u timeout\n", static_cast<unsigned>(e.seq));
            else
                outf("  %u bytes from %u.%u.%u.%u: seq=%u time=%ld ms ttl=%u\n", static_cast<unsigned>(e.bytes), pingTarget[0],
                     pingTarget[1], pingTarget[2], pingTarget[3], static_cast<unsigned>(e.seq), static_cast<long>(e.ms),
                     static_cast<unsigned>(e.ttl));
            continue;
        }
        if (!ended)
            return;
        char sum[96];
        pingStats.summary(sum, sizeof sum);
        outf("ping: %s\n", sum);
        esp_ping_delete_session(pingHdl);
        pingRunning = false;
    }
}

const char *editWhy(NetEdit r)
{
    switch (r)
    {
        case NetEdit::Invalid: return "invalid (name 1..32 characters; password empty or 8..63 printable ASCII)";
        case NetEdit::Full: return "the list is full (wifi forget one first)";
        case NetEdit::Unknown: return "not a saved network";
        case NetEdit::Last: return "the only network while Own WiFi is Off";
        default: return "could not store it";
    }
}

void refused(const char *what, const char *err)
{
    outf("%s: refused: %s\n", what, err);
    if (std::strcmp(err, "custom") == 0)
        out("  custom build: update with the installer over USB\n");
    else if (std::strcmp(err, "offline") == 0)
        out("  no internet: join a saved network first (wifi, wifi join <name>)\n");
    else if (std::strcmp(err, "mount busy") == 0)
        out("  the mount moves or tracks, or a session, solve, guiding or autofocus runs: stop it first\n");
}

void run(const Command &c, bool moving, bool quiet)
{
    switch (c.kind)
    {
        case Kind::Empty:
            return;
        case Kind::Help:
            out(helpText());
            return;
        case Kind::Status:
            status(moving, quiet);
            return;
        case Kind::Channel:
            if (c.arg[0])
            {
                updapi::Channel ch;
                if (updapi::parseChannel(c.arg, std::strlen(c.arg), ch))
                    update::setChannel(ch);
            }
            outf("channel %s\n", updapi::channelName(update::channel()));
            return;
        case Kind::UpdateCheck:
        {
            // The Robin's check looks the channel's release up for both boards (it sets the bridge's latest too); both
            // at once would collide on the one outbound slot. Without a Robin answering, the bridge's own check.
            const char *st = nullptr, *e = nullptr;
            std::string r;
            robinfw::statusText(r);
            if (r.find("\"robin\":null") == std::string::npos && (e = robinfw::startJob(true, true, false, &st)) == nullptr)
                return out("update check: started (Link and Drive); see progress\n");
            if ((e = update::consoleStart(false, false)) != nullptr)
                return refused("update check", e);
            out("update check: started (Link); see progress\n");
            return;
        }
        case Kind::UpdateBridge:
            if (!kBridgeOfficial)
                return refused("update link", "custom");
            if (!c.yes)
            {
                outf("update link: would install the newest %s release from GitHub and restart the Link.\n"
                     "  add --yes to go ahead (--downgrade to allow an older or equal version)\n",
                     updapi::channelName(update::channel()));
                return;
            }
            if (const char *e = update::consoleStart(true, c.downgrade))
                return refused("update link", e);
            out("update link: started; see progress (the Link restarts once the mount is quiet)\n");
            return;
        case Kind::UpdateRobin:
        {
            if (!c.yes)
            {
                outf("update drive: would back up the settings, then install %s through the OAFE loader.\n"
                     "  add --yes to go ahead (--downgrade to allow an older or equal version)\n",
                     c.card ? "the image kept on the card" : "the newest release of the channel from GitHub");
                return;
            }
            const char *st = nullptr;
            if (const char *e = robinfw::startJob(false, !c.card, c.downgrade, &st))
                return refused("update drive", e);
            out("update drive: started; see progress\n");
            return;
        }
        case Kind::UpdateAll:
        {
            if (!c.yes)
            {
                outf("update all: would install the newest %s release on the Link and the Drive:\n",
                     updapi::channelName(update::channel()));
                out("  both images downloaded first, then the Drive (settings backup, OAFE loader), then the Link restarts.\n"
                    "  A part already on that release is skipped.\n"
                    "  add --yes to go ahead (--downgrade to allow going back to an older release)\n");
                return;
            }
            const char *st = nullptr;
            if (const char *e = robinfw::startAll(c.downgrade, &st))
                return refused("update all", e);
            out("update all: started; see progress (\"all\": step, name, percent)\n");
            return;
        }
        case Kind::Progress:
        {
            char u[320];
            update::statusText(u, sizeof u);
            std::string r;
            robinfw::statusText(r);
            out("link   ");
            out(u);
            out("\n");
            out("drive  ");
            out(r.c_str());
            out("\n");
            return;
        }
        case Kind::Log:
        {
            const size_t n = blog::count(), want = static_cast<size_t>(c.n);
            char line[kLogWidth + 1];
            for (size_t i = n > want ? n - want : 0; i < n; ++i)
                if (blog::line(i, line, sizeof line))
                    outf("%s\n", line);
            return;
        }
        case Kind::Wifi:
        {
            const netview::Nets nets = netview::readNets();
            const netview::View v    = netview::read();
            outf("saved networks (%u, in join order; passwords are never shown):\n", static_cast<unsigned>(nets.count));
            for (uint8_t i = 0; i < nets.count; ++i)
                outf("  %s%s\n", nets.ssid[i], (v.staIp && std::strcmp(nets.ssid[i], v.sta) == 0) ? "  (joined)" : "");
            outf("access point %s\n", v.apIp ? "up" : "down");
            netLine(v);
            return;
        }
        case Kind::WifiJoin:
        {
            // As the LCD's Saved networks: the network goes first, and a link to another one is dropped for a round
            // once the mount rests (net/Wifi joinNet). With the access point up and a phone on it nothing joins yet.
            const netview::View v = netview::read();
            if (v.staIp && std::strcmp(v.sta, c.arg) == 0)
                return outf("wifi join: already joined to %s\n", c.arg);
            if (const NetEdit r = wifi::joinNet(c.arg); r != NetEdit::Ok)
                return outf("wifi join: refused: %s\n", editWhy(r));
            outf("wifi join: %s is first in the list; the Link joins it at its next round (once the mount rests)\n", c.arg);
            return;
        }
        case Kind::WifiScan:
            if (const char *why = wifi::scanAsk())
                return refused("wifi scan", why);
            scanWaits = true;
            out("wifi scan: scanning (a few seconds)\n");
            return;
        case Kind::WifiOwn:
            if (c.n < 0)
                return outf("own wifi: %s%s (the Drive's setting: its LCD, Settings > Network)\n", kOwnNames[ownNow < 3 ? ownNow : 1],
                            ownSeen ? "" : ", assumed: no answer from the Drive");
            if (!ownSeen)
                return refused("wifi own", "no answer from the Drive (it keeps the setting)");
            ownWant = c.n;
            ownSent = false;
            return;
        case Kind::WifiAdd:
        {
            // The page's save (SavedNets rules, same list and NVS blob): a known name gets the new password, a new one
            // goes last. The password is never printed or logged, here or in the log.
            const NetEdit r = wifi::putNet(c.arg, c.arg2);
            if (r != NetEdit::Ok)
                return outf("wifi add: refused: %s\n", editWhy(r));
            outf("wifi add: saved %s (%u of %u); the Link tries it at its next round, wifi join %s puts it first\n", c.arg,
                 static_cast<unsigned>(netview::readNets().count), static_cast<unsigned>(cfg::kMaxSavedNets), c.arg);
            return;
        }
        case Kind::WifiForget:
        {
            const netview::View v = netview::read();
            const bool inUse      = v.staIp && std::strcmp(c.arg, v.sta) == 0;
            const NetEdit r       = wifi::removeNet(c.arg);
            if (r != NetEdit::Ok)
                return outf("wifi forget: refused: %s\n", editWhy(r));
            outf("wifi forget: removed %s (%u left)%s\n", c.arg, static_cast<unsigned>(netview::readNets().count),
                 inUse ? "; the station drops it in a moment" : "");
            return;
        }
        case Kind::Ping:
            pingStart(c);
            return;
        case Kind::TxPower:
            if (c.n > 0)
            {
                const esp_err_t e = esp_wifi_set_max_tx_power(static_cast<int8_t>(c.n * 4));
                blog::printf("wifi: tx power %d dBm by console (%s)\n", c.n, esp_err_to_name(e));
            }
            netLine(netview::read());
            return;
        case Kind::CamOff:
            if (const char *why = cam::requestOff())
                return refused("cam off", why);
            out("cam off: asked; the camera task prints the result (log)\n");
            return;
        case Kind::CamOn:
            cam::requestOn();
            blog::printf("cam: on by console\n");
            return;
        case Kind::Prime:
        {
            const prime::View v = prime::view();
            if (!v.has)
                return out("prime: none stored; the next phone to connect takes control (every phone controls meanwhile)\n");
            outf("prime: a phone is stored, %s", v.live ? "connected" : "not connected");
            if (v.pending)
                outf("; another phone asks for control (%lu s left)", static_cast<unsigned long>(v.left));
            out("\n");
            return;
        }
        case Kind::PrimeClear:
            prime::clear();
            blog::printf("prime: cleared by console\n");
            out("prime: forgotten; the next phone to connect takes control\n");
            return;
        case Kind::Reboot:
            if (!c.yes)
                return out("reboot: add --yes to restart the Link (it waits until the mount is quiet)\n");
            rebootArmed = true;
            out("reboot: once the mount is quiet and no controller update runs\n");
            return;
        case Kind::BadArgs:
            outf("usage: %s\n", usage(c.about));
            return;
        case Kind::Unknown:
        default:
            out("unknown command, try help\n");
            return;
    }
}

// The scan's result, once: strongest first, names made safe for the terminal (a neighbour's name is outside input).
void scanPump()
{
    const wifi::Seen *s = nullptr;
    const int n         = scanWaits ? wifi::scanTake(s) : -1;
    if (n == -1)
        return;
    scanWaits = false;
    if (n == -2)
        return out("wifi scan: the scan failed or was cut (the mount moved, or a phone came onto the Link's own WiFi); try again\n");
    outf("wifi scan: %d network%s in range (strongest first%s):\n", n, n == 1 ? "" : "s", n == wifi::kSeenMax ? ", the first only" : "");
    const netview::Nets saved = netview::readNets();
    for (int i = 0; i < n; ++i)
    {
        char name[33];
        printable(s[i].ssid, name, sizeof name);
        bool isSaved = false;
        for (uint8_t k = 0; k < saved.count && !isSaved; ++k)
            isSaved = std::strcmp(saved.ssid[k], s[i].ssid) == 0;
        outf("  %4d dBm  ch %2u  %-7s %s%s\n", static_cast<int>(s[i].rssi), static_cast<unsigned>(s[i].channel),
             s[i].open ? "open" : "secured", name, isSaved ? "  (saved)" : "");
    }
}
}  // namespace

size_t nextCommand(char *cmd, size_t cap)
{
    if (ownWant < 0 || ownSent)
        return 0;
    const int n = std::snprintf(cmd, cap, ":XCS4,%d#", ownWant);
    if (n <= 0 || static_cast<size_t>(n) >= cap)
        return 0;
    ownSent = true;
    return static_cast<size_t>(n);
}

void onReply(const char *p, size_t n)
{
    const bool ok = n == 2 && p[0] == '1' && p[1] == '#';
    if (ownWant >= 0)
        outf(ok ? "wifi own: the Drive stores %s\n" : "wifi own: the Drive refused %s\n", kOwnNames[ownWant]);
    ownWant = -1;
    ownSent = false;
}

void noReply()
{
    if (ownWant >= 0)
        out("wifi own: no answer from the Drive; nothing changed\n");
    ownWant = -1;
    ownSent = false;
}

void poll(uint32_t nowMs, bool moving, bool quiet, uint8_t own, bool ownKnown)
{
    ownNow  = own;
    ownSeen = ownKnown;
#if defined(OAFE_SELFTEST) || defined(OAFE_SESSIONTEST) || defined(OAFE_CARDDUMP)
    (void) nowMs, (void) moving, (void) quiet;  // these bench builds read the port themselves
#else
    for (int i = 0; i < kBytesPerPass && Serial.available() > 0; ++i)
    {
        const int b = Serial.read();
        if (b < 0)
            break;
        if (reader.feed(static_cast<char>(b)))
        {
            Command cmd = parse(reader.line(), reader.length());
            run(cmd, moving, quiet);
            wipe(&cmd, sizeof cmd);  // a wifi add line holds a password: every copy goes
            reader.scrub();
        }
        if (reader.overflow())
        {
            out("line too long, ignored\n");
            reader.scrub();  // the dropped line's first characters are still in the buffer
        }
    }
    pingPump();
    scanPump();
    // Never in the middle of a controller update: a restart after its START leaves the Robin in its loader with no app.
    if (rebootArmed && quiet && !robinfw::busy() && nowMs - rebootAtMs > 500)
    {
        out("reboot\n");
        Serial.flush();
        esp_restart();
    }
    if (!rebootArmed)
        rebootAtMs = nowMs;
#endif
}
}  // namespace bridge::console
