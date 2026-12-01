#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Arbiter.hpp"

// The focus motor's front ends, pure: the LX200 focus commands the bridge answers itself (instead of the Robin), and the
// GET/POST /api/focus bodies. The motor itself is hw/Focus (FocusPort), its step logic core/FocusStepper.
namespace bridge
{
struct FocusState
{
    int32_t pos;     // half steps, 0..max
    int32_t target;  // where it is heading (= pos when idle)
    bool moving;
    int32_t max;     // cfg::kFocusMaxSteps
    int32_t backlash = 0;  // half steps taken up on a reversal (core/FocusStepper), 0 = off
};

// The motor as the front ends (and autofocus) drive it. hw/Focus implements it thread-safe: any task may call it.
struct FocusPort
{
    virtual void moveBy(int32_t steps) = 0;  // relative; adds to the target of a move in progress
    virtual void moveTo(int32_t pos) = 0;    // absolute, clamped to 0..max
    virtual void run(int8_t dir) = 0;        // continuous: -1 in (toward 0), +1 out, until stop() or the limit
    virtual void stop() = 0;                 // ramps down
    virtual void setRate(int rate) = 0;      // 1..4: 5, 20, 50, 100 % of cfg::kFocusSpeed
    virtual void setPosition(int32_t pos) = 0;  // halts at once and sets the counter (0 = set zero)
    virtual void setBacklash(int32_t halfSteps) = 0;  // 0..cfg::kFocusBacklashMax, stored (NVS)
    virtual FocusState state() = 0;
};

// Answers an LX200 command as firmware/drive/src/core/meade/MeadeParserFocus.cpp would with the focuser fitted, plus :MXf<n>#
// (MeadeParserMovement.cpp, focus axis). Returns -1 when cmd (":...#") is none of these, else the reply length written
// to out (0 = silent). Every :F... spelling is ours, unknown ones silent as in the firmware; cap >= 16.
int focusLx(const char *cmd, size_t len, FocusPort &f, char *out, size_t cap);

// The arbiter's local responder for the focus commands; :Q# stops the focus too (as the firmware's onStopAll).
class FocusResponder : public LocalResponder
{
  public:
    explicit FocusResponder(FocusPort &f) : f_(f) {}
    int answer(const char *cmd, size_t len, char *out, size_t cap) override { return focusLx(cmd, len, f_, out, cap); }
    void stopAll() override { f_.stop(); }

  private:
    FocusPort &f_;
};

// GET /api/focus: {"pos":n,"moving":b,"target":n,"max":n,"backlash":n}. False when it does not fit cap (with NUL).
bool focusStatusJson(const FocusState &s, char *out, size_t cap);

// POST /api/focus body: exactly one of {"move":n} (relative), {"to":n} (absolute), {"stop":true}, {"zero":true},
// {"backlash":n} (half steps, 0..cfg::kFocusBacklashMax); n an integer (no fraction or exponent) within int32. Other keys
// are ignored.
enum class FocusOp : uint8_t
{
    Bad,
    Move,
    To,
    Stop,
    Zero,
    Backlash
};
struct FocusRequest
{
    FocusOp op;
    int32_t value;
};
FocusRequest parseFocusPost(const char *body, size_t n);
void applyFocus(const FocusRequest &r, FocusPort &f);  // Bad does nothing
}  // namespace bridge
