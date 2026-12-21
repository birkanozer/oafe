#pragma once

#include <cstddef>
#include <cstdint>

// Status pushes over the page's WebSocket (net/Ws, net/Http): instead of polling GET /api/info, /api/cam, ... the page
// names the topics it shows in one text frame, `{push info,cam,ses}` (no ':', '#' or 0x06, so a Link without pushes
// drops it in its LX200 framer), and the Link sends each topic's GET body as its own BINARY frame, `<topic> <json>`,
// at once and then whenever the body changes (LX200 replies stay TEXT frames, so the two never mix). Nothing is pushed
// to a socket that did not subscribe (a page from before pushes reads every frame as LX200 bytes). `{push }` stops it.
namespace bridge::push
{
// Bit i of a mask is kNames[i]; the route each one mirrors is in net/Http.cpp pushBody().
enum Topic : uint8_t { Info, Nets, Cam, Ses, Guide, Solve, Focus, Af, Sd, Cat, Mnt, Jobs, Prm, kTopics };
extern const char *const kNames[kTopics];

// A WebSocket text frame: true when it is a subscription (starts with '{'; never forwarded as LX200), with mask set to
// the topics named in it (unknown names are skipped, so a newer page still gets the topics this Link knows). A frame
// starting with '{' that is not `{push ...}` is a subscription to nothing.
bool parseSubscribe(const char *p, size_t n, uint16_t &mask);

// FNV-1a of a body, never 0 (0 marks "not sent yet" in the per-topic table).
uint32_t hash(const char *p, size_t n);

// A server-to-client (unmasked, final) binary frame header for `payload` bytes into out (at least 4 bytes); returns its
// length (2, or 4 from 126 bytes on). payload < 65536.
size_t frameHeader(size_t payload, uint8_t *out);

// The change-detection hash of a topic's body: hash() of it, except info, whose "staRssi" value is left out (it jitters
// by a dB or two every second; the keep-alive below still carries the current value), and mnt, whose "age" is left
// out (it grows by the millisecond). The body sent is never altered.
uint32_t topicHash(Topic t, const char *p, size_t n);

// Every subscribed topic goes out again after this long even when unchanged, so the page can tell a live push from a
// silent one (it takes a topic silent for longer than ~25 s as not pushed and polls it again).
constexpr uint32_t kKeepMs = 10000;
// mnt is a heartbeat: due again at every push round (cfg::kWsPushMs, 1 s) even when unchanged, so the page sees its age
// grow when the Drive goes deaf. The loop also marks it due at each fresh reply pair (ws::pushNow, no round wait); 900:
// a round tick within the second after such a frame sends nothing, while the round ticks alone (>= 1000 ms apart, the
// httpd task's jitter well under 100 ms) still send one each.
constexpr uint32_t kMntKeepMs = 900;
constexpr uint32_t keepMs(Topic t)
{
    return t == Mnt ? kMntKeepMs : kKeepMs;
}

// The mnt body (GET /api/mount and its push): the Link's own last :XU#, :GR#, :GD# replies as the page reads them (one
// trailing '#' dropped, JSON-escaped) and age, the ms since that :XU# reply came (-1: none yet). Inputs are C strings;
// the :XU# text past kMntXu bytes and RA/DEC past kMntPos are cut. False when it does not fit cap (kMntBody always does).
// ponytail: kMntXu holds a 22-field :XU# (78 bytes at worst) with room; a longer future reply would be cut (the page then
// reads fewer fields). Upgrade: raise it with the reply.
constexpr size_t kMntXu   = 96;
constexpr size_t kMntPos  = 24;  // "HH:MM:SS#", "sDD*MM'SS#" and their high-precision forms
constexpr size_t kMntBody = 48 + (kMntXu + 2 * kMntPos) * 6 + 3;  // every byte at worst a 6-byte \u00XX escape
bool mntBody(const char *xu, const char *ra, const char *dec, int32_t ageMs, char *out, size_t cap);

// One slot's change table: the hash of each topic's body as last sent and when.
struct Sent
{
    uint32_t hash[kTopics] = {};
    uint32_t at[kTopics]   = {};
    void clear()
    {
        for (uint32_t &h : hash)
            h = 0;
    }
};

// The next topic of `mask` (from bit 0) whose body differs from the one last sent, or that was last sent keepMs() or
// more before nowMs; bodyOf(topic, out, cap) writes the body and returns its length, 0 when there is none this time
// (skipped, asked again next round). On a hit: the topic, with out holding `<name> <body>` (len set) and h its hash,
// to be stored in sent (with nowMs) once the frame went out. kTopics when nothing is due. A body that does not fit cap
// is skipped.
template <class BodyOf> uint8_t nextChanged(uint16_t mask, const Sent &sent, uint32_t nowMs, char *out, size_t cap,
                                            size_t &len, uint32_t &h, BodyOf bodyOf)
{
    for (uint8_t t = 0; t < kTopics; ++t)
    {
        if (!(mask & (1u << t)))
            continue;
        size_t k = 0;
        for (const char *s = kNames[t]; *s && k < cap; ++s)
            out[k++] = *s;
        if (k + 1 >= cap)
            continue;
        out[k++]       = ' ';
        const size_t b = bodyOf(static_cast<Topic>(t), out + k, cap - k);
        if (b == 0 || b >= cap - k)
            continue;
        const uint32_t v = topicHash(static_cast<Topic>(t), out + k, b);
        if (v == sent.hash[t] && nowMs - sent.at[t] < keepMs(static_cast<Topic>(t)))
            continue;
        len = k + b;
        h   = v;
        return t;
    }
    return kTopics;
}

// What a push send did: Sent (all of it), Skip (nothing went out: the phone is not reading; try again next round) or
// Cut (part of the frame went out: the stream is broken, close the client). n: what send() returned (< 0: nothing).
enum class SendResult : uint8_t { Sent, Skip, Cut };
SendResult sendResult(int n, size_t want);
}  // namespace bridge::push
