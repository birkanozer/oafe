#pragma once

#include <cstddef>

// The camera's NTC temperature sensor: the ADC node voltage to degrees C, and the master-dark key of a reading. Pure
// functions; hw reads the pin. Divider 3.3 V -> rFixed -> node (GPIO2) -> NTC -> GND.
namespace bridge
{
struct NtcCfg
{
    float b      = 3950;   // beta, K
    float r25    = 10000;  // NTC ohms at 25 C
    float rFixed = 10000;  // divider resistor ohms (the measured value)
};

// The sensor setting of a Link that never stored one (hw/CamTemp, CamLimits): On. A board with no NTC is kept out of the
// darks by the pin probe (hw) and NtcTrust, not by the setting.
constexpr bool kNtcDefaultOn = true;

// The settings' ranges (POST /api/cam "ntc"): b 2000-6000 K, r25 and rFixed 1000-200000 ohm.
bool ntcCfgValid(const NtcCfg &cfg);

// Sensor C from the node voltage `mv` (beta model). False, no reading, for mv >= 3050 (the ADC saturates near 3.1 V at
// 12 dB: an open NTC, or colder than about -23 C), mv < 100 (short) or a config value not positive and finite.
bool ntcCelsius(int mv, const NtcCfg &cfg, float &out);

// Whether the sensor's readings can be believed, fed once per read cycle (2 s): `valid` and the reading in -25..+60 C,
// trusted after 15 in a row (30 s) whose spread (max - min) is <= 2.0 C. An invalid reading or a step over 3.0 C from
// the last one starts over (that reading is not counted). An unfitted board (a floating pin, or one carrying the IO2
// LED) gives noise that never holds still for that long; hw makes `have` the trusted state, so such a board keeps notemp.
class NtcTrust
{
public:
    static constexpr int kCount = 15;
    void feed(bool valid, float c);
    bool trusted() const;
    void reset() { n_ = 0; }

private:
    float w_[kCount] = {};  // the last 15 readings (a ring)
    int n_           = 0;   // valid readings in a row, capped at kCount
    int head_        = 0;   // where the next one goes
};

// The OAFETEMP key (kTempKeyNone when !have, else "t<C>", C = 5 x round(c / 5), half away from zero, never "t-0").
// `cap` of 12 holds every key a reading in range makes.
void tempKey(bool have, float c, char *out, size_t cap);

// A frame's reading as it is kept: rounded to 0.1 C (half away from zero), the value its FITS CCD-TEMP prints, so a
// re-stack reading the cards back keys the same step as the run's own stack.
float ccdRound(float c);

// A run's readings, one per frame (NaN: that frame had none): how many, min, median (an even count: the mean of the two
// middle ones) and max. A dark run's master is keyed by tempKey(n > 0, med). Sorts `c` in place (readings first).
struct TempStats
{
    int n;
    float min, med, max;  // 0 when n is 0
};
TempStats tempStats(float *c, int n);
}  // namespace bridge
