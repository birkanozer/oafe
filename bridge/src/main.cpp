#include <Arduino.h>
#include <LittleFS.h>

#include <cstring>

#include "BridgeConfig.hpp"
#include "core/Arbiter.hpp"
#include "core/FocusApi.hpp"
#include "core/Version.hpp"
#include "core/XnPoller.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Focus.hpp"
#include "hw/RobinUart.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Tcp4030.hpp"
#include "net/Wifi.hpp"
#include "net/Ws.hpp"
#ifdef OAE_SELFTEST
#include "selftest/SelfTest.hpp"
#endif
#ifdef OAE_SESSIONTEST
#include "selftest/SessionRun.hpp"
#endif
#ifdef OAE_CARDDUMP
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
OwnWifi ownWifi = OwnWifi::On;  // the firmware default until the first :XNG# answer (B6 note)
// The bridge's own command in flight: an :XNG# reply is the Own WiFi setting, an :XNF reply the LCD's focus orders.
enum class Poll : uint8_t { Other, G, F };
Poll lastPoll   = Poll::Other;
bool focusOn    = false;  // the bridge drives the focus motor and answers :F... itself
bool fUnanswered = false; // an :XNF went out and no reply came yet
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

void Sink::reply(ClientId c, const char *p, size_t n)
{
    if (c == 0)
    {
        OwnWifi o;
        FocusOrders f;
        if (lastPoll == Poll::G && parseXng(p, n, o))
            ownWifi = o;
        else if (lastPoll == Poll::F)
        {
            fUnanswered = false;
            poller.focusAnswered();
            if (parseXnf(p, n, f))  // stop, then zero, then the move (core/XnPoller.hpp)
            {
                FocusPort &m = focus::port();
                if (f.stop)
                {
                    m.stop();
                    autofocus::stop();  // the LCD's STOP ends an autofocus run too
                }
                if (f.zero)
                    m.setPosition(0);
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
NetState net{};
uint32_t stateMs = 0;

void refreshState(uint32_t now)
{
    if (now - stateMs < kStateMs && stateMs != 0)
        return;
    stateMs = now;
    net     = wifi::state();
    netview::View v{};
    v.mode = net.mode;
    v.ip   = net.ipv4;
    std::memcpy(v.ssid, net.ssid, sizeof(v.ssid));
    v.defaultPass = wifi::defaultApPass();
    v.staIp       = wifi::staIp();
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
    robin.begin();
    wifi::begin();
    const bool fs   = LittleFS.begin(true, "/littlefs", 10, "littlefs");  // data only: a failed mount is formatted
    const bool web  = http::begin();
    const bool lx   = tcp4030::begin();
    const bool card = sd::begin();
    const bool cam  = cam::begin();  // its task inits the camera; no camera only logs and answers ok:false
    focusOn         = cfg::kFocusOnBridge && focus::begin();
    if (focusOn)
        arbiter.setLocal(&focusResponder);  // :F... and :MXf answered here, :Q# stops the focus (and autofocus) too
    const bool af = focusOn && autofocus::begin();
    const bool stk = session::begin();  // imaging sessions: the camera task exposes, this task stacks
    Serial.printf("OAE bridge %s: Robin UART%u RX GPIO%d TX GPIO%d @%lu, fs %s, http %s, tcp %u %s, sd task %s, cam task %s\n",
                  kBridgeVersion, static_cast<unsigned>(cfg::kRobinUartNum), cfg::kRobinRxPin, cfg::kRobinTxPin,
                  static_cast<unsigned long>(cfg::kRobinBaud), fs ? "ok" : "none", web ? "ok" : "FAILED",
                  static_cast<unsigned>(cfg::kLx200TcpPort), lx ? "ok" : "FAILED", card ? "ok" : "FAILED",
                  cam ? "ok" : "FAILED");
    Serial.printf("focus %s, autofocus %s, stack task %s\n",
                  focusOn ? "on the bridge" : cfg::kFocusOnBridge ? "FAILED, :F to the Robin" : "on the Robin",
                  af ? "ok" : "off", stk ? "ok" : "FAILED");
#ifdef OAE_SELFTEST
    selftest::begin();  // test build only (bridge/CLAUDE.md "Self-test")
#endif
#ifdef OAE_SESSIONTEST
    sessionrun::begin();  // bench sessions only (bridge/CLAUDE.md "Self-test")
#endif
#ifdef OAE_CARDDUMP
    carddump::begin();  // bench file copy only
#endif
}

void loop()
{
    uint8_t buf[64];
    size_t n;
    while ((n = robin.read(buf, sizeof(buf))) > 0)
        arbiter.onRobinBytes(buf, n, millis());
    ws::poll(arbiter);
    tcp4030::poll(arbiter);
    const uint32_t now = millis();
    arbiter.tick(now);
    const bool quiet = arbiter.quiet(now, cfg::kUpdateQuietMs) && !(focusOn && focus::port().state().moving) &&
                       !autofocus::running();  // the motor rests between autofocus samples
    // Phone updates also wait for an imaging session and its stacking (camera and card); WiFi scans do not.
    netview::setMountQuiet(quiet && !session::busy());
    refreshState(now);
    if (arbiter.idle())
    {
        if (fUnanswered)  // a Robin without :XNF backs off (3 in a row) instead of losing a reply cap every poll
        {
            fUnanswered = false;
            poller.focusUnanswered(now);
        }
        char cmd[40];
        size_t len = 0;
        Poll kind  = Poll::Other;
        if (focusOn)
        {
            const FocusState f = focus::port().state();
            // A live autofocus run reports moving the whole time, gaps between samples included, so an LCD click in a
            // gap is a focus STOP there, not a normal click.
            if ((len = poller.nextFocus(f.pos, f.moving || autofocus::running(), now, cmd, sizeof(cmd))) > 0)
                kind = Poll::F;
        }
        if (!len && (len = poller.next(net, now, cmd, sizeof(cmd))) > 0)
            kind = std::strncmp(cmd, ":XNG", 4) == 0 ? Poll::G : Poll::Other;
        if (len)
        {
            lastPoll    = kind;
            fUnanswered = kind == Poll::F;
            arbiter.submit(0, cmd, len);
        }
    }
    wifi::loop(ownWifi, quiet, arbiter.moved(now, cfg::kUpdateQuietMs), net.clients > 0);  // net.clients: phones on the own access point (0 in other modes)
    http::poll();
    delay(cfg::kLoopSleepMs);
}
