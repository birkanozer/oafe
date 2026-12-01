#include <gtest/gtest.h>

#include "core/HttpCache.hpp"

using bridge::etagMatches;

namespace
{
const char *const kTag = "\"3bb47e555cf6d33a\"";
}

TEST(HttpCache, ExactTag)
{
    EXPECT_TRUE(etagMatches("\"3bb47e555cf6d33a\"", kTag));
    EXPECT_FALSE(etagMatches("\"3bb47e555cf6d33b\"", kTag));
    EXPECT_FALSE(etagMatches("3bb47e555cf6d33a", kTag));  // unquoted is not the same tag
    EXPECT_FALSE(etagMatches("\"3bb47e555cf6d33a", kTag));
}

TEST(HttpCache, ListWeakAndStar)
{
    EXPECT_TRUE(etagMatches("\"aaaa\", \"3bb47e555cf6d33a\"", kTag));
    EXPECT_TRUE(etagMatches("\"aaaa\",\"3bb47e555cf6d33a\" ", kTag));
    EXPECT_TRUE(etagMatches("W/\"3bb47e555cf6d33a\"", kTag));
    EXPECT_TRUE(etagMatches("*", kTag));
    EXPECT_TRUE(etagMatches(" \"x\" , * ", kTag));
    EXPECT_FALSE(etagMatches("\"aaaa\", W/\"bbbb\"", kTag));
    EXPECT_FALSE(etagMatches("**", kTag));
}

TEST(HttpCache, EmptyOrNull)
{
    EXPECT_FALSE(etagMatches(nullptr, kTag));
    EXPECT_FALSE(etagMatches("", kTag));
    EXPECT_FALSE(etagMatches(" , ", kTag));
    EXPECT_FALSE(etagMatches("\"a\"", ""));
}
