#pragma once

#include <cstddef>
#include <cstdint>

// The temperature log (m30): one sample every kStepS in the loop task (the ESP32 die and the camera's NTC), kept in a
// ring in PSRAM for GET /api/temps and appended to /OAFE/LOGS/TEMP_<yyyymmdd>.csv on the card (hw/TempLog). Pure here:
// the ring, the CSV line and row, the one-minute slots and the JSON pieces, so the host tests cover them.
namespace bridge::templog
{
constexpr uint32_t kStepS = 10;       // the sampling step: the ring and the card CSV
constexpr uint32_t kSlotS = 60;       // GET /api/temps sends one-minute means
constexpr size_t kSlots   = 360;      // 6 h of slots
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
    // The oldest sample's utc (0 when empty or unclocked).
    uint32_t oldestUtc() const { return n_ ? buf_[(head_ + cap_ - n_) % cap_].utc : 0; }
    // The clock became valid: every sample without one gets utcNow - (upNow - up).
    void stampClock(uint32_t utcNow, uint32_t upNow);
    // k older samples (oldest first) go before the oldest one, as many as the free room takes (the oldest of them drop).
    void prepend(const Sample *older, size_t k);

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

// One-minute slot of GET /api/temps: the means of the clocked samples in it (kNone = none), with the sums they come from.
struct Slot
{
    int16_t chip, cam;
    int32_t sum[2];
    uint16_t cnt[2];
};
// The kSlots slots of the 6 h ending at `now` (a multiple of kSlotS; slot i covers [now - (kSlots - i) x kSlotS, +kSlotS)),
// from the samples with a clock (utc 0 and samples outside the window are left out). Means round half away from zero.
void slotMeans(const Sample *s, size_t n, uint32_t now, Slot *out);

// One card row "2026-12-21T08:07:10Z,1234,45.2,23.4" (a '\n' or '\r' after it is fine; chip or camera may be empty) -> Sample;
// false for the header, a row without a clock, a torn or any other line that does not parse.
bool parseCsvRow(const char *line, size_t len, Sample &out);
// The rows of a file's tail (`n` bytes in `buf`; skipFirst: the tail starts mid-file, so its first line is partial) with
// from <= utc < before, appended to out[nOut..cap); returns the new nOut.
size_t csvRows(const char *buf, size_t n, bool skipFirst, uint32_t from, uint32_t before, Sample *out, size_t nOut, size_t cap);

// GET /api/temps in pieces (httpd sends each as a chunk): the head up to the chip array's "[" (now 0: no clock, empty arrays),
// the elements of one series from index `from` (as many as fit in `cap`, "null" for kNone, a comma before every one but the
// first; `next` = the index after the last one written), and the glue the caller sends as plain text between and after them.
size_t jsonHead(char *out, size_t cap, uint32_t now);
size_t jsonSeries(const Slot *s, size_t n, size_t from, bool cam, char *out, size_t cap, size_t &next);
constexpr const char *kJsonMid  = "],\"cam\":[";
constexpr const char *kJsonTail = "]}";
}  // namespace bridge::templog
