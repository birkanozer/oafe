#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/Arbiter.hpp"
#include "core/Lx200Framer.hpp"

using bridge::ClientId;

namespace
{
struct FakePort : bridge::RobinPort
{
    std::vector<std::string> writes;
    void write(const char *p, size_t n) override
    {
        writes.emplace_back(p, n);
    }
};

struct FakeSink : bridge::ClientSink
{
    std::vector<std::pair<int, std::string>> got;
    std::vector<int> kicks;
    bridge::Arbiter *arb = nullptr;  // set: kicks client kickOn at its first reply, as a transport whose send failed
    int kickOn           = -1;
    void reply(ClientId c, const char *p, size_t n) override
    {
        got.emplace_back(c, std::string(p, n));
        if (arb && c == kickOn)
            arb->kicked(c);
    }
    void kick(ClientId c) override
    {
        kicks.push_back(c);
    }
};

using Writes  = std::vector<std::string>;
using Replies = std::vector<std::pair<int, std::string>>;
}  // namespace

class ArbiterTest : public ::testing::Test
{
  protected:
    FakePort port;
    FakeSink sink;
    bridge::Arbiter arb{port, sink};
    uint32_t now = 1000;
    bridge::Lx200Framer framer;

    void submit(ClientId c, const char *cmd)
    {
        arb.submit(c, cmd, std::strlen(cmd));
    }
    void robin(const char *bytes)
    {
        arb.onRobinBytes(reinterpret_cast<const uint8_t *>(bytes), std::strlen(bytes), now);
    }
    void client(ClientId c, const char *bytes)  // through a framer, as the net layer will
    {
        framer.feed(
            reinterpret_cast<const uint8_t *>(bytes), std::strlen(bytes), [&](const char *cmd, size_t n) { arb.submit(c, cmd, n); },
            [] {});
    }
    void tick(uint32_t ms = 0)
    {
        now += ms;
        arb.tick(now);
    }
};

TEST_F(ArbiterTest, OneInFlight)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    tick(500);
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
}

TEST_F(ArbiterTest, NoneShapeCompletesOnSend)
{
    submit(1, ":RS#");
    submit(1, ":GR#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":RS#", ":GR#"}));
}

TEST_F(ArbiterTest, RoutesReplyToSender)
{
    submit(2, ":GR#");
    tick();
    robin("01:02:03#");
    EXPECT_EQ(sink.got, (Replies{{2, "01:02:03#"}}));
}

TEST_F(ArbiterTest, RoundRobinTwoClients)
{
    submit(1, ":GR#");
    submit(1, ":GD#");
    submit(2, ":GVP#");
    submit(2, ":GVN#");
    tick();
    for (int i = 0; i < 4; ++i)
        robin("x#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GVP#", ":GD#", ":GVN#"}));
    EXPECT_EQ(sink.got, (Replies{{1, "x#"}, {2, "x#"}, {1, "x#"}, {2, "x#"}}));
}

TEST_F(ArbiterTest, StopJumpsQueue)
{
    submit(2, ":Q#");  // idle link: out at once, no tick needed
    EXPECT_EQ(port.writes, (Writes{":Q#"}));

    submit(1, ":GR#");
    tick();
    submit(1, ":GD#");
    submit(3, ":GVP#");
    submit(2, ":Qe#");
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":Q#", ":GR#", ":Qe#", ":GVP#"}));  // round-robin: client 3 after client 1
}

// R20: the Robin answers strictly in order and a STOP has no reply, so the STOP goes at once and the reply in flight
// is still its owner's.
TEST_F(ArbiterTest, StopWrittenImmediatelyWithReplyInFlight)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    submit(3, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#"}));  // no tick needed
    robin("12:0");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#"}));
    robin("0:00#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}}));
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#", ":GD#"}));
}

// C1: the Robin reads nothing while it decelerates after :Q#; silence never ends an owed reply, so the late reply
// still goes to its owner and the next client's command waits for it.
TEST_F(ArbiterTest, DeafRobinAfterStopReplyStillRoutedToOwner)
{
    submit(1, ":Q#");  // idle link: out at once, and the Robin goes deaf
    submit(2, ":GR#");
    tick();
    submit(3, ":GD#");
    submit(1, ":Qe#");  // a second STOP goes at once too; :GR# stays owed
    EXPECT_EQ(port.writes, (Writes{":Q#", ":GR#", ":Qe#"}));
    for (int i = 0; i < 300; ++i)
        tick(5);  // 1.5 s of silence
    EXPECT_EQ(port.writes, (Writes{":Q#", ":GR#", ":Qe#"}));
    EXPECT_TRUE(sink.got.empty());
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}}));
    EXPECT_EQ(port.writes, (Writes{":Q#", ":GR#", ":Qe#", ":GD#"}));
    robin("+10*00'00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}, {3, "+10*00'00#"}}));
}

TEST_F(ArbiterTest, StopKeepsUnknownReply)
{
    submit(1, ":ZZ#");
    tick();
    submit(2, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":Q#"}));
    robin("abc#");
    EXPECT_EQ(sink.got, (Replies{{1, "abc#"}}));
}

TEST_F(ArbiterTest, UnknownKeepsItsSilenceRuleAfterStop)
{
    submit(1, ":ZZ#");
    tick();
    submit(2, ":GR#");
    submit(2, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":Q#"}));
    robin("1");  // :ZZ#'s reply: the Robin answers it before it reads the STOP
    tick(149);
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":Q#"}));
    tick(1);  // its own 150 ms of silence ends it
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":Q#", ":GR#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{1, "1"}, {2, "12:00:00#"}}));
}

TEST_F(ArbiterTest, StopBypassesTargetHold)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(2, ":Q#");
    submit(2, ":Qw#");
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Q#", ":Qw#"}));
}

TEST_F(ArbiterTest, TargetHoldBlocksOtherTarget)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(2, ":Sd+10*00:00#");
    submit(3, ":MS#");
    submit(4, ":CM#");
    tick();
    EXPECT_EQ(port.writes.size(), 1u);  // others' :Sd :MS :CM all wait
    submit(1, ":Sd+20*00:00#");
    tick();
    robin("1");
    submit(1, ":MS#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+20*00:00#", ":MS#"}));
    robin("0");  // hold released by client 1's :MS: round-robin from client 1 serves 2, 3, 4
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+20*00:00#", ":MS#", ":Sd+10*00:00#"}));
    robin("1");  // client 2's :Sd now holds the target; 3's :MS and 4's :CM keep waiting
    tick();
    EXPECT_EQ(port.writes.size(), 4u);
}

TEST_F(ArbiterTest, TargetHoldPassesReads)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(2, ":GR#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#"}));
}

TEST_F(ArbiterTest, TargetHoldExpiresAfter2s)
{
    submit(1, ":Sr12:00:00#");
    tick();  // hold starts here
    robin("1");
    submit(2, ":Sr01:00:00#");
    tick(1999);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, HoldPausedWhileHolderInFlight)
{
    // R24: the holder's slow :Sr reply (under the reply cap) must not use up its 2 s hold.
    submit(1, ":Sr12:00:00#");
    tick();  // sent: hold starts, paused while this is in flight
    submit(2, ":Sr01:00:00#");
    tick(2500);
    robin("1");  // answered after 2.5 s: the 2 s hold starts counting only now
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#"}));
    tick(1999);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, HoldCappedWhileHolderStaysInFlight)
{
    // The pause cannot stretch the hold past kHoldMs + kReplyCapMs (5 s) from its start.
    submit(1, ":Sr12:00:00#");
    tick();  // t0: hold starts
    submit(2, ":Sr01:00:00#");
    submit(1, ":GR#");
    tick(2900);
    robin("1");  // :Sr answered under the cap; client 2 is held, so client 1's :GR# goes
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#"}));
    tick(2000);
    robin("12:00:00#");  // t0 + 4.9 s: paused time would keep the hold until t0 + 6.9 s
    EXPECT_EQ(port.writes.size(), 2u);
    tick(99);
    EXPECT_EQ(port.writes.size(), 2u);
    tick(1);  // t0 + 5 s: the cap ends it
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, HoldCapWaitsForHolderInFlight)
{
    // The cap never ends the hold under the holder's command in flight: its queued :MS goes before another's :Sr.
    submit(1, ":Sr12:00:00#");
    tick();  // t0
    submit(2, ":Sr01:00:00#");
    submit(1, ":GR#");
    submit(1, ":MS#");
    tick(2900);
    robin("1");  // client 1's :GR# goes (client 2 is held)
    tick(2200);  // t0 + 5.1 s: past the cap, :GR# still in flight
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#", ":MS#"}));
}

TEST_F(ArbiterTest, HoldCapRefusesHoldersQueuedGoto)
{
    submit(1, ":Sr12:00:00#");
    tick();  // t0
    submit(2, ":Sr01:00:00#");
    tick(2900);
    robin("1");  // paused 2.9 s
    submit(1, ":Sd+10*00:00#");
    tick();
    tick(1000);
    submit(3, ":GR#");
    robin("1");  // :Sd paused 1 s more; client 3's :GR# goes, the holder's :MS waits behind it
    submit(1, ":MS#");
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+10*00:00#", ":GR#"}));
    tick(1099);
    EXPECT_TRUE(sink.got.size() == 2u);
    tick(1);  // t0 + 5 s: cap with the holder idle: its :MS is refused, never sent
    EXPECT_EQ(sink.got.back(), (std::pair<int, std::string>{1, "1Target expired#"}));
    robin("x#");
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+10*00:00#", ":GR#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, ResentTargetDoesNotRestartCap)
{
    submit(1, ":Sr12:00:00#");
    tick();  // t0: the cap counts from here
    submit(2, ":Sr01:00:00#");
    tick(2900);
    robin("1");
    submit(1, ":Sr12:30:00#");  // same holder, new :Sr at 2.9 s
    tick();
    tick(1000);
    robin("1");  // the normal hold would now run to 5.9 s
    tick(1099);
    EXPECT_EQ(port.writes.size(), 2u);
    tick(1);  // t0 + 5 s
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sr12:30:00#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, KickedInDeliverNeverSendsItsQueue)
{
    sink.arb    = &arb;
    sink.kickOn = 1;
    submit(1, ":GR#");
    submit(1, ":MS#");
    submit(2, ":GD#");
    tick();
    robin("12:00:00#");  // its reply cannot reach the client: kicked inside deliver
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
    robin("+10*00:00#");
    tick(5000);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
}

TEST_F(ArbiterTest, KickedInCannedReplyNeverSendsItsQueue)
{
    sink.arb    = &arb;
    sink.kickOn = 1;
    submit(1, ":XNM2,1,0#");  // refused locally (R10): its canned reply goes from flushCanned
    submit(1, ":MS#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_TRUE(arb.idle());
}

TEST_F(ArbiterTest, QuietAfterMotionAndClients)
{
    EXPECT_TRUE(arb.quiet(now, 5000));
    submit(1, ":Me#");
    tick();  // a motion command goes out
    EXPECT_FALSE(arb.quiet(now, 5000));
    submit(0, ":XNG#");
    tick(5000);
    EXPECT_TRUE(arb.quiet(now, 5000));  // the bridge's own poll in flight does not count
    submit(1, ":GR#");
    EXPECT_FALSE(arb.quiet(now, 5000));
}

TEST_F(ArbiterTest, MovedOnlyByMotion)
{
    EXPECT_FALSE(arb.moved(now, 5000));
    submit(1, ":GR#");
    tick();  // a read in flight: not quiet, but nothing moved
    EXPECT_FALSE(arb.quiet(now, 5000));
    EXPECT_FALSE(arb.moved(now, 5000));
    robin("12:00:00#");
    submit(1, ":Me#");
    tick();
    EXPECT_TRUE(arb.moved(now, 5000));
    tick(4999);
    EXPECT_TRUE(arb.moved(now, 5000));
    tick(1);
    EXPECT_FALSE(arb.moved(now, 5000));
}

TEST_F(ArbiterTest, OwnGuidePulsesAreNotMotionForTheQuietGate)
{
    // The Link's guide pulses (client 0): main.cpp counts a guiding run itself; the update gates leave the finder's
    // automatic guiding out. A client's pulse still counts.
    submit(0, ":Mgw0200#");
    tick();
    EXPECT_FALSE(arb.moved(now, 5000));
    EXPECT_TRUE(arb.quiet(now, 5000));
    submit(0, ":MGn0100#");
    tick();
    EXPECT_FALSE(arb.moved(now, 5000));
    submit(1, ":Mgw0200#");
    tick();
    EXPECT_TRUE(arb.moved(now, 5000));
    tick(5000);
    submit(0, ":MXr100#");  // the Link's other moves (a solve's) still count
    tick();
    EXPECT_TRUE(arb.moved(now, 5000));
}

TEST_F(ArbiterTest, GotoReplyBothForms)
{
    submit(1, ":MS#");
    submit(1, ":MS#");
    submit(1, ":GR#");
    tick();
    robin("0");
    EXPECT_EQ(port.writes.size(), 2u);
    robin("1Below");
    EXPECT_EQ(port.writes.size(), 2u);
    robin(" horizon#");
    EXPECT_EQ(port.writes.size(), 3u);
    EXPECT_EQ(sink.got, (Replies{{1, "0"}, {1, "1Below horizon#"}}));
}

// The Drive's LCD runs a move: its refusal "1LCD in use#" reaches the client whole, the next command goes on, and the
// silent refusals (a jog, a guide pulse) leave nothing in flight.
TEST_F(ArbiterTest, LcdInUseRefusalPassesAndSilentOnesLeaveNothingInFlight)
{
    submit(1, ":MS#");
    submit(1, ":Me#");
    submit(1, ":GR#");
    tick();
    robin("1LCD in use#");
    EXPECT_EQ(sink.got, (Replies{{1, "1LCD in use#"}}));
    EXPECT_EQ(port.writes.size(), 3u);  // :Me# is silent and went at once; :GR# is next
}

// A client's jog / manual run ends with its disconnect: only the directional stops and :XSM0# go out (they act on the Drive,
// also during an LCD move), never an escalation to :Qa# or :Q#.
TEST_F(ArbiterTest, ADisconnectNeverEscalatesToAStopAll)
{
    submit(1, ":Me#");
    submit(1, ":XSM1#");
    submit(1, ":XSX2.0#");
    submit(1, ":XSY2.0#");
    tick();
    port.writes.clear();
    arb.disconnect(1);
    for (const auto &w : port.writes)
        EXPECT_TRUE(w == ":Qe#" || w == ":Qn#" || w == ":XSM0#") << w;
    EXPECT_FALSE(port.writes.empty());
}

// fw-ui-protocol replies (docs/lx200-extensions.md): the refused :MS form and the longest :XCL row arrive whole.
TEST_F(ArbiterTest, FirmwareUiRepliesPassWhole)
{
    const std::string row = "3,E,0,4,0,0,S,supply,|Supply|Besleme|Auto/12 V/15 V/20 V/24 V|Otomatik/12 V/15 V/20 V/24 V#";
    submit(1, ":MS#");
    submit(1, ":XCL3#");
    submit(1, ":XU#");
    tick();
    robin("1Too close to the Sun#");
    robin(row.c_str());
    robin("1,1,1,0,0,0,0,00000,11000,1,45296,-163800#");
    EXPECT_EQ(sink.got, (Replies{{1, "1Too close to the Sun#"}, {1, row}, {1, "1,1,1,0,0,0,0,00000,11000,1,45296,-163800#"}}));
}

TEST_F(ArbiterTest, DateReplyWaitsForSecondHash)
{
    submit(1, ":SC11/28/26#");
    submit(1, ":GR#");
    tick();
    robin("1Updating Planetary Data#");
    EXPECT_EQ(port.writes.size(), 1u);
    robin("   #");
    EXPECT_EQ(port.writes.size(), 2u);
    EXPECT_EQ(sink.got, (Replies{{1, "1Updating Planetary Data#   #"}}));
}

TEST_F(ArbiterTest, UnknownEndsOnSilence150ms)
{
    submit(1, ":ZZ#");
    submit(1, ":GR#");
    tick();
    tick(100);
    robin("ab");
    tick(149);
    EXPECT_TRUE(sink.got.empty());
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);
    EXPECT_EQ(sink.got, (Replies{{1, "ab"}}));
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":GR#"}));
}

TEST_F(ArbiterTest, UnknownEndsOnHash)
{
    submit(1, ":ZZ#");
    tick();
    robin("ok#");
    EXPECT_EQ(sink.got, (Replies{{1, "ok#"}}));
}

TEST_F(ArbiterTest, UnknownCappedAt1s)
{
    submit(1, ":ZZ#");
    submit(1, ":GR#");
    tick();
    for (int i = 0; i < 9; ++i)
    {
        tick(100);
        robin("a");
    }
    tick(99);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);  // 1 s after send, bytes still trickling: deliver what came, then drain 150 ms
    EXPECT_EQ(sink.got, (Replies{{1, "aaaaaaaaa"}}));
    EXPECT_EQ(port.writes.size(), 1u);
    tick(150);
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":GR#"}));
}

TEST_F(ArbiterTest, RobinSilentTimesOutAndContinues)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    tick(2999);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);  // 3 s cap: orphaned, drain 150 ms of silence before the next send
    EXPECT_EQ(port.writes.size(), 1u);
    tick(149);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
    EXPECT_TRUE(sink.got.empty());
    robin("+10*00'00#");
    EXPECT_EQ(sink.got, (Replies{{2, "+10*00'00#"}}));
}

TEST_F(ArbiterTest, KnownShapeTimeoutDropsPartialReply)
{
    submit(1, ":GR#");
    tick();
    robin("12:0");
    for (int i = 0; i < 2999; ++i)
        tick(1);
    EXPECT_FALSE(arb.idle());  // silence never ends a known reply before the cap
    tick(1);
    EXPECT_TRUE(sink.got.empty());
}

TEST_F(ArbiterTest, DisconnectReleasesHoldAndInFlight)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(1, ":GR#");
    tick();
    submit(1, ":GD#");
    submit(2, ":Sd+10*00:00#");
    arb.disconnect(1);
    robin("12:00:00#");  // late reply of client 1's :GR#
    EXPECT_EQ(sink.got, (Replies{{1, "1"}}));  // only the :Sr ack from before the disconnect
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#", ":Sd+10*00:00#"}));
}

TEST_F(ArbiterTest, BridgePollsOnlyWhenIdle)
{
    EXPECT_TRUE(arb.idle());
    submit(0, ":XNG#");
    submit(1, ":GR#");
    EXPECT_FALSE(arb.idle());
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":XNG#"}));
    robin("1#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {0, "1#"}}));
    EXPECT_TRUE(arb.idle());
}

TEST_F(ArbiterTest, QueueFullRefuses)
{
    for (int i = 0; i < 8; ++i)
        submit(1, ":GR#");
    submit(1, ":GD#");
    submit(1, ":ZZ#");  // Unknown: refused with no reply, as a STOP drops an Unknown move
    submit(1, ":MS#");
    submit(1, ":Q#");  // STOP is never refused
    EXPECT_EQ(port.writes, (Writes{":Q#"}));
    tick();
    for (int i = 0; i < 8; ++i)
        robin("x#");
    Replies want(8, {1, "x#"});
    want.push_back({1, "0#"});            // a client reading to '#' is not left one reply off
    want.push_back({1, "1Queue full#"});  // never a bare '0' for :MS
    EXPECT_EQ(sink.got, want);
}

TEST_F(ArbiterTest, FullQueueKeepsTheEightAndSendsThemLater)
{
    for (int i = 0; i < 8; ++i)
        submit(1, ":GR#");
    submit(1, ":GD#");
    tick();
    for (int i = 0; i < 8; ++i)
        robin("x#");
    tick(2000);
    EXPECT_EQ(port.writes, Writes(8, ":GR#"));
}

// I1: a full queue never refuses a silent non-motion command; :XSX0# ends a manual slew dead (R17).
TEST_F(ArbiterTest, FullQueueStillTakesSlewEnd)
{
    for (int i = 0; i < 8; ++i)
        submit(1, ":GR#");
    submit(1, ":XSX0#");
    submit(1, ":FQ#");
    submit(1, ":GD#");  // the 8 real slots are still full: refused
    submit(1, ":Me#");  // a silent move is still refused, with nothing to answer
    tick();
    for (int i = 0; i < 8; ++i)
        robin("x#");
    Writes writes(8, ":GR#");
    writes.push_back(":XSX0#");
    writes.push_back(":FQ#");
    EXPECT_EQ(port.writes, writes);
    Replies want(8, {1, "x#"});
    want.push_back({1, "0#"});
    EXPECT_EQ(sink.got, want);
}

// I2: a local refusal has the command's reply shape, so a client reading to '#' stays in step.
TEST_F(ArbiterTest, HashRefusalIsTerminated)
{
    for (int i = 0; i < 8; ++i)
        submit(1, ":GR#");
    submit(1, ":GD#");          // Hash
    submit(1, ":SC11/28/26#");  // DateReply: '0' is a whole reply
    submit(1, ":Sr12:00:00#");  // OneChar
    submit(1, ":MS#");          // GotoReply
    submit(2, ":XNG#");         // R10 refusal of a Hash command
    tick();
    for (int i = 0; i < 8; ++i)
        robin("x#");
    Replies want{{2, "0#"}};
    for (int i = 0; i < 8; ++i)
        want.push_back({1, "x#"});
    want.push_back({1, "0#"});
    want.push_back({1, "0"});
    want.push_back({1, "0"});
    want.push_back({1, "1Queue full#"});
    EXPECT_EQ(sink.got, want);
}

TEST_F(ArbiterTest, ClientXnRefusalKeepsOrder)
{
    submit(1, ":GR#");
    submit(1, ":XNG#");
    tick();
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {1, "0#"}}));
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

TEST_F(ArbiterTest, ClientXnRefused)
{
    submit(2, ":XNM2,1,0#");
    submit(1, ":XNG#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_EQ(sink.got, (Replies{{1, "0#"}, {2, "0"}}));  // :XNG is Hash, :XNM one char; per-client order is the rule; across clients, by id
    EXPECT_TRUE(arb.idle());
    submit(0, ":XNG#");  // the bridge's own poll still goes
    tick();
    EXPECT_EQ(port.writes, (Writes{":XNG#"}));
}

TEST_F(ArbiterTest, OverlongReplyConsumedAndDropped)
{
    submit(1, ":GX#");
    submit(1, ":GR#");
    tick();
    const std::string longReply = std::string(bridge::Arbiter::kReply, 'a') + "#";
    robin(longReply.c_str());
    EXPECT_TRUE(sink.got.empty());
    EXPECT_EQ(port.writes, (Writes{":GX#", ":GR#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}}));
}

TEST_F(ArbiterTest, StopDropsQueuedMoves)
{
    submit(1, ":Me#");  // a quick jog tap: both in one go, no tick between
    submit(1, ":Qe#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Qe#"}));
    EXPECT_TRUE(sink.got.empty());  // :Me# is silent: no refusal reply

    submit(1, ":GR#");
    tick();
    submit(2, ":MS#");
    submit(2, ":GD#");
    submit(1, ":Mw#");
    submit(1, ":MXr100#");
    submit(0, ":MAZ+1.0#");
    submit(3, ":Q#");
    EXPECT_TRUE(sink.got.empty());  // dropped commands answer when they reach the head, after the sender's earlier replies
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":Qe#", ":GR#", ":Q#", ":GD#"}));
    // :MXr and :MS expect a reply, :Mw and :MAZ are silent
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {1, "0"}, {2, "1Stopped#"}}));
    tick(2000);
    EXPECT_EQ(port.writes.size(), 4u);
}

TEST_F(ArbiterTest, LateBytesAfterTimeoutNotRoutedToNextClient)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    tick(3000);  // Robin silent up to the cap: orphaned
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    tick(50);
    robin("12:00:00#");  // late reply of :GR#
    tick(149);
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
    robin("+10*00'00#");
    EXPECT_EQ(sink.got, (Replies{{2, "+10*00'00#"}}));
}

TEST_F(ArbiterTest, DroppedGotoRepliesFailure)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":MS#");
    submit(2, ":MXd50#");
    submit(2, ":Q#");
    robin("12:00:00#");
    // never a bare '0' for :MS: that means "slew accepted"
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {2, "1Stopped#"}, {2, "0"}}));
}

TEST_F(ArbiterTest, DroppedGotoReleasesHold)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(1, ":GR#");
    tick();
    submit(1, ":MS#");
    submit(2, ":Sr01:00:00#");
    submit(3, ":Q#");
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":GR#", ":Q#", ":Sr01:00:00#"}));
    EXPECT_EQ(sink.got, (Replies{{1, "1"}, {1, "12:00:00#"}, {1, "1Stopped#"}}));  // one reply per command, in order
}

TEST_F(ArbiterTest, ClientXnWithSpaceRefused)
{
    client(2, ":X NM2,1,0#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_EQ(sink.got, (Replies{{2, "0"}}));
}

TEST_F(ArbiterTest, SpacedStopIsStop)
{
    submit(1, ":GR#");
    tick();
    client(2, ":Me#");
    client(2, ": Q#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#"}));  // went as STOP, at once
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#"}));  // and dropped the queued :Me#
}

TEST_F(ArbiterTest, StopFromAnyClientIdGoes)
{
    submit(7, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":Q#"}));
}

TEST_F(ArbiterTest, StopDropsHomeAndFocusMoves)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":hP#");
    submit(2, ":MSe#");  // the firmware slews east on this spelling
    submit(2, ":F+#");
    submit(2, ":XSX1.5#");
    submit(2, ":FP100#");  // sets the focus counter only: kept
    submit(3, ":Q#");
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#", ":FP100#"}));
    robin("1");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {2, "1"}}));
}

// R17: :XSX0# and :XSM0# end a manual slew (a silent non-motion command), so a STOP never drops them.
TEST_F(ArbiterTest, StopKeepsManualSlewEnd)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":XSX0#");
    submit(2, ":XSY1.5#");  // a non-zero speed is still motion: dropped
    submit(2, ":XSM0#");
    submit(3, ":Q#");
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#", ":XSX0#", ":XSM0#"}));
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}}));
}

// R18: a client 16 slots ahead of its replies is kicked, never left one reply short.
TEST_F(ArbiterTest, RingOverflowKicksClient)
{
    submit(1, ":GR#");
    tick();  // in flight
    for (int i = 0; i < 16; ++i)
        submit(1, ":GD#");  // 8 real + 8 canned refusals fill the ring
    EXPECT_TRUE(sink.kicks.empty());
    submit(1, ":GD#");
    EXPECT_EQ(sink.kicks, (std::vector<int>{1}));
    submit(2, ":GR#");
    robin("12:00:00#");  // the kicked client's reply: framed and dropped
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GR#"}));
    robin("x#");
    EXPECT_EQ(sink.got, (Replies{{2, "x#"}}));
    tick(2000);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GR#"}));
    EXPECT_TRUE(arb.idle());
    EXPECT_EQ(sink.kicks.size(), 1u);
}

TEST_F(ArbiterTest, MalformedGuideRefusedLocally)
{
    submit(1, ":MGe100#");  // three digits: the firmware would answer '0'
    submit(2, ":Sr12:00:00#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#"}));
    robin("1");
    EXPECT_EQ(sink.got, (Replies{{1, "0"}, {2, "1"}}));
}

TEST_F(ArbiterTest, BridgePollGoesWhileClientOnlyHoldBlocked)
{
    submit(1, ":Sr12:00:00#");
    tick();
    robin("1");
    submit(2, ":Sr01:00:00#");
    submit(0, ":XNG#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":XNG#"}));
}

TEST_F(ArbiterTest, HoldRestartsOnHoldersSecondTargetSet)
{
    submit(1, ":Sr12:00:00#");
    tick();  // hold from T
    robin("1");
    submit(2, ":Sr01:00:00#");
    tick(1500);
    submit(1, ":Sd+10*00:00#");
    tick();  // hold restarts at T + 1500
    robin("1");
    tick(1999);
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+10*00:00#"}));
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":Sr12:00:00#", ":Sd+10*00:00#", ":Sr01:00:00#"}));
}

TEST_F(ArbiterTest, DisconnectDuringUnknown)
{
    submit(1, ":ZZ#");
    submit(2, ":GR#");
    tick();
    arb.disconnect(1);
    robin("abc");
    tick(149);
    EXPECT_EQ(port.writes, (Writes{":ZZ#"}));
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":ZZ#", ":GR#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}}));
}

TEST_F(ArbiterTest, DisconnectDuringDrain)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    tick(3000);  // capped: draining
    tick(50);
    robin("1");
    arb.disconnect(1);
    tick(149);
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
    robin("+10*00'00#");
    EXPECT_EQ(sink.got, (Replies{{2, "+10*00'00#"}}));
}

TEST_F(ArbiterTest, TimersSurviveClockWrap)
{
    now = 0xFFFFFF00u;
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    tick(2999);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);  // crosses 0: capped, drain
    tick(149);
    EXPECT_EQ(port.writes.size(), 1u);
    tick(1);
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
}

TEST_F(ArbiterTest, StrayRobinBytesDiscarded)
{
    robin("1#");
    EXPECT_TRUE(sink.got.empty());
    submit(1, ":GR#");
    tick();
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}}));
}

TEST_F(ArbiterTest, TailAfterReplyInSameChunkIsStray)
{
    submit(1, ":GR#");
    submit(2, ":GD#");
    tick();
    robin("12:00:00#xx");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":GD#"}));
    robin("+10*00'00#");
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {2, "+10*00'00#"}}));
}

// ---- a client's jog is stopped when it goes ----

TEST_F(ArbiterTest, JogThenDisconnectStopsIt)
{
    submit(1, ":Me#");
    submit(1, ":Mn#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Mn#", ":Qe#", ":Qn#"}));
    arb.disconnect(1);  // a second end (kick then disconnect, a reopened slot) writes nothing more
    EXPECT_EQ(port.writes.size(), 4u);
}

TEST_F(ArbiterTest, JogStopWrittenWithReplyInFlight)
{
    submit(1, ":Mw#");
    submit(2, ":GR#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":Mw#", ":GR#", ":Qw#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}}));  // the reply in flight still goes to its owner
}

TEST_F(ArbiterTest, QueuedJogNeverSentStopsNothing)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":Ms#");
    arb.disconnect(2);
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

TEST_F(ArbiterTest, StopsEndJogOwnership)
{
    submit(1, ":Me#");
    submit(1, ":Mn#");
    submit(2, ":Mw#");
    submit(2, ":Ms#");
    tick();
    submit(1, ":Qe#");  // its own direction
    submit(3, ":Qw#");  // another client's direction stop ends that jog too
    arb.disconnect(1);
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Mw#", ":Mn#", ":Ms#", ":Qe#", ":Qw#", ":Qn#", ":Qs#"}));  // round robin
}

TEST_F(ArbiterTest, OtherClientsStopAllClearsEveryJog)
{
    submit(1, ":Me#");
    submit(2, ":Mn#");
    tick();
    submit(3, ":Q#");
    arb.disconnect(1);
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Mn#", ":Q#"}));
}

TEST_F(ArbiterTest, QaClearsJogs)
{
    submit(1, ":Me#");
    submit(1, ":Qa#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Qa#"}));
}

TEST_F(ArbiterTest, LastJoggerOwnsTheDirection)
{
    submit(1, ":Me#");
    tick();
    submit(2, ":Me#");
    tick();
    arb.disconnect(1);  // client 2's jog east is still held: not stopped
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Me#"}));
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Me#", ":Qe#"}));
}

TEST_F(ArbiterTest, JogSpellingsAsTheFirmwareReadsThem)
{
    submit(1, ":MSe#");  // the parser consumes the 'S' and slews east (an Unknown here: ends on silence)
    submit(1, ":Mwx#");  // anything after the letter is ignored
    submit(1, ":MS#");   // a GoTo, not a jog
    tick();
    tick(200);
    robin("0");
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":MSe#", ":Mwx#", ":MS#", ":Qe#", ":Qw#"}));
}

TEST_F(ArbiterTest, KickedClientsJogStopped)
{
    submit(1, ":Me#");
    tick();
    arb.kicked(1);
    tick();
    EXPECT_EQ(port.writes, (Writes{":Me#", ":Qe#"}));
}

TEST_F(ArbiterTest, StopFromOddIdClearsJogsSafely)
{
    submit(1, ":Ms#");
    tick();
    submit(7, ":Qs#");
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":Ms#", ":Qs#"}));
}

// ---- a client's manual slew (:XSX/:XSY) is stopped when it goes ----

TEST_F(ArbiterTest, ManualSlewThenDisconnectStopsBothAxes)
{
    submit(1, ":XSM1#");
    submit(1, ":XSX1.5#");
    submit(1, ":XSY-0.5#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSX1.5#", ":XSY-0.5#", ":Qe#", ":Qn#", ":XSM0#"}));
    arb.disconnect(1);  // a second end writes nothing more
    EXPECT_EQ(port.writes.size(), 6u);
}

// :XSM1# alone stops tracking: the arming client's end leaves manual mode, so tracking comes back.
TEST_F(ArbiterTest, ArmOnlyThenDisconnectLeavesManualMode)
{
    submit(1, ":XSM1#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSM0#"}));
    arb.disconnect(1);
    EXPECT_EQ(port.writes.size(), 2u);
}

TEST_F(ArbiterTest, ArmWrittenOffWithReplyInFlight)
{
    submit(1, ":XSM1#");
    submit(2, ":GR#");
    tick();
    arb.kicked(1);
    tick();
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":GR#", ":XSM0#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}}));
}

TEST_F(ArbiterTest, QueuedArmNeverSentWritesNothing)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":XSM1#");
    arb.disconnect(2);
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

TEST_F(ArbiterTest, ManualModeOffOrDisarmingMoveEndsArming)
{
    for (const char *end : {":XSM0#", ":Mw#", ":hF#", ":MXd10#"})
    {
        port.writes.clear();
        submit(1, ":XSM1#");
        tick();
        submit(2, end);
        tick();
        robin("1");  // :MX's reply; the others are silent
        arb.disconnect(1);
        EXPECT_EQ(port.writes, (Writes{":XSM1#", end})) << end;
        arb.disconnect(2);
        tick();
    }
}

TEST_F(ArbiterTest, LastArmerOwnsTheArming)
{
    submit(1, ":XSM1#");
    tick();
    submit(2, ":XSM1#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSM1#"}));
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSM1#", ":XSM0#"}));
}

// Never leave manual mode under another client's slew: the arming passes to it, and its end writes :XSM0#.
TEST_F(ArbiterTest, ArmerEndKeepsAnotherClientsSlew)
{
    submit(1, ":XSM1#");
    tick();
    submit(2, ":XSY1#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSY1#"}));
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSY1#", ":Qn#", ":XSM0#"}));
}

TEST_F(ArbiterTest, ManualSlewStopWrittenWithReplyInFlight)
{
    submit(1, ":XSX2#");
    submit(2, ":GR#");
    tick();
    arb.kicked(1);
    tick();
    EXPECT_EQ(port.writes, (Writes{":XSX2#", ":GR#", ":Qe#"}));
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "12:00:00#"}}));
}

TEST_F(ArbiterTest, QueuedManualSlewNeverSentStopsNothing)
{
    submit(1, ":GR#");
    tick();
    submit(2, ":XSX1.5#");
    arb.disconnect(2);
    robin("12:00:00#");
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

TEST_F(ArbiterTest, ZeroSpeedEndsManualOwnership)
{
    submit(1, ":XSX1.5#");
    submit(1, ":XSY1.5#");
    tick();
    submit(1, ":XSX0#");
    tick();
    submit(2, ":XSY0.0#");  // another client's zero halts the axis too
    tick();
    arb.disconnect(1);
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSX1.5#", ":XSY1.5#", ":XSX0#", ":XSY0.0#"}));
}

TEST_F(ArbiterTest, StopsEndManualOwnership)
{
    submit(1, ":XSX1#");
    submit(1, ":XSY1#");
    submit(2, ":XSX1#");
    submit(2, ":XSY1#");
    tick();
    submit(3, ":Qw#");  // RA stop from anyone: RA slews end, DEC's go on
    arb.disconnect(1);
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSX1#", ":XSY1#", ":XSY1#", ":Qw#", ":Qn#"}));  // only client 2 owns DEC now
}

TEST_F(ArbiterTest, StopAllAndQaAndManualModeOffClearManualOwnership)
{
    submit(1, ":XSX1#");
    submit(2, ":XSY1#");
    tick();
    submit(3, ":Q#");
    arb.disconnect(1);
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSY1#", ":Q#"}));

    port.writes.clear();
    submit(1, ":XSX1#");
    submit(1, ":XSY1#");
    submit(1, ":Qa#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSY1#", ":Qa#"}));

    port.writes.clear();
    submit(1, ":XSX1#");
    submit(1, ":XSY1#");
    submit(1, ":XSM0#");  // leaves manual mode
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSY1#", ":XSM0#"}));
}

TEST_F(ArbiterTest, LastSpeedSetterOwnsTheManualSlew)
{
    submit(1, ":XSX1#");
    tick();
    submit(2, ":XSX-1#");
    tick();
    arb.disconnect(1);  // client 2 turned it round: not 1's to stop
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSX-1#"}));
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSX1#", ":XSX-1#", ":Qe#"}));
}

// The firmware ends a manual slew on any positional move (Mount::endManualForMove): after a park, home, :MXr/:MXd or a
// jog from anyone, the slew's owner leaving must not stop that move. :MS# may be refused (the slew goes on): kept.
TEST_F(ArbiterTest, PositionalMovesEndManualOwnership)
{
    for (const char *move : {":hP#", ":hF#", ":MXr100#", ":MXd-50#", ":Mw#"})
    {
        port.writes.clear();
        submit(1, ":XSM1#");
        submit(1, ":XSX1.5#");
        submit(1, ":XSY1#");
        tick();
        submit(2, move);
        tick();
        robin("1");  // :MX's reply; the others are silent
        arb.disconnect(1);
        EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSX1.5#", ":XSY1#", move})) << move;
        arb.disconnect(2);
        tick();
    }
    port.writes.clear();
    submit(1, ":XSX1.5#");
    tick();
    submit(2, ":MS#");
    tick();
    robin("1Below horizon#");  // refused: the slew still runs
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSX1.5#", ":MS#", ":Qe#"}));
}

// v0.20 move by angle: :XCM on RA or DEC ends a manual slew in the firmware (Mount::moveByAngle -> endManualForMove), as
// :MXr/:MXd; on AZ, ALT or Focus it does not.
TEST_F(ArbiterTest, AngleMovesOnRaDecEndManualOwnership)
{
    for (const char *move : {":XCM0,5,1#", ":XCM1,-600,3#"})
    {
        port.writes.clear();
        submit(1, ":XSM1#");
        submit(1, ":XSX1.5#");
        tick();
        submit(2, move);
        tick();
        robin("1#");
        arb.disconnect(1);
        EXPECT_EQ(port.writes, (Writes{":XSM1#", ":XSX1.5#", move})) << move;
        arb.disconnect(2);
        tick();
    }
    port.writes.clear();
    submit(1, ":XSX1.5#");
    tick();
    submit(2, ":XCM2,60,3#");  // AZ: the RA slew goes on
    tick();
    robin("1#");
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSX1.5#", ":XCM2,60,3#", ":Qe#"}));
    // A malformed one never reaches moveByAngle in the firmware (its parser answers 0#): the slew goes on, still owned.
    for (const char *bad : {":XCM0,0,1#", ":XCM1,5,4#", ":XCM0,1234567,1#", ":XCM0,5#", ":XCM1,+5,1#", ":XCM0,5,1,#"})
    {
        port.writes.clear();
        submit(1, ":XSX1.5#");
        tick();
        submit(2, bad);
        tick();
        robin("0#");
        arb.disconnect(1);
        EXPECT_EQ(port.writes, (Writes{":XSX1.5#", bad, ":Qe#"})) << bad;
        arb.disconnect(2);
        tick();
    }
}

// v0.20 AZ/ALT hold run: the client that started a run last (:XCR<id>...) has it stopped with the silent :XSQ<id># when
// it disconnects, is kicked or overflows; a stop from anyone (:XSQ<id>#, :Q#) clears that.
TEST_F(ArbiterTest, HoldRunEndsWithItsClient)
{
    const uint32_t before = arb.interventions();
    submit(1, ":XCR2+1#");
    tick();
    EXPECT_EQ(arb.interventions(), before + 1);  // a client's run: a solve's snapshot goes stale
    robin("1#");
    submit(1, ":XCR4-0#");
    tick();
    robin("1#");
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSQ2#", ":XSQ4#"}));
    port.writes.clear();
    arb.disconnect(1);  // once only
    EXPECT_TRUE(port.writes.empty());
}

TEST_F(ArbiterTest, HoldRunTakenOverOrStoppedIsNotStoppedAgain)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");  // client 2 turned it round: not 1's to stop
    tick();
    robin("1#");
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());
    submit(3, ":XCR4+2#");
    tick();
    robin("1#");
    submit(3, ":XSQ4#");  // stopped by its own button
    submit(2, ":XSQ2#");
    tick();
    port.writes.clear();
    arb.disconnect(2);
    arb.disconnect(3);
    EXPECT_TRUE(port.writes.empty());
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":Q#");  // every STOP ends it
    tick();
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());
}

// Only a started run ("1#") is its client's: a refused (0#) or v0.19-answered (#) :XCR leaves the real owner's alone.
TEST_F(ArbiterTest, HoldRunRefusedLeavesTheOwner)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");
    tick();
    robin("0#");  // refused
    submit(3, ":XCR2-1#");
    tick();
    robin("#");  // a v0.19 Drive
    port.writes.clear();
    arb.disconnect(2);
    arb.disconnect(3);
    EXPECT_TRUE(port.writes.empty());
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
}

// A client that goes while its :XCR reply is still in flight gets the stop too (the run may have started).
TEST_F(ArbiterTest, HoldRunStartInFlightWhenItsClientGoes)
{
    submit(1, ":XCR4+2#");
    tick();
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSQ4#"}));
    robin("1#");  // the orphaned reply: framed, nobody owns the run
    tick();
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());
}

TEST_F(ArbiterTest, HoldRunStopGoesOutBesideAReplyInFlight)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":GR#");  // in flight
    tick();
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));  // silent, so the :GR# reply still goes to client 2
    robin("12:00:00#");
    tick();
    EXPECT_EQ(sink.got.back(), (std::pair<int, std::string>{2, "12:00:00#"}));
}

// A release (:XSQ) is STOP class for its own client: an :XCR still queued behind another client's command never goes out
// after it (it answers 0#), the stop goes out at once beside the reply in flight, and the run is nobody's.
TEST_F(ArbiterTest, HoldRunStopCancelsItsQueuedStart)
{
    submit(2, ":GR#");  // in flight
    tick();
    submit(1, ":XCR2+1#");  // queued behind it
    port.writes.clear();
    submit(1, ":XSQ2#");  // the finger lifts
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    robin("12:00:00#");
    for (int i = 0; i < 5; ++i)
        tick();
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));  // the :XCR never reached the Drive
    EXPECT_EQ(sink.got.back(), (std::pair<int, std::string>{1, "0#"}));
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());  // no run of client 1 to stop
}

// An :XSQ after its :XCR went out: written right behind it, and the start's late "1#" does not make the run the client's.
TEST_F(ArbiterTest, HoldRunStopRightBehindItsStartInFlight)
{
    submit(1, ":XCR4-2#");
    tick();
    port.writes.clear();
    submit(1, ":XSQ4#");
    EXPECT_EQ(port.writes, (Writes{":XSQ4#"}));
    robin("1#");
    tick();
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());
}

// Z: a late release (:XSQ) from a client whose run another client took over (or is taking over: its :XCR in flight)
// never reaches the Drive, which keys :XSQ on the axis; the owner's own release and a STOP still do.
TEST_F(ArbiterTest, HoldRunLateReleaseOfAnotherClientIsDropped)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");  // phone 2 takes the axis over
    tick();
    port.writes.clear();
    submit(1, ":XSQ2#");  // phone 1's late release, with 2's start in flight
    EXPECT_TRUE(port.writes.empty());
    robin("1#");
    tick();
    submit(1, ":XSQ2#");  // and once 2 owns it
    EXPECT_TRUE(port.writes.empty());
    submit(1, ":XSQ4#");  // another axis: nobody's run, goes out
    EXPECT_EQ(port.writes, (Writes{":XSQ4#"}));
    port.writes.clear();
    submit(2, ":XSQ2#");  // the owner's release
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
}

// A phone that reconnected on another WebSocket slot (its old socket not yet seen dead) is the same client for its hold
// run: its re-sent release goes out at once. Another phone (another id) and an id-less tool are still kept off (Z).
TEST_F(ArbiterTest, HoldRunReleaseFromTheSamePhoneAfterAReconnect)
{
    arb.setIdentity(1, "phone-a");
    arb.setIdentity(2, "phone-b");
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    tick();
    port.writes.clear();
    submit(2, ":XSQ2#");  // another phone: dropped
    EXPECT_TRUE(port.writes.empty());
    arb.setIdentity(2, "phone-a");  // phone A reconnects on slot 2 while slot 1 lingers
    submit(2, ":XSQ2#");  // its owed release
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    port.writes.clear();
    arb.setIdentity(1, "");  // tools (no id) never share an identity
    arb.setIdentity(2, "");
    submit(1, ":XCR4+1#");
    tick();
    robin("1#");
    tick();
    port.writes.clear();
    submit(2, ":XSQ4#");
    EXPECT_TRUE(port.writes.empty());
    submit(1, ":XSQ4#");
    EXPECT_EQ(port.writes, (Writes{":XSQ4#"}));
}

// A client's own release goes out while its own :XCR is in flight, even when another client owns the axis: phone 2
// quick-taps AZ- over phone 1's run; its release stops the run its start takes over, and phone 1's release still goes.
TEST_F(ArbiterTest, HoldRunOwnReleaseWithItsStartInFlightOverAnotherRun)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");  // phone 2's quick tap
    tick();
    port.writes.clear();
    submit(2, ":XSQ2#");  // its release, the start still in flight
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    robin("1#");  // the late "1#" makes the run nobody's
    tick();
    port.writes.clear();
    submit(1, ":XSQ2#");  // phone 1's release: nobody owns the axis, goes out (harmless)
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    port.writes.clear();
    arb.disconnect(2);
    EXPECT_TRUE(port.writes.empty());
}

// A release held back only by another client's start in flight is written when that start does not answer "1#": the
// owner's run would otherwise go on with its release lost.
TEST_F(ArbiterTest, HoldRunReleaseHeldBackByAStartThatFails)
{
    const char *answers[] = {"0#", "#", nullptr};  // refused, a v0.19 Drive, no answer
    for (const char *a : answers)
    {
        submit(1, ":XCR2+1#");
        tick();
        robin("1#");
        submit(2, ":XCR2-1#");
        tick();
        port.writes.clear();
        submit(1, ":XSQ2#");  // phone 1's release, phone 2's start in flight
        EXPECT_TRUE(port.writes.empty());
        if (a)
            robin(a);
        else
        {
            tick(bridge::Arbiter::kReplyCapMs + 10);  // given up, then drained to silence
            tick(bridge::Arbiter::kSilenceMs + 10);
        }
        tick();
        EXPECT_EQ(port.writes, (Writes{":XSQ2#"})) << (a ? a : "none");
        port.writes.clear();
        arb.disconnect(1);
        arb.disconnect(2);
        EXPECT_TRUE(port.writes.empty()) << (a ? a : "none");  // nobody's run any more
    }
    // A start that answers "1#" takes the axis: the held-back release stays dropped.
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");
    tick();
    port.writes.clear();
    submit(1, ":XSQ2#");
    robin("1#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    arb.disconnect(2);
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
}

// The held-back release belongs to that one start: a STOP or the owner's own release in between ends it, so a later
// refused start never writes a stale :XSQ over someone's new run.
TEST_F(ArbiterTest, HoldRunHeldBackReleaseEndsWithItsStart)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");
    tick();
    submit(1, ":XSQ2#");  // held back
    submit(3, ":Q#");     // every STOP ends it
    port.writes.clear();
    robin("0#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");
    tick();
    submit(1, ":XSQ2#");  // held back
    submit(2, ":XSQ2#");  // phone 2's own release: goes out, the axis stops
    port.writes.clear();
    robin("0#");
    tick();
    EXPECT_TRUE(port.writes.empty());
}

// A start with no clear answer may run with nobody to end it: the Link stops it at once (:XSQ), the axis is nobody's
// and the previous owner's release still goes out; the starter presses again.
TEST_F(ArbiterTest, HoldRunStartWithNoClearAnswerIsStopped)
{
    submit(1, ":XCR2+1#");
    tick();
    robin("1#");
    submit(2, ":XCR2-1#");
    tick();
    port.writes.clear();
    robin("x#");  // garbled
    tick();
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    port.writes.clear();
    arb.disconnect(2);
    EXPECT_TRUE(port.writes.empty());  // nobody's run
    submit(1, ":XSQ2#");               // the previous owner's release is not dropped
    EXPECT_EQ(port.writes, (Writes{":XSQ2#"}));
    submit(1, ":XCR4+1#");
    tick();
    port.writes.clear();
    tick(bridge::Arbiter::kReplyCapMs + 10);  // no answer: given up, drained to silence
    tick(bridge::Arbiter::kSilenceMs + 10);
    EXPECT_EQ(port.writes, (Writes{":XSQ4#"}));
    port.writes.clear();
    arb.disconnect(1);
    EXPECT_TRUE(port.writes.empty());
}

TEST_F(ArbiterTest, JogAndManualSlewOfOneClientBothStopped)
{
    submit(1, ":Me#");
    submit(1, ":XSX1#");
    tick();
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":Me#", ":XSX1#", ":Qe#", ":Qe#"}));  // harmless twice
}

namespace
{
std::vector<std::string> watched;
void watchCmd(const char *cmd, size_t len)
{
    watched.emplace_back(cmd, len);
}
}  // namespace

TEST_F(ArbiterTest, WatchSeesClientCommandsAndStopsNotTheBridges)
{
    watched.clear();
    arb.setWatch(watchCmd);
    submit(0, ":XU#");
    submit(1, ":MS#");
    submit(2, ":Q#");
    submit(3, ":GR#");
    EXPECT_EQ(watched, (Writes{":MS#", ":Q#", ":GR#"}));
}

TEST_F(ArbiterTest, DropMotionOfTheBridgeKeepsItsPolls)
{
    submit(1, ":GR#");  // in flight
    tick();
    submit(0, ":Mgw0500#");
    submit(0, ":XNM2,1,0#");
    submit(0, ":Mgn0300#");
    arb.dropMotionOf(0);
    robin("12:00:00#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#", ":XNM2,1,0#"}));
}

TEST_F(ArbiterTest, GuidePulsesGoAsSilentMotion)
{
    submit(0, ":Mgw0500#");
    submit(0, ":Mgs0120#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":Mgw0500#", ":Mgs0120#"}));
    EXPECT_TRUE(arb.idle());
    EXPECT_FALSE(arb.moved(now, 100));  // v0.21: the Link's own pulses are not motion for the quiet gate
    EXPECT_TRUE(sink.got.empty());
}

TEST_F(ArbiterTest, InterventionsCountClientStopsAndMovesOnly)
{
    EXPECT_EQ(arb.interventions(), 0u);
    submit(0, ":Sr12:00:00#");  // the bridge's own GoTo does not count
    tick();
    robin("1");
    submit(0, ":MS#");
    tick();
    robin("0");
    submit(0, ":Q#");
    EXPECT_EQ(arb.interventions(), 0u);
    submit(1, ":GR#");  // a client's poll does not either
    tick();
    robin("12:00:00#");
    submit(1, ":F+#");  // nor a focus run (to the Robin here: no local responder)
    tick();
    EXPECT_EQ(arb.interventions(), 0u);
    submit(2, ":Qe#");  // a client's STOP does
    EXPECT_EQ(arb.interventions(), 1u);
    submit(1, ":Mn#");  // and a client's motion command, once sent
    EXPECT_EQ(arb.interventions(), 1u);
    tick();
    EXPECT_EQ(arb.interventions(), 2u);
    submit(3, ":MS#");
    tick();
    EXPECT_EQ(arb.interventions(), 3u);
}

// Accepted client GoTos (core/Frame GotoWatch: a GoTo shorter than one :XU# poll): a client's :MS# answered "0" only.
TEST_F(ArbiterTest, GotosCountAcceptedClientMsOnly)
{
    EXPECT_EQ(arb.gotos(), 0u);
    submit(0, ":MS#");  // the bridge's own (a Centre round): never
    tick();
    robin("0");
    EXPECT_EQ(arb.gotos(), 0u);
    submit(1, ":MS#");  // refused: nothing moved
    tick();
    robin("1Below minimum altitude#");
    EXPECT_EQ(arb.gotos(), 0u);
    submit(1, ":MS#");  // accepted
    tick();
    EXPECT_EQ(arb.gotos(), 0u);  // not before its reply
    robin("0");
    EXPECT_EQ(arb.gotos(), 1u);
    submit(2, ":Mn#");  // other moves, a guide pulse, start tracking: not GoTos
    tick();
    submit(2, ":Qn#");
    submit(2, ":MT1#");
    tick();
    robin("1");
    submit(2, ":CM#");  // a Sync
    tick();
    robin("NONE#");
    EXPECT_EQ(arb.gotos(), 1u);
}

// Every STOP form from any client counts (the loop ends a running plate solve on a change); other commands do not.
TEST_F(ArbiterTest, StopsCounted)
{
    EXPECT_EQ(arb.stops(), 0u);
    submit(1, ":GR#");
    submit(2, ":Q#");
    submit(1, ":Qe#");
    submit(0, ":Qn#");
    EXPECT_EQ(arb.stops(), 3u);
    arb.disconnect(1);  // its own end writes no STOP of a client
    EXPECT_EQ(arb.stops(), 3u);
    EXPECT_EQ(arb.driveQ(), 1u);  // only :Q# moves the Drive's :XU field 19 (core DriveStops)
    submit(0, ":Q#");             // the Link's own halt (solve::takeStop) too
    EXPECT_EQ(arb.driveQ(), 2u);
}

// Only the bridge's own updater talks to the controller's loader: a client can neither ask the Robin to enter it
// (:XNB#, a bridge-only :XN leaf) nor put a loader frame (0xA5 0x5A ...) on the UART inside a command.
TEST_F(ArbiterTest, ClientsCannotReachTheLoader)
{
    submit(1, ":XNB#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_EQ(sink.got, (Replies{{1, "0#"}}));
    const char frame[] = ":\xA5" "Z\x01\x01\x04" "\x00OAFE#";
    arb.submit(2, frame, sizeof frame - 1);
    tick();
    client(3, ":\xA5" "ZHELLO#");  // through the framer: the 0xA5 is dropped, the rest is plain text
    tick();
    for (const auto &w : port.writes)
        for (char ch : w)
            EXPECT_NE(static_cast<uint8_t>(ch), 0xA5);
    tick(4000);  // :ZHELLO# (unknown) ends on silence
    submit(0, ":XNB#");  // the bridge's own command goes
    tick();
    EXPECT_EQ(port.writes.back(), ":XNB#");
}

// While the controller is in its loader every client command is refused at once in its own shape; nothing is queued.
TEST_F(ArbiterTest, OfflineRefusesClients)
{
    arb.setOffline(true);
    submit(1, ":GR#");
    submit(1, ":MS#");
    submit(1, ":Sr12:00:00#");
    submit(1, ":Me#");  // silent: nothing to answer
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_EQ(sink.got, (Replies{{1, "0#"}, {1, "1Drive update#"}, {1, "0"}}));
    arb.setOffline(false);
    submit(1, ":GR#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

// One controlling phone (core/Prime): a watcher's commands other than STOPs and reads are refused here, in their own
// shape and the client's reply order, and leave no trace; its STOP keeps every effect.
namespace
{
struct CountingLocal : bridge::LocalResponder
{
    int answered = 0, stopped = 0;
    int answer(const char *cmd, size_t len, char *out, size_t) override
    {
        if (len < 2 || cmd[1] != 'F')
            return -1;
        ++answered;
        out[0] = '1';
        return 0;  // silent, as :F+#
    }
    void stopAll() override { ++stopped; }
};
}  // namespace

TEST_F(ArbiterTest, WatcherRefusedInShapeAndOrder)
{
    arb.setWatcher(1, true);
    EXPECT_TRUE(arb.watcher(1));
    submit(1, ":GR#");          // a read: goes
    submit(1, ":MS#");          // GotoReply
    submit(1, ":Sr12:00:00#");  // OneChar
    submit(1, ":XCS1,-10#");    // Hash
    submit(1, ":SC01/02/26#");  // DateReply
    submit(1, ":Me#");          // silent motion: dropped, nothing to answer
    submit(1, ":XSQ2#");        // a hold-run release: refused too
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    robin("12:00:00#");
    tick();
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {1, "1Not in control#"}, {1, "0"}, {1, "0#"}, {1, "0"}}));
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    arb.setWatcher(1, false);
    submit(1, ":Me#");
    tick();
    EXPECT_EQ(port.writes.back(), ":Me#");
}

TEST_F(ArbiterTest, WatcherRefusalLeavesNoTrace)
{
    watched.clear();
    CountingLocal local;
    arb.setLocal(&local);
    arb.setWatch(watchCmd);
    arb.setWatcher(2, true);
    submit(2, ":MS#");
    submit(2, ":SC01/02/26#");
    submit(2, ":F+#");
    submit(2, ":MT0#");
    submit(2, ":Mgn0300#");
    tick();
    EXPECT_TRUE(watched.empty());  // the guider never sees them: no pause
    EXPECT_FALSE(arb.clientClock());
    EXPECT_EQ(local.answered, 0);
    EXPECT_EQ(arb.interventions(), 0u);
    EXPECT_EQ(arb.gotos(), 0u);
    EXPECT_TRUE(port.writes.empty());
}

TEST_F(ArbiterTest, WatcherStopKeepsEveryEffect)
{
    watched.clear();
    CountingLocal local;
    arb.setLocal(&local);
    arb.setWatch(watchCmd);
    arb.setWatcher(2, true);
    submit(1, ":GR#");  // the prime's read in flight
    tick();
    submit(1, ":MS#");  // the prime's queued GoTo: a STOP drops it
    submit(2, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":GR#", ":Q#"}));
    EXPECT_EQ(watched, (Writes{":GR#", ":MS#", ":Q#"}));
    EXPECT_EQ(arb.stops(), 1u);
    EXPECT_EQ(arb.interventions(), 1u);
    EXPECT_EQ(local.stopped, 1);
    robin("12:00:00#");
    tick();
    EXPECT_EQ(sink.got, (Replies{{1, "12:00:00#"}, {1, "1Stopped#"}}));
}

// A watcher's directional stop (a hold release) is dropped: it would end the prime's guiding and its queued moves.
TEST_F(ArbiterTest, WatcherDirectionalStopDropped)
{
    watched.clear();
    arb.setWatch(watchCmd);
    arb.setWatcher(2, true);
    submit(1, ":GR#");  // in flight
    tick();
    submit(1, ":MS#");  // the prime's queued GoTo
    for (const char *q : {":Qe#", ":Qw#", ":Qn#", ":Qs#", ":Qa#"})
        submit(2, q);
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
    EXPECT_EQ(arb.stops(), 0u);
    EXPECT_EQ(watched, (Writes{":GR#", ":MS#"}));
    robin("12:00:00#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":GR#", ":MS#"}));  // the prime's GoTo still goes
}

TEST_F(ArbiterTest, HttpStopIsAClientStop)
{
    watched.clear();
    arb.setWatch(watchCmd);
    submit(1, ":MS#");
    submit(bridge::Arbiter::kHttpStop, ":Q#");
    EXPECT_EQ(port.writes, (Writes{":Q#"}));
    EXPECT_EQ(watched, (Writes{":MS#", ":Q#"}));
    EXPECT_EQ(arb.stops(), 1u);
    tick();
    EXPECT_EQ(sink.got, (Replies{{1, "1Stopped#"}}));
    submit(bridge::Arbiter::kHttpStop, ":MS#");  // only STOPs pass for it: nothing queued, nothing written
    tick();
    EXPECT_EQ(port.writes, (Writes{":Q#"}));
    EXPECT_TRUE(arb.idle());
    arb.setWatcher(0, true);  // the Link itself is never a watcher
    EXPECT_FALSE(arb.watcher(0));
}
