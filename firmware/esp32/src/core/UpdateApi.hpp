#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Pure parts of the bridge updates (net/Update): the POST /api/update JSON commands, release tags, the GitHub URLs and
// the GET /api/update body. docs/architecture.md section 6 "Phone updates".
namespace bridge::updapi
{
struct Version
{
    uint16_t major, minor, patch;
};

// "0.12.0" or "v0.12.0": three dot-separated numbers of 1..3 digits, nothing else.
bool parseVersion(const char *s, size_t n, Version &out);
int compare(const Version &a, const Version &b);  // <0, 0, >0

// A release tag the bridge installs: "v" + a version, e.g. "v0.13.0".
bool validTag(const char *s, size_t n);

// The tag from github.com's redirect of /releases/latest: ".../releases/tag/v0.13.0" (absolute or relative). False when
// it is not that shape or the tag is not validTag. `cap` must hold the tag and its NUL.
bool tagFromLocation(const char *loc, char *tag, size_t cap);

// The newest firmware tag among the ".../releases/tag/<tag>" links of a page read in pieces (the releases Atom feed,
// github.com/<repo>/releases.atom): the fallback when /releases/latest points at a release that is not a firmware
// version (any tag other than vX.Y.Z, e.g. a data or test release). Only exact validTag tags count (vX.Y.Z; not
// catalog-*, not v1.0.0-rc1). A link split between two pieces is still found.
class TagScan
{
  public:
    void feed(const char *p, size_t n);
    bool best(char *tag, size_t cap) const;  // false: no firmware tag seen

  private:
    std::string tail_;
    Version best_{};
    bool have_ = false;
};
// https://github.com/<repo>/releases.atom. 0 when `cap` is too small.
size_t feedUrl(const char *repo, char *out, size_t cap);

enum class Cmd : uint8_t { Invalid, Check, Latest, Tag };
// {"check":true} | {"github":"latest"} | {"github":"vX.Y.Z"}, the github forms optionally with "downgrade":true (an
// image not newer than this bridge is refused without it). For Tag the tag is copied to `tag`.
Cmd parseCmd(const char *json, size_t n, char *tag, size_t cap, bool &downgrade);

// A .sig file (or the upload's sig= value): "<version>:<128 hex digits>", then only optional whitespace; the version
// as parseVersion without the "v", at most 11 characters. `version` gets it NUL-terminated (cap >= 12).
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
    char latest[16];
    uint32_t got;    // bytes of the image downloaded so far
    uint32_t total;  // its size, 0 when not known
    const char *error;
    bool internet;   // the station is joined to a hotspot (the only way out)
    bool quiet;      // the mount is quiet: an update may start and the reboot may happen
    bool rebooting;  // a new image is selected; the bridge restarts once quiet
};
size_t statusJson(const Status &s, const char *current, char *out, size_t cap);

// A refusal reads and drops at most `budget` more body bytes: the next read size, 0 when done.
size_t drainStep(size_t left, size_t budget, size_t chunk);

// When a background job that needs the internet is due (net/Update's release check, hw/Catalog's fetch of a missing
// catalog): on each new station connection (up after down), then periodMs after a success (0 = not again on this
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
// Busy; "net", "ratelimit", "github", "server", "memory", "offline" Soft (they cost no download); anything else (notfound, a bad file, a
// SHA-256 mismatch) Hard, so mobile data is not spent on the same failure again.
OnlineTimer::Result resultOf(const char *error);
}  // namespace bridge::updapi
