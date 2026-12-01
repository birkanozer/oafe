#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/JsonLite.hpp"
#include "core/SavedNets.hpp"

using namespace bridge;

namespace
{
std::vector<std::string> ssids(const SavedNets &l)
{
    std::vector<std::string> v;
    for (uint8_t i = 0; i < l.count(); ++i) v.emplace_back(l[i].ssid);
    return v;
}

using V = std::vector<std::string>;
}  // namespace

TEST(SavedNetsTest, AddAppendsAndUpdatesInPlace)
{
    SavedNets l;
    EXPECT_EQ(l.put("A", "12345678"), NetEdit::Ok);
    EXPECT_EQ(l.put("B", ""), NetEdit::Ok);  // open hotspot
    EXPECT_EQ(l.put("A", "87654321"), NetEdit::Ok);
    EXPECT_EQ(ssids(l), (V{"A", "B"}));
    EXPECT_STREQ(l[0].pass, "87654321");
    EXPECT_EQ(l.find("B"), 1);
    EXPECT_EQ(l.find("C"), -1);
}

TEST(SavedNetsTest, RejectsInvalid)
{
    SavedNets l;
    EXPECT_EQ(l.put("", "12345678"), NetEdit::Invalid);
    EXPECT_EQ(l.put("A", "short"), NetEdit::Invalid);
    EXPECT_EQ(l.put(std::string(33, 'a').c_str(), "12345678"), NetEdit::Invalid);
    EXPECT_EQ(l.put(nullptr, "12345678"), NetEdit::Invalid);
    EXPECT_EQ(l.count(), 0);
}

TEST(SavedNetsTest, CapIsFullButUpdateStillWorks)
{
    SavedNets l;
    for (uint8_t i = 0; i < cfg::kMaxSavedNets; ++i) EXPECT_EQ(l.put(std::string(1, char('A' + i)).c_str(), "12345678"), NetEdit::Ok);
    EXPECT_EQ(l.put("Z", "12345678"), NetEdit::Full);
    EXPECT_EQ(l.count(), cfg::kMaxSavedNets);
    EXPECT_EQ(l.put("A", "abcdefgh"), NetEdit::Ok);
    EXPECT_STREQ(l[0].pass, "abcdefgh");
}

TEST(SavedNetsTest, RemoveKeepsOrder)
{
    SavedNets l;
    l.put("A", "");
    l.put("B", "");
    l.put("C", "");
    EXPECT_EQ(l.remove("B"), NetEdit::Ok);
    EXPECT_EQ(ssids(l), (V{"A", "C"}));
    EXPECT_EQ(l.remove("B"), NetEdit::Unknown);
    EXPECT_EQ(l.remove("A"), NetEdit::Ok);
    EXPECT_EQ(l.remove("C"), NetEdit::Ok);
    EXPECT_EQ(l.count(), 0);
}

TEST(SavedNetsTest, UpMovesOnePlace)
{
    SavedNets l;
    l.put("A", "");
    l.put("B", "12345678");
    l.put("C", "");
    EXPECT_EQ(l.up("C"), NetEdit::Ok);
    EXPECT_EQ(ssids(l), (V{"A", "C", "B"}));
    EXPECT_STREQ(l[2].pass, "12345678");  // the pass moves with its SSID
    EXPECT_EQ(l.up("C"), NetEdit::Ok);
    EXPECT_EQ(ssids(l), (V{"C", "A", "B"}));
    EXPECT_EQ(l.up("C"), NetEdit::Ok);  // already first: unchanged
    EXPECT_EQ(ssids(l), (V{"C", "A", "B"}));
    EXPECT_EQ(l.up("X"), NetEdit::Unknown);
}

TEST(SavedNetsTest, SsidsAreExactBytes)
{
    SavedNets l;
    l.put("Phone", "");
    EXPECT_EQ(l.find("phone"), -1);
    EXPECT_EQ(l.put("phone", ""), NetEdit::Ok);
    EXPECT_EQ(l.count(), 2);
}

TEST(SavedNetsTest, MigratesLegacyOnlyIntoEmptyList)
{
    SavedNets l;
    EXPECT_FALSE(l.adoptLegacy("", ""));  // nothing stored before
    EXPECT_FALSE(l.adoptLegacy("A", "bad"));
    EXPECT_TRUE(l.adoptLegacy("Old", "12345678"));
    EXPECT_EQ(ssids(l), (V{"Old"}));
    EXPECT_STREQ(l[0].pass, "12345678");
    EXPECT_FALSE(l.adoptLegacy("Other", "12345678"));
    EXPECT_EQ(l.count(), 1);
}

TEST(SavedNetsTest, BlobRoundTrip)
{
    SavedNets l;
    l.put("Ay\xc5\x9f" "e\xe2\x80\x99s iPhone", "12345678");
    l.put("B", "");
    uint8_t blob[SavedNets::kBlobMax];
    const size_t n = l.toBlob(blob);
    EXPECT_EQ(n, 1 + 2 * sizeof(SavedNet));
    SavedNets m;
    ASSERT_TRUE(m.fromBlob(blob, n));
    EXPECT_EQ(ssids(m), ssids(l));
    EXPECT_STREQ(m[0].pass, "12345678");
    EXPECT_STREQ(m[1].pass, "");

    SavedNets empty;
    EXPECT_EQ(empty.toBlob(blob), 1u);  // an empty list is stored too, so a removed last entry stays removed
    ASSERT_TRUE(m.fromBlob(blob, 1));
    EXPECT_EQ(m.count(), 0);
}

TEST(SavedNetsTest, BlobRejectsBadHeaderAndDropsBadEntries)
{
    uint8_t blob[1 + 3 * sizeof(SavedNet)] = {};
    SavedNets m;
    m.put("X", "");
    EXPECT_FALSE(m.fromBlob(blob, sizeof(blob)));  // version 0
    EXPECT_EQ(m.count(), 0);
    blob[0] = 1;
    EXPECT_FALSE(m.fromBlob(blob, sizeof(blob) - 1));  // not whole entries
    EXPECT_FALSE(m.fromBlob(blob, 0));
    EXPECT_FALSE(m.fromBlob(nullptr, 1));

    SavedNet *e = reinterpret_cast<SavedNet *>(blob + 1);
    std::strcpy(e[0].ssid, "A");
    std::strcpy(e[1].ssid, "A");  // duplicate
    std::memset(e[2].ssid, 'C', sizeof(e[2].ssid));  // not terminated
    ASSERT_TRUE(m.fromBlob(blob, sizeof(blob)));
    EXPECT_EQ(ssids(m), (V{"A"}));
}

TEST(SavedNetsTest, BlobPastCapKeepsFirst)
{
    constexpr size_t kN = cfg::kMaxSavedNets + 2;
    uint8_t blob[1 + kN * sizeof(SavedNet)] = {1};
    SavedNet *e = reinterpret_cast<SavedNet *>(blob + 1);
    for (size_t i = 0; i < kN; ++i) e[i].ssid[0] = static_cast<char>('A' + i);
    SavedNets m;
    ASSERT_TRUE(m.fromBlob(blob, sizeof(blob)));
    EXPECT_EQ(m.count(), cfg::kMaxSavedNets);
    EXPECT_STREQ(m[0].ssid, "A");
}

// The try order is the list order, whatever the scan order or signal; unseen networks are skipped.
TEST(SavedNetsTest, TryOrderIsListOrderOfSeen)
{
    SavedNets l;
    l.put("Home", "12345678");
    l.put("Phone", "12345678");
    l.put("Car", "");
    const std::vector<std::string> scan = {"Car", "Neighbour", "Home", "Car"};  // strongest first, duplicates possible
    auto seen = [&](const char *s) {
        for (const auto &x : scan)
            if (x == s) return true;
        return false;
    };
    uint8_t order[cfg::kMaxSavedNets];
    ASSERT_EQ(l.seenInOrder(seen, order), 2);
    EXPECT_EQ(order[0], 0);  // Home
    EXPECT_EQ(order[1], 2);  // Car
    EXPECT_EQ(l.seenInOrder([](const char *) { return false; }, order), 0);
}

// Access point up: strongest saved network first, list order on a tie, none below the floor or unseen.
TEST(SavedNetsTest, ByRssiStrongestFirstAboveFloor)
{
    SavedNets l;
    l.put("Home", "12345678");
    l.put("Phone", "12345678");
    l.put("Car", "");
    l.put("Van", "12345678");
    l.put("Boat", "12345678");
    const int16_t rssi[] = {-70, -50, SavedNets::kNotSeen, -70, -81};
    uint8_t order[cfg::kMaxSavedNets];
    ASSERT_EQ(l.byRssi(rssi, -80, order), 3);
    EXPECT_EQ(order[0], 1);  // Phone -50
    EXPECT_EQ(order[1], 0);  // Home -70 (before Van: list order)
    EXPECT_EQ(order[2], 3);  // Van -70; Boat -81 is under the floor, Car not seen
    const int16_t floorEdge[] = {-80, -79, SavedNets::kNotSeen, SavedNets::kNotSeen, SavedNets::kNotSeen};
    ASSERT_EQ(l.byRssi(floorEdge, -80, order), 2);  // the floor itself counts
    EXPECT_EQ(order[0], 1);
    EXPECT_EQ(order[1], 0);
    EXPECT_EQ(SavedNets{}.byRssi(rssi, -80, order), 0);
}

// GET /api/wifi sends raw SSID bytes through jsonEscape so the page can send them back to remove/up.
TEST(SavedNetsTest, SsidRoundTripsThroughJson)
{
    const char *ssid = "Ay\xc5\x9f" "e\xe2\x80\x99s \"iPhone\"\\";
    char esc[32 * 6 + 1];
    ASSERT_TRUE(jsonEscape(ssid, esc, sizeof(esc)));
    const std::string body = std::string("{\"remove\":\"") + esc + "\"}";
    char back[33];
    bool found = false;
    ASSERT_TRUE(jsonFlatString(body.data(), body.size(), "remove", back, sizeof(back), found));
    EXPECT_TRUE(found);
    EXPECT_STREQ(back, ssid);
}

// The glue writes nothing (and keeps the join cycle going) when an edit leaves the list as it was.
TEST(SavedNetsTest, NoOpEditsCompareEqual)
{
    SavedNets l;
    l.put("A", "12345678");
    l.put("B", "");
    SavedNets m = l;
    EXPECT_EQ(m.up("A"), NetEdit::Ok);  // already first
    EXPECT_TRUE(m == l);
    EXPECT_EQ(m.put("B", ""), NetEdit::Ok);  // same pass
    EXPECT_TRUE(m == l);
    EXPECT_EQ(m.put("B", "abcdefgh"), NetEdit::Ok);
    EXPECT_FALSE(m == l);
    m = l;
    m.up("B");
    EXPECT_FALSE(m == l);
    m = l;
    m.remove("B");
    EXPECT_FALSE(m == l);
}

// Own WiFi Off: removing the only network would turn the radio off and lock everyone out.
TEST(SavedNetsTest, KeepOneRefusesLastRemoval)
{
    SavedNets l;
    l.put("A", "");
    l.put("B", "");
    EXPECT_EQ(l.remove("A", true), NetEdit::Ok);
    EXPECT_EQ(l.remove("B", true), NetEdit::Last);
    EXPECT_EQ(l.remove("X", true), NetEdit::Unknown);
    EXPECT_EQ(l.count(), 1);
    EXPECT_EQ(l.remove("B"), NetEdit::Ok);
}

TEST(HomeSeed, TagDependsOnNameAndPassword)
{
    char a[kSeedTagLen], b[kSeedTagLen], c[kSeedTagLen], d[kSeedTagLen];
    homeSeedTag("Home", "secret123", a);
    homeSeedTag("Home", "secret124", b);
    homeSeedTag("Hom", "esecret123", c);  // the NUL between them keeps these apart
    homeSeedTag("Home", "secret123", d);
    EXPECT_EQ(std::strlen(a), kSeedTagLen - 1);
    EXPECT_EQ(a[0], 'h');
    EXPECT_STRNE(a, b);
    EXPECT_STRNE(a, c);
    EXPECT_STREQ(a, d);
}

TEST(HomeSeed, Steps)
{
    char tag[kSeedTagLen];
    homeSeedTag("Home", "secret123", tag);
    EXPECT_EQ(homeSeedStep("", tag), SeedStep::Apply);      // first boot with a home network
    EXPECT_EQ(homeSeedStep(tag, tag), SeedStep::Skip);      // applied; a delete in the app sticks
    EXPECT_EQ(homeSeedStep("Home", tag), SeedStep::Apply);  // a bare-SSID seed (test builds): applied once
    EXPECT_EQ(homeSeedStep("Other", tag), SeedStep::Apply); // a new name
    char newPass[kSeedTagLen];
    homeSeedTag("Home", "corrected1", newPass);
    EXPECT_EQ(homeSeedStep(tag, newPass), SeedStep::Apply); // a corrected password reaches the list
}

TEST(HomeSeed, CorrectedPasswordUpdatesTheSavedEntry)
{
    SavedNets l;
    ASSERT_EQ(l.put("Home", "wrongpass1"), NetEdit::Ok);
    ASSERT_EQ(l.put("Home", "corrected1"), NetEdit::Ok);  // what an Apply does
    EXPECT_EQ(l.count(), 1);
    EXPECT_STREQ(l[0].pass, "corrected1");
}
