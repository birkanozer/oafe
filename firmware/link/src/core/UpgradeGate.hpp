#pragma once

#include <cstddef>
#include <cstdint>

namespace bridge
{
// Watches the first request on an HTTP session, byte by byte as the server reads it, and keeps what the WebSocket
// upgrade decision needs: is it `GET /ws`, and what does its Origin header say. esp_http_server in this Arduino core has
// no pre-handshake hook (CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT is off and it never calls the handler at the upgrade),
// so the net layer feeds this from a recv override and judges the upgrade before the 101 goes out.
// Fails closed: an Origin it cannot read for sure (too long, duplicated, folded, odd framing) is Unreadable, never Absent,
// because Absent is the allowed direction.
class UpgradeGate
{
  public:
    enum class Origin : uint8_t { Absent, Present, Unreadable };
    static constexpr size_t kLine = 128;  // longest header line kept; an Origin line longer than this is Unreadable

    void reset();
    void feed(const char *p, size_t n);  // bytes after the first request's header block are ignored
    bool done() const { return done_; }  // the first request's header block has ended
    bool wsPath() const { return ws_; }  // its request line is `GET /ws` (a query is allowed)
    Origin origin() const { return origin_; }
    const char *originValue() const { return value_; }  // NUL-terminated, trimmed; meaningful when Present
    // The phone id of `GET /ws?id=<16 lowercase hex>` (core/Prime); "" when there is none or it is not valid.
    const char *phoneId() const { return id_; }

  private:
    void endLine();

    char line_[kLine]   = {};
    size_t len_         = 0;
    bool overflow_      = false;
    bool cr_            = false;  // last byte was CR
    bool first_         = true;   // the next line is the request line
    bool lastOrigin_    = false;  // the previous header line was Origin (a folded continuation would extend it)
    bool done_          = false;
    bool ws_            = false;
    Origin origin_      = Origin::Absent;
    char value_[kLine]  = {};
    char id_[17]        = {};
};
}  // namespace bridge
