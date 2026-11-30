#pragma once

#if USE_LCD_UI == 1 && USE_GYRO_LEVEL == 1

    #include "core/Level.hpp"
    #include "core/ui/UiController.hpp"
    #include "core/ui/UiSettings.hpp"

// The MPU-6050 on the RA housing (upstream Gyro does the I2C): averages the accelerometer, runs core::LevelRun and hands
// its moves back as LCD actions (LcdUi applies them through UiMountAdapter, the same Mount calls as Adjust and Set home).
// A missing sensor never blocks anything: the readout says so and the runs refuse. An optional second MPU-6050 at 0x69
// on the DEC body adds Home DEC (and DEC in the startup sequence once calibrated); without it DEC homes by hand.
class LevelAdapter
{
  public:
    void begin();  // probes the sensor (EEPROMStore::initialize has the bus up)
    // Every main-loop pass, with the snapshot UiMountAdapter just filled (its state is the mount's own) and the settings
    // holding the calibration. Returns the move for this pass (None mostly).
    core::LevelCmd update(uint32_t nowMs, const core::MountSnapshot &snap, const core::UiSettings &s);
    void fill(core::MountSnapshot &snap) const;  // the level status; a run shows as Homing
    core::LevelResult start(core::LevelMode mode, uint32_t nowMs, const core::MountSnapshot &snap, const core::UiSettings &s);
    // RA at the home mark, knownAltDeg measured another way: the new row values (lvlalt in 0.01 deg, lvlra in 0.1 deg).
    // Done, or the refusal (NoSensor, Busy, Range); either is shown as the outcome.
    core::LevelResult calibrate(float knownAltDeg, const core::MountSnapshot &snap, int &altOfs, int &raZero);
    // DEC pointing at the pole, RA at the home mark: the new lvldec value (0.1 deg). Done or the refusal (NoSensor: either
    // sensor without a reading; Busy; NotHome: RA more than kDecNeedsRaDeg from home; Range).
    core::LevelResult calibrateDec(const core::MountSnapshot &snap, const core::UiSettings &s, int &decZero);
    bool abort();                              // STOP from any source; true when a run was going
    bool running() const { return _run.running(); }
    const char *status();                      // :XLGS body, valid until the next call

  private:
    void sample(uint32_t nowMs);
    void sampleDec(uint32_t nowMs);
    core::LevelInputs inputs(uint32_t nowMs, const core::MountSnapshot &snap) const;
    uint8_t sensorState() const;
    uint8_t decState() const;
    void outcome(core::LevelResult r);

    static constexpr uint32_t kSampleMs = 25;       // the sensor's 5 Hz low-pass makes faster reads pointless
    static constexpr uint8_t kSamples = 16;         // one average per 400 ms
    static constexpr uint32_t kProbeMs = 5000;      // a missing sensor is looked for again this often

    core::LevelRun _run;
    bool _present = false;
    uint32_t _lastSample = 0, _lastProbe = 0;
    int32_t _sum[4] = {};  // ax, ay, az, temp
    uint8_t _n = 0;
    bool _haveAvg = false;
    float _avg[3] = {};
    int _tempC = 0;
    uint32_t _seq = 0;
    core::LevelReading _reading;  // calibrated, from the last update()
    float _rawAlt = 0;
    // The DEC sensor (I2C 0x69), sampled and averaged like the RA one.
    bool _decPresent = false;
    uint32_t _decLastSample = 0, _decLastProbe = 0;
    int32_t _decSum[3] = {};
    uint8_t _decN = 0;
    bool _decHaveAvg = false;
    float _decAvg[3] = {};
    uint32_t _decSeq = 0;
    core::LevelReading _decReading;
    core::LevelResult _status = core::LevelResult::None;
    uint8_t _outcomes = 0;
    char _body[48];
};

#endif
