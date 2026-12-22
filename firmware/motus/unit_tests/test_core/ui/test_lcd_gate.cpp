// m15: the LCD-move gate (core/meade/MeadeLcdGate) on the real parser and dispatcher. Drift guard: every command of the
// design's refused and never-refused lists (plans/m15-lcd-priority/design.md) goes through lcdGateRun and then, as in
// MeadeCommandProcessor::processCommand, the real dispatchMeadeCommand with a fake that records every handler.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "../meade/RecordingMeadeHandlers.hpp"
#include "core/meade/MeadeLcdGate.hpp"
#include "core/meade/MeadeParser.hpp"

namespace meade = oat::core::meade;
using core::LcdMoveLatch;
using core::MountState;
using meade::LcdGate;

namespace
{
// processCommand's order: the gate first, then the dispatcher.
std::string process(const char *cmd, LcdMoveLatch &l, meade::RecordingMeadeHandlers &h, MountState st = MountState::Slewing)
{
    if (const char *refused = meade::lcdGateRun(l, st, 100, cmd))
        return refused;
    static meade::MeadeResponse r;
    meade::dispatchMeadeCommand(r, cmd, h);
    return r.c_str();
}

LcdMoveLatch busy()
{
    LcdMoveLatch l;
    l.start(0);
    return l;
}

struct Refused {
    const char *cmd;
    const char *reply;    // the gate's canned refusal
    const char *handler;  // the move it would run
};

// The design's refuse table, with and without the '#' (the serial port strips it) and the parser's spellings.
const Refused kRefused[] = {
    {":MS#", "1LCD in use#", "onStartSlewToTarget"},
    {":MS", "1LCD in use#", "onStartSlewToTarget"},
    {": M S #", "1LCD in use#", "onStartSlewToTarget"},
    {":MXr100#", "0", "onMoveStepper"},
    {":MXd-50#", "0", "onMoveStepper"},
    {":MXz10#", "0", "onMoveStepper"},
    {":MXl10#", "0", "onMoveStepper"},
    {":MXf10#", "0", "onMoveStepper"},
    {":MT1#", "0", "onTrackingOn"},
    {":MAA#", "0", "onMoveAzAltHome"},
    {":MHRR#", "0", "onHomeRa"},
    {":MHRL#", "0", "onHomeRa"},
    {":MHDU#", "0", "onHomeDec"},
    {":MHDD#", "0", "onHomeDec"},
    {":XCM0,3600,3#", "0#", "onMoveAngle"},
    {":XCM2,-60,1#", "0#", "onMoveAngle"},
    {":XCR2+1#", "0#", "onHoldRun"},
    {":XCR4-3#", "0#", "onHoldRun"},
    {":XKS3#", "0#", "onLoadStart"},
    {":Me#", "", "onSlewEast"},
    {":Mw#", "", "onSlewWest"},
    {":Mn#", "", "onSlewNorth"},
    {":Ms#", "", "onSlewSouth"},
    {":MSe#", "", "onSlewEast"},  // the parser: an 'S' that is not :MS is skipped, then a slew east
    {":MGn0500#", "", "onGuidePulse"},
    {":Mgw0100#", "", "onGuidePulse"},
    {":MAZ1.5#", "", "onMoveAzimuth"},
    {":MAL-2#", "", "onMoveAltitude"},
    {":hF#", "", "onSlewToHome"},
    {":hP#", "", "onPark"},
    {":FM100#", "", "onFocusMoveBy"},
    {":F+#", "", "onFocusContinuousIn"},
    {":F-#", "", "onFocusContinuousOut"},
    {":F1+#", "", "onFocusContinuousIn"},    // a speed digit, then a run in
    {":XSX1.5#", "", "onSetRaManualSpeed"},  // a manual RA/DEC speed: a manual run
    {":XSY-0.5#", "", "onSetDecManualSpeed"},
    {":XSX+2#", "", "onSetRaManualSpeed"},
    {":XSY.1#", "", "onSetDecManualSpeed"},
    {":XSM1#", "", "onSetManualSlewMode"},  // arming a manual run stops all slewing: a start, not a STOP
};

struct Passed {
    const char *cmd;
    const char *handler;  // the handler it reaches (nullptr: the parser runs none)
    bool clears;          // it ends the LCD move's priority at once
};

// Never refused: every STOP form, which acts even when it cuts an axis of the LCD's move (only :Q# also ends the flag), and
// the rest of the design's list.
const Passed kPassed[] = {
    {":Q#", "onStopAll", true},
    {":Q", "onStopAll", true},
    {": Q #", "onStopAll", true},
    {":Qe#", "onStopEast", false},
    {":Qw#", "onStopWest", false},
    {":Qn#", "onStopNorth", false},
    {":Qs#", "onStopSouth", false},
    {":Qa#", "onStopDirectionalAll", false},
    {":Qq#", "onQuitControlMode", false},
    {":XSQ2#", "onHoldStop", false},
    {":XSQ4#", "onHoldStop", false},
    {":MT0#", "onTrackingOff", false},
    {":FQ#", "onFocusStop", false},
    {":XSX0#", "onSetRaManualSpeed", false},  // speed 0: the manual run's STOP
    {":XSX0.0#", "onSetRaManualSpeed", false},
    {":XSX+0#", "onSetRaManualSpeed", false},
    {":XSX-0#", "onSetRaManualSpeed", false},
    {":XSX#", "onSetRaManualSpeed", false},
    {":XSY0#", "onSetDecManualSpeed", false},
    {":XSY-0.00#", "onSetDecManualSpeed", false},
    {":XSY+0#", "onSetDecManualSpeed", false},
    {":XSM0#", "onSetManualSlewMode", false},
    {":XSM#", "onSetManualSlewMode", false},
    {":GR#", "onCurrentRa", false},
    {":GD#", "onCurrentDec", false},
    {":D#", "onIsSlewingRaOrDec", false},
    {":XU#", "onUiState", false},
    {":XCA0#", "onAdjustSteps", false},
    {":XCI0#", "onAngleList", false},
    {":XCL0#", "onSettingRow", false},
    {":XCG0#", "onSettingGet", false},
    {":XCD0#", "onDriverResult", false},
    {":XKR#", "onLoadResult", false},
    {":XKPR+#", "onLoadProfile", false},
    {":XKB#", "onLoadSave", false},
    {":XCN#", "onSettingCount", false},
    {":XCS1,5#", "onSettingSet", false},
    {":SG+03#", "onSetUtcOffset", false},
    {":Sr12:00:00#", "onSetTargetRa", false},
    {":XSR100#", "onSetRaStepsPerDegree", false},
    {":XNM1,0,0#", "onNetStatus", false},
    {":XHC3600,100#", "onHomeFromSolve", false},
    {":XHS0,0#", "onHomeFromSolve", false},
    {":XHPA#", "onSetHome", false},
    {":XHP2#", "onSetHome", false},
    {":CM#", "onSyncToTarget", false},
    {":hZ#", "onSetAzAltHome", false},
    {":F1#", "onFocusSetSpeedByRate", false},
    {":Fp#", "onFocusGetPosition", false},
    {":MAX#", nullptr, false},
    {":MH#", nullptr, false},
};

std::vector<std::string> only(const char *handler)
{
    return handler ? std::vector<std::string> {handler} : std::vector<std::string> {};
}

}  // namespace

// While the flag is set: the canned refusal, and no handler runs at all.
TEST(LcdGate, RefusedWhileTheLcdMoves)
{
    for (const Refused &c : kRefused)
    {
        LcdMoveLatch l = busy();
        meade::RecordingMeadeHandlers h;
        EXPECT_EQ(c.reply, process(c.cmd, l, h)) << c.cmd;
        EXPECT_TRUE(h.calls.empty()) << c.cmd;
        EXPECT_TRUE(l.busy) << c.cmd;
        EXPECT_EQ(1, l.starts) << c.cmd;  // field 22 counts LCD starts only
    }
}

// The same commands with the flag off: the dispatcher runs the move (so each entry really is one), and the canned
// refusal is the reply the command itself gives when its handler refuses.
TEST(LcdGate, RefusedCommandsAreMovesWithTheirOwnReplyShape)
{
    for (const Refused &c : kRefused)
    {
        LcdMoveLatch l;
        meade::RecordingMeadeHandlers h;
        const std::string real = process(c.cmd, l, h);
        EXPECT_EQ(only(c.handler), h.calls) << c.cmd;
        if (c.reply[0] == '1')  // :MS: Meade's refused-slew form "1<reason>#" (the fake refuses "1Invalid target#")
        {
            EXPECT_TRUE(real.size() > 2 && real.front() == '1' && real.back() == '#') << c.cmd << ": " << real;
        }
        else if (std::string(c.cmd) != ":MAA#")  // :MAA's parser always answers "1"
        {
            EXPECT_EQ(c.reply, real) << c.cmd;
        }
    }
}

// While the flag is set every STOP form and the rest of the list reach their own handler; only :Q# ends the flag.
TEST(LcdGate, NeverRefusedReachTheirHandler)
{
    for (const Passed &c : kPassed)
    {
        LcdMoveLatch l = busy();
        meade::RecordingMeadeHandlers h;
        process(c.cmd, l, h);
        EXPECT_EQ(only(c.handler), h.calls) << c.cmd;
        EXPECT_EQ(!c.clears, l.busy) << c.cmd;
        EXPECT_EQ(1, l.starts) << c.cmd;
    }
}

// A jog refused during an LCD GoTo, then its release (:Qe, which acts) and :XSQ: the flag stays (the motion rule clears
// it once the mount was seen stopping); :Q# ends it at once, also while the axes still slow down.
TEST(LcdGate, AJogReleaseKeepsTheLcdMove)
{
    LcdMoveLatch l = busy();
    meade::RecordingMeadeHandlers h;
    EXPECT_EQ("", process(":Me#", l, h));
    process(":Qe#", l, h);
    process(":XSQ2#", l, h);
    EXPECT_EQ((std::vector<std::string> {"onStopEast", "onHoldStop"}), h.calls);
    EXPECT_TRUE(l.busy);
    EXPECT_EQ("", process(":Mw#", l, h));  // still refused
    process(":Q#", l, h);
    EXPECT_FALSE(l.busy);
    h.calls.clear();
    process(":Me#", l, h);  // the phone's again
    EXPECT_EQ(std::vector<std::string> {"onSlewEast"}, h.calls);
}

// The gate reads the flag with the mount's state now: the LCD move seen ending lets the next command through.
TEST(LcdGate, AnEndedLcdMovePassesTheNextCommand)
{
    LcdMoveLatch l = busy();
    meade::RecordingMeadeHandlers h;
    EXPECT_EQ("1LCD in use#", process(":MS#", l, h, MountState::Slewing));
    process(":MS#", l, h, MountState::Tracking);
    EXPECT_EQ(std::vector<std::string> {"onStartSlewToTarget"}, h.calls);
}
