#include "net/Wifi.hpp"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include <cstring>

#include "BridgeConfig.hpp"

namespace bridge::wifi
{
namespace
{
Preferences prefs;
bool prefsOk = false;
WifiPolicy policy;
char staSsid[33];  // in use; haveCreds() and the policy read these
char staPass[64];
char apPass[64];
// Stored in NVS but applied kWifiApplyDelayMs later (applyStored()), so the HTTP reply that stored them goes out first.
char newSsid[33];
char newPass[64];
char newApPass[64];
bool staPending      = false;
bool apPending       = false;
uint32_t staStoredMs = 0;
uint32_t apStoredMs  = 0;
bool staOn = false;
bool apOn  = false;
bool mdnsOn = false;
uint32_t mdnsTryMs = 0;
bool apUp          = false;  // softAP() succeeded for the current apOn
uint32_t apTryMs   = 0;

bool haveCreds()
{
    return staSsid[0] != '\0';
}

void applyMode()
{
    WiFi.mode(staOn && apOn ? WIFI_AP_STA : staOn ? WIFI_STA : apOn ? WIFI_AP : WIFI_OFF);
}

void apply(WifiAction a)
{
    switch (a)
    {
        case WifiAction::StartSta:
            staOn = true;
            applyMode();
            WiFi.setAutoReconnect(true);  // retries forever
            WiFi.begin(staSsid, staPass);
            break;
        case WifiAction::StartAp:
            apOn = true;
            applyMode();
            apUp    = WiFi.softAP(kDefaultApSsid, apPass, cfg::kApChannel);  // a failure is retried from loop(), see retryAp()
            apTryMs = millis();
            break;
        case WifiAction::StopAp:
            apOn = false;
            apUp = false;
            WiFi.softAPdisconnect(true);
            applyMode();
            break;
        case WifiAction::None: return;
    }
}

// A softAP() failure is a radio/driver fault (validApPass already keeps the stored pass acceptable to WPA2), so retry
// with the same pass each second; falling back to the public default would silently downgrade security.
void retryAp(uint32_t now)
{
    if (!apOn || apUp || now - apTryMs < cfg::kWifiRetryMs) return;
    apTryMs = now;
    apUp    = WiFi.softAP(kDefaultApSsid, apPass, cfg::kApChannel);
}

// ponytail: one MDNS.begin for both interfaces, retried each second until it succeeds; the stack follows later interface
// changes itself. Ceiling: one name, cfg::kMdnsHost, on both interfaces. Upgrade: MDNS.end() + begin() on each interface change
// if the bench shows oae.local dying after a mode change.
void startMdns(uint32_t now)
{
    if (mdnsOn || !(staOn || apOn) || now - mdnsTryMs < cfg::kWifiRetryMs) return;
    mdnsTryMs = now;
    mdnsOn    = MDNS.begin(cfg::kMdnsHost);
    if (!mdnsOn) MDNS.end();  // a begin that failed after mdns_init() would make every retry fail
}

void applyStored(uint32_t now)
{
    if (staPending && now - staStoredMs >= cfg::kWifiApplyDelayMs)
    {
        staPending = false;
        std::strcpy(staSsid, newSsid);
        std::strcpy(staPass, newPass);
        if (staOn) WiFi.begin(staSsid, staPass);  // a station that is not running yet starts from the policy
    }
    if (apPending && now - apStoredMs >= cfg::kWifiApplyDelayMs)
    {
        apPending = false;
        std::strcpy(apPass, newApPass);
        if (apOn)  // restart the running access point with the new password: joined phones rejoin with it
        {
            apUp    = WiFi.softAP(kDefaultApSsid, apPass, cfg::kApChannel);
            apTryMs = now;
        }
    }
}

// Empty = open hotspot: no key.
bool putPass(const char *pass)
{
    if (pass[0] != '\0') return prefs.putString("pass", pass) != 0;
    prefs.remove("pass");
    return !prefs.isKey("pass");
}
}  // namespace

void begin()
{
    Network.begin();  // esp_netif/lwIP init: the HTTP and TCP servers open sockets before WiFi.mode() would do it
    prefsOk = prefs.begin(cfg::kNvsNamespace, false);
    WiFi.persistent(false);  // credentials live only in our NVS namespace, not also in the WiFi library's copy
    WiFi.setSleep(false);    // modem sleep adds 100-300 ms inbound latency, against the 20 ms STOP budget
    prefs.getString("ssid", staSsid, sizeof(staSsid));
    prefs.getString("pass", staPass, sizeof(staPass));
    if (prefs.getString("appass", apPass, sizeof(apPass)) == 0 || !validApPass(apPass)) std::strcpy(apPass, kDefaultApPass);
}

void loop(OwnWifi ownWifi)
{
    const uint32_t now = millis();
    applyStored(now);
    apply(policy.step(WifiInputs{haveCreds(), staOn && WiFi.status() == WL_CONNECTED, ownWifi, now}));
    retryAp(now);
    startMdns(now);
}

bool setCreds(const char *ssid, const char *pass)
{
    if (!validStaCreds(ssid, pass) || !prefsOk) return false;
    // pass before ssid, put back if the ssid write fails: NVS never pairs one network's ssid with another's pass
    const char *storedPass = staPending ? newPass : staPass;
    char oldPass[64];
    std::strcpy(oldPass, storedPass);
    if (!putPass(pass)) return false;
    if (prefs.putString("ssid", ssid) == 0)
    {
        putPass(oldPass);
        return false;
    }
    std::strcpy(newSsid, ssid);
    std::strcpy(newPass, pass);
    staPending  = true;
    staStoredMs = millis();
    return true;
}

bool setApPass(const char *pass)
{
    if (!validApPass(pass)) return false;
    if (!prefsOk || prefs.putString("appass", pass) == 0) return false;
    std::strcpy(newApPass, pass);
    apPending  = true;
    apStoredMs = millis();
    return true;
}

bool defaultApPass()
{
    return std::strcmp(apPending ? newApPass : apPass, kDefaultApPass) == 0;
}

uint32_t staIp()
{
    return staOn && WiFi.status() == WL_CONNECTED ? static_cast<uint32_t>(WiFi.localIP()) : 0;
}

uint32_t apIp()
{
    return apOn && apUp ? static_cast<uint32_t>(WiFi.softAPIP()) : 0;
}

NetState state()
{
    NetState s{};
    s.mode = policy.mode();
    if (s.mode == Mode::OwnWifi)
    {
        s.clients = static_cast<uint8_t>(WiFi.softAPgetStationNum());
        s.ipv4    = static_cast<uint32_t>(WiFi.softAPIP());
        std::strncpy(s.ssid, kDefaultApSsid, sizeof(s.ssid) - 1);
    }
    else if (s.mode == Mode::Hotspot)
    {
        s.rssi = static_cast<int8_t>(WiFi.RSSI());
        s.ipv4 = static_cast<uint32_t>(WiFi.localIP());
        std::strncpy(s.ssid, staSsid, sizeof(s.ssid) - 1);
    }
    return s;
}
}  // namespace bridge::wifi
