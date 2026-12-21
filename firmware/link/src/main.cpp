#include <Arduino.h>
#include <LittleFS.h>
#include <aes/esp_aes.h>
#include <esp_crypto_lock.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "BridgeConfig.hpp"
#include "core/Arbiter.hpp"
#include "core/ClockSync.hpp"
#include "core/FocusApi.hpp"
#include "core/Guide.hpp"
#include "core/Push.hpp"
#include "core/Solve.hpp"
#include "core/Version.hpp"
#include "core/XnPoller.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Catalog.hpp"
#include "hw/Focus.hpp"
#include "hw/Frame.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/RobinUart.hpp"
#include "hw/RobinUpdate.hpp"
#include "hw/Sd.hpp"
#include "hw/Darks.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "hw/TempLog.hpp"
#include "net/Console.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Prime.hpp"
#include "net/Sntp.hpp"
#include "net/Tcp4030.hpp"
#include "net/TlsMem.hpp"
#include "net/Update.hpp"
#include "net/Wifi.hpp"
#include "net/Ws.hpp"
#ifdef OAFE_SELFTEST
#include "selftest/SelfTest.hpp"
#endif
#ifdef OAFE_SESSIONTEST
#include "selftest/SessionRun.hpp"
#endif
#ifdef OAFE_CARDDUMP
namespace bridge::carddump
{
void begin();  // selftest/CardDump.cpp: bench file copy to the PC over USB
}
#endif

// Everything below runs in the Arduino loop task: arbiter, framers, poller and WiFi glue are single-threaded. The HTTP
// server task reaches them only through net/Ws (byte queue) and net/Http (one pending WiFi request).
namespace
{
using namespace bridge;

constexpr uint32_t kStateMs = 50;  // NetState refresh for the polls and the server's view

RobinUart robin;
OwnWifi ownWifi = OwnWifi::On;  // assumed until the first :XNG# answer (the Drive's default is Auto since v0.20; a Link with no Drive stays On) (B6 note)
bool ownWifiKnown = false;      // the first :XNG# answer came: until then (5 s at most) the policy raises no access point
// The bridge's own command in flight: an :XNG# reply is the Own WiFi setting, an :XNF reply the LCD's focus orders, an
// :XU# reply the mount state; a Clock reply to the SNTP clock push
// (core/ClockSync), a Solve reply to the plate solver (hw/Solve), a Fw reply to the controller update (hw/RobinUpdate),
// an Ra/Dec reply (:GR#/:GD#, sent only while a page subscribes to the mnt push or guiding runs) to the mount view, a Site reply (:Gg#)
// to the night rule's longitude (core/ClockSync SiteRead), a C reply (:XNC) to the LCD's network orders, a Console reply
// to the USB console's wifi own (:XCS).
enum class Poll : uint8_t { Other, G, F, U, Clock, Solve, Fw, Ra, Dec, Site, C, Console };
Poll lastPoll   = Poll::Other;
bool focusOn    = false;  // the bridge drives the focus motor and answers :F... itself
Poll unanswered = Poll::Other;  // a command whose reply someone waits for went out and no reply came yet
uint32_t stopsSeen = 0;         // Arbiter::stops() at the last pass: a new STOP ends a plate solve
uint32_t focusZeros = 0;        // focus::zeroCount() already known to the Drive: a newer one sends :XNZ# (its Focus home)
bool driveLocks     = false;    // the last :XU# had the setup lock field (a v0.20 Drive): only it takes :XNZ# and :XNP
bool driveStopField = false;    // the last :XU# had the STOP count (field 19): only such a Drive takes :XNZ0#
bool focusUnsetSent = false;    // :XNZ0# went once this Link boot: the Drive's Focus home is not ours any more
int32_t focusScaleSent = 0;     // the focus half steps per mm (* 10) the Drive was told with :XNP<n>#; 0 = tell it
bool xuLost            = false; // an :XU# went unanswered: the Drive may have restarted (it forgets :XNP)
// One :XU# owner: the poller's poll (XnPoller::nextUi, every cfg::kXuPollMs) is the only :XU# the bridge sends. Every
// reply feeds the update gate (robinMotion). A module that needs the mount state newer than its own trigger (a guide
// pulse: tracking?; the SNTP clock push: clock unset?; the plate solver's
// RA turn: stopped yet?) asks for it (xuWanted): the poll goes at once (XnPoller::uiNow), and the reply (or its loss)
// goes to the modules that were waiting when that poll went out, not to one that asked later.
RobinMotion robinMotion;  // the Robin's own moving state, from :XU#
LcdStarts lcdStarts;      // the Drive's LCD-move starts, from :XU# field 22 (hw/Solve run gates, guiding's pause)
DriveStops driveStops;    // the Drive's STOPs the Link did not write, from :XU# field 19 (hw/Solve run gates)
netview::Mount mount{};   // the last :XU#, :GR#, :GD# replies for the mnt push (net/NetView)
enum : uint8_t { kXuGuide = 1, kXuClock = 4, kXuSolve = 8 };
uint8_t xuWaiters = 0;      // who the :XU# in flight answers
uint32_t xuSentMs = 0;      // when the :XU# in flight went out (automatic guiding counts only replies to polls after a move)
bool guideWaitsXu = false;  // a guide pulse was asked (guide::ask) and waits for the mount state
uint32_t guideId  = 0;      // that pulse
// The motor as the LX200 focus commands see it: every halt among them (:FQ#, :Fn Q#, and :Q# through the responder's
// stopAll) also ends an autofocus run. The arbiter has one local responder slot, so the chain lives here.
struct LxFocus : FocusPort
{
    FocusPort &m = focus::port();
    void moveBy(int32_t s) override { m.moveBy(s); }
    void moveTo(int32_t p) override { m.moveTo(p); }
    void run(int8_t d) override { m.run(d); }
    void stop() override
    {
        m.stop();
        autofocus::stop();
    }
    void setRate(int r) override { m.setRate(r); }
    void setPosition(int32_t p) override { m.setPosition(p); }
    void setBacklash(int32_t n) override { m.setBacklash(n); }
    void setScale(const FocusScale &s) override { m.setScale(s); }
    FocusState state() override { return m.state(); }
} lxFocus;
FocusResponder focusResponder(lxFocus);

struct Sink : ClientSink
{
    void reply(ClientId c, const char *p, size_t n) override;
    void kick(ClientId c) override
    {
        if (ws::owns(c))
            ws::kick(c);
        else if (tcp4030::owns(c))
            tcp4030::kick(c);
    }
} sink;

Arbiter arbiter(robin, sink);
XnPoller poller;
NetState net{};  // refreshState(): the polls' WiFi state, the saved list and the channel (the :XNC reply reads it too)
ClockSync clockSync;  // the Robin's clock from SNTP when no phone sets it
SiteRead siteRead;    // the site longitude (:Gg#) for the card's night rule

// A guide pulse the mount confirmed tracking for: both axes at once (the firmware times them separately).
void sendPulse(const GuidePulse &p)
{
    char cmd[16];
    size_t n;
    if ((n = guidePulseCmd(true, p.raMs, cmd, sizeof(cmd))) > 0)
        arbiter.submit(0, cmd, n);
    if ((n = guidePulseCmd(false, p.decMs, cmd, sizeof(cmd))) > 0)
        arbiter.submit(0, cmd, n);
}

// Every client command passes here at submit (Arbiter::setWatch): a STOP, GoTo, park, home, jog or tracking off ends a
// guiding run (automatic guiding then pauses or waits: core/Guide GuideAuto), and the bridge's guide pulses still queued
// go with it.
void watchClient(const char *cmd, size_t len)
{
    siteRead.onClient(cmd, len);  // a client's :Sg: read the longitude again once it is done
    const GuideCmd c = guideCmdOf(cmd, len);
    if (c == GuideCmd::None)
        return;
    const bool ran = guide::running();
    guide::command(c);  // never waits for the guider's mutex
    if (ran && c != GuideCmd::TrackOn)
        arbiter.dropMotionOf(0);
}

void onXu(const char *p, size_t n, uint32_t now)  // p == nullptr: the :XU# in flight got no reply
{
    const uint8_t w = xuWaiters;
    xuWaiters       = 0;
    if (p)  // the mnt push: the reply text and its time; a lost reply leaves the age growing
    {
        std::snprintf(mount.xu, sizeof(mount.xu), "%.*s", static_cast<int>(n), p);
        mount.xuMs = now ? now : 1;  // 0 means "none yet"
        netview::publishMount(mount);
    }
    if (!p)
    {
        xuLost = true;  // tell it :XNP again, but only once it answers (a silent Drive must not get one per pass)
        poller.driveNets(kNoNetsField);  // a deaf Drive (or none) gets no :XNC / :XNS until it answers with field 20
    }
    else if (xuLost)
    {
        xuLost         = false;
        focusScaleSent = 0;
        siteRead.again();  // the Drive may have restarted (a site set on its LCD meanwhile)
    }
    bool lcdNew = false;  // this reply showed an LCD move start (field 22 counted up), whether or not lcd read 1
    if (p)  // a v0.19 Drive (no lock field) gets no :XNZ# (each would cost it a reply cap)
    {
        XuMotors xm{};
        const bool xuOk = lxParseXuMotors(p, n, xm);
        driveLocks      = xuOk && xm.lock != 0;
        driveStopField  = xuOk && xm.stops >= 0;
        poller.driveNets(xuOk ? xm.nets : kNoNetsField);  // field 20: the LCD's saved networks and update channel
        driveStops.onXu(xuOk ? xm.stops : -1, arbiter.driveQ());  // before solve::onXu below hands this reply over
        solve::noteDriveStops(driveStops.count());
        lcdNew = lcdStarts.onXu(xuOk ? xm.lcdn : -1);
        solve::noteLcdStarts(lcdStarts.count());  // before solve::onXu below, as the STOP count
        siteRead.onXu(xuOk ? xm.siteSet : -1);  // the longitude counts only while the Drive says a site is set
        netview::publishSite(siteRead.site());
        if (clockSync.observeXu(p, n))  // the Drive reset with the Link up: its clock is unset again, set it once more
        {
            arbiter.clearClientClock();
            siteRead.onDriveReset();  // a site set on its LCD before this poll showed no flag change: read it again
            solve::pointingDriveReset();  // its pointing model went with it: the points go too
        }
        solve::pointingXu(xuOk ? xm.pmEpoch : -1, xuOk ? xm.state : -1);  // the geometry epoch (m25)
    }
    uint8_t st;
    if (p && parseXuState(p, n, st))  // "#" alone (no LCD UI): nothing known, the stale rule lets it go
        robinMotion.onState(st, now);
    XuMount gm = p ? guideXuMount(p, n) : XuMount::Unknown;
    if (lcdNew && gm != XuMount::Unknown)
        gm = XuMount::Lcd;  // an LCD step that began and ended between two polls: guiding pauses for it all the same
    guide::mountState(gm, xuSentMs);  // automatic guiding: moves, STOPs, tracking
    frame::onXu(p, n, arbiter.interventions(), arbiter.gotos());  // a GoTo's end: the automatic Centre on target
    if (w & kXuGuide)
    {
        guideWaitsXu = false;
        GuidePulse g;  // no reply: no pulse (the guider stops with "norobin"); not tracking: it stops too
        if (guide::confirm(guideId, p != nullptr, p && guideMountTracking(p, n), now, g))
            sendPulse(g);  // queued behind nothing of the bridge's; clients' commands still go first
    }
    if (w & kXuClock)
    {
        if (p)
            clockSync.reply(p, n, now);
        else
            clockSync.noReply(now);
    }
    if (w & kXuSolve)
        solve::onXu(p, n);
}

uint8_t xuWanted()
{
    return (guideWaitsXu ? kXuGuide : 0) | (clockSync.wantsXu() ? kXuClock : 0) |
           (solve::wantsXu() ? kXuSolve : 0);
}

void Sink::reply(ClientId c, const char *p, size_t n)
{
    if (c == 0)
    {
        OwnWifi o;
        FocusOrders f;
        NetOrders no;
        if (lastPoll == Poll::Solve)
        {
            unanswered = Poll::Other;
            solve::onReply(p, n);
        }
        else if (lastPoll == Poll::Fw)
        {
            unanswered = Poll::Other;
            robinfw::onReply(p, n);
        }
        else if (lastPoll == Poll::Console)
        {
            unanswered = Poll::Other;
            console::onReply(p, n);
        }
        else if (lastPoll == Poll::Clock)
        {
            unanswered = Poll::Other;
            clockSync.reply(p, n, millis());
        }
        else if (lastPoll == Poll::Site)
        {
            unanswered = Poll::Other;
            siteRead.reply(p, n, millis());
            netview::publishSite(siteRead.site());
        }
        else if (lastPoll == Poll::G && parseXng(p, n, o))
        {
            ownWifi      = o;
            ownWifiKnown = true;
        }
        else if (lastPoll == Poll::C && parseXnc(p, n, no))  // the LCD's orders (Settings > Network, System)
        {
            if (no.channel != poller.channelSent())  // its pick; an echo of what went out changes nothing
                update::setChannel(no.channel ? updapi::Channel::Beta : updapi::Channel::Stable);
            // a join of the list the Drive showed: the tag must still be this one (a phone may have edited it since)
            if (no.join >= 0 && no.join < net.saved && no.tag == static_cast<int>(poller.netsTag(net)))
            {
                blog::printf("wifi: join of saved network %d asked on the LCD\n", no.join + 1);  // names stay out of the log
                wifi::joinNet(net.savedSsid[no.join]);
            }
        }
        else if (lastPoll == Poll::U)
        {
            unanswered = Poll::Other;
            // RA/DEC follow while a page shows the mnt push, or while guiding runs or calibrates (its RA rates follow
            // cos(DEC), hw/Guide reads the DEC from the mount view)
            const bool pos = ws::subscribed(push::Mnt) || guide::running() || guide::calibrating();
            poller.uiAnswered(pos, millis());
            if (!pos)
                mount.ra[0] = mount.dec[0] = '\0';  // not read meanwhile: a page subscribing later gets none, not old ones
            onXu(p, n, millis());
        }
        else if (lastPoll == Poll::Ra || lastPoll == Poll::Dec)
        {
            char *to = lastPoll == Poll::Ra ? mount.ra : mount.dec;
            std::snprintf(to, sizeof(mount.ra), "%.*s", static_cast<int>(n), p);
            netview::publishMount(mount);
            if (lastPoll == Poll::Dec)
                ws::pushNow(push::Mnt);  // the pair is complete: out now, not at the next push round
        }
        else if (lastPoll == Poll::F)
        {
            unanswered = Poll::Other;
            const bool ok = parseXnf(p, n, f);
            poller.focusAnswered(ok && (f.stop || f.zero || f.move != 0), millis());  // an order keeps :XNF fast
            if (ok)  // stop, then zero, then the move (core/XnPoller.hpp)
            {
                FocusPort &m = focus::port();
                if (f.stop)
                {
                    m.stop();
                    autofocus::stop();  // the LCD's STOP ends an autofocus run too
                }
                if (f.zero)
                {
                    m.setPosition(0);
                    focusZeros = focus::zeroCount();  // the LCD's own zero: the Drive set its Focus home already
                }
                if (f.move)
                    m.moveBy(f.move);
            }
        }
        return;
    }
    const bool sent = ws::owns(c) ? ws::reply(c, p, n) : tcp4030::owns(c) ? tcp4030::reply(c, p, n) : true;
    if (!sent)  // a lost reply would shift every later one: end the client; the arbiter sends nothing more of it
    {
        arbiter.kicked(c);
        kick(c);
    }
}
uint32_t stateMs = 0;
}  // namespace

namespace bridge
{
RobinUart &robinUart()
{
    return robin;
}
}  // namespace bridge

namespace
{

void refreshState(uint32_t now)
{
    if (now - stateMs < kStateMs && stateMs != 0)
        return;
    stateMs = now;
    net     = wifi::state();
    net.channel = update::channel() == updapi::Channel::Beta ? 1 : 0;
    netview::View v{};
    v.mode = net.mode;
    v.ip   = net.ipv4;
    std::memcpy(v.ssid, net.ssid, sizeof(v.ssid));
    v.defaultPass = wifi::defaultApPass();
    v.defaultPassIgnored = wifi::defaultPassIgnored();
    v.staIp       = wifi::staIp();
    sntp::poll(v.staIp != 0);  // SNTP starts once the station first has an address
    std::strncpy(v.sta, wifi::staSsid(), sizeof(v.sta) - 1);
    v.apIp        = wifi::apIp();
    v.staRssi     = wifi::staRssi();
    v.join        = wifi::joinPhase();
    netview::publish(v);
}
}  // namespace

void setup()
{
    // USB CDC log: a PC that holds the port without reading it (monitor closed, cable still in) made every print block
    // up to 20 x the TX timeout (100 ms default: 2 s), in whichever task printed (httpd error logs included; seen in the
    // self-test). A 2 ms timeout caps that at 40 ms and then drops; the 4 KB ring takes bursts while the host reads.
    Serial.setTxBufferSize(4096);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(2);
    poller.seedTag(esp_random());  // the saved-list tag starts elsewhere each boot: a Drive may hold the last boot's
    // The console's write locks (UART and USB-JTAG VFS) are created at the first stdout write: an IDF error log during
    // an HTTPS loan (esp-tls "select() timeout") put both in the RAW DMA reserve's hole for good (bench 2026-12-10,
    // heap hooks). Created now, before the reserve is taken.
    std::fputs("\n", stdout);
    std::fflush(stdout);
    // Same for the lazy locks of the first HTTPS session: the MPI and SHA/AES hardware locks (the first certificate
    // key check took the MPI lock inside the hole for good, bench 2026-12-11) and newlib's time locks (time() in the
    // certificate date check).
    esp_crypto_mpi_lock_acquire();
    esp_crypto_mpi_lock_release();
    esp_crypto_sha_aes_lock_acquire();
    esp_crypto_sha_aes_lock_release();
    // ... and the AES interrupt (esp_aes_init) and the SHA/AES shared GDMA channels (crypto_shared_gdma_init, at the
    // first SHA over SHA_DMA_MODE_THRESHOLD, 256 B, or the first AES operation): made once and never freed; with the
    // live view down for a session its GDMA group goes too and would be made again there.
    {
        esp_aes_context aes;
        esp_aes_init(&aes);
        esp_aes_free(&aes);
        uint8_t block[512] = {};  // DMA mode: above the 256 B threshold
        uint8_t digest[32];
        mbedtls_sha256(block, sizeof(block), digest, 0);
    }
    (void)time(nullptr);
    tlsmem::begin();  // mbedTLS's big blocks to PSRAM, before the WiFi supplicant or any HTTPS session uses it
    mem::reserveBegin();  // the RAW init's DMA block, before NVS, WiFi, httpd and the tasks split the internal heap
    tlsmem::log("boot");
    optics::begin();  // the optics settings from NVS, before anything reads the pixel scale; before wifi::begin (which
                      // writes the hotspot list on a fresh Link): the upgrade check looks at keys earlier firmware left
    camtemp::setup();  // the camera temperature sensor's setting (NVS)
    templog::begin();  // the temperature log's ring and card writer (off when out of memory)
    prime::begin();   // the controlling phone from NVS, before the first WebSocket upgrade
    robin.begin();
    update::begin();   // the update channel from NVS
    robinfw::begin();  // controller updates through the OAFE loader (its locks before the first HTTP request)
    wifi::begin();
    tlsmem::log("wifi up");
    const bool fs   = LittleFS.begin(true, "/littlefs", 10, "littlefs");  // data only: a failed mount is formatted
    const bool web  = http::begin();
    tlsmem::log("httpd up");
    const bool lx   = tcp4030::begin();
    const bool card = sd::begin();
    const bool cam  = cam::begin();  // its task inits the camera; no camera only logs and answers ok:false
    focusOn         = cfg::kFocusOnBridge && focus::begin();
    if (focusOn)
        arbiter.setLocal(&focusResponder);  // :F... and :MXf answered here, :Q# stops the focus (and autofocus) too
    const bool af = focusOn && autofocus::begin();
    const bool stk = session::begin();  // imaging sessions: the camera task exposes, this task stacks
    const bool gd  = guide::begin();    // autoguiding: its task reads the frames, the loop sends the pulses
    const bool frm = frame::begin();    // the Frame loop's preview sender (the loop itself is a session job)
    arbiter.setWatch(watchClient);
    const bool slv = solve::begin();    // plate solving and polar alignment: its own task
    const bool drk = darks::begin();    // the dark-frame list from NVS (the batch runs in on-demand tasks)
    blog::printf("OAFE Link %s (%s): Drive UART%u RX GPIO%d TX GPIO%d @%lu, fs %s, http %s, tcp %u %s, sd task %s, cam task %s\n",
                  kBridgeVersion, kBridgeOfficial ? "official" : "custom build", static_cast<unsigned>(cfg::kRobinUartNum), cfg::kRobinRxPin, cfg::kRobinTxPin,
                  static_cast<unsigned long>(cfg::kRobinBaud), fs ? "ok" : "none", web ? "ok" : "FAILED",
                  static_cast<unsigned>(cfg::kLx200TcpPort), lx ? "ok" : "FAILED", card ? "ok" : "FAILED",
                  cam ? "ok" : "FAILED");
    blog::printf("focus %s, autofocus %s, stack task %s, guide task %s, solve task %s, darks %s, frame tx %s\n",
                  focusOn ? "on the Link" : cfg::kFocusOnBridge ? "FAILED, :F to the Drive" : "on the Drive",
                  af ? "ok" : "off", stk ? "ok" : "FAILED", gd ? "ok" : "FAILED", slv ? "ok" : "FAILED", drk ? "ok" : "FAILED",
                  frm ? "ok" : "FAILED");
    // esp_reset_reason_t: 1 power-on, 3 software, 4 panic, 5-7 watchdogs, 9 brownout, 11 USB, 14 power glitch, 15 CPU
    // lockup (bench t11: one silent reset, its reason not logged)
    blog::printf("reset reason %d\n", static_cast<int>(esp_reset_reason()));
    tlsmem::log("tasks up");  // the camera's own init (DMA buffers) follows in its task: "cam: ... ready" has its line
#ifdef OAFE_SELFTEST
    selftest::begin();  // test build only (firmware/link/CLAUDE.md "Self-test")
#endif
#ifdef OAFE_SESSIONTEST
    sessionrun::begin();  // bench sessions only (firmware/link/CLAUDE.md "Self-test")
#endif
#ifdef OAFE_CARDDUMP
    carddump::begin();  // bench file copy only
#endif
}

void loop()
{
    uint8_t buf[64];
    size_t n;
    while ((n = robin.read(buf, sizeof(buf))) > 0)
        arbiter.onRobinBytes(buf, n, millis());
    // The controller update owns the Robin UART (its loader): clients get refusals, the bridge's polls wait.
    const bool robinOffline = robinfw::offline();
    arbiter.setOffline(robinOffline);
    ws::poll(arbiter);
    tcp4030::poll(arbiter);
    if (http::takeStop())  // POST /api/stop: a phone with no socket pressed STOP (a client STOP, written at once)
        arbiter.submit(Arbiter::kHttpStop, ":Q#", 3);
    const uint32_t now = millis();
    static uint32_t reserveTried = 0;
    if (now - reserveTried >= kMemReserveRetryMs)  // a reserve lost at a back() (hw/Mem reserveRetry)
    {
        reserveTried = now;
        mem::reserveRetry();
    }
    // A polar or ALT/AZ solve (or a Centre/nudge) ended the finder's guiding at its accept: a pulse already queued is
    // dropped before tick() could send it in this pass.
    if (guide::takeDrop())
        arbiter.dropMotionOf(0);
    arbiter.tick(now);
    if (arbiter.stops() != stopsSeen)  // a STOP from any client ends a plate solve or polar run too
    {
        stopsSeen = arbiter.stops();
        solve::stop();
    }
    // The mount moves: a motion command in the last 5 s (a GoTo shows in :XU one poll late) or the Robin says so (a
    // GoTo, home or manual slew started earlier, from any client or the LCD), or one of the bridge's own runs
    // moves it: guiding (pulses), a plate solve or polar run (RA turn, sync).
    const bool ownRun = guide::running() || solve::busy();
    const bool moving = arbiter.moved(now, cfg::kUpdateQuietMs) || robinMotion.moving(now) || ownRun;
    const bool quiet  = arbiter.quiet(now, cfg::kUpdateQuietMs) && !robinMotion.moving(now) && !ownRun &&
                       !(focusOn && focus::port().state().moving) &&
                       !autofocus::running();  // the motor rests between autofocus samples
    // Work for WiFi: an imaging session and its stacking (camera and card), a file download or a controller update.
    const bool work = session::busy() || session::fileBusy() || robinfw::busy();
    // The updates' gates do not count the finder's automatic guiding (its loop job, its run; its pulses are not motion
    // for the arbiter): an install pauses it (hw/Guide), the Link's reboot waits for the rest as before. WiFi keeps
    // `work` and `quiet` above, which still count it.
    const bool autoLoop = guide::autoLoop();
    const bool ownRunUpd = (guide::running() && !autoLoop) || solve::busy();
    const bool quietUpd = arbiter.quiet(now, cfg::kUpdateQuietMs) && !robinMotion.moving(now) && !ownRunUpd &&
                          !(focusOn && focus::port().state().moving) && !autofocus::running();
    const bool camUpd   = session::busy() && !autoLoop;
    netview::setMountQuiet(quietUpd && !camUpd && !session::fileBusy() && !robinfw::busy());
    // A controller update starts only with the mount quiet and the camera jobs and the focus idle (hw/RobinUpdate).
    robinfw::setGate(quietUpd && !session::fileBusy(), camUpd || solve::busy() || (guide::running() && !autoLoop) ||
                     autofocus::running(), focusOn && focus::port().state().moving);
    netview::setMountMoving(moving);
    refreshState(now);
    solve::noteInterventions(arbiter.interventions());  // a client's move makes the last solve stale
    prime::tick();  // a take request's window and lease (net/Prime)
    static uint32_t handoversSeen = 0;
    if (prime::handovers() != handoversSeen)  // control moved (a handover, a claim): the demoted phone's leased runs end
    {
        handoversSeen = prime::handovers();
        cam::recheckViewer();  // its live view too (the camera and the one viewer socket)
        solve::leaseLapse();
        frame::leaseLapse();
        if (focusOn)
            autofocus::leaseLapse();
    }
    solve::tick(now);      // a run whose phone stopped watching ends (core/Lease)
    frame::tick(now);      // the Frame loop's lease and hand-over, Keep centred's drift solve
    if (focusOn)
        autofocus::tick(now);
    if (solve::takeStop())  // the polar RA turn halts at once too (panel Stop, timeout)
        arbiter.submit(0, ":Q#", 3);  // a STOP: written at once, also halts the focus (as every :Q#)
    GuidePulse settled;
    if (guide::settle(settled))  // a pulse answer the guider's busy mutex held back (guide::confirm)
        sendPulse(settled);
    if (arbiter.idle() && !robinOffline)
    {
        // The arbiter gave a reply up (reply cap). A Robin without :XNF or :XU, or no Robin at all, backs off (3 in a
        // row) instead of losing a reply cap every poll.
        if (unanswered == Poll::F)
            poller.focusUnanswered(now);
        else if (unanswered == Poll::U)
        {
            poller.uiUnanswered(now);
            onXu(nullptr, 0, now);
        }
        else if (unanswered == Poll::Solve)
            solve::noReply();
        else if (unanswered == Poll::Clock)
            clockSync.noReply(now);
        else if (unanswered == Poll::Site)
            siteRead.noReply(now);
        else if (unanswered == Poll::Fw)
            robinfw::noReply();
        else if (unanswered == Poll::Console)
            console::noReply();
        unanswered = Poll::Other;
        char cmd[40];
        size_t len = 0;
        Poll kind  = Poll::Other;
        if ((len = robinfw::nextCommand(now, cmd, sizeof(cmd))) > 0)  // the update's own commands and the :XNV# poll
            kind = Poll::Fw;
        else if ((len = solve::nextCommand(cmd, sizeof(cmd))) > 0)
            kind = Poll::Solve;
        else if ((len = console::nextCommand(cmd, sizeof(cmd))) > 0)  // wifi own: the Drive's Own WiFi row
            kind = Poll::Console;
        GuidePulse gp;
        if (!guideWaitsXu && guide::ask(gp, guideId))  // a correction: ask the mount whether it tracks (no pulse otherwise)
            guideWaitsXu = true;
        if (!len && focusOn && driveStopField && !focusUnsetSent)  // this boot's focus counter is not the Drive's home
        {
            focusUnsetSent = true;
            std::memcpy(cmd, ":XNZ0#", 7);  // "1#", dropped; before any :XNZ# of this boot (the next pass)
            len = 6;
        }
        if (!driveLocks)  // a zero meanwhile is not sent later to a Drive that rebooted into v0.20 (not zeroed since its boot)
            focusZeros = focus::zeroCount();
        else if (!len && focusOn && focus::zeroCount() != focusZeros)  // a client zeroed the focus: tell the Drive, fire and forget
        {
            focusZeros = focus::zeroCount();
            std::memcpy(cmd, ":XNZ#", 6);  // "1#"; Poll::Other drops the reply
            len = 5;
        }
        if (!driveLocks)
            focusScaleSent = 0;  // a v0.20 Drive is told once it answers with the lock field; a v0.19 one never
        else if (!len && focusOn)  // the LCD's Focus sizes in mm: at boot and on a change of the Focus card's settings
        {
            const int32_t s = focusPerMmX10(focus::port().state().scale);
            if (s != focusScaleSent)
            {
                focusScaleSent = s;
                len = static_cast<size_t>(std::snprintf(cmd, sizeof(cmd), ":XNP%ld#", static_cast<long>(s)));  // "1#", dropped
            }
        }
        if (xuWanted())
            poller.uiNow();  // someone waits for the mount state: the :XU# poll goes next
        if (!len && focusOn)
        {
            const FocusState f = focus::port().state();
            // A live autofocus run reports moving the whole time, gaps between samples included, so an LCD click in a
            // gap is a focus STOP there, not a normal click.
            if ((len = poller.nextFocus(f.pos, f.moving || autofocus::running(), now, cmd, sizeof(cmd))) > 0)
                kind = Poll::F;
        }
        if (!len && (len = poller.nextUi(now, cmd, sizeof(cmd))) > 0)
        {
            kind      = Poll::U;
            xuWaiters = xuWanted();
            xuSentMs  = now;
        }
        if (!len && (len = poller.nextPos(cmd, sizeof(cmd))) > 0)
            kind = cmd[2] == 'R' ? Poll::Ra : Poll::Dec;
        if (!len && (len = poller.next(net, now, cmd, sizeof(cmd))) > 0)
            kind = std::strncmp(cmd, ":XNG", 4) == 0 ? Poll::G : Poll::Other;
        if (!len && (len = poller.nextNets(net, now, cmd, sizeof(cmd))) > 0)  // :XNS replies are dropped
            kind = cmd[3] == 'C' ? Poll::C : Poll::Other;
        // The site read waits only for client commands and Drive-reported motion: guiding, a session or a download would
        // hold it all night (the night rule's 5-minute recheck and an :Sg's read never went).
        const bool siteQuiet = arbiter.quiet(now, cfg::kUpdateQuietMs) && !robinMotion.moving(now);
        if (!len && (len = siteRead.next(!xuLost, siteQuiet, now, cmd, sizeof(cmd))) > 0)
            kind = Poll::Site;
        if (!len && (len = clockSync.next(sntp::utcMs(), arbiter.clientClock(), now, cmd, sizeof(cmd))) > 0)
            kind = Poll::Clock;
        if (len)
        {
            lastPoll   = kind;
            // G, C, Ra, Dec: nothing waits on a lost reply (the next round sends them again).
            unanswered = kind == Poll::G || kind == Poll::C || kind == Poll::Other || kind == Poll::Ra || kind == Poll::Dec
                             ? Poll::Other
                             : kind;
            arbiter.submit(0, cmd, len);
        }
    }
    // Auto drops its access point only with nothing running: quiet and no work (plus the Link's own update or upload and
    // the catalog, kept out of mountQuiet, which their own gates read).
    // The focus counts as motion for WiFi (a phone's focus STOP must not wait for a scan); net.clients: phones on the own
    // access point (0 in other modes).
    const bool focusMoving = (focusOn && focus::port().state().moving) || autofocus::running();
    wifi::loop(ownWifi, ownWifiKnown, quiet, moving || focusMoving, net.clients > 0,
               work || update::running() || catalog::busy());
    http::poll();
    const bool online = netview::read().staIp != 0;  // a joined hotspot: the only way to GitHub
    update::tick(now, online);                       // the background release check (never installs)
    console::poll(now, moving, quiet, static_cast<uint8_t>(ownWifi), ownWifiKnown);  // the USB console (net/Console)
#ifdef OAFE_FILES_PROF
    static uint32_t chipAt = 0;  // bench builds: the chip temperature and the signal once a minute, for slow drifts
    if (now - chipAt >= 60000)
    {
        chipAt = now;
        // temperatureRead() must stay in the loop task (the core's lazy sensor init is unlocked)
        blog::printf("chip %.1f C, rssi %d, up %lu s\n", temperatureRead(), static_cast<int>(netview::read().staRssi),
                     static_cast<unsigned long>(now / 1000));
    }
#endif
    static uint32_t dieAt = 0;  // the die temperature for the masters' OAFEDIE (temperatureRead() stays in this task)
    if (dieAt == 0 || now - dieAt >= 10000)
    {
        dieAt = now ? now : 1;
        const float die = temperatureRead();
        session::noteDie(die);
        templog::add(die, now);  // the temperature log (chip + camera NTC)
    }
    camtemp::tick(now);  // the camera NTC, every 2 s
    catalog::tick(now, online);                      // the fetch of a missing star catalog
    delay(cfg::kLoopSleepMs);
}
