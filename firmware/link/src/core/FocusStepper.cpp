#include "core/FocusStepper.hpp"

#include <algorithm>
#include <cmath>

namespace bridge
{
namespace
{
// Half-step sequence on IN1..IN4 (bit 0 = IN1): IN1, IN1+IN2, IN2, IN2+IN3, IN3, IN3+IN4, IN4, IN4+IN1. The same coil
// order as the firmware's ULN2003 focuser (AccelStepper HALF4WIRE on IN1, IN3, IN2, IN4), so a motor wired for the Robin
// turns the same way here.
constexpr int8_t kSeq[8] = {0x1, 0x3, 0x2, 0x6, 0x4, 0xC, 0x8, 0x9};
}  // namespace

FocusStepper::FocusStepper(int32_t maxSteps, float speed, float accel, uint32_t holdUs, bool invert)
    : max_(maxSteps > 0 ? maxSteps : 0), speed_(speed > 1 ? speed : 1), accel_(accel > 1 ? accel : 1), holdUs_(holdUs),
      invert_(invert), vmax_(speed_)
{
}

void FocusStepper::restore(int32_t pos, uint8_t phase, int8_t lastDir)
{
    pos_     = clamp(pos);
    target_  = pos_;
    phase_   = phase & 7;
    lastDir_ = lastDir > 0 ? 1 : (lastDir < 0 ? -1 : 0);
    slack_   = lastDir_ > 0 ? bl_ : 0;
}

void FocusStepper::setBacklash(int32_t halfSteps)
{
    const int32_t n = halfSteps > 0 ? halfSteps : 0;
    if (bl_ == 0 || slack_ == bl_)
        slack_ = lastDir_ > 0 ? n : (slack_ > n ? n : slack_);
    else if (slack_ > n)
        slack_ = n;
    bl_ = n;
}

int32_t FocusStepper::need(int8_t dir) const
{
    if (lastDir_ == 0)
        return 0;
    return dir > 0 ? bl_ - slack_ : slack_;
}

int32_t FocusStepper::clamp(int64_t v) const
{
    return static_cast<int32_t>(v < 0 ? 0 : (v > max_ ? max_ : v));
}

int32_t FocusStepper::goal() const
{
    switch (mode_)
    {
        case Mode::Target:
            return target_;
        case Mode::Run:
            return runDir_ > 0 ? max_ : 0;
        default:
            return pos_;
    }
}

int32_t FocusStepper::target() const
{
    return goal();
}

bool FocusStepper::kick()
{
    if (mode_ == Mode::Idle || timer_ == Timer::Step)
        return false;
    timer_ = Timer::Step;
    return true;
}

bool FocusStepper::moveTo(int32_t target)
{
    target_ = clamp(target);
    mode_   = Mode::Target;
    return kick();
}

bool FocusStepper::moveBy(int32_t steps)
{
    const int64_t base = mode_ == Mode::Target ? target_ : pos_;
    return moveTo(clamp(base + steps));
}

bool FocusStepper::run(int8_t dir)
{
    runDir_ = dir < 0 ? -1 : 1;
    mode_   = Mode::Run;
    return kick();
}

void FocusStepper::stop()
{
    if (mode_ == Mode::Idle)
        return;
    // Steps to rest at the current speed: v^2 / 2a, rounded up (the ramp loses at most 2a of v^2 per step); the slack
    // still to cross takes the first of them without moving the counter.
    const int64_t brake = v2_ > 0 ? static_cast<int64_t>(std::ceil(v2_ / (2 * accel_))) : 0;
    const int64_t moved = brake > need(dir_) ? brake - need(dir_) : 0;
    target_             = clamp(static_cast<int64_t>(pos_) + dir_ * moved);
    mode_               = Mode::Target;
}

void FocusStepper::setPosition(int32_t p)
{
    pos_     = clamp(p);
    target_  = pos_;
    v2_      = 0;
    mode_    = Mode::Idle;
    stopped_ = true;
}

void FocusStepper::setRate(int rate)
{
    static constexpr float kFactor[5] = {0, 0.05f, 0.2f, 0.5f, 1.0f};  // MeadeCommandProcessor -> Mount::focusSetSpeedByRate
    vmax_                             = kFactor[std::clamp(rate, 1, 4)] * speed_;
}

int8_t FocusStepper::coils() const
{
    return kSeq[invert_ ? (8 - phase_) & 7 : phase_];
}

FocusStepper::Tick FocusStepper::onTimer()
{
    if (mode_ != Mode::Idle)
    {
        const int64_t d = static_cast<int64_t>(goal()) - pos_;
        if (v2_ > 0 && (dir_ > 0 ? pos_ >= max_ : pos_ <= 0))
            v2_ = 0;  // an overshoot would leave 0..max: halt on the limit instead
        if (v2_ <= 0 && d == 0)
        {
            mode_    = Mode::Idle;  // at rest on the goal
            stopped_ = true;
        }
        else
        {
            if (v2_ <= 0)
                dir_ = d > 0 ? 1 : -1;
            int64_t ahead = d * dir_;  // steps still to go in the direction of motion; <= 0: past the goal
            if (ahead > 0)
                ahead += need(dir_);  // the slack first
            const float a2      = 2 * accel_;
            float next;
            if (ahead <= 0)
                next = v2_ - a2;  // brake, then come back
            else
            {
                const float cap2 = vmax_ * vmax_;
                next             = std::min(v2_ + a2, a2 * static_cast<float>(ahead - 1));  // still able to stop on it
                next             = std::min(next, v2_ > cap2 ? std::max(v2_ - a2, cap2) : cap2);  // rate lowered: ramp down
                next             = std::max(next, v2_ - a2);  // never brake harder than the ramp (overshoot instead)
            }
            if (lastDir_ == 0)
                slack_ = dir_ > 0 ? bl_ : 0;  // first motion: taken as against its flank already
            lastDir_ = dir_;
            if (need(dir_) > 0)
                slack_ += dir_;  // through the slack: the shaft does not turn, the counter stays
            else
                pos_ += dir_;
            phase_     = static_cast<uint8_t>((phase_ + dir_) & 7);
            v2_        = next > 0 ? next : 0;
            timer_     = Timer::Step;
            energized_ = true;
            // floor: the first step's speed, so a tiny v^2 left by braking never means one very long wait
            const float v = std::sqrt(std::max(v2_, std::min(a2, vmax_ * vmax_)));
            return {static_cast<uint32_t>(1e6f / v), coils()};
        }
    }
    if (timer_ == Timer::Step && energized_)
    {
        timer_ = Timer::Hold;
        return {holdUs_ > 0 ? holdUs_ : 1, kKeep};
    }
    timer_ = Timer::Off;
    if (energized_)
    {
        energized_ = false;
        return {0, 0};
    }
    return {0, kKeep};
}

bool FocusStepper::takeStopped()
{
    const bool s = stopped_;
    stopped_     = false;
    return s;
}
}  // namespace bridge
