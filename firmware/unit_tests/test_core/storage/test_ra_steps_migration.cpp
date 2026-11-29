#include <gtest/gtest.h>
#include <cstdint>
#include "core/storage/RaStepsMigration.hpp"

using core::isOldRaStepsDefault;

namespace {

// Robin E3 numbers: 704.97 mm wheel, 16 tooth pulley, GT2, 8 microsteps; stored as 100x steps/deg at 256 MS.
constexpr float kTransmission = 704.97f / (16 * 2.0f);
constexpr float kOld = kTransmission * (400 * 9) * 8 / 360.0f;  // the 0.9 deg default
constexpr float kNew = kTransmission * (200 * 9) * 8 / 360.0f;
constexpr float kFactor = 25600.0f / 8;

int32_t stored(float stepsPerDeg)  // as EEPROMStore::storeRAStepsPerDegree writes it
{
    return static_cast<int32_t>(stepsPerDeg * kFactor);
}

}  // namespace

TEST(RaStepsMigrationTest, TheOldDefaultIsDropped)
{
    EXPECT_TRUE(isOldRaStepsDefault(stored(kOld), kOld, kFactor));
}

TEST(RaStepsMigrationTest, TheOldDefaultReadBackWithOneDecimalIsDropped)
{
    // :XGR# prints one decimal; a bench :XSR# wrote that value back
    const float wire = static_cast<int32_t>(kOld * 10 + 0.5f) / 10.0f;
    EXPECT_TRUE(isOldRaStepsDefault(stored(wire), kOld, kFactor));
    EXPECT_TRUE(isOldRaStepsDefault(stored(kOld - 0.09f), kOld, kFactor));
    EXPECT_TRUE(isOldRaStepsDefault(stored(kOld + 0.09f), kOld, kFactor));
}

TEST(RaStepsMigrationTest, CalibrationsStay)
{
    EXPECT_FALSE(isOldRaStepsDefault(stored(kNew), kOld, kFactor));
    EXPECT_FALSE(isOldRaStepsDefault(stored(kNew * 1.003f), kOld, kFactor));
    EXPECT_FALSE(isOldRaStepsDefault(stored(kOld + 0.25f), kOld, kFactor));  // a calibration near the old value
    EXPECT_FALSE(isOldRaStepsDefault(stored(kOld - 0.25f), kOld, kFactor));
    EXPECT_FALSE(isOldRaStepsDefault(-1, kOld, kFactor));  // a failed read (0xFFFFFFFF)
}
