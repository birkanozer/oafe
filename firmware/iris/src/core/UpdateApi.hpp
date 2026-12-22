#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Pure parts of Iris updates (net/Update): the POST /api/update JSON commands, release tags, the GitHub URLs and
// the GET /api/update body. docs/architecture.md section 6 "Phone updates".
namespace iris::updapi
{
struct Version
{
    uint16_t major, minor, patch;
    uint16_t beta;  // the N of "-beta.N" (1..999); 0 = a stable release
};

// Version texts: at most "999.999.999-beta.999" (20 characters) as parsed from a tag or feed; a tag adds the "v".
// Buffers holding either use these. Signed versions (.sig, images) are shorter: kSignedVersionMax.
constexpr size_t kVersionMax = 20;
// A signed version (.sig): at most 15 characters, all of them signed (OacSig signedMessage, tools/sign_release.py).
constexpr size_t kSignedVersionMax = 15;
constexpr size_t kTagCap     = kVersionMax + 2;  // "v" + version + NUL

// "0.12.0", "v0.12.0" or "0.16.0-beta.2": three dot-separated numbers of 1..3 digits, optionally "-beta." and 1..3
// digits (not 0), nothing else.
bool parseVersion(const char *s, size_t n, Version &out);
// <0, 0, >0. Semver order with the one pre-release kind: 0.16.0-beta.1 < 0.16.0-beta.2 < 0.16.0 < 0.16.1-beta.1.
int compare(const Version &a, const Version &b);
// "0.16.0" or "0.16.0-beta.2" (no "v"); false when `cap` is too small.
bool formatVersion(const Version &v, char *out, size_t cap);

// The update channel (docs/releasing.md): Stable = vX.Y.Z GitHub releases (from main); Beta = vX.Y.Z-beta.N
// pre-releases (from dev) and the stable ones too, whichever is newest. Kept in NVS by Iris (default Stable).
enum class Channel : uint8_t { Stable, Beta };
const char *channelName(Channel c);                        // "stable" / "beta"
bool parseChannel(const char *s, size_t n, Channel &out);  // exactly "stable" or "beta"
bool inChannel(const Version &v, Channel c);               // Stable: no -beta.N; Beta: any

// A release tag Iris installs: "v" + a version, e.g. "v0.13.0" or "v0.16.0-beta.1".
bool validTag(const char *s, size_t n);

// The tag from github.com's redirect of /releases/latest: ".../releases/tag/v0.13.0" (absolute or relative). False when
// it is not that shape or the tag is not validTag. `cap` must hold the tag and its NUL.
bool tagFromLocation(const char *loc, char *tag, size_t cap);

// The newest firmware tag of a channel among the ".../releases/tag/<tag>" links of a page read in pieces (the releases
// Atom feed, github.com/<repo>/releases.atom, which lists pre-releases too): the beta channel's lookup, and the stable
// one's fallback when /releases/latest points at a release that is not a firmware version (e.g. a data or test
// release). Only validTag tags of the channel count (vX.Y.Z, plus vX.Y.Z-beta.N on Beta; not catalog-*, not
// v1.0.0-rc1). A link split between two pieces is still found.
class TagScan
{
  public:
    explicit TagScan(Channel c = Channel::Stable) : channel_(c) {}
    void feed(const char *p, size_t n);
    bool best(char *tag, size_t cap) const;  // false: no firmware tag seen

  private:
    Channel channel_;
    std::string tail_;
    Version best_{};
    bool have_ = false;
};
// https://github.com/<repo>/releases.atom. 0 when `cap` is too small.
size_t feedUrl(const char *repo, char *out, size_t cap);

enum class Cmd : uint8_t { Invalid, Check, Latest, Tag, SetChannel };
// {"check":true} | {"github":"latest"} | {"github":"vX.Y.Z[-beta.N]"} | {"channel":"stable"|"beta"}, the github forms
// optionally with "downgrade":true (an image not newer than this Iris is refused without it). For Tag the tag is
// copied to `tag`; for SetChannel the channel goes to *channel (when given).
Cmd parseCmd(const char *json, size_t n, char *tag, size_t cap, bool &downgrade, Channel *channel = nullptr);

// A .sig file (or the upload's sig= value): "<version>:<128 hex digits>", then only optional whitespace; the version
// as parseVersion without the "v", at most kSignedVersionMax characters. `version` gets it NUL-terminated.
bool parseSigFile(const char *s, size_t n, char *version, size_t cap, uint8_t sig[64]);

// Rollback rule: an image is installed only when its (signed) version is newer than `current`, or with an explicit
// downgrade (the same version counts as a downgrade: a reinstall). Bad: a version that does not parse.
enum class Allow : uint8_t { Ok, NotNewer, Bad };
Allow versionAllowed(const char *image, const char *current, bool downgrade);

// https://github.com/<repo>/releases/latest, and .../releases/download/<tag>/<asset>. 0 when `cap` is too small.
size_t latestUrl(const char *repo, char *out, size_t cap);
size_t assetUrl(const char *repo, const char *tag, const char *asset, char *out, size_t cap);

// GET /api/update. phase: idle, checking, downloading, verifying, done (signed and selected; `rebooting` says whether
// the reboot still waits for the mount), failed. latest "" = not known yet. error only when failed.
enum class Phase : uint8_t { Idle, Checking, Downloading, Verifying, Done, Failed };
struct Status
{
    Phase phase;
    char latest[kTagCap];  // the newest release of `channel`
    uint32_t got;    // bytes of the image downloaded so far
    uint32_t total;  // its size, 0 when not known
    const char *error;
    bool internet;   // the station is joined to a hotspot (the only way out)
    bool quiet;      // the mount is quiet: an update may start and the reboot may happen
    bool rebooting;  // a new image is selected; Iris restarts once quiet
    Channel channel; // the update channel the release check follows
    bool official;   // this Iris is an official release build (OAC_RELEASE): WiFi updates are allowed
};
// Also "channel", "official" and "ahead" (this Iris is newer than the channel's latest release, e.g. a beta after a
// switch back to Stable: nothing is offered until a newer stable appears; a downgrade needs the explicit confirm).
size_t statusJson(const Status &s, const char *current, char *out, size_t cap);

// An upload is dropped: `limitMs` are over, or after its first 10 s it has come in slower than `minRate` bytes/s on average
// (the server task, and with it every WebSocket STOP, waits for it).
bool uploadTooSlow(uint32_t elapsedMs, size_t received, uint32_t limitMs, uint32_t minRate);
constexpr uint8_t kMaxTimeouts = 3;  // or this many reads in a row brought nothing (1 s each)

// A refusal reads and drops at most `budget` more body bytes: the next read size, 0 when done.
size_t drainStep(size_t left, size_t budget, size_t chunk);
// A transfer with a total deadline (net/Files' page tasks: a page asset's send, a refused upload's linger): the next
// read or send size, up to `chunk`, after `elapsedMs` of `limitMs`; 0 when nothing is left or the time is up. A refusal
// whose body is bigger than that drain lingers there (no httpd time), reading the rest so the close sends no reset,
// for at most kLingerMs.
constexpr uint32_t kLingerMs = 10000;
size_t timedStep(size_t left, uint32_t elapsedMs, uint32_t limitMs, size_t chunk);
// A page asset's whole-send deadline: 2 KB/s (a weak-WiFi phone) plus 10 s.
uint32_t pageSendMs(size_t bytes);

// When a background job that needs the internet is due (net/Update's release check): on each new station connection (up after down), then periodMs after a success (0 = not again on this
// connection), retryMs after a soft failure (no route, rate limit), busyMs when it could not start (the outbound slot
// or the mount was busy). A hard failure waits for the next connection. Never due while down. Loop task only.
class OnlineTimer
{
  public:
    enum class Result : uint8_t { Ok, Busy, Soft, Hard };
    OnlineTimer(uint32_t periodMs, uint32_t retryMs, uint32_t busyMs) : period_(periodMs), retry_(retryMs), busy_(busyMs) {}
    bool due(bool up, uint32_t now);
    void ran(Result r, uint32_t now);

  private:
    uint32_t period_, retry_, busy_;
    uint32_t next_ = 0;
    bool up_       = false;
    bool armed_    = false;
};
// A background job's error code as an OnlineTimer result: nullptr Ok; "busy" (the outbound slot, the mount, the card)
// Busy; "net", "tlsmem", "ratelimit", "github", "server", "memory", "offline" Soft (they cost no download); anything else (notfound, a
// bad file, a SHA-256 mismatch) Hard, so mobile data is not spent on the same failure again.
OnlineTimer::Result resultOf(const char *error);

// The host of an absolute "scheme://host[:port]/..." URL (a download or a redirect's Location) for the update log lines;
// false for a relative one or when it does not fit `cap`.
bool hostOf(const char *url, char *out, size_t cap);

// One connection attempt of a download (net/Update open(): all its redirect hops) ended with `status` (an HTTP status,
// -1 connection, handshake or timeout failure, -2 out of memory, -3 a redirect the client refused). Only a failed
// connection (-1) is retried, once, after a short pause (the caller does the one retry); never a memory failure, a
// refused redirect (it would fail again) or an HTTP status (404, 429, ...).
bool retryOpen(int status);

// The error code a failed HTTPS session reports when it ran out of memory (the page says "no memory for HTTPS").
constexpr const char *kTlsNoMemory = "tlsmem";
// A failed TLS session's esp-tls error (`espErr`, esp_err_t: ESP_ERR_NO_MEM 0x101 when esp-tls itself could not
// allocate) and mbedTLS code (`mbedErr`, negative or the positive value esp-tls records): true when it is an allocation
// failure, of any mbedTLS module (SSL, X.509, PK, ECP, MD, cipher, PEM, PKCS7, DHM; low-level MPI, ASN.1, LMS),
// alone or combined (an mbedTLS code is high-level part + low-level part).
bool tlsNoMemory(int espErr, int mbedErr);
}  // namespace iris::updapi
