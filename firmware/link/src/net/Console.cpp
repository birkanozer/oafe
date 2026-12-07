#include "net/Console.hpp"

#include <Arduino.h>
#include <esp_system.h>
#include <esp_wifi.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "BridgeConfig.hpp"
#include "core/Console.hpp"
#include "core/UpdateApi.hpp"
#include "core/Version.hpp"
#include "hw/Cam.hpp"
#include "hw/RobinUpdate.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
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
            // Moves the network to the top of the list (one place per step); the join cycle tries it at its next
            // round, never while a phone is on the access point.
            for (int i = 0; i < static_cast<int>(cfg::kMaxSavedNets); ++i)
            {
                const netview::Nets now = netview::readNets();
                if ((now.count && std::strcmp(now.ssid[0], c.arg) == 0) || wifi::upNet(c.arg) != NetEdit::Ok)
                    break;  // first already (no needless NVS write), or not saved
            }
            const netview::Nets nets = netview::readNets();
            if (nets.count == 0 || std::strcmp(nets.ssid[0], c.arg) != 0)
                return refused("wifi join", "not a saved network");
            outf("wifi join: %s is first in the list; the Link joins it at its next round\n", c.arg);
            return;
        }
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
}  // namespace

void poll(uint32_t nowMs, bool moving, bool quiet)
{
#if defined(OAFE_SESSIONTEST) || defined(OAFE_CARDDUMP)
    (void) nowMs, (void) moving, (void) quiet;  // these bench builds read the port themselves
#else
    for (int i = 0; i < kBytesPerPass && Serial.available() > 0; ++i)
    {
        const int b = Serial.read();
        if (b < 0)
            break;
        if (reader.feed(static_cast<char>(b)))
            run(parse(reader.line(), reader.length()), moving, quiet);
        if (reader.overflow())
            out("line too long, ignored\n");
    }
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
