#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/Lx200Framer.hpp"

namespace
{
struct Collected
{
    std::vector<std::string> cmds;
    int refused = 0;

    void feed(bridge::Lx200Framer &f, const std::string &bytes)
    {
        f.feed(
            reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), [&](const char *c, size_t n) { cmds.emplace_back(c, n); },
            [&]() { ++refused; });
    }
};
}  // namespace

TEST(FramerTest, SplitsTwoCommandsInOneChunk)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":GR#:GD#");
    ASSERT_EQ(r.cmds.size(), 2u);
    EXPECT_EQ(r.cmds[0], ":GR#");
    EXPECT_EQ(r.cmds[1], ":GD#");
}

TEST(FramerTest, JoinsCommandAcrossChunks)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":Sr12:0");
    EXPECT_TRUE(r.cmds.empty());
    r.feed(f, "0:00");
    r.feed(f, "#");
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":Sr12:00:00#");
}

TEST(FramerTest, DropsBytesBeforeColon)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, "\r\nxyz:GR#");
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
    EXPECT_EQ(r.refused, 0);
}

TEST(FramerTest, AcceptsExactly31AndRefusesOver31Chars)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":" + std::string(29, 'A') + "#");  // 31 characters: fine
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0].size(), 31u);
    EXPECT_EQ(r.refused, 0);

    r.feed(f, ":" + std::string(30, 'A') + "#");  // 32 characters: refused, once
    EXPECT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.refused, 1);
}

TEST(FramerTest, RefusedTailDroppedUpToHash)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":" + std::string(60, 'B'));  // never terminated
    EXPECT_EQ(r.refused, 1);
    r.feed(f, std::string(20, 'C') + "#");  // rest of the junk and its '#': dropped, no second refusal
    EXPECT_EQ(r.refused, 1);
    EXPECT_TRUE(r.cmds.empty());
    r.feed(f, ":GR#");
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, RefusedTailWithColonNotForwarded)
{
    // The firmware discards up to the next '#', so a ':' in the tail must not start a command.
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":Sr" + std::string(40, 'J') + "12:00:00#:GR#");
    EXPECT_EQ(r.refused, 1);
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, RefusedTailAckDropped)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":" + std::string(40, 'J'));
    r.feed(f, std::string("\x06JJ\x06#:GR#", 9));
    EXPECT_EQ(r.refused, 1);
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, RefusalOnTheHashItselfDiscardsNothingMore)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ":" + std::string(30, 'A') + "#:GR#");  // 32nd character is the '#'
    EXPECT_EQ(r.refused, 1);
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, ReportedCommandIsNulTerminated)
{
    bridge::Lx200Framer f;
    const uint8_t in[] = {':', 'G', 'R', '#'};
    int calls          = 0;
    f.feed(
        in, sizeof in,
        [&](const char *c, size_t n) {
            ++calls;
            EXPECT_EQ(c[n], '\0');
        },
        []() {});
    EXPECT_EQ(calls, 1);
}

TEST(FramerTest, SpacesInsideCommandDropped)
{
    // The firmware strips spaces before it parses (MeadeParser.cpp parseMeadeCommand); the arbiter must see the same command.
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, ": Q#:X NM2,1,0#: G R #");
    ASSERT_EQ(r.cmds.size(), 3u);
    EXPECT_EQ(r.cmds[0], ":Q#");
    EXPECT_EQ(r.cmds[1], ":XNM2,1,0#");
    EXPECT_EQ(r.cmds[2], ":GR#");
}

TEST(FramerTest, StrayHashIgnored)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, "#");
    r.feed(f, "##:GR#");
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, AckByteIsACommand)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, std::string("\x06:GR#", 5));
    ASSERT_EQ(r.cmds.size(), 2u);
    EXPECT_EQ(r.cmds[0], std::string("\x06", 1));
    EXPECT_EQ(r.cmds[1], ":GR#");
}

TEST(FramerTest, ControlBytesInsideACommandAreDropped)
{
    // The Robin takes 0x06 for ACK and drops other control bytes; none may reach it inside a command.
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, std::string(":G\x06R\r\n#", 8));
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], ":GR#");
}

TEST(FramerTest, StreamStartRejectsHttp)
{
    EXPECT_TRUE(bridge::lx200StreamStartOk(':'));
    EXPECT_TRUE(bridge::lx200StreamStartOk('#'));
    EXPECT_TRUE(bridge::lx200StreamStartOk(0x06));
    EXPECT_TRUE(bridge::lx200StreamStartOk('K'));  // Stellarium Mobile Plus opens with the Celestron probe "Ka"
    for (const char *method : {"GET", "POST", "PUT", "OPTIONS", "HEAD", "PATCH", "DELETE"})
        EXPECT_FALSE(bridge::lx200StreamStartOk(static_cast<uint8_t>(method[0]))) << method;
    EXPECT_FALSE(bridge::lx200StreamStartOk(0x0D));  // CR
}

TEST(FramerTest, CelestronProbeIsDroppedAndAckStillAnswers)
{
    bridge::Lx200Framer f;
    Collected r;
    r.feed(f, "Ka###\x06");  // the app's "Ka", "##", then "#\x06" in one stream
    ASSERT_EQ(r.cmds.size(), 1u);
    EXPECT_EQ(r.cmds[0], "\x06");
    EXPECT_EQ(r.refused, 0);
}
