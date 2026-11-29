#include <Arduino.h>
#include <LittleFS.h>

#include <cstring>

#include "BridgeConfig.hpp"
#include "core/Arbiter.hpp"
#include "core/Version.hpp"
#include "core/XnPoller.hpp"
#include "hw/RobinUart.hpp"
#include "hw/Sd.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Tcp4030.hpp"
#include "net/Wifi.hpp"
#include "net/Ws.hpp"

// Everything below runs in the Arduino loop task: arbiter, framers, poller and WiFi glue are single-threaded. The HTTP
// server task reaches them only through net/Ws (byte queue) and net/Http (one pending WiFi request).
namespace
{
using namespace bridge;

constexpr uint32_t kStateMs = 50;  // NetState refresh for the polls and the server's view

RobinUart robin;
OwnWifi ownWifi = OwnWifi::On;  // the firmware default until the first :XNG# answer (B6 note)
bool lastPollG  = false;        // the bridge's command in flight is :XNG#, so its reply is the Own WiFi setting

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

void Sink::reply(ClientId c, const char *p, size_t n)
{
    if (c == 0)
    {
        OwnWifi o;
        if (lastPollG && parseXng(p, n, o))
            ownWifi = o;
        return;
    }
    const bool sent = ws::owns(c) ? ws::reply(c, p, n) : tcp4030::owns(c) ? tcp4030::reply(c, p, n) : true;
    if (!sent)  // a lost reply would shift every later one: end the client; the arbiter sends nothing more of it
    {
        arbiter.kicked(c);
        kick(c);
    }
}
XnPoller poller;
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
    netview::publish(v);
}
}  // namespace

void setup()
{
    Serial.begin(115200);
    robin.begin();
    wifi::begin();
    const bool fs   = LittleFS.begin(true, "/littlefs", 10, "littlefs");  // data only: a failed mount is formatted
    const bool web  = http::begin();
    const bool lx   = tcp4030::begin();
    const bool card = sd::begin();
    Serial.printf("OAE bridge %s: Robin UART%u RX GPIO%d TX GPIO%d @%lu, fs %s, http %s, tcp %u %s, sd task %s\n",
                  kBridgeVersion, static_cast<unsigned>(cfg::kRobinUartNum), cfg::kRobinRxPin, cfg::kRobinTxPin,
                  static_cast<unsigned long>(cfg::kRobinBaud), fs ? "ok" : "none", web ? "ok" : "FAILED",
                  static_cast<unsigned>(cfg::kLx200TcpPort), lx ? "ok" : "FAILED", card ? "ok" : "FAILED");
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
    const bool quiet = arbiter.quiet(now, cfg::kUpdateQuietMs);
    netview::setMountQuiet(quiet);
    refreshState(now);
    if (arbiter.idle())
    {
        char cmd[40];
        const size_t len = poller.next(net, now, cmd, sizeof(cmd));
        if (len)
        {
            lastPollG = std::strncmp(cmd, ":XNG", 4) == 0;
            arbiter.submit(0, cmd, len);
        }
    }
    wifi::loop(ownWifi, quiet, arbiter.moved(now, cfg::kUpdateQuietMs), net.clients > 0);  // net.clients: phones on the own access point (0 in other modes)
    http::poll();
    delay(cfg::kLoopSleepMs);
}
