#include <gtest/gtest.h>

#include <string>

#include "core/Jobs.hpp"

using namespace bridge;
using namespace bridge::jobs;

namespace
{
std::string json(const Inputs &in)
{
    char out[kBodyMax];
    return toJson(in, out, sizeof(out)) ? std::string(out) : std::string("<fail>");
}

Inputs light()
{
    Inputs in;
    in.run   = true;
    in.state = SessionState::Exposing;
    in.count = 20;
    in.done  = 3;
    return in;
}
}  // namespace

TEST(JobsTest, NothingRuns)
{
    EXPECT_EQ(json(Inputs{}), "{\"jobs\":[]}");
    for (Kind k : {Kind::Light, Kind::Dark, Kind::Restack, Kind::Link, Kind::Drive, Kind::All, Kind::Catalog})
        EXPECT_EQ(cancelVerdict(Inputs{}, k), Verdict::NoJob) << kindName(k);
}

TEST(JobsTest, SessionKinds)
{
    Inputs in = light();
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"light\",\"state\":\"exposing\",\"done\":3,\"count\":20,\"cancel\":true}]}");
    in.stacking = true;  // its own stack: still a light session (count > 0)
    EXPECT_NE(json(in).find("\"kind\":\"light\",\"state\":\"stacking\""), std::string::npos);
    in.pairs = 9;
    in.pair  = 2;
    in.dark  = true;
    EXPECT_NE(json(in).find("\"kind\":\"dark\",\"state\":\"stacking\",\"done\":3,\"count\":20,\"pair\":2,\"pairs\":9"),
              std::string::npos);
    in = light();
    in.dark = true;  // a single dark session: no pair fields
    EXPECT_EQ(json(in).find("pair"), std::string::npos);
    EXPECT_NE(json(in).find("\"kind\":\"dark\""), std::string::npos);
    // a dark run between its pairs: the run holds the camera, the state is done
    in = Inputs{};
    in.run   = true;
    in.pairs = 9;
    in.pair  = 4;
    in.state = SessionState::Done;
    EXPECT_NE(json(in).find("\"kind\":\"dark\",\"state\":\"done\""), std::string::npos);
}

TEST(JobsTest, RestackIsAStackWithNoFrames)
{
    Inputs in;
    in.run      = true;
    in.stacking = true;
    in.state    = SessionState::Stacking;
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"restack\",\"state\":\"stacking\",\"cancel\":true}]}");
    EXPECT_EQ(cancelVerdict(in, Kind::Restack), Verdict::Ok);
    EXPECT_EQ(cancelVerdict(in, Kind::Light), Verdict::NoJob);  // the other kinds are not running
    in.run = in.stacking = false;
    EXPECT_EQ(cancelVerdict(in, Kind::Restack), Verdict::NoJob);
}

TEST(JobsTest, SessionsAlwaysStopOk)
{
    Inputs in = light();
    for (SessionState s : {SessionState::Metering, SessionState::Exposing, SessionState::Saving, SessionState::Stacking})
    {
        in.state = s;
        EXPECT_EQ(cancelVerdict(in, Kind::Light), Verdict::Ok);
    }
}

TEST(JobsTest, LinkUpdateCancelsOnlyBeforeTheFirstWrite)
{
    Inputs in;
    in.link      = updapi::Phase::Downloading;
    in.linkTotal = 0;  // the signature fetch, the image's size not known yet
    EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::Ok);
    in.linkTotal = 1000000;  // the image's size known, nothing written yet
    EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::Ok);
    in.linkGot = 1;
    EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::NotNow);
    EXPECT_NE(json(in).find("{\"kind\":\"link\",\"state\":\"downloading\",\"percent\":0,\"cancel\":false}"), std::string::npos);
    in.linkGot = 410000;
    EXPECT_NE(json(in).find("\"percent\":41,"), std::string::npos);
    in.link = updapi::Phase::Verifying;
    EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::NotNow);
    EXPECT_NE(json(in).find("\"state\":\"verifying\",\"percent\":100"), std::string::npos);
    for (updapi::Phase p : {updapi::Phase::Idle, updapi::Phase::Checking, updapi::Phase::Done, updapi::Phase::Failed})
    {
        in.link = p;  // a lookup, a finished or a failed update is no job
        EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::NoJob);
        EXPECT_EQ(json(in), "{\"jobs\":[]}");
    }
}

TEST(JobsTest, DriveUpdateCancelsUntilTheLoader)
{
    Inputs in;
    for (const char *p : {"downloading", "verifying", "backup"})
    {
        in.drive = p;
        EXPECT_EQ(cancelVerdict(in, Kind::Drive), Verdict::Ok) << p;
    }
    for (const char *p : {"entering", "sync", "writing", "finishing", "starting", "readback"})
    {
        in.drive = p;
        EXPECT_EQ(cancelVerdict(in, Kind::Drive), Verdict::NotNow) << p;
    }
    for (const char *p : {"idle", "checking", "done", "failed"})
    {
        in.drive = p;
        EXPECT_EQ(cancelVerdict(in, Kind::Drive), Verdict::NoJob) << p;
    }
    in.drive        = "writing";
    in.drivePercent = 12;
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"drive\",\"state\":\"writing\",\"percent\":12,\"cancel\":false}]}");
}

TEST(JobsTest, UpdateAllOwnsTheDriveSteps)
{
    Inputs in;
    in.all          = "running";
    in.allStep      = "drive";
    in.allStepNo    = 1;
    in.allSteps     = 4;
    in.allPercent   = 10;
    in.drive        = "downloading";  // the same flow's own phase: one job, not two
    in.drivePercent = 10;
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"all\",\"state\":\"running\",\"step\":1,\"steps\":4,\"name\":\"drive\","
                        "\"percent\":10,\"cancel\":true}]}");
    EXPECT_EQ(cancelVerdict(in, Kind::Drive), Verdict::NoJob);
    in.allStep = "link";
    EXPECT_EQ(cancelVerdict(in, Kind::All), Verdict::NotNow);
    in.allStep = "install";
    EXPECT_EQ(cancelVerdict(in, Kind::All), Verdict::NotNow);
    in.all     = "checking";
    in.allStep = "";
    EXPECT_EQ(cancelVerdict(in, Kind::All), Verdict::Ok);
    in.all = "done";
    EXPECT_EQ(cancelVerdict(in, Kind::All), Verdict::NoJob);
}

TEST(JobsTest, CatalogBuild)
{
    Inputs in;
    in.cat      = catapi::Phase::Build;
    in.catFile  = 8;
    in.catFiles = 21;
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"catalog\",\"state\":\"build\",\"percent\":38,\"cancel\":true}]}");
    in.catAssembling = true;
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::NotNow);
    in.catAssembling = false;
    in.cat           = catapi::Phase::Waiting;  // stopped for now, resumes on its own: cancel ends the wait
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::Ok);
    EXPECT_NE(json(in).find("\"state\":\"waiting\",\"cancel\":true"), std::string::npos);  // no percent while waiting
    in.cat = catapi::Phase::Upload;  // a phone upload is not a build
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::NotNow);
    for (catapi::Phase p : {catapi::Phase::Idle, catapi::Phase::Done, catapi::Phase::Failed})
    {
        in.cat = p;
        EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::NoJob);
    }
}

TEST(JobsTest, VerdictCodes)
{
    EXPECT_STREQ(verdictCode(Verdict::Ok), "ok");
    EXPECT_STREQ(verdictCode(Verdict::NotNow), "notnow");
    EXPECT_STREQ(verdictCode(Verdict::NoJob), "nojob");
}

TEST(JobsTest, WorstCaseFits)
{
    Inputs in = light();
    in.dark   = true;
    in.pairs  = 9999;
    in.pair   = 9999;
    in.done = in.count = 999;
    in.link      = updapi::Phase::Downloading;
    in.linkGot   = 1;
    in.linkTotal = 0xFFFFFFFFu;
    in.all         = "running";
    in.allStep     = "install";
    in.allStepNo   = in.allSteps = 4;
    in.allPercent  = 100;
    in.cat         = catapi::Phase::Build;
    in.catFile     = in.catFiles = 21;
    const std::string s = json(in);
    EXPECT_NE(s, "<fail>");
    EXPECT_LT(s.size(), kBodyMax);
    char tiny[20];
    EXPECT_FALSE(toJson(in, tiny, sizeof(tiny)));  // too small: false, never a cut body taken for a whole one
}

TEST(JobsTest, UpdateAllLaterStepsAreNotNowEvenWithADrivePhaseToCancel)
{
    Inputs in;
    in.all   = "running";
    in.drive = "backup";  // the Drive's own phase would allow a stop; Update all decides by its step
    for (const char *step : {"link", "install", "restart"})
    {
        in.allStep = step;
        EXPECT_EQ(cancelVerdict(in, Kind::All), Verdict::NotNow) << step;
        EXPECT_EQ(cancelVerdict(in, Kind::Drive), Verdict::NoJob) << step;
    }
}

TEST(JobsTest, CatalogAssemblyAndTheLastFileAreNotCancellable)
{
    Inputs in;
    in.cat           = catapi::Phase::Build;
    in.catAssembling = true;
    in.catFile       = in.catFiles = 21;
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"catalog\",\"state\":\"build\",\"percent\":100,\"cancel\":false}]}");
    in.catAssembling = false;  // the objects build: read-back, hash and swap after its last file ignore a cancel
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::NotNow);
    in.catFile = 20;
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::Ok);
    in.catFile = in.catFiles = 0;  // no file count yet (a build just started)
    EXPECT_EQ(cancelVerdict(in, Kind::Catalog), Verdict::Ok);
}

TEST(JobsTest, LinkBytesWrittenWithNoTotalAndPercentClamp)
{
    Inputs in;
    in.link      = updapi::Phase::Downloading;
    in.linkGot   = 5;
    in.linkTotal = 0;
    EXPECT_EQ(cancelVerdict(in, Kind::Link), Verdict::NotNow);
    EXPECT_EQ(json(in), "{\"jobs\":[{\"kind\":\"link\",\"state\":\"downloading\",\"cancel\":false}]}");  // no percent
    in.linkTotal = 4;  // got past total: never over 100
    EXPECT_NE(json(in).find("\"percent\":100,"), std::string::npos);
    in = Inputs{};
    in.drive        = "downloading";
    in.drivePercent = 250;
    EXPECT_NE(json(in).find("\"percent\":100,"), std::string::npos);
}

TEST(JobsTest, DriveReleaseCheckIsNotListed)
{
    Inputs in;
    in.drive = "checking";
    EXPECT_EQ(json(in), "{\"jobs\":[]}");
    in.all = "running";  // but a "checking" Drive phase inside Update all is the all job alone
    in.allStep = "drive";
    EXPECT_EQ(json(in).find("\"kind\":\"drive\""), std::string::npos);
}

TEST(JobsTest, SessionFieldsFromTheStatusBody)
{
    Inputs in;
    const char *b = "{\"state\":\"exposing\",\"mode\":\"custom\",\"id\":\"M31_5s_x1_n20_20261210200000\",\"dir\":\"OAFE/NIGHTS/2026-12-10/RAWS/x\","
                    "\"exp\":5,\"count\":20,\"done\":3,\"stacked\":0,\"stack\":\"\",\"fits\":\"\",\"sat\":0.12,\"over\":false,"
                    "\"pair\":2,\"pairs\":9,\"gain\":4,\"darkAdvice\":{\"exp\":30,\"gain\":4}}";
    ASSERT_TRUE(sessionFromStatus(b, in));
    EXPECT_EQ(in.state, SessionState::Exposing);
    EXPECT_EQ(in.count, 20);
    EXPECT_EQ(in.done, 3);
    EXPECT_EQ(in.pair, 2);
    EXPECT_EQ(in.pairs, 9);
    Inputs in2;
    ASSERT_TRUE(sessionFromStatus("{\"state\":\"done\",\"count\":0,\"done\":0,\"error\":\"x\"}", in2));
    EXPECT_EQ(in2.state, SessionState::Done);
    EXPECT_EQ(in2.pairs, 0);  // "pair" absent: 0, and "pairs" is not found inside another key
    EXPECT_FALSE(sessionFromStatus("{\"mode\":\"x\"}", in2));
    EXPECT_FALSE(sessionFromStatus("{\"state\":\"bogus\"}", in2));
}
