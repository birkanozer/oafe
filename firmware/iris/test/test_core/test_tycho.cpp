#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/Catalog.hpp"
#include "core/Tycho.hpp"
#include "tycho_fixture.inc"

using namespace iris;
using namespace iris::tycho;

namespace
{
std::vector<uint8_t> bytes(const char *hex)
{
    std::vector<uint8_t> v;
    for (; *hex; hex += 2)
        v.push_back(static_cast<uint8_t>(std::stoi(std::string(hex, 2), nullptr, 16)));
    return v;
}
uint32_t id(const std::vector<uint8_t> &ids, size_t star)
{
    uint32_t x = 0;
    std::memcpy(&x, ids.data() + kIdsHeadBytes + 4 * star, 4);
    return x;
}
}  // namespace

// The headers make_catalog.py writes (app/catwork.js: the same bytes, tools/tests/test_app_catwork.py).
TEST(TychoTest, ScriptHeadersAreAccepted)
{
    const std::vector<uint8_t> head = bytes(kFixtureHead), ids = bytes(kFixtureIds);
    CatFile cf{};
    ASSERT_TRUE(catapi::checkHead(head.data(), head.size(), kFixtureSize, cf));
    EXPECT_EQ(cf.stars, kFixtureStars);
    uint32_t n = 0;
    ASSERT_TRUE(idsCheckHead(ids.data(), ids.size(), ids.size(), n));
    EXPECT_EQ(n, kFixtureStars);
    char t[24];
    tycText(id(ids, 0), t);
    EXPECT_STREQ(t, kFixtureFirstId);
}

TEST(TychoTest, TychoIdText)
{
    char t[24];
    tycText(1234u << 17 | 5678u << 3 | 1u, t);
    EXPECT_STREQ(t, "1234-5678-1");
    tycText(9537u << 17 | 12121u << 3 | 4u, t);
    EXPECT_STREQ(t, "9537-12121-4");
    tycText(0, t);
    EXPECT_STREQ(t, "");
}

TEST(TychoTest, IdsHeaderMustAddUp)
{
    const std::vector<uint8_t> ids = bytes(kFixtureIds);
    uint32_t n = 0;
    EXPECT_FALSE(idsCheckHead(ids.data(), ids.size(), ids.size() + 1, n));  // cut or padded
    EXPECT_FALSE(idsCheckHead(ids.data(), kIdsHeadBytes - 1, ids.size(), n));
    std::vector<uint8_t> old = ids;
    std::memcpy(old.data(), "OAETYCID", 8);  // the retired magic
    EXPECT_FALSE(idsCheckHead(old.data(), old.size(), old.size(), n));
}
