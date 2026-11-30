#pragma once

#include <cstddef>
#include <cstdint>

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
}  // namespace bridge::updapi
