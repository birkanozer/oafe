#pragma once

#include <cstdint>

#include "IrisConfig.hpp"

// How long the one httpd task may be held by slow or hostile clients (net/Ws): every WebSocket STOP and POST /api/stop
// waits meanwhile. A request (its head, body, the server's purge of an unread body and its replies together) may take
// cfg::kRequestMs of reading and sending in all, less what the task has spent on it lately, but
// at least cfg::kRequestCrowdedMs. So one slow phone gets its time, and a pool full of them cannot add theirs up. A small
// body (a STOP, a control) that comes after its head gets cfg::kBodyMs even then, once per cfg::kBodyEveryMs, so one lost
// packet does not cut it, and so does every frame of an open WebSocket (`floor`), so another client's stall does not cost
// a good phone its WebSocket. N requests in a row stay under (kRequestMs + their floors + kBodyMs) * 4 / 3: 9 s for the 7
// other sessions, one of them a WebSocket.
// The clock runs from one read to the next, not only while waiting, and a request whose time is up reads nothing more,
// even bytes that are there: a client that never pauses ends as a slow one does.
namespace iris
{
class HttpWait
{
public:
    void start(uint32_t now, uint32_t floor = cfg::kRequestCrowdedMs)  // a request's first read or send
    {
        const uint32_t back = (now - at_) / kBackPer;  // spent time is forgotten at a quarter of the clock's pace
        at_ += back * kBackPer;
        spent_ -= back < spent_ ? back : spent_;
        const uint32_t rest = cfg::kRequestMs - spent_;
        left_               = rest > floor ? rest : floor;
        last_               = now;
        uploading_          = false;
        body_               = false;
    }
    void body() { body_ = true; }  // what is read next is a small body
    // The body being read may take `ms` in all instead, not counted for the others, until uploadEnd().
    void upload(uint32_t now, uint32_t ms)
    {
        uploading_ = true;
        upload_    = ms;
        last_      = now;
    }
    void uploadEnd(uint32_t now)
    {
        uploading_ = false;
        last_      = now;
    }
    uint32_t left(uint32_t now)
    {
        if (uploading_)
            return upload_;
        if (body_ && left_ < cfg::kBodyMs && now - bodyAt_ >= cfg::kBodyEveryMs)
        {
            left_   = cfg::kBodyMs;
            bodyAt_ = now;
        }
        body_ = false;
        return left_;
    }
    // One read of the request: recv(ms) may wait that long. `timeout` with the time up, whatever is there.
    template <class Clock, class Recv> int read(Clock clock, Recv recv, int timeout)
    {
        const uint32_t ms = left(clock());
        if (ms == 0)
            return timeout;
        const int n        = recv(ms < cfg::kHttpReadMs ? ms : cfg::kHttpReadMs);
        const uint32_t now = clock();
        spend(now - last_);
        last_ = now;
        return n;
    }
    // One send: with the time up it still sends what fits without waiting (a refusal's reply). The handler's own work
    // before it is not the client's.
    template <class Clock, class Send> int send(Clock clock, Send send)
    {
        const uint32_t t0 = clock();
        const int n       = send(left(t0));
        last_             = clock();
        spend(last_ - t0);
        return n;
    }

private:
    void spend(uint32_t ms)
    {
        uint32_t &left = uploading_ ? upload_ : left_;
        left -= ms < left ? ms : left;
        if (!uploading_)
            spent_ = spent_ + ms < cfg::kRequestMs ? spent_ + ms : cfg::kRequestMs;
    }

    static constexpr uint32_t kBackPer = 4;
    uint32_t at_     = 0;
    uint32_t spent_  = 0;  // at most cfg::kRequestMs
    uint32_t left_   = 0;
    uint32_t last_   = 0;  // the end of the request's last read or send
    uint32_t upload_ = 0;
    uint32_t bodyAt_ = 0;  // when a body last got its extra time
    bool uploading_  = false;
    bool body_       = false;
};
}  // namespace iris
