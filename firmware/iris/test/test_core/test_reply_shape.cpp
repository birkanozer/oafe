#include <gtest/gtest.h>

#include <cstring>

#include "core/ReplyShape.hpp"

using iris::Shape;

namespace
{
Shape shapeOf(const char *cmd)
{
    return iris::replyShape(cmd, std::strlen(cmd));
}
bool stop(const char *cmd)
{
    return iris::isStop(cmd, std::strlen(cmd));
}
}  // namespace

TEST(ReplyShapeTest, Samples)
{
    EXPECT_EQ(shapeOf(":GR#"), Shape::Hash);
    EXPECT_EQ(shapeOf(":Q#"), Shape::None);
    EXPECT_EQ(shapeOf(":Sr12:00:00#"), Shape::OneChar);
    EXPECT_EQ(shapeOf(":MS#"), Shape::GotoReply);
    EXPECT_EQ(shapeOf(":MXr-100#"), Shape::OneChar);
    EXPECT_EQ(shapeOf(":XNM1,2,-60#"), Shape::OneChar);
    EXPECT_EQ(shapeOf(":XUZZ#"), Shape::Hash);
    EXPECT_EQ(shapeOf(":ZZ#"), Shape::Unknown);
    EXPECT_EQ(iris::replyShape("\x06", 1), Shape::Ack);
}

TEST(ReplyShapeTest, FixedCommandsAreExactAndPrefixCommandsTakeAPayload)
{
    EXPECT_EQ(shapeOf(":GRX#"), Shape::Unknown);  // :GR# takes no suffix
    EXPECT_EQ(shapeOf(":GVP#"), Shape::Hash);
    EXPECT_EQ(shapeOf(":GVZ#"), Shape::Unknown);
    EXPECT_EQ(shapeOf(":Qe#"), Shape::None);
    EXPECT_EQ(shapeOf(":XNI192.168.4.1#"), Shape::OneChar);
    EXPECT_EQ(shapeOf(":XNNMy WiFi#"), Shape::OneChar);
    EXPECT_EQ(shapeOf(":XNS1235201Home Net#"), Shape::Hash);  // the LCD's saved networks and channel (field 20 of Motus)
    EXPECT_EQ(shapeOf(":XNC0#"), Shape::Hash);
    EXPECT_EQ(shapeOf(":XNG#"), Shape::Hash);
    EXPECT_EQ(shapeOf(":XSR12.5#"), Shape::None);
    EXPECT_EQ(shapeOf(":XGAA#"), Shape::Hash);
}

TEST(ReplyShapeTest, MalformedInputIsUnknown)
{
    EXPECT_EQ(iris::replyShape("", 0), Shape::Unknown);
    EXPECT_EQ(iris::replyShape(":", 1), Shape::Unknown);
    EXPECT_EQ(iris::replyShape("GR#", 3), Shape::Unknown);
    EXPECT_EQ(iris::replyShape("\x06\x06", 2), Shape::Unknown);
}

TEST(ReplyShapeTest, ScHasDateShape)
{
    EXPECT_EQ(shapeOf(":SC11/28/26#"), Shape::DateReply);
}

TEST(ReplyShapeTest, EveryAppCommandKnown)
{
    struct Case
    {
        const char *cmd;
        Shape shape;
    };
    const Case cases[] = {
        {":GVP#", Shape::Hash},
        {":GX#", Shape::Hash},
        {":GR#", Shape::Hash},
        {":GD#", Shape::Hash},
        {":GC#", Shape::Hash},
        {":GL#", Shape::Hash},
        {":GG#", Shape::Hash},
        {":Gt#", Shape::Hash},
        {":Gg#", Shape::Hash},
        {":SC01/02/26#", Shape::DateReply},
        {":SL12:00:00#", Shape::OneChar},
        {":SG+03#", Shape::OneChar},
        {":St+41*00#", Shape::OneChar},
        {":Sg-029*00#", Shape::OneChar},
        {":Sr12:00:00#", Shape::OneChar},
        {":Sd+45*00:00#", Shape::OneChar},
        {":MS#", Shape::GotoReply},
        {":CM#", Shape::Hash},
        {":SY+45*00:00.12:00:00#", Shape::OneChar},
        {":Q#", Shape::None},
        {":Me#", Shape::None},
        {":Mw#", Shape::None},
        {":Mn#", Shape::None},
        {":Ms#", Shape::None},
        {":MXr100#", Shape::OneChar},
        {":MXd-100#", Shape::OneChar},
        {":MXz5#", Shape::OneChar},
        {":MXl5#", Shape::OneChar},
        {":MXf5#", Shape::OneChar},
        {":SHP#", Shape::OneChar},
        {":hF#", Shape::None},
        {":hP#", Shape::None},
        {":XGAA#", Shape::Hash},
        // fw-ui-protocol (docs/lx200-extensions.md): every reply ends with '#'
        {":XU#", Shape::Hash},
        {":XCN#", Shape::Hash},
        {":XCL0#", Shape::Hash},
        {":XCG1#", Shape::Hash},
        {":XCS1,-10#", Shape::Hash},
        {":XCS3,2#", Shape::Hash},
        {":XCA4#", Shape::Hash},
        {":XCD0#", Shape::Hash},  // v0.20 driver check result: "<health>,<A%>,<B%>,<n>,<gstat>#" (v0.19: "#")
        // webui-core (app/lx.js shapeOf mirrors these): site, clock, tracking, jog pad, set home
        {":GG#", Shape::Hash},
        {":SG-03#", Shape::OneChar},
        {":SC11/29/26#", Shape::DateReply},
        {":St-33*52#", Shape::OneChar},
        {":Sg+073*59#", Shape::OneChar},
        {":Sd-05*23:00#", Shape::OneChar},
        {":MT1#", Shape::OneChar},
        {":MT0#", Shape::OneChar},
        {":MXr-1000#", Shape::OneChar},
        {":Qe#", Shape::None},
        {":Qw#", Shape::None},
        {":Qn#", Shape::None},
        {":Qs#", Shape::None},
        {":RG#", Shape::None},
        {":RC#", Shape::None},
        {":RM#", Shape::None},
        {":RS#", Shape::None},
        {":hZ#", Shape::OneChar},
        {":XCL4#", Shape::Hash},
        {":XCG4#", Shape::Hash},
        {":XCS4,2#", Shape::Hash},
        // plate-solve: the phone's Solve + GoTo (target read back, re-sent, GoTo) and polar Correct ALT; Iris's own
        // :GR# :GD# :Sr :Sd :CM# :XCA0# :MXr :XU# are rows above
        {":Gr#", Shape::Hash},
        {":Gd#", Shape::Hash},
        {":MAL-12.5#", Shape::None},
        {":XCA0#", Shape::Hash},
        // focus hold pad (fix round 3): rate, run, halt; lx.js shapeOf has them silent
        {":F4#", Shape::None},
        {":F+#", Shape::None},
        {":F-#", Shape::None},
        {":FQ#", Shape::None},
        {":XCL7#", Shape::Hash},
        {":XCS7,20#", Shape::Hash},
        // set home from a plate solve (the Camera page asks :XHC, Iris sends :XHS)
        {":XHC20117,-19408#", Shape::Hash},
        {":XHS20117,-19408#", Shape::Hash},
        // v0.20 per-axis set home ("1#"/"0#") and Iris's own focus zero report ("1#"; a v0.19 Motus is silent)
        {":XHP0#", Shape::Hash},
        {":XHP3#", Shape::Hash},
        {":XHPA#", Shape::Hash},
        {":XNZ#", Shape::Hash},
        {":XNZ0#", Shape::Hash},  // Iris restarted: the Focus home goes ("1#")
        // v0.20 move by angle: the sizes and the move ("1#"/"0#", "#" on a v0.19 Motus); Iris's focus scale ("1#")
        {":XCI0#", Shape::Hash},
        {":XCM0,5,1#", Shape::Hash},
        {":XCM4,-7200,3#", Shape::Hash},
        {":XNP8192#", Shape::Hash},
        // v0.20 AZ/ALT hold run: the start answers ("1#"/"0#", "#" on a v0.19 Motus), the stop is silent
        {":XCR2+1#", Shape::Hash},
        {":XSQ2#", Shape::None},
        // v0.22 pointing model (Iris's own and any client's): every :XP answers "...#"
        {":XPR#", Shape::Hash},
        // m20 load check (Iris's own and a tool's)
        {":XKS3#", Shape::Hash},
        {":XKR#", Shape::Hash},
        {":XKPR+#", Shape::Hash},
        {":XKB#", Shape::Hash},
        {":XPT5,-7200#", Shape::Hash},
        {":XPA65535,3#", Shape::Hash},
        {":XPC#", Shape::Hash},
        {":XPG#", Shape::Hash},
    };
    for (const Case &c : cases)
        EXPECT_EQ(shapeOf(c.cmd), c.shape) << c.cmd;
}

TEST(ReplyShapeTest, StopCommands)
{
    for (const char *c : {":Q#", ":Qe#", ":Qw#", ":Qn#", ":Qs#"})
        EXPECT_TRUE(stop(c)) << c;
    for (const char *c : {":Qx#", ":QQ#", ":Me#", ":GR#", ":Qe", "Q#", ":Qe1#"})
        EXPECT_FALSE(stop(c)) << c;
    EXPECT_FALSE(iris::isStop("\x06", 1));
    EXPECT_TRUE(iris::isStop(":Q#extra", 3));  // len bounds the command
    EXPECT_FALSE(iris::isStop(":Q#extra", 8));
}

TEST(ReplyShapeTest, MotionCommandsComeFromTheTable)
{
    auto motion = [](const char *c) { return iris::isMotion(c, std::strlen(c)); };
    // Every handler that starts motion, firmware lines in ReplyShape.cpp.
    for (const char *c : {":MS#", ":MAAH#", ":MAZ+10#", ":MAL-5#", ":MHRR#", ":MHDU#", ":MT1#", ":MGe1000#", ":Mgw0500#",
                          ":MXr100#", ":MXf-5#", ":Me#", ":Mw#", ":Mn#", ":Ms#", ":hP#", ":hF#", ":F+#", ":F-#", ":FM100#",
                          ":XD5#", ":XSM1#", ":XSX1.5#", ":XSY-1.5#", ":XCM0,5,1#", ":XCM2,-60,3#", ":XCM3,500,0#",
                          ":XCR2+1#", ":XCR4-3#", ":XKS3#"})
        EXPECT_TRUE(motion(c)) << c;
    // Spellings the handlers still act on: the cursor keeps what it consumed and falls through.
    for (const char *c : {":MSe#", ":F1+#", ":F2M50#", ":F+x#"})
        EXPECT_TRUE(motion(c)) << c;
    // Queries and settings in the same families do not move.
    for (const char *c : {":XKR#", ":XKPD-#", ":XKB#", ":MT0#", ":MT#", ":FB#", ":Fp#", ":FP100#", ":F1#", ":F4#", ":FF#", ":FS#", ":FQ#", ":hU#", ":hZ#",
                          ":XSR12.5#", ":XGAA#", ":XNG#", ":GR#", ":Q#", ":Sr12:00:00#", ":CM#", ":hPx#", ":XSX0#", ":XSM0#",
                          ":XU#", ":XCN#", ":XCL3#", ":XCG3#", ":XCS3,2#", ":XCA0#", ":XLGS#", ":XLC41.25#", ":XLCD#", ":XLGC#", ":XL1#",
                          ":XLH#", ":XLA#", ":XLR#", ":XLD#",  // the removed level runs: Motus answers "0#"
                          ":XHC20117,-19408#", ":XHS20117,-19408#",  // set home from a solve: counters, no motor
                          ":XHP0#", ":XHPA#", ":XNZ#", ":XNZ0#",     // set home per axis, focus zeroed/unset: counters only
                          ":XCI0#", ":XNP8192#",                      // the angle sizes, the focus scale
                          ":XSQ2#", ":XSQ4#",                         // the hold run's stop
                          ":XPR#", ":XPT0,-312#", ":XPA4,1#", ":XPC#", ":XPG#"})  // the pointing model: no motor
        EXPECT_FALSE(motion(c)) << c;
}

// R17: a zero manual speed and manual mode off end a manual slew (the ISR's runSpeed ignores a STOP), so they are never
// motion and never STOP class. The value is read as the firmware does: strtod (Extra.cpp:271, 276), '1' only (266).
TEST(ReplyShapeTest, ManualSlewZeroIsNotMotion)
{
    auto motion = [](const char *c) { return iris::isMotion(c, std::strlen(c)); };
    for (const char *c : {":XSX0#", ":XSY0#", ":XSM0#", ":XSX0.0#", ":XSX-0#", ":XSX.0#", ":XSX#", ":XSY-0.00#", ":XSM#", ":XSM2#"})
    {
        EXPECT_FALSE(motion(c)) << c;
        EXPECT_FALSE(stop(c)) << c;
        EXPECT_EQ(shapeOf(c), Shape::None) << c;
    }
    for (const char *c : {":XSX0.5#", ":XSX-0.01#", ":XSY2#", ":XSY-1.5#", ":XSM1#"})
        EXPECT_TRUE(motion(c)) << c;
    EXPECT_FALSE(iris::isMotion(":XSX0.5#", 5));  // len bounds the value: ":XSX0" reads 0
    EXPECT_TRUE(iris::isMotion(":XSX0.5#", 7));
}

TEST(ReplyShapeTest, LocalReplyForMalformedGuide)
{
    auto local = [](const char *c) { return iris::localReply(c, std::strlen(c)); };
    EXPECT_EQ(local(":MGe1000#"), nullptr);
    EXPECT_EQ(local(":Mgn0001#"), nullptr);
    EXPECT_EQ(local(":MG11234#"), nullptr);  // any direction character: the firmware takes it as East
    for (const char *c : {":MGe100#", ":MGe10000#", ":MG#", ":Mg#", ":MGe1x00#", ":MGe#"})
    {
        ASSERT_NE(local(c), nullptr) << c;
        EXPECT_STREQ(local(c), "0") << c;  // MeadeParserMovement.cpp:145
    }
    EXPECT_EQ(local(":GR#"), nullptr);
    EXPECT_EQ(local(":Me#"), nullptr);
}

TEST(ReplyShapeTest, TargetSetAndEnds)
{
    EXPECT_TRUE(iris::isTargetSet(":Sr12:00:00#", 12));
    EXPECT_TRUE(iris::isTargetSet(":Sd+45*00:00#", 13));
    EXPECT_FALSE(iris::isTargetSet(":St+41*00#", 10));
    EXPECT_FALSE(iris::isTargetSet(":GR#", 4));
    EXPECT_FALSE(iris::isTargetSet(":S", 2));
    EXPECT_TRUE(iris::endsTarget(":MS#", 4));
    EXPECT_TRUE(iris::endsTarget(":CM#", 4));
    EXPECT_FALSE(iris::endsTarget(":MXr10#", 7));
    EXPECT_FALSE(iris::endsTarget(":SY+45*00:00.12:00:00#", 22));
}
