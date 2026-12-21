// core/Console: the USB console's line reader, command parser and log ring.
#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/Console.hpp"

using namespace bridge::console;

namespace
{
Command p(const char *s)
{
    return parse(s, std::strlen(s));
}
}  // namespace

TEST(ConsoleTest, Commands)
{
    EXPECT_EQ(p("").kind, Kind::Empty);
    EXPECT_EQ(p("   \t ").kind, Kind::Empty);
    EXPECT_EQ(p("help").kind, Kind::Help);
    EXPECT_EQ(p("?").kind, Kind::Help);
    EXPECT_EQ(p("  status  ").kind, Kind::Status);
    EXPECT_EQ(p("progress").kind, Kind::Progress);
    EXPECT_EQ(p("Status").kind, Kind::Unknown);  // case-sensitive
    EXPECT_EQ(p("format").kind, Kind::Unknown);

    Command c = p("channel");
    EXPECT_EQ(c.kind, Kind::Channel);
    EXPECT_STREQ(c.arg, "");
    c = p("channel beta");
    EXPECT_EQ(c.kind, Kind::Channel);
    EXPECT_STREQ(c.arg, "beta");
    c = p("channel nightly");
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_EQ(c.about, Kind::Channel);
    EXPECT_STREQ(usage(c.about), "channel [stable|beta]");

    EXPECT_EQ(p("update check").kind, Kind::UpdateCheck);
    EXPECT_EQ(p("update").kind, Kind::BadArgs);
    c = p("update link");
    EXPECT_EQ(c.kind, Kind::UpdateBridge);
    EXPECT_FALSE(c.yes);
    c = p("update drive --yes");
    EXPECT_EQ(c.kind, Kind::UpdateRobin);
    EXPECT_TRUE(c.yes);
    EXPECT_FALSE(c.downgrade);
    EXPECT_FALSE(c.card);
    c = p("update drive --downgrade --card --yes");
    EXPECT_TRUE(c.yes && c.downgrade && c.card);
    c = p("update link --card");  // the Link has no card image
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_EQ(c.about, Kind::UpdateBridge);
    EXPECT_EQ(p("update drive -y").kind, Kind::BadArgs);
    EXPECT_EQ(p("update bridge").kind, Kind::UpdateBridge);  // the names up to v0.16 still work
    EXPECT_EQ(p("update robin --yes").kind, Kind::UpdateRobin);
    EXPECT_STREQ(usage(Kind::UpdateRobin), "update drive [--yes] [--downgrade] [--card]");
    c = p("update all");
    EXPECT_EQ(c.kind, Kind::UpdateAll);
    EXPECT_FALSE(c.yes);
    c = p("update all --downgrade --yes");
    EXPECT_EQ(c.kind, Kind::UpdateAll);
    EXPECT_TRUE(c.yes && c.downgrade);
    c = p("update all --card");  // both images come from the release
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_EQ(c.about, Kind::UpdateAll);
    EXPECT_STREQ(usage(Kind::UpdateAll), "update all [--yes] [--downgrade]");
    EXPECT_NE(std::string(helpText()).find("update all"), std::string::npos);

    c = p("log");
    EXPECT_EQ(c.kind, Kind::Log);
    EXPECT_EQ(c.n, 20);
    EXPECT_EQ(p("log 5").n, 5);
    EXPECT_EQ(p("log 1000").n, static_cast<int>(kLogLines));
    EXPECT_EQ(p("log 0").kind, Kind::BadArgs);
    EXPECT_EQ(p("log x").kind, Kind::BadArgs);
    EXPECT_EQ(p("log 1 2").kind, Kind::BadArgs);

    EXPECT_EQ(p("wifi").kind, Kind::Wifi);
    c = p("wifi join My Home Net  ");
    EXPECT_EQ(c.kind, Kind::WifiJoin);
    EXPECT_STREQ(c.arg, "My Home Net");  // spaces inside a name kept
    EXPECT_EQ(p("wifi join").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi txpower").kind, Kind::TxPower);
    EXPECT_EQ(p("wifi txpower").n, 0);
    c = p("wifi txpower 8");
    EXPECT_EQ(c.kind, Kind::TxPower);
    EXPECT_EQ(c.n, 8);
    EXPECT_EQ(p("wifi txpower 1").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi txpower 21").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi txpower 8x").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi txpower 8 9").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi join 123456789012345678901234567890123").kind, Kind::BadArgs);  // 33 characters
    c = p("wifi forget  My Home Net ");
    EXPECT_EQ(c.kind, Kind::WifiForget);
    EXPECT_STREQ(c.arg, "My Home Net");
    EXPECT_STREQ(p("wifi forget \"My Home Net\"").arg, "My Home Net");  // one pair of quotes is dropped
    EXPECT_STREQ(p("wifi join \"My Net\" ").arg, "My Net");
    EXPECT_EQ(p("wifi join \"\"").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi forget").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi forget 123456789012345678901234567890123").kind, Kind::BadArgs);
    // list, remove: aliases of wifi and forget; scan; own [auto|on|off]
    EXPECT_EQ(p("wifi list").kind, Kind::Wifi);
    EXPECT_EQ(p("wifi list x").kind, Kind::BadArgs);
    c = p("wifi remove My Home Net");
    EXPECT_EQ(c.kind, Kind::WifiForget);
    EXPECT_STREQ(c.arg, "My Home Net");
    EXPECT_EQ(p("wifi remove").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi scan").kind, Kind::WifiScan);
    EXPECT_EQ(p("wifi scan now").kind, Kind::BadArgs);
    c = p("wifi own");
    EXPECT_EQ(c.kind, Kind::WifiOwn);
    EXPECT_EQ(c.n, -1);
    EXPECT_EQ(p("wifi own auto").n, 0);
    EXPECT_EQ(p("wifi own on").n, 1);
    EXPECT_EQ(p("wifi own off").n, 2);
    c = p("wifi own maybe");
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_EQ(c.about, Kind::WifiOwn);
    EXPECT_EQ(p("wifi own on off").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi own On").kind, Kind::BadArgs);  // case-sensitive, as every command

    // wifi add <name> <password>: bare words or "quoted" (spaces kept); "" is an open network
    c = p("wifi add Home secret123");
    EXPECT_EQ(c.kind, Kind::WifiAdd);
    EXPECT_STREQ(c.arg, "Home");
    EXPECT_STREQ(c.arg2, "secret123");
    c = p("wifi add \"My Home Net 5G\"   \"pass word 99\"  ");
    EXPECT_EQ(c.kind, Kind::WifiAdd);
    EXPECT_STREQ(c.arg, "My Home Net 5G");
    EXPECT_STREQ(c.arg2, "pass word 99");
    c = p("wifi add \"Cafe\" \"\"");
    EXPECT_EQ(c.kind, Kind::WifiAdd);
    EXPECT_STREQ(c.arg2, "");
    EXPECT_EQ(p("wifi add").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi add Home").kind, Kind::BadArgs);               // a password is always given ("" = open)
    EXPECT_EQ(p("wifi add Home secret123 extra").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi add \"Home secret123").kind, Kind::BadArgs);    // unterminated quote
    EXPECT_EQ(p("wifi add \"Home\"x secret123").kind, Kind::BadArgs);
    EXPECT_EQ(p("wifi add \"\" secret123").kind, Kind::BadArgs);      // empty name
    EXPECT_EQ(p("wifi add 123456789012345678901234567890123 secret123").kind, Kind::BadArgs);  // name 33
    c = p("wifi add a 1234567890123456789012345678901234567890123456789012345678901234");        // password 64
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_EQ(c.about, Kind::WifiAdd);
    EXPECT_EQ(p("wifi add a b c d e f g h").kind, Kind::BadArgs);
    EXPECT_EQ(std::string(usage(c.about)).find("secret"), std::string::npos);

    // ping [IPv4] [count]
    c = p("ping");
    EXPECT_EQ(c.kind, Kind::Ping);
    EXPECT_FALSE(c.hasIp);
    EXPECT_EQ(c.n, 10);
    c = p("ping 8.8.4.4");
    EXPECT_TRUE(c.hasIp);
    EXPECT_EQ(c.ip[0], 8);
    EXPECT_EQ(c.ip[3], 4);
    EXPECT_EQ(c.n, 10);
    c = p("ping 203.0.113.9 3");
    EXPECT_TRUE(c.hasIp);
    EXPECT_EQ(c.n, 3);
    c = p("ping 5");  // a lone number is the count, to the gateway
    EXPECT_FALSE(c.hasIp);
    EXPECT_EQ(c.n, 5);
    EXPECT_EQ(p("ping 30").n, 30);
    EXPECT_EQ(p("ping 31").kind, Kind::BadArgs);
    EXPECT_EQ(p("ping 0").kind, Kind::BadArgs);
    EXPECT_EQ(p("ping github.com").kind, Kind::BadArgs);  // names are not resolved
    EXPECT_EQ(p("ping 1.2.3.256").kind, Kind::BadArgs);
    EXPECT_EQ(p("ping 1.2.3").kind, Kind::BadArgs);
    EXPECT_EQ(p("ping 1.2.3.4 5 6").kind, Kind::BadArgs);
    EXPECT_EQ(p("ping 1.2.3.4 x").kind, Kind::BadArgs);

    EXPECT_EQ(p("cam off").kind, Kind::CamOff);
    EXPECT_EQ(p("cam on").kind, Kind::CamOn);
    EXPECT_EQ(p("  cam   off ").kind, Kind::CamOff);
    c = p("cam");
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_STREQ(usage(c.about), "cam off | cam on");
    EXPECT_EQ(p("cam toggle").kind, Kind::BadArgs);
    EXPECT_EQ(p("cam off now").kind, Kind::BadArgs);
    EXPECT_EQ(p("cam on --yes").kind, Kind::BadArgs);
    EXPECT_EQ(p("Cam off").kind, Kind::Unknown);
    EXPECT_NE(std::string(helpText()).find("cam off | cam on"), std::string::npos);

    EXPECT_EQ(p("prime").kind, Kind::Prime);
    EXPECT_EQ(p("prime clear").kind, Kind::PrimeClear);
    c = p("prime forget");
    EXPECT_EQ(c.kind, Kind::BadArgs);
    EXPECT_STREQ(usage(c.about), "prime | prime clear");
    EXPECT_EQ(p("prime clear now").kind, Kind::BadArgs);
    EXPECT_NE(std::string(helpText()).find("prime | prime clear"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("wifi txpower [2..20]"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("wifi add <name> <password>"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("wifi remove <name>"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("wifi scan"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("wifi own [auto|on|off]"), std::string::npos);
    EXPECT_NE(std::string(helpText()).find("ping [IPv4] [count]"), std::string::npos);

    c = p("reboot");
    EXPECT_EQ(c.kind, Kind::Reboot);
    EXPECT_FALSE(c.yes);
    EXPECT_TRUE(p("reboot --yes").yes);
    EXPECT_EQ(p("reboot --downgrade").kind, Kind::BadArgs);
    EXPECT_EQ(p("help me").kind, Kind::BadArgs);
    EXPECT_EQ(p("a b c d e f g").kind, Kind::Unknown);
    EXPECT_NE(std::string(helpText()).find("update drive"), std::string::npos);
    EXPECT_STREQ(usage(Kind::Unknown), "");
}

TEST(ConsoleTest, LineReader)
{
    LineReader r;
    std::string got;
    auto feed = [&](const std::string &s) {
        int lines = 0;
        for (char c : s)
            if (r.feed(c))
            {
                ++lines;
                got = std::string(r.line(), r.length());
            }
        return lines;
    };
    EXPECT_EQ(feed("status\r\n"), 1);  // CRLF is one line end
    EXPECT_EQ(got, "status");
    EXPECT_EQ(feed("help\n"), 1);
    EXPECT_EQ(got, "help");
    EXPECT_EQ(feed("logx\b 3\r"), 1);  // backspace edits
    EXPECT_EQ(got, "log 3");
    EXPECT_EQ(feed("\n"), 0);  // the LF after a CR
    EXPECT_EQ(feed("\n"), 1);  // a blank line
    EXPECT_EQ(got, "");
    EXPECT_EQ(feed(std::string("a\x01" "b\x1b" "c\n")), 1);  // control bytes dropped
    EXPECT_EQ(got, "abc");
    EXPECT_EQ(feed(std::string(LineReader::kMaxLine + 5, 'x') + "\n"), 0);  // too long: dropped whole
    EXPECT_TRUE(r.overflow());
    EXPECT_FALSE(r.overflow());
    EXPECT_EQ(feed("status\n"), 1);  // and the next line is fine
    EXPECT_EQ(got, "status");
    EXPECT_EQ(feed(std::string(LineReader::kMaxLine, 'y') + "\n"), 1);  // exactly the limit fits
    EXPECT_EQ(got.size(), LineReader::kMaxLine);
}

TEST(ConsoleTest, LogRing)
{
    static LogRing ring;  // ~6 KB: not on the test's stack
    EXPECT_EQ(ring.count(), 0u);
    EXPECT_STREQ(ring.at(0), "");
    ring.add("one\r\ntw", 7);
    EXPECT_EQ(ring.count(), 1u);
    EXPECT_STREQ(ring.at(0), "one");
    ring.add("o\n", 2);  // a line in two pieces
    EXPECT_EQ(ring.count(), 2u);
    EXPECT_STREQ(ring.at(1), "two");
    for (size_t i = 0; i < kLogLines + 3; ++i)
    {
        const std::string s = "line " + std::to_string(i) + "\n";
        ring.add(s.data(), s.size());
    }
    EXPECT_EQ(ring.count(), kLogLines);
    EXPECT_EQ(std::string(ring.at(0)), "line 3");  // the oldest kept
    EXPECT_EQ(std::string(ring.at(kLogLines - 1)), "line " + std::to_string(kLogLines + 2));
    const std::string longLine = std::string(kLogWidth + 30, 'z') + "\n";
    ring.add(longLine.data(), longLine.size());
    EXPECT_EQ(std::strlen(ring.at(kLogLines - 1)), kLogWidth);  // cut
}

TEST(ConsoleTest, PingStats)
{
    PingStats s;
    char b[96];
    s.summary(b, sizeof b);
    EXPECT_STREQ(b, "0 sent, 0 received, 0% loss");
    s.reply(4);
    s.reply(2);
    s.lost();
    s.reply(9);
    s.summary(b, sizeof b);
    EXPECT_STREQ(b, "4 sent, 3 received, 25% loss, min/avg/max 2/5/9 ms");
    PingStats z;
    z.lost();
    z.summary(b, sizeof b);
    EXPECT_STREQ(b, "1 sent, 0 received, 100% loss");
}

TEST(ConsoleTest, LineReaderScrub)
{
    LineReader r;
    for (const char *q = "wifi add a secret123\n"; *q; ++q)
        r.feed(*q);
    r.scrub();
    EXPECT_EQ(r.length(), 0u);
    EXPECT_STREQ(r.line(), "");
    char b[8] = "secret";
    wipe(b, sizeof b);
    EXPECT_EQ(b[0], 0);
    EXPECT_EQ(b[5], 0);
}

// A scanned name is outside input: control bytes (ESC included) never reach the terminal.
TEST(ConsoleTest, PrintableNames)
{
    char b[33];
    printable("Cafe \x1b[2J\x7f" "\xC3\xA7", b, sizeof b);
    EXPECT_STREQ(b, "Cafe ?[2J?\xC3\xA7");  // UTF-8 kept
    printable("a\x9b" "b\xC2\x85" "c\xC2\xA0" "d\xF0\x9F\x98\x80" "e\xC3", b, sizeof b);
    EXPECT_STREQ(b, "a?b??c\xC2\xA0" "d\xF0\x9F\x98\x80" "e?");  // C1 raw and as UTF-8 go, an emoji stays, a cut one goes
    printable("ab\xF0\x9F\x98\x80", b, 5);
    EXPECT_STREQ(b, "ab");  // never half a sequence
    printable("123456789", b, 5);
    EXPECT_STREQ(b, "1234");
    printable(nullptr, b, sizeof b);
    EXPECT_STREQ(b, "");
}
