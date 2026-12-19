#include <gtest/gtest.h>

#include <string>

#include "core/CamApi.hpp"

using bridge::CamFramesize;
using bridge::CamLimits;
using bridge::CamPostVerdict;
using bridge::CamSettings;
using bridge::CamState;
using bridge::CamStatus;
using bridge::StreamRequest;

namespace
{
constexpr uint32_t kAp  = 0x0104A8C0;  // 192.168.4.1
constexpr uint32_t kSta = 0x030A14AC;  // 172.20.10.3

CamStatus ready()
{
    CamStatus s{};
    s.state        = CamState::Ready;
    s.sensor       = "OV5640";
    s.framesize    = bridge::camFramesizeIndex("VGA");
    s.maxFramesize = bridge::camFramesizeIndex("QVGA");  // short sizes list for the test
    s.quality      = 12;
    s.aec          = true;
    s.exposure     = 300;
    s.exposureMax  = 984;
    s.agc          = false;
    s.gain         = 8;
    s.gainMax      = 64;
    s.hmirror      = true;
    s.viewer       = true;
    s.fps          = 15;
    return s;
}

std::string json(const CamStatus &s, size_t cap = 1024)
{
    char out[1024];
    return bridge::camStatusJson(s, 81, out, cap) ? std::string(out) : std::string("<no fit>");
}

CamPostVerdict post(const std::string &body, CamSettings &out, bool isReady = true)
{
    const CamLimits lim{isReady, bridge::camFramesizeIndex("5MP"), 64};
    return bridge::camPostVerdict(body.data(), body.size(), lim, out);
}

StreamRequest stream(const std::string &req)
{
    return bridge::streamRequestVerdict(req.data(), req.size(), kSta, kAp, 81);
}
}  // namespace

TEST(CamApiTest, FramesizeTable)
{
    EXPECT_EQ(bridge::camFramesizeIndex("96X96"), 0);
    EXPECT_EQ(bridge::camFramesizeIndex("VGA"), 10);  // FRAMESIZE_VGA
    EXPECT_EQ(bridge::camFramesizeIndex("UXGA"), 15);
    EXPECT_EQ(bridge::camFramesizeIndex("QXGA"), 19);
    EXPECT_EQ(bridge::camFramesizeIndex("5MP"), 24);  // FRAMESIZE_5MP, the last one
    EXPECT_EQ(bridge::camFramesizeIndex("vga"), -1);
    EXPECT_EQ(bridge::camFramesizeIndex(nullptr), -1);
    EXPECT_EQ(bridge::kCamFramesize[24].width, 2592);
}

TEST(CamApiTest, StatusReady)
{
    EXPECT_EQ(json(ready()),
              R"({"ok":true,"state":"ready","sensor":"OV5640","framesize":"VGA","width":640,"height":480,)"
              R"("maxFramesize":"QVGA","sizes":["96X96","QQVGA","128X128","QCIF","HQVGA","240X240","QVGA"],)"
              R"("quality":12,"aec":true,"exposure":300,"exposureMax":984,"agc":false,"gain":8,"gainMax":64,)"
              R"("vflip":false,"hmirror":true,"streamPort":81,"viewer":true,"fps":15,)"
              R"("ntc":{"on":false,"b":3950,"r25":10000,"rf":10000,"c":null}})");
}

TEST(CamApiTest, StatusNotReady)
{
    CamStatus s{};
    s.state = CamState::Failed;
    s.error = "ESP_ERR_NOT_FOUND";
    EXPECT_EQ(json(s), R"({"ok":false,"state":"failed","error":"ESP_ERR_NOT_FOUND","streamPort":81,)"
                        R"("ntc":{"on":false,"b":3950,"r25":10000,"rf":10000,"c":null}})");
    s.state = CamState::Starting;
    EXPECT_EQ(json(s), R"({"ok":false,"state":"starting","streamPort":81,)" R"("ntc":{"on":false,"b":3950,"r25":10000,"rf":10000,"c":null}})");
}

TEST(CamApiTest, StatusNtc)
{
    CamStatus s = ready();
    s.ntcOn     = true;
    s.ntc       = {3435, 4700, 9870};
    EXPECT_NE(json(s).find(R"("ntc":{"on":true,"b":3435,"r25":4700,"rf":9870,"c":null})"), std::string::npos);  // no reading
    s.ntcHave = true;
    s.ntcC    = -2.449f;
    EXPECT_NE(json(s).find(R"("c":-2.4})"), std::string::npos);
    s.ntcOn = false;  // a stale reading never shows while off
    EXPECT_NE(json(s).find(R"("on":false,"b":3435,"r25":4700,"rf":9870,"c":null})"), std::string::npos);
}

TEST(CamApiTest, StatusFullSizesListFits)
{
    CamStatus s     = ready();
    s.maxFramesize  = bridge::camFramesizeIndex("5MP");
    s.ntcOn         = true;  // the longest "ntc" object
    s.ntcHave       = true;
    s.ntc           = {6000, 200000, 200000};
    s.ntcC          = -123.4f;
    const std::string all = json(s, 896);  // the size Cam.cpp's GET uses
    EXPECT_NE(all, "<no fit>");
    EXPECT_NE(all.find(R"("QSXGA","5MP"])"), std::string::npos);
    EXPECT_EQ(json(s, all.size()), "<no fit>");  // NUL needs one more byte
    EXPECT_EQ(json(s, all.size() + 1), all);
}

TEST(CamApiTest, PostSettings)
{
    CamSettings c{};
    ASSERT_EQ(post(R"({"framesize":"UXGA","quality":10,"aec":false,"exposure":1200,"agc":false,"gain":30,)"
                   R"("vflip":true,"hmirror":false})",
                   c),
              CamPostVerdict::Apply);
    EXPECT_TRUE(c.hasFramesize);
    EXPECT_EQ(c.framesize, 15);
    EXPECT_EQ(c.quality, 10);
    EXPECT_TRUE(c.hasAec);
    EXPECT_FALSE(c.aec);
    EXPECT_EQ(c.exposure, 1200);
    EXPECT_EQ(c.gain, 30);
    EXPECT_TRUE(c.vflip);
    EXPECT_TRUE(c.hasHmirror);
    EXPECT_FALSE(c.hmirror);
    EXPECT_FALSE(c.init);

    ASSERT_EQ(post(R"({"vflip":true})", c), CamPostVerdict::Apply);
    EXPECT_TRUE(c.hasVflip);
    EXPECT_FALSE(c.hasFramesize);
    EXPECT_FALSE(c.hasQuality);
}

TEST(CamApiTest, PostRefusals)
{
    CamSettings c{};
    EXPECT_EQ(post(R"({})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"other":1})", c), CamPostVerdict::BadRequest);  // nothing known
    EXPECT_EQ(post(R"({"framesize":"HUGE"})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"framesize":10})", c), CamPostVerdict::BadRequest);  // names only
    EXPECT_EQ(post(R"({"quality":3})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"quality":64})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"exposure":-1})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"exposure":65536})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"gain":65})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"aec":1})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"vflip":true)", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"init":true,"vflip":true})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"init":false})", c), CamPostVerdict::BadRequest);

    const CamLimits ov2640{true, bridge::camFramesizeIndex("UXGA"), 30};
    const std::string big = R"({"framesize":"QXGA"})";
    EXPECT_EQ(bridge::camPostVerdict(big.data(), big.size(), ov2640, c), CamPostVerdict::BadRequest);  // over the sensor's max
    const std::string gain = R"({"gain":31})";
    EXPECT_EQ(bridge::camPostVerdict(gain.data(), gain.size(), ov2640, c), CamPostVerdict::BadRequest);
}

TEST(CamApiTest, PostNtc)
{
    CamSettings c{};
    ASSERT_EQ(post(R"({"ntc":{"on":true,"b":3435,"r25":4700,"rf":9870}})", c), CamPostVerdict::Apply);
    EXPECT_TRUE(c.hasNtc);
    EXPECT_TRUE(c.ntcOn);
    EXPECT_FLOAT_EQ(c.ntc.b, 3435);
    EXPECT_FLOAT_EQ(c.ntc.r25, 4700);
    EXPECT_FLOAT_EQ(c.ntc.rFixed, 9870);
    EXPECT_FALSE(c.hasVflip);

    ASSERT_EQ(post(R"({"ntc":{"on":true}})", c), CamPostVerdict::Apply);  // a subset: the rest keeps its value
    EXPECT_TRUE(c.ntcOn);
    EXPECT_FLOAT_EQ(c.ntc.b, 3950);
    EXPECT_FLOAT_EQ(c.ntc.rFixed, 10000);

    ASSERT_EQ(post(R"({"vflip":true,"ntc":{"rf":9000},"quality":10})", c), CamPostVerdict::Apply);  // beside others
    EXPECT_TRUE(camTouchesCamera(c));
    EXPECT_TRUE(c.hasNtc && c.hasVflip && c.hasQuality);
    EXPECT_TRUE(c.ntcOn);  // the default (On, kNtcDefaultOn) of a Link that never stored the setting
    EXPECT_TRUE(bridge::kNtcDefaultOn);
    EXPECT_FLOAT_EQ(c.ntc.rFixed, 9000);

    ASSERT_EQ(post(R"({"vflip":true, "ntc" : { "rf" : 9000 } , "quality":10})", c), CamPostVerdict::Apply);  // spaces
    EXPECT_TRUE(c.hasNtc && c.hasVflip && c.hasQuality);
    EXPECT_FLOAT_EQ(c.ntc.rFixed, 9000);

    ASSERT_EQ(post(R"({"ntc":{"on":true}})", c, false), CamPostVerdict::Apply);  // needs no camera
    EXPECT_FALSE(camTouchesCamera(c));  // applied at once: no live-view claim on the finder's guide loop
    EXPECT_EQ(post(R"({"ntc":{"on":true},"vflip":true})", c, false), CamPostVerdict::NoCamera);
}

TEST(CamApiTest, PostNtcRefusals)
{
    CamSettings c{};
    EXPECT_EQ(post(R"({"ntc":{"b":1999}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"b":6001}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"r25":999}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"rf":200001}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"rf":0}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"on":1}})", c), CamPostVerdict::BadRequest);        // a wrong type
    EXPECT_EQ(post(R"({"ntc":{"b":"3950"}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"b":3950.5}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"ntc":{"on":true})", c), CamPostVerdict::BadRequest);     // unterminated
    EXPECT_EQ(post(R"({"ntc":{}})", c), CamPostVerdict::BadRequest);             // nothing to set
    EXPECT_EQ(post(R"({"ntc":3})", c), CamPostVerdict::BadRequest);              // not an object
    EXPECT_EQ(post(R"({"ntc":{"on":true},"ntc":{"on":false}})", c), CamPostVerdict::BadRequest);  // twice
    EXPECT_EQ(post(R"({"init":true,"ntc":{"on":true}})", c), CamPostVerdict::BadRequest);
    EXPECT_EQ(post(R"({"vflip":true,"ntc":{"b":9999}})", c), CamPostVerdict::BadRequest);  // one bad value refuses all
}

TEST(CamApiTest, PostWithoutCamera)
{
    CamSettings c{};
    EXPECT_EQ(post(R"({"vflip":true})", c, false), CamPostVerdict::NoCamera);
    EXPECT_EQ(post(R"({"vflip":2})", c, false), CamPostVerdict::BadRequest);  // a bad body stays 400
    ASSERT_EQ(post(R"({"init":true})", c, false), CamPostVerdict::Apply);
    EXPECT_TRUE(c.init);
    ASSERT_EQ(post(R"({"init":true})", c, true), CamPostVerdict::Apply);  // taken when ready too (no-op)
}

TEST(CamApiTest, Merge)
{
    CamSettings a{};
    a.hasQuality = true;
    a.quality    = 10;
    a.hasVflip   = true;
    a.vflip      = true;
    CamSettings b{};
    b.hasQuality = true;
    b.quality    = 20;
    b.hasGain    = true;
    b.gain       = 5;
    bridge::camMerge(a, b);
    EXPECT_EQ(a.quality, 20);
    EXPECT_TRUE(a.hasVflip);
    EXPECT_TRUE(a.vflip);
    EXPECT_TRUE(a.hasGain);
    EXPECT_EQ(a.gain, 5);
    EXPECT_FALSE(a.init);
    CamSettings i{};
    i.init = true;
    bridge::camMerge(a, i);
    EXPECT_TRUE(a.init);
}

TEST(CamApiTest, StreamRequest)
{
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nHost: oafe.local:81\r\n\r\n"), StreamRequest::Ok);
    EXPECT_EQ(stream("GET /stream?t=123 HTTP/1.1\r\nhost:192.168.4.1:81 \r\nAccept: */*\r\n\r\n"), StreamRequest::Ok);
    EXPECT_EQ(stream("GET /stream HTTP/1.0\r\n\r\n"), StreamRequest::Ok);  // no Host: allowed, as on :80
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nHost: oafe.local:81\r\n"), StreamRequest::Incomplete);
    EXPECT_EQ(stream("GET /str"), StreamRequest::Incomplete);
    EXPECT_EQ(stream(""), StreamRequest::Incomplete);
    EXPECT_EQ(stream("POST /stream HTTP/1.1\r\n\r\n"), StreamRequest::BadRequest);
    EXPECT_EQ(stream("GET / HTTP/1.1\r\nHost: oafe.local:81\r\n\r\n"), StreamRequest::NotFound);
    EXPECT_EQ(stream("GET /streamx HTTP/1.1\r\n\r\n"), StreamRequest::NotFound);
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nHost: evil.com:81\r\n\r\n"), StreamRequest::Forbidden);
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nHost: oafe.local\r\n\r\n"), StreamRequest::Forbidden);  // port 80
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nX-Host: a\r\nHost: " + std::string(120, 'a') + "\r\n\r\n"),
              StreamRequest::Forbidden);
    EXPECT_EQ(stream("GET /stream HTTP/1.1\r\nX-Host: evil.com\r\nHost: oafe.local:81\r\n\r\n"), StreamRequest::Ok);
}
