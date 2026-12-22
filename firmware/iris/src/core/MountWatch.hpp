#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Guide.hpp"

// The guiding watch (m20): reads what guiding measures and suggests the mount's load check when the RA error repeats
// with a period (belt, pulley, gear). It only reads the guider: it never moves or stops anything. DEC backlash is not
// judged here (guiding corrections show it too rarely): that is the mount check's job. One hint, then nothing until the next session (hw/Guide newSession; a loop-source
// run, which has no imaging session, starts afresh each time). Single-threaded: hw/Guide calls it under its mutex.
// The limits are provisional until the hand test.
namespace iris
{
constexpr int kWatchRing            = 1024;
constexpr float kWatchRaStepsPerDeg = 110.15f;  // raFpd: RA full steps per degree, stock OAE
constexpr float kWatchMotorTurnS    = 200 / kWatchRaStepsPerDeg * 3600 / kSiderealArcsecPerS;  // 434.6 s
constexpr float kWatchMinPeriodS    = 240;
constexpr float kWatchMaxPeriodS    = 2400;
constexpr float kWatchMinAmpArcsec  = 3;     // semi-amplitude
constexpr float kWatchMinExplained  = 0.5f;  // share of the detrended variance
constexpr float kWatchMinPeriods    = 3;     // sampled time, in periods
constexpr int kWatchMinDof          = 30;    // samples beyond the fit's parameters: fewer fit noise too well
constexpr uint32_t kWatchGapMs      = 90000; // a longer step between samples is a gap: not sampled time

struct WatchSample
{
    uint32_t ms : 31;
    uint32_t cut : 1;  // the reference moved just before (dither, nudge): a new offset starts here
    float ra;          // the RA offset without the guider's pulses, arcsec
};
static_assert(sizeof(WatchSample) == 8, "8 KB of PSRAM");

class MountWatch
{
  public:
    explicit MountWatch(WatchSample (&ring)[kWatchRing]) : ring_(ring) {}

    // The guider after onFrame: takes its newest counted frame, if there is a new one. nearPole (|DEC| past
    // cfg::kGuideDecCompMaxDeg, where the guider's RA rate is held): nothing is taken.
    void feed(const Guider &g, bool nearPole = false);
    void newRun(bool loop);
    // One counted frame: the RA offset as measured (arcsec), arcsec per RA pulse ms, cut: the reference moved since the
    // last one.
    void sample(uint32_t ms, float ra, float raArcsecPerMs, bool cut);
    void sent(const GuidePulse &p);  // a guide pulse went out
    // One trial period of the RA scan over the whole ring: a full fit, 2048 sinf/cosf and ~40 flops a sample, computed
    // 2-4 ms for 1024 samples at 240 MHz (not measured). A pass is ~0.015 x the ring's span in seconds trials. The loop
    // only tries hw/Guide's mutex, so a trial holds up no STOP or pulse pass: only guide::onFrame and GET wait it out.
    void step();
    void newSession()  // the next hint needs new samples: the ring may be an ended run's
    {
        hint_   = Hint::None;
        passed_ = added_;
        trial_  = 0;
    }
    const char *hint() const;  // "" or "raPeriod"
    bool line(char *out, size_t cap) const;  // the session text's line; false without a hint
    float periodS() const { return periodS_; }

  private:
    enum class Hint : uint8_t
    {
        None,
        RaPeriod
    };
    const WatchSample &at(int i) const { return ring_[(head_ - n_ + i + kWatchRing) % kWatchRing]; }
    bool fit(float periodS, float &explained, float &amp) const;

    WatchSample (&ring_)[kWatchRing];
    int head_ = 0, n_ = 0;
    uint32_t added_ = 0;  // samples ever
    Hint hint_      = Hint::None;
    // the feed
    uint32_t epoch_ = 0, endMs_ = 0;
    int dithers_ = 0, nudges_ = 0;
    bool ditherCut_ = false;  // the last sample's pulse carried a dither
    // pulses
    float raRate_ = 0;  // arcsec per RA ms at the last sample
    float sumRa_  = 0;  // arcsec of RA pulses sent this run
    // scan
    int trial_       = 0;  // the next trial of the pass; 0: none open
    int trials_      = 0;
    uint32_t passed_ = 0;  // added_ at the last pass's start
    float df_ = 0, sampledS_ = 0;
    float bestExpl_ = 0, bestAmp_ = 0, bestS_ = 0;
    float periodS_ = 0, amp_ = 0;
};
}  // namespace iris
