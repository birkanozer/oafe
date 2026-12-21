#pragma once

#include <cstddef>
#include <cstdint>

// The temperature log (m30): one sample every kStepS in the loop task (the ESP32 die and the camera's NTC), kept in a
// ring in PSRAM for GET /api/temps and appended to /OAFE/LOGS/TEMP_<yyyymmdd>.csv on the card (hw/TempLog). Pure here:
// the ring, the CSV line and the JSON pieces, so the host tests cover them.
namespace bridge::templog
{
constexpr uint32_t kStepS = 10;       // the sampling step: the ring and the card CSV
constexpr size_t kPerPoint = 6;       // GET /api/temps sends one-minute means: 6 samples a point
constexpr uint32_t kPointS = kStepS * kPerPoint;  // the reply's "step"
constexpr size_t kRingCap = 2160;  // 6 h at 10 s
constexpr int16_t kNone   = INT16_MIN;

struct Sample
{
    uint32_t utc;   // UTC seconds, 0 = no clock
    uint32_t up;    // uptime s
    int16_t chip;   // 0.1 C, kNone = no reading
    int16_t cam;    // 0.1 C, kNone = none (sensor off, not trusted)
};

// C to 0.1 C, half away from zero, clamped to +-3000; NaN or infinite: kNone.
int16_t tenths(float c);

// The newest kRingCap samples; the storage is the caller's (PSRAM on the board). Not thread safe: hw/TempLog locks.
class Ring
{
public:
    Ring(Sample *buf, size_t cap) : buf_(buf), cap_(cap) {}
    void push(const Sample &s);
    size_t size() const { return n_; }
    // The samples oldest first into out[0..size()); returns size().
    size_t copyTo(Sample *out) const;

private:
    Sample *buf_;
    size_t cap_;
    size_t head_ = 0;  // where the next one goes
    size_t n_    = 0;
};

constexpr const char *kCsvHeader = "utc,uptime_s,chip_c,camera_c\n";
// "TEMP_<yyyymmdd>.csv" of the sample's UTC date, "TEMP_NODATE.csv" with no clock; false when `cap` is short.
bool csvName(uint32_t utc, char *out, size_t cap);
// "2026-12-21T08:07:10Z,1234,45.2,23.4\n"; no clock: an empty utc, no camera reading: an empty camera_c. 0 when `cap` is short.
size_t csvLine(const Sample &s, char *out, size_t cap);

// The reply's points: the samples in groups of kPerPoint counted back from the newest (the oldest group may be shorter), each
// group one Sample: the mean of its chip readings and of its camera readings (kNone when it has none), the newest member's
// utc and up. So point i of n is at newest - (n - 1 - i) x kPointS. Writes ceil(n / kPerPoint) points to `out`, oldest first
// (out == s is fine); returns that count.
size_t minuteMeans(const Sample *s, size_t n, Sample *out);

// GET /api/temps in pieces (httpd sends each as a chunk; its points are minuteMeans): the head up to the chip array's "[", the elements of one series
// from index `from` (as many as fit in `cap`, "null" for kNone, a comma before every one but the first; `next` = the
// index after the last one written), and the glue the caller sends as plain text between and after them.
size_t jsonHead(char *out, size_t cap, uint32_t now, uint32_t up);
size_t jsonSeries(const Sample *s, size_t n, size_t from, bool cam, char *out, size_t cap, size_t &next);
constexpr const char *kJsonMid  = "],\"cam\":[";
constexpr const char *kJsonTail = "]}";
}  // namespace bridge::templog
