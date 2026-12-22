// The names a phone, a card, a router or a GitHub release sees (m28): one assertion per value, so a stray old name fails here.
#include <gtest/gtest.h>

#include <cstring>

#include "IrisConfig.hpp"
#include "core/MotusFw.hpp"
#include "core/OriginCheck.hpp"

using namespace iris;

TEST(NamesTest, SettingsAndWifiDefaults)
{
    EXPECT_STREQ(cfg::kNvsNamespace, "oac");
    EXPECT_STREQ(cfg::kApSsid, "OAC-Iris");
    EXPECT_STREQ(cfg::kApPassDefault, "oac12345");
    EXPECT_STREQ(cfg::kMdnsHost, "oac");
}

TEST(NamesTest, ReleaseRepoAndAssets)
{
    EXPECT_STREQ(cfg::kReleaseRepo, "birkanozer/openastrocam");
    EXPECT_STREQ(cfg::kReleaseAsset, "iris-firmware.bin");
    char name[64];
    ASSERT_GT(motusfw::assetName(3001, name, sizeof(name)), 0u);  // the Robin E3's board id
    EXPECT_STREQ(name, "motus-robin_e3-firmware.bin");
}

TEST(NamesTest, OnlyTheNewHostIsOurs)
{
    EXPECT_TRUE(originAllowed("https://oac.local", 0, 0));
    EXPECT_FALSE(originAllowed("https://oafe.local", 0, 0));
}
