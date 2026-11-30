#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

// MPU-6050 on the RA housing (it turns with RA), its z axis along the polar axis. Accelerometer only: with g the
// gravity vector in the sensor frame, the polar-axis elevation is asin(|g_z| / |g|) whatever the RA angle, and the RA
// angle about the polar axis is atan2(g_x, g_y). |g_z| makes the sensor's z direction (towards or away from the pole)
// irrelevant; the RA direction this gives is checked against the motor on the first move (LevelRun).
//
// Optional DEC sensor: a second MPU-6050 (I2C 0x69) on the DEC body, its z axis along the DEC axis. The same maths gives
// the DEC angle (levelAngles' raDeg with the DEC zero; raValid = the axis is not near vertical). With RA at home
// (counterweight down) the DEC axis lies in the meridian plane, so gravity across it points along the meridian whatever
// the polar-axis elevation: the reading does not change with ALT, and DEC home (the tube along the polar axis, pointing
// at the pole) reads the same before and after Level ALT. Off RA home it is off by about the RA error * cot(latitude),
// so Home DEC needs RA within kDecNeedsRaDeg of home (after Home RA: within the tolerance).

struct LevelReading
{
    bool valid = false;    // |g| plausible (0.8..1.2 g)
    bool raValid = false;  // and the polar axis at most kLevelMaxAltDeg up: the RA angle means something
    float altDeg = 0;      // polar-axis elevation, calibrated
    float raDeg = 0;       // RA angle from the calibrated home, -180..180
};

constexpr float kLevelMaxAltDeg = 80.0f;  // above this the RA angle is ill-conditioned (|g| across the axis < 0.17 g)
constexpr float kLevelMinAltDeg = 5.0f;   // below this |g_z| folds at the horizon: no auto-level target there

float wrap180(float deg);

// ax..az in any one unit; gUnit = that unit's 1 g (16384 counts at +-2 g). altOfsDeg, raZeroDeg: the calibration.
LevelReading levelAngles(float ax, float ay, float az, float gUnit, float altOfsDeg, float raZeroDeg);

// Calibration at the OAE home mark (counterweight down) with the polar-axis elevation measured another way
// (inclinometer, phone level app): the offsets that make this reading show knownAltDeg and RA 0. A typed angle is used
// rather than the two-position (RA 0 / 180) average, because turning about the polar axis leaves g_z unchanged, so the
// average cannot remove the accelerometer's own z offset (up to ~80 mg, several degrees of ALT).
// False: the reading is unusable or knownAltDeg is outside kLevelMinAltDeg..kLevelMaxAltDeg.
bool levelCalibrate(float ax, float ay, float az, float gUnit, float knownAltDeg, float &altOfsDeg, float &raZeroDeg);

// What a run does. Wire values of :XLGS <run>.
enum class LevelMode : uint8_t
{
    Idle,
    HomeRa,   // RA until the sensor's RA angle is 0, then RA home is set there
    Level,    // ALT until the polar-axis elevation equals the target (|latitude|)
    Sequence,  // HomeRa, HomeDec (with a calibrated DEC sensor), then Level: the guided startup
    HomeDec    // DEC until the DEC sensor reads 0 (pointing at the pole), then DEC home is set there
};

// How the last run ended or why it was refused. Wire values of :XLGS <result>.
enum class LevelResult : uint8_t
{
    None,        // no run since boot
    Running,
    Done,
    Stopped,     // STOP, or something else moved the mount
    NoSensor,    // no sensor, or no usable reading
    Timeout,     // too many moves, a move or a reading that took too long
    NoProgress,  // the sensor did not follow the move (stalled, wrong axis, scale far off)
    Busy,        // refused: the mount is not idle, or a driver fault
    NotHome,     // refused: Level needs RA within kLevelHomeDeg of home (Home RA first)
    Range,         // refused: target outside 5..80 deg, or too far to go
    NotCalibrated  // refused: no calibration stored yet (the RA zero would be wherever the sensor happens to sit)
};

constexpr float kLevelHomeDeg = 5.0f;
constexpr float kDecNeedsRaDeg = 1.0f;  // Home DEC: RA this close to home (about 1.15 deg of DEC error at 41 deg latitude)

// Per-axis limits of a seek.
struct LevelAxis
{
    float stepsPerDeg;   // slew microsteps per degree (sign = the configured direction)
    float stepsPerSec;   // max speed, for the move timeout
    float probeDeg;      // first move at most this far (checks the direction before a long move)
    float maxMoveDeg;    // later moves at most this far
    float maxTotalDeg;   // refused (Range) when the first reading is further than this from the target
    float verifyMinDeg;  // a move this long or longer must show on the sensor (gain 0.3..3)
};

// Everything a tick needs, filled by the adapter.
struct LevelInputs
{
    uint32_t nowMs;
    bool sensor;           // the sensor answers
    uint32_t seq;          // averages published so far (a new reading increments it)
    LevelReading reading;  // the latest average
    bool moving;           // any mount motion (slew, jog, AZ/ALT/Focus, tracking, driver check)
    int32_t raPos, altPos;  // stepper positions (slew microsteps)
    // The DEC sensor (all zero without one).
    bool decSensor;
    uint32_t decSeq;
    LevelReading decReading;  // raDeg = the DEC angle from the calibrated pole
    int32_t decPos;
};

struct LevelCmd
{
    enum Kind : uint8_t
    {
        None,
        MoveRa,     // steps
        MoveAlt,    // steps
        SetRaHome,  // RA home here (sensor RA angle within tolerance of 0)
        Stop,       // a run failed while its own move ran: stop the mount
        MoveDec,    // steps
        SetDecHome  // DEC home here (DEC sensor angle within tolerance of 0)
    } kind = None;
    int32_t steps = 0;
};

// The closed loop for Level and Home RA: settle, take a fresh average, move by the error (the first move a short probe),
// check the sensor followed, repeat until within tolerance. Bounded: kMaxMoves moves, a timeout per move and per reading.
class LevelRun
{
  public:
    static constexpr uint32_t kSettleMs = 1000;      // after motion stops, before a reading counts
    static constexpr uint32_t kReadTimeoutMs = 3000;  // a fresh reading must arrive within this
    static constexpr uint8_t kMaxMoves = 16;
    static constexpr float kMaxRaDeg = 120.0f;        // Home RA refuses beyond this (the way may cross the limits)

    // idleOk: the mount is idle and no driver fault blocks the axes. targetAltDeg: |latitude| (Level, Sequence).
    // dec: the DEC axis (HomeDec, and a Sequence with withDec: a calibrated DEC sensor is there).
    // Running when started, else the refusal (also kept as result()).
    LevelResult start(LevelMode mode, const LevelInputs &in, bool idleOk, float targetAltDeg, float tolDeg, const LevelAxis &ra,
                      const LevelAxis &alt, const LevelAxis &dec = LevelAxis{}, bool withDec = false);
    LevelCmd tick(const LevelInputs &in);
    void abort();  // STOP from any source: Stopped, no more commands

    LevelMode mode() const { return _mode; }
    LevelResult result() const { return _result; }
    bool running() const { return _mode != LevelMode::Idle; }
    bool seekingRa() const { return running() && _seek == Seek::Ra; }  // a Sequence seeks RA, then DEC, then ALT
    bool seekingDec() const { return running() && _seek == Seek::Dec; }

  private:
    enum class Phase : uint8_t
    {
        Settle,
        Measure,
        Moving
    };
    enum class Seek : uint8_t
    {
        Ra,
        Dec,
        Alt
    };
    LevelCmd fail(LevelResult r, bool ownMove = false);
    void beginAxis(Seek s, const LevelInputs &in);
    LevelCmd measured(const LevelInputs &in);
    LevelCmd axisDone(const LevelInputs &in);
    const LevelAxis &axis() const { return _seek == Seek::Ra ? _raAxis : (_seek == Seek::Dec ? _decAxis : _altAxis); }
    uint32_t seqOf(const LevelInputs &in) const { return _seek == Seek::Dec ? in.decSeq : in.seq; }

    LevelMode _mode = LevelMode::Idle;
    LevelResult _result = LevelResult::None;
    Phase _phase = Phase::Settle;
    Seek _seek = Seek::Ra;  // the axis being sought
    bool _withDec = false;  // a Sequence homes DEC between RA and ALT
    float _target = 0, _tol = 0.1f;
    LevelAxis _raAxis{}, _altAxis{}, _decAxis{};
    float _dir = 1;  // +1, or -1 after the first move went the wrong way
    bool _flipped = false;
    uint8_t _moves = 0;
    bool _havePrev = false;
    float _prevValue = 0, _prevCmdDeg = 0;
    uint32_t _from = 0;      // phase start
    uint32_t _needSeq = 0;   // Measure: the first reading that counts
    uint32_t _moveMs = 0;    // Moving: timeout
    int32_t _expRa = 0, _expAlt = 0, _expDec = 0;  // positions the mount must be at (own moves only)
};

// :XLGS reply body without the '#': "<sensor>,<alt>,<ra>,<temp>,<run>,<result>,<decSensor>,<dec>" (docs/lx200-extensions.md).
// sensor 0 none, 1 reading, 2 no usable reading; alt and ra in degrees with two decimals (0.00 unless sensor is 1); temp
// whole deg C (0 without a sensor); run = LevelMode, result = LevelResult; decSensor and dec the same for the DEC sensor
// (dec 0.00 unless decSensor is 1). Integer maths only (no float printf on the board).
size_t formatLevelStatus(char *out, size_t n, uint8_t sensor, float altDeg, float raDeg, int tempC, LevelMode run, LevelResult result,
                         uint8_t decSensor = 0, float decDeg = 0.0f);

}  // namespace core
