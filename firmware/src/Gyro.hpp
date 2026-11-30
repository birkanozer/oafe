#pragma once

#if USE_GYRO_LEVEL == 1
struct angle_t {
    float pitchAngle = 0;
    float rollAngle  = 0;
};

class Gyro
{
  public:
    static void startup();
    static void shutdown();
    static angle_t getCurrentAngles();
    static float getCurrentTemperature();
    #if BOARD == BOARD_STM32_MKS_ROBIN_E3
    // MKS Robin E3 level (adapters/LevelAdapter): presence, and one raw read of the accelerometer and temperature
    // registers. False on any I2C error (the caller treats the sensor as gone and probes again with startup()).
    static bool present()
    {
        return isPresent;
    }
    static bool readRaw(int16_t &ax, int16_t &ay, int16_t &az, int16_t &temp, uint8_t addr = MPU6050_I2C_ADDR);
    // The optional DEC sensor: a second MPU-6050 with AD0 high. wake(addr) probes the one at addr (WHO_AM_I reads 0x68 at
    // either address), and wakes it with the same settings as startup(); false when it did not answer.
    static constexpr uint8_t DEC_I2C_ADDR = 0x69;
    static bool wake(uint8_t addr);
    #endif

  private:
    static void collectSample();

    // MPU6050 constants
    enum
    {
        MPU6050_I2C_ADDR = 0x68,  // I2C address of the MPU6050 accelerometer

        // Register addresses
        MPU6050_REG_CONFIG       = 0x1A,
        MPU6050_REG_ACCEL_XOUT_H = 0x3B,
        MPU6050_REG_TEMP_OUT_H   = 0x41,
        MPU6050_REG_PWR_MGMT_1   = 0x6B,
        MPU6050_REG_WHO_AM_I     = 0x75
    };

    static constexpr float EMA_ALPHA           = 0.1f;  // Smoothing factor for exponential moving average
    static const unsigned long SAMPLE_INTERVAL = 5;     // ms between samples

    static bool isPresent;
    static float _pitchEma;
    static float _rollEma;
    static bool _initialized;
    static unsigned long _lastSampleTime;
};
#endif
