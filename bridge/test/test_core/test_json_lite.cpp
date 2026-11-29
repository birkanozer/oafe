#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/JsonLite.hpp"

using bridge::jsonEscape;
using bridge::jsonFlatString;

namespace
{
struct Got
{
    bool ok;
    bool found;
    std::string value;
};

Got get(const std::string &json, const char *key, size_t cap = 64)
{
    char out[128] = {};
    bool found    = false;
    const bool ok = jsonFlatString(json.data(), json.size(), key, out, cap, found);
    return {ok, found, found ? std::string(out) : std::string()};
}
}  // namespace

TEST(JsonLiteTest, ReadsStringValues)
{
    const std::string body = R"({"ssid":"My Phone","pass":"secret123"})";
    const Got s            = get(body, "ssid");
    EXPECT_TRUE(s.ok);
    EXPECT_TRUE(s.found);
    EXPECT_EQ(s.value, "My Phone");
    EXPECT_EQ(get(body, "pass").value, "secret123");
}

TEST(JsonLiteTest, MissingKeyIsValidNotFound)
{
    const Got g = get(R"( { "apPass" : "abcdefgh" } )", "ssid");
    EXPECT_TRUE(g.ok);
    EXPECT_FALSE(g.found);
    EXPECT_TRUE(get("{}", "ssid").ok);
}

TEST(JsonLiteTest, Escapes)
{
    EXPECT_EQ(get(R"({"ssid":"a\"b\\c\/d\te"})", "ssid").value, "a\"b\\c/d\te");
    EXPECT_EQ(get("{\"ssid\":\"" "\\" "u0041" "\\" "u00e7" "\"}", "ssid").value, "A\xc3\xa7");
    EXPECT_FALSE(get("{\"ssid\":\"" "\\" "ud83d" "\\" "ude00" "\"}", "ssid").ok);  // surrogates refused
    EXPECT_FALSE(get("{\"ssid\":\"" "\\" "u0000" "\"}", "ssid").ok);
    EXPECT_FALSE(get(R"({"ssid":"\x"})", "ssid").ok);
}

TEST(JsonLiteTest, SkipsScalarsRejectsNesting)
{
    EXPECT_EQ(get(R"({"n":12.5e3,"t":true,"z":null,"ssid":"x"})", "ssid").value, "x");
    EXPECT_FALSE(get(R"({"o":{"ssid":"x"}})", "ssid").ok);
    EXPECT_FALSE(get(R"({"a":["x"],"ssid":"x"})", "ssid").ok);
    EXPECT_FALSE(get(R"({"ssid":5})", "ssid").ok);  // the wanted key must hold a string
    EXPECT_FALSE(get(R"({"t":tru,"ssid":"x"})", "ssid").ok);
}

TEST(JsonLiteTest, RejectsMalformed)
{
    EXPECT_FALSE(get(R"({"ssid":"x"} trailing)", "ssid").ok);
    EXPECT_FALSE(get(R"({"ssid":"x",})", "ssid").ok);
    EXPECT_FALSE(get(R"({"ssid":"x")", "ssid").ok);
    EXPECT_FALSE(get(R"({"ssid" "x"})", "ssid").ok);
    EXPECT_FALSE(get(R"(["ssid"])", "ssid").ok);
    EXPECT_FALSE(get("{\"ssid\":\"a\nb\"}", "ssid").ok);  // raw control byte
    EXPECT_FALSE(get("", "ssid").ok);
}

TEST(JsonLiteTest, DuplicateKeyRejected)
{
    EXPECT_FALSE(get(R"({"ssid":"a","ssid":"b"})", "ssid").ok);
}

TEST(JsonLiteTest, ValueMustFit)
{
    EXPECT_TRUE(get(R"({"ssid":"abcd"})", "ssid", 5).ok);
    EXPECT_FALSE(get(R"({"ssid":"abcde"})", "ssid", 5).ok);
    const std::string longKey(100, 'k');
    EXPECT_TRUE(get("{\"" + longKey + "\":\"v\",\"ssid\":\"x\"}", "ssid").ok);  // a long other key is skipped
}

TEST(JsonLiteTest, EscapeForOutput)
{
    char out[32];
    ASSERT_TRUE(jsonEscape("a\"b\\c\x01", out, sizeof(out)));
    EXPECT_STREQ(out, "a\\\"b\\\\c\\u0001");
    EXPECT_FALSE(jsonEscape("abcdef", out, 6));
    EXPECT_TRUE(jsonEscape("abcde", out, 6));
}
