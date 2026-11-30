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

TEST(JsonLiteTest, FlatInt)
{
    const auto num = [](const std::string &body, const char *key, long &out, bool &found) {
        return bridge::jsonFlatInt(body.data(), body.size(), key, out, found);
    };
    long v     = 0;
    bool found = false;
    ASSERT_TRUE(num(R"({"quality":12,"aec":true,"framesize":"VGA"})", "quality", v, found));
    EXPECT_TRUE(found);
    EXPECT_EQ(v, 12);
    ASSERT_TRUE(num(R"({ "exposure" : -40 })", "exposure", v, found));
    EXPECT_EQ(v, -40);
    ASSERT_TRUE(num(R"({"gain":3})", "quality", v, found));
    EXPECT_FALSE(found);
    EXPECT_FALSE(num(R"({"quality":"12"})", "quality", v, found));    // a string is not a number
    EXPECT_FALSE(num(R"({"quality":1.5})", "quality", v, found));     // no fractions
    EXPECT_FALSE(num(R"({"quality":1e3})", "quality", v, found));
    EXPECT_FALSE(num(R"({"quality":true})", "quality", v, found));
    EXPECT_FALSE(num(R"({"quality":1234567890})", "quality", v, found));  // more than 9 digits
    EXPECT_FALSE(num(R"({"quality":-})", "quality", v, found));
    EXPECT_FALSE(num(R"({"quality":1,"quality":2})", "quality", v, found));
    EXPECT_FALSE(num(R"({"quality":1)", "quality", v, found));
}

TEST(JsonLiteTest, FlatBool)
{
    const auto flag = [](const std::string &body, const char *key, bool &out, bool &found) {
        return bridge::jsonFlatBool(body.data(), body.size(), key, out, found);
    };
    bool v     = false;
    bool found = false;
    ASSERT_TRUE(flag(R"({"vflip":true,"quality":10})", "vflip", v, found));
    EXPECT_TRUE(found);
    EXPECT_TRUE(v);
    ASSERT_TRUE(flag(R"({"vflip":false})", "vflip", v, found));
    EXPECT_FALSE(v);
    ASSERT_TRUE(flag(R"({})", "vflip", v, found));
    EXPECT_FALSE(found);
    EXPECT_FALSE(flag(R"({"vflip":1})", "vflip", v, found));
    EXPECT_FALSE(flag(R"({"vflip":"true"})", "vflip", v, found));
    EXPECT_FALSE(flag(R"({"vflip":null})", "vflip", v, found));
}

TEST(JsonLiteTest, FlatDecimal)
{
    const auto num = [](const std::string &body, const char *key, double &out, bool &found) {
        return bridge::jsonFlatDecimal(body.data(), body.size(), key, out, found);
    };
    double v   = 0;
    bool found = false;
    ASSERT_TRUE(num(R"({"exp":0.5,"count":20})", "exp", v, found));
    EXPECT_TRUE(found);
    EXPECT_DOUBLE_EQ(v, 0.5);
    ASSERT_TRUE(num(R"({"exp":4})", "exp", v, found));
    EXPECT_DOUBLE_EQ(v, 4.0);
    ASSERT_TRUE(num(R"({"exp":-12.25})", "exp", v, found));
    EXPECT_DOUBLE_EQ(v, -12.25);
    ASSERT_TRUE(num(R"({"exp":0.000001})", "exp", v, found));
    EXPECT_NEAR(v, 1e-6, 1e-12);
    ASSERT_TRUE(num(R"({"gain":3})", "exp", v, found));
    EXPECT_FALSE(found);
    EXPECT_FALSE(num(R"({"exp":"0.5"})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":.5})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":5.})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":1e3})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":0.1234567})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":1234567})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":1.2.3})", "exp", v, found));
    EXPECT_FALSE(num(R"({"exp":true})", "exp", v, found));
}
