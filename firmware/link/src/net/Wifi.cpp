#include "net/Wifi.hpp"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include <esp_wifi.h>

#include <atomic>
#include <cstring>

#include "BridgeConfig.hpp"
#include "net/NetView.hpp"

namespace bridge::wifi
{
namespace
{
constexpr const char *kOldDefaultApPass = "oae12345";  // the public default up to v0.16: a stored copy is still public
constexpr const char *kNetsKey = "nets";  // SavedNets blob; "ssid"/"pass" held the single hotspot before it

Preferences prefs;
bool prefsOk = false;
WifiPolicy policy;
JoinCycle cycle;
SavedNets nets;
OwnWifi own   = OwnWifi::On;  // as last passed to loop(): removeNet() keeps the last network while it is Off
bool haveNets = false;         // nets not empty, as last applied: the policy follows a list change kWifiApplyDelayMs later
char linkSsid[33];      // the saved network the station tries or holds (a copy: the list may change meanwhile)
char linkPass[64];
// Where the last scan saw each saved network (by list index): the connect goes straight there, no second scan.
int32_t seenChan[cfg::kMaxSavedNets];
uint8_t seenBssid[cfg::kMaxSavedNets][6];
// The driver has no "connecting" status: a connect is pending from our connect call until its next STA disconnect
// event (failure, link loss or our own drop), and the driver is busy meanwhile (set_config and scans fail).
std::atomic<uint32_t> staDiscs{0};  // STA disconnect events (Arduino event task)
uint32_t discsAtConnect = 0;
bool connectIssued      = false;
char apPass[64];
constexpr const char *kIgnoreKey = "apign";  // the banner for a default password was dismissed; any new password clears it
bool defaultIgnored = false;
// Stored in NVS but applied kWifiApplyDelayMs later (applyStored()), so the HTTP reply that stored them goes out first.
char newApPass[64];
bool netsPending      = false;
// The console's scan: Asked by scanAsk(), Running once loop() started it, Done with the result in seen[] (Failed: none).
enum class ConScan : uint8_t { None, Asked, Running, Done, Failed };
ConScan conScan   = ConScan::None;
Seen seen[kSeenMax];
int seenN         = 0;
bool lastIdle     = false;  // loop()'s quiet && !work, and phones on the access point, for scanAsk()
bool lastApClients = false;
bool joinAsked        = false;  // joinNet(): drop a link to another network for a round once quiet (kJoinAskWaitMs at most)
uint32_t joinAskMs    = 0;
bool joinFirst        = false;  // joinNet(): the next scan tries the first network first, also with the access point up
bool apPending        = false;
uint32_t netsStoredMs = 0;
uint32_t apStoredMs   = 0;
bool staOn = false;
bool apOn  = false;
bool mdnsOn = false;
uint32_t mdnsTryMs = 0;
bool apUp          = false;  // softAP() succeeded for the current apOn
uint32_t apTryMs   = 0;

void onStaDisconnected(arduino_event_id_t)
{
    staDiscs.fetch_add(1);
}

bool staBusy()
{
    return WiFi.STA.connected() || (connectIssued && staDiscs.load() == discsAtConnect);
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
            WiFi.setAutoReconnect(false);  // JoinCycle picks the network and retries; the driver would stick to one
            cycle = JoinCycle{};           // its first step (next pass) scans
            break;
        case WifiAction::StopSta:
            staOn = false;
            cycle = JoinCycle{};
            WiFi.disconnect(false, false, 0);
            WiFi.scanDelete();
            linkSsid[0]   = '\0';
            connectIssued = false;
            applyMode();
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
            if (mdnsOn) MDNS.end();  // Auto stops the access point at runtime: startMdns() begins again for the interface left
            mdnsOn = false;
            WiFi.softAPdisconnect(true);
            applyMode();
            break;
        case WifiAction::None: return;
    }
}

// ponytail: a scan visits every channel in turn (kScanChanMs each, 30 ms back on the home channel in between, IDF
// default), and a join moves the access point to the station's channel. Hence with the access point up nothing scans or
// joins while it has clients (a client arriving aborts either, see JoinCycle::step; Own WiFi Auto's fallback access point
// is the exception: there a phone is rejoined through the hotspot, one scan a kAutoJoinScanMs, and a motion command
// holds it), scans run only while the mount is quiet, and a motion command aborts one (reads such as Stellarium's polls
// do not: they only wait for the radio). A scan drops frames off the phone's channel: a STOP in one waits for a TCP
// retransmit (~0.2-1 s, estimate).
// Hidden hotspots are never seen, so never joined.
// Upgrade path: a scan limited to the channels the saved hotspots were last seen on.
void joinStep(JoinAction a)
{
    switch (a)
    {
        case JoinAction::Scan:
            WiFi.disconnect(false, false, 0);  // a connect attempt still running makes the scan fail (ESP_ERR_WIFI_STATE)
            if (WiFi.scanNetworks(true, false, false, cfg::kScanChanMs) == WIFI_SCAN_FAILED)
                cycle.scanned(nullptr, 0);  // retried after the gap
            break;
        case JoinAction::StopScan:
            esp_wifi_scan_stop();
            WiFi.scanDelete();  // clears the library's scanning bit, else the next scanNetworks() would not start one
            break;
        case JoinAction::Try:
        {
            const uint8_t i = cycle.net();
            // never: listChanged() empties the round on every edit; a held association would make connect block 1 s
            if (i >= nets.count() || WiFi.STA.connected())
            {
                cycle.tryFailed();
                return;
            }
            std::strcpy(linkSsid, nets[i].ssid);
            std::strcpy(linkPass, nets[i].pass);
            discsAtConnect = staDiscs.load();  // before the connect: a fast failure event counts
            connectIssued  = true;
            if (!WiFi.STA.begin() || !WiFi.STA.connect(linkSsid, linkPass, seenChan[i], seenBssid[i]))
            {
                connectIssued = false;
                cycle.tryFailed();
            }
            break;
        }
        case JoinAction::Drop: WiFi.disconnect(false, false, 0); break;
        case JoinAction::None: break;
    }
}

// The async scan ended (or failed, or ran past setScanTimeout): hand the saved networks it saw to the cycle, in list
// order while the access point is down, strongest first above cfg::kAutoJoinMinRssi while it is up (auto-join).
void pollScan()
{
    if (!cycle.scanning()) return;
    const int16_t r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING) return;
    int16_t rssi[cfg::kMaxSavedNets];
    for (int16_t &x : rssi) x = SavedNets::kNotSeen;
    for (int16_t i = 0; i < r; ++i)  // several access points may share an SSID: the strongest record is kept
    {
        const auto *ap = static_cast<const wifi_ap_record_t *>(WiFi.getScanInfoByIndex(i));
        const int k    = ap ? nets.find(reinterpret_cast<const char *>(ap->ssid)) : -1;
        if (k < 0 || ap->rssi <= rssi[k]) continue;
        rssi[k]     = ap->rssi;
        seenChan[k] = ap->primary;
        std::memcpy(seenBssid[k], ap->bssid, sizeof(seenBssid[k]));
    }
    uint8_t order[cfg::kMaxSavedNets];
    uint8_t n = apOn ? nets.byRssi(rssi, cfg::kAutoJoinMinRssi, order)
                     : nets.seenInOrder([&](const char *ssid) { return rssi[nets.find(ssid)] != SavedNets::kNotSeen; }, order);
    if (joinFirst && nets.count() && rssi[0] != SavedNets::kNotSeen)  // a join asked: that one first, past the floor too
    {
        uint8_t k = 0;
        while (k < n && order[k] != 0) ++k;
        if (k == n) ++n;  // below the floor: added (n < count here)
        for (; k > 0; --k) order[k] = order[k - 1];
        order[0] = 0;
    }
    joinFirst = false;
    WiFi.scanDelete();
    cycle.scanned(order, n);
}

// The console's scan: started once nothing else uses the radio, collected when it ends (the strongest kSeenMax, hidden
// names left out), then the station's mode as it was (the driver turns the station on for a scan). Aborted, as the join
// cycle's, when the mount or the focus starts moving or a phone comes onto the access point (cut: a STOP must not wait).
void conScanStep(WifiAction act, bool cut)
{
    if (conScan == ConScan::Asked && (cut || !lastIdle))
        conScan = ConScan::Failed;
    if (conScan == ConScan::Asked && act == WifiAction::None && !cycle.scanning())
        conScan = WiFi.scanNetworks(true, false, false, cfg::kScanChanMs) == WIFI_SCAN_FAILED ? ConScan::Failed : ConScan::Running;
    if (conScan != ConScan::Running) return;
    int16_t r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING && !cut) return;
    if (r == WIFI_SCAN_RUNNING)
    {
        esp_wifi_scan_stop();
        r = WIFI_SCAN_FAILED;
    }
    seenN = 0;
    for (int16_t i = 0; i < r; ++i)
    {
        const auto *ap = static_cast<const wifi_ap_record_t *>(WiFi.getScanInfoByIndex(i));
        if (!ap || ap->ssid[0] == '\0') continue;
        int k = seenN < kSeenMax ? seenN++ : kSeenMax;  // insertion by signal, strongest first
        while (k > 0 && seen[k - 1].rssi < ap->rssi)
        {
            if (k < kSeenMax) seen[k] = seen[k - 1];
            --k;
        }
        if (k >= kSeenMax) continue;
        std::memcpy(seen[k].ssid, ap->ssid, sizeof(seen[k].ssid) - 1);
        seen[k].ssid[sizeof(seen[k].ssid) - 1] = '\0';
        seen[k].rssi    = ap->rssi;
        seen[k].channel = ap->primary;
        seen[k].open    = ap->authmode == WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
    if (!staOn) applyMode();
    conScan = r < 0 ? ConScan::Failed : ConScan::Done;
}

void publishNets()
{
    netview::Nets v{};
    v.count = nets.count();
    for (uint8_t i = 0; i < v.count; ++i) std::strcpy(v.ssid[i], nets[i].ssid);
    netview::publishNets(v);
}

// NVS first, then memory: a failed write changes nothing, and one blob never pairs a network with another's pass.
NetEdit commit(const SavedNets &next)
{
    if (next == nets) return NetEdit::Ok;  // nothing changed (up on the first, same pass): no write, no new round
    uint8_t blob[SavedNets::kBlobMax];
    const size_t n = next.toBlob(blob);
    if (!prefsOk || prefs.putBytes(kNetsKey, blob, n) != n) return NetEdit::Store;
    nets = next;
    publishNets();        // before the HTTP reply: the page reads the list right after
    cycle.listChanged();  // the round's list indexes are stale now
    netsPending  = true;
    netsStoredMs = millis();
    return NetEdit::Ok;
}

template <class Edit> NetEdit edit(Edit e)
{
    SavedNets next  = nets;
    const NetEdit r = e(next);
    return r == NetEdit::Ok ? commit(next) : r;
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
// changes itself, except that apply(StopAp) (Own WiFi Auto, at runtime) ends it so this begins again for the interface
// left. Ceiling: one name, cfg::kMdnsHost, on both interfaces. Upgrade: MDNS.end() + begin() on every interface change
// if the bench shows oafe.local dying after another mode change.
void startMdns(uint32_t now)
{
    if (mdnsOn || !(staOn || apOn) || now - mdnsTryMs < cfg::kWifiRetryMs) return;
    mdnsTryMs = now;
    mdnsOn    = MDNS.begin(cfg::kMdnsHost);
    if (!mdnsOn) MDNS.end();  // a begin that failed after mdns_init() would make every retry fail
}

void applyStored(uint32_t now)
{
    if (netsPending && now - netsStoredMs >= cfg::kWifiApplyDelayMs)
    {
        netsPending = false;
        haveNets    = nets.count() > 0;
        // Keep a link whose network is still saved with the same pass; else (or while not joined) a round starts now.
        const int i = nets.find(linkSsid);
        if (!(cycle.linked() && i >= 0 && std::strcmp(nets[i].pass, linkPass) == 0)) cycle.restart();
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

// The installer's home network (OAFE_HOME_WIFI_SSID / _PASS): applied once per name and password, remembered under
// "seed" as a tag (core/SavedNets homeSeedStep), so a delete in the app sticks and a new name or a corrected password
// from a later install is applied. A full list or a bad name leaves it for the next boot.
void seedHomeNet()
{
    if (!prefsOk || cfg::kHomeWifiSsid[0] == '\0') return;
    char done[33] = "";
    if (prefs.isKey("seed")) prefs.getString("seed", done, sizeof(done));
    char tag[kSeedTagLen];
    homeSeedTag(cfg::kHomeWifiSsid, cfg::kHomeWifiPass, tag);
    if (homeSeedStep(done, tag) == SeedStep::Skip) return;
    SavedNets next = nets;
    if (next.put(cfg::kHomeWifiSsid, cfg::kHomeWifiPass) != NetEdit::Ok) return;  // updates a saved entry's password
    uint8_t blob[SavedNets::kBlobMax];
    const size_t n = next.toBlob(blob);
    if (prefs.putBytes(kNetsKey, blob, n) != n) return;
    nets = next;
    prefs.putString("seed", tag);
}

void loadNets()
{
    uint8_t blob[SavedNets::kBlobMax];
    if (prefs.isKey(kNetsKey))
    {
        nets.fromBlob(blob, prefs.getBytes(kNetsKey, blob, sizeof(blob)));  // 0 (empty list) when it does not fit
    }
    else
    {
        // First boot after the update: the single hotspot of earlier versions becomes entry 0, then its keys go.
        char ssid[33] = "";
        char pass[64] = "";
        if (prefs.isKey("ssid")) prefs.getString("ssid", ssid, sizeof(ssid));
        if (prefs.isKey("pass")) prefs.getString("pass", pass, sizeof(pass));
        nets.adoptLegacy(ssid, pass);
        const size_t n = nets.toBlob(blob);
        if (prefsOk) prefs.putBytes(kNetsKey, blob, n);
    }
    // The single-hotspot keys go whenever the list is stored (kept for the next boot if that write failed).
    if (prefs.isKey(kNetsKey))
        for (const char *k : {"ssid", "pass"})
            if (prefs.isKey(k)) prefs.remove(k);
    seedHomeNet();
    haveNets = nets.count() > 0;
    publishNets();
}
}  // namespace

void begin()
{
    Network.begin();  // esp_netif/lwIP init: the HTTP and TCP servers open sockets before WiFi.mode() would do it
    prefsOk = prefs.begin(cfg::kNvsNamespace, false);
    WiFi.persistent(false);  // credentials live only in our NVS namespace, not also in the WiFi library's copy
    WiFi.setSleep(false);    // modem sleep adds 100-300 ms inbound latency, against the 20 ms STOP budget
    WiFi.setScanTimeout(cfg::kJoinTimeoutMs);  // a scan (about 2 s) still running after this is lost: retried after the gap
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    loadNets();
    if (prefs.getString("appass", apPass, sizeof(apPass)) == 0 || !validApPass(apPass)) std::strcpy(apPass, kDefaultApPass);
    defaultIgnored = prefs.getBool(kIgnoreKey, false);
}

void loop(OwnWifi ownWifi, bool ownKnown, bool quiet, bool moving, bool apClients, bool work)
{
    own = ownWifi;
    const bool idle    = quiet && !work;
    const uint32_t now = millis();
    applyStored(now);
    // Waits for the rest, for the station the list may start, and for the phones to leave Own WiFi On's access point
    // (nothing joins then: the link would only be dropped).
    if (joinAsked && !netsPending && (!idle || !staOn || (apOn && apClients && ownWifi != OwnWifi::Auto)))
        joinFirst = joinAsked = now - joinAskMs < cfg::kJoinAskWaitMs;
    else if (joinAsked && !netsPending)
    {
        joinAsked = false;
        // A round that starts with the first network, unless the station tries or holds it already
        if (nets.count() && std::strcmp(linkSsid, nets[0].ssid) != 0) cycle.restart();
    }
    const bool linked    = staOn && WiFi.status() == WL_CONNECTED;
    const WifiAction act = policy.step(WifiInputs{haveNets, linked, ownWifi, !idle, now, ownKnown});
    apply(act);
    lastIdle      = idle;
    lastApClients = apClients;
    conScanStep(act, moving || apClients);
    const bool conHolds = conScan == ConScan::Asked || conScan == ConScan::Running;  // the join cycle waits for it
    if (staOn && act == WifiAction::None && !conHolds)  // one radio change per pass: a scan right after a mode change can fail
    {
        pollScan();
        // A join under Auto's access point with a phone on it also waits for a session, a download or an update (idle),
        // and one running ends when they start (work): it would cut them.
        const bool autoAp = apOn && ownWifi == OwnWifi::Auto;
        joinStep(cycle.step(
            JoinInputs{linked, staBusy(), autoAp && apClients ? idle : quiet, moving, apClients, apOn, autoAp, now, work}));
    }
    retryAp(now);
    startMdns(now);
}

NetEdit putNet(const char *ssid, const char *pass)
{
    return edit([&](SavedNets &l) { return l.put(ssid, pass); });
}

NetEdit removeNet(const char *ssid)
{
    // Own WiFi Off: the last network keeps the bridge reachable (removing it would turn the radio off)
    return edit([&](SavedNets &l) { return l.remove(ssid, own == OwnWifi::Off); });
}

NetEdit upNet(const char *ssid)
{
    return edit([&](SavedNets &l) { return l.up(ssid); });
}

const char *scanAsk()
{
    if (conScan == ConScan::Asked || conScan == ConScan::Running) return "a scan runs already";
    if (!lastIdle) return "the mount moves, or a session, download or update runs";
    if (lastApClients) return "a phone is on the Link's own WiFi (a scan would cut it off for a moment)";
    if (staOn && cycle.phase() != JoinPhase::Idle) return "the Link is searching or joining; try again in a moment";
    conScan = ConScan::Asked;
    return nullptr;
}

int scanTake(const Seen *&out)
{
    if (conScan == ConScan::Failed)
    {
        conScan = ConScan::None;
        return -2;
    }
    if (conScan != ConScan::Done) return -1;
    conScan = ConScan::None;
    out     = seen;
    return seenN;
}

NetEdit joinNet(const char *ssid)
{
    const NetEdit r = edit([&](SavedNets &l) {
        if (l.find(ssid) < 0) return NetEdit::Unknown;
        while (l.find(ssid) > 0) l.up(ssid);
        return NetEdit::Ok;
    });
    if (r == NetEdit::Ok)
    {
        joinAsked = joinFirst = true;
        joinAskMs = millis();
    }
    return r;
}

bool setApPass(const char *pass)
{
    if (!validApPass(pass)) return false;
    if (!prefsOk) return false;
    defaultIgnored = false;  // a password set again that is a default shows the banner again; erased first, so a power loss
    if (prefs.isKey(kIgnoreKey)) prefs.remove(kIgnoreKey);  // between the two writes never leaves a stale flag
    if (prefs.putString("appass", pass) == 0) return false;
    std::strcpy(newApPass, pass);
    apPending  = true;
    apStoredMs = millis();
    return true;
}

bool defaultApPass()
{
    const char *p = apPending ? newApPass : apPass;
    return std::strcmp(p, kDefaultApPass) == 0 || std::strcmp(p, kOldDefaultApPass) == 0;
}

bool ignoreDefaultPass()
{
    if (!defaultApPass()) return true;  // nothing to dismiss
    if (!prefsOk || prefs.putBool(kIgnoreKey, true) == 0) return false;
    defaultIgnored = true;
    return true;
}

bool defaultPassIgnored()
{
    return defaultIgnored;
}

uint32_t staIp()
{
    return staOn && WiFi.status() == WL_CONNECTED ? static_cast<uint32_t>(WiFi.localIP()) : 0;
}

const char *staSsid()
{
    return staIp() ? linkSsid : "";
}

int8_t staRssi()
{
    return staIp() ? static_cast<int8_t>(WiFi.RSSI()) : 0;
}

uint8_t channel()
{
    uint8_t primary = 0;
    wifi_second_chan_t second;
    return esp_wifi_get_channel(&primary, &second) == ESP_OK ? primary : 0;
}

const char *powerSave()
{
    wifi_ps_type_t ps;
    if (esp_wifi_get_ps(&ps) != ESP_OK)
        return "?";
    return ps == WIFI_PS_NONE ? "none" : ps == WIFI_PS_MIN_MODEM ? "min" : "max";
}

JoinPhase joinPhase()
{
    return staOn ? cycle.phase() : JoinPhase::Idle;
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
        std::strncpy(s.ssid, linkSsid, sizeof(s.ssid) - 1);
    }
    s.saved  = nets.count();
    s.joined = static_cast<int8_t>(staIp() ? nets.find(linkSsid) : -1);
    for (uint8_t i = 0; i < s.saved; ++i) std::strcpy(s.savedSsid[i], nets[i].ssid);
    return s;
}
}  // namespace bridge::wifi
