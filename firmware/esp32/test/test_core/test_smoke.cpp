#include <gtest/gtest.h>

#include <cstring>

#include "core/Version.hpp"

TEST(SmokeTest, VersionIsSet)
{
    EXPECT_GT(std::strlen(bridge::kBridgeVersion), 0u);
}
