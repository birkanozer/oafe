#pragma once

#include <cstddef>
#include <cstdint>
#include "core/AngleMove.hpp"

namespace core {

// The focus motor on the ESP32 bridge as the Robin sees it (FOCUS_ON_BRIDGE): its last report and the LCD's focus orders
// for the bridge. The bridge polls with :XNF<pos>,<moving># every 250 ms; the reply hands over what the LCD queued since:
// "[S][Z]<n>" = stop first (S), then set zero (Z), then move by n half steps (n may be 0). Moves add up, a stop drops the
// moves queued before it. The values come from the bridge, a trust boundary: the parser checks them first.
//
// STOP delivery: a reply can arrive garbled (the bridge then ignores it and polls again), so a stop stays pending and
// every reply is "S0" until a poll that came after at least two of them reports moving=0 (two, so one bad reply cannot
// hide behind a motor that was already at rest, e.g. an autofocus run between samples). A reply that never arrives makes
// the bridge pause its poll (kXnFocusBackoffMs), so the stop then expires undelivered: that case is the bridge's to fix. Zero and moves queued meanwhile wait for the stop to
// clear (a repeated S would cancel them). A stop is never delivered late: one pressed while the link is stale is dropped,
// a pending one expires kStopMs after the press, and a poll after a stale gap drops every queued order.
class FocusLink
{
  public:
    static constexpr uint32_t kStaleMs = 5000;    // no report this long: no bridge focus (the LCD hides the axis)
    static constexpr int32_t kMaxMove = 99999999;  // queued moves are clamped to +-this (8 digits)
    static constexpr uint32_t kStopMs = 2000;      // a stop not confirmed this long after the press is dropped

    void report(int32_t pos, bool moving, uint32_t nowMs);  // a :XNF poll
    bool fresh(uint32_t nowMs) const;
    int32_t position() const { return _pos; }
    bool moving(uint32_t nowMs) const { return _moving && fresh(nowMs); }

    // LCD orders, each dropped while the link is stale (it would run much later).
    void pushMove(int32_t steps, uint32_t nowMs);
    void pushZero(uint32_t nowMs);
    void pushStop(uint32_t nowMs);
    // The reply to the poll just reported: "S0" while a stop is pending, else "[Z]<n>" and those are cleared
    // (NUL-terminated, at most 11 characters + NUL). cap < 12: writes "" and keeps everything.
    void take(char *out, size_t cap, uint32_t nowMs);
    // The bridge's focus half steps per mm, times 10 (:XNP, v0.20): the LCD's Focus sizes in mm move by it. A value <= 0
    // is ignored; kFocusPerMmX10Def until the bridge tells it.
    void setPerMm(int32_t perMmX10)
    {
        if (perMmX10 > 0)
            _perMmX10 = perMmX10;
    }
    int32_t perMmX10() const { return _perMmX10; }

  private:
    bool _seen = false;
    uint32_t _atMs = 0;
    int32_t _pos = 0;
    bool _moving = false;
    bool _stop = false, _zero = false;
    uint32_t _stopAtMs = 0;  // the press
    uint8_t _stopSent = 0;   // replies that carried it (saturates)
    int32_t _move = 0;
    int32_t _perMmX10 = kFocusPerMmX10Def;
    void dropOrders()
    {
        _stop = _zero = false;
        _move = 0;
    }
};

}  // namespace core
