#pragma once

#include <cstddef>
#include <cstdint>

// The OAFE controller image header (docs/loader-protocol.md "Image header"). Shared by the loader (boot check, commit),
// the Robin app (emits it), the bridge (checks a downloaded image) and tools/robin_image.py (fills length and CRC after
// the link). Pure C++17, no allocation, no Arduino: it also builds into the bare-metal loader.
//
// The header sits kHeaderOffset bytes into the app image, after the vector table (0x130 bytes on the F103, 0x188 on the
// F407: one fixed offset covers both). All fields little-endian:
//   +0  magic "OAFH"   +4 header version (u16)   +6 board id (u16, the firmware's BOARD, e.g. 3001)
//   +8  flags (bit 0 OFFICIAL: built by tools/build_release.sh)   +12 version, 16 bytes ASCII, NUL-padded ("0.16.0")
//   +28 image length in bytes (the whole .bin, a multiple of 4)   +32 CRC-32 (zlib) over the image, see ImageCrc
//   +36 commit marker, two halfwords the F1 flash can each program once from erased (0xFFFF -> 0x0000):
//       0xFFFFFFFF as built (an app written by ST-Link: the loader checks its CRC once and commits it),
//       kPending (low halfword 0) from the loader's START (written over the bridge UART: committed only with a valid
//       release signature), kCommitted (both 0)
//   +40 variant (u16): 0 = the standard image of the board; another value names a language-pack variant (e.g. a
//       Cyrillic LCD font and texts) of the same board, same settings and update channels, so an updater offers the
//       variant matching the installed one. Images from before the field have 0 here.
//   +42..63 reserved (0)
namespace oafe
{
constexpr uint32_t kHeaderOffset  = 0x200;
constexpr size_t kHeaderSize      = 64;
constexpr uint32_t kHeaderMagic   = 0x4846414Fu;  // "OAFH" in memory order
constexpr uint16_t kHeaderVersion = 1;
constexpr uint32_t kFlagOfficial  = 1u;
constexpr uint32_t kCommitted     = 0x00000000u;
constexpr uint32_t kPending       = 0xFFFF0000u;
constexpr uint32_t kErasedWord    = 0xFFFFFFFFu;
constexpr size_t kVersionLen      = 16;

constexpr uint32_t kOffMagic   = 0;
constexpr uint32_t kOffHdrVer  = 4;
constexpr uint32_t kOffBoard   = 6;
constexpr uint32_t kOffFlags   = 8;
constexpr uint32_t kOffVersion = 12;
constexpr uint32_t kOffLength  = 28;
constexpr uint32_t kOffCrc     = 32;
constexpr uint32_t kOffCommit  = 36;
constexpr uint32_t kOffVariant = 40;
constexpr uint16_t kVariantStandard = 0;
// From the image start.
constexpr uint32_t kCrcAt    = kHeaderOffset + kOffCrc;
constexpr uint32_t kCommitAt = kHeaderOffset + kOffCommit;
constexpr uint32_t kMinImage = kHeaderOffset + kHeaderSize;

struct Header
{
    uint32_t magic;
    uint16_t headerVersion;
    uint16_t boardId;
    uint32_t flags;
    char version[kVersionLen + 1];  // NUL-terminated copy
    uint32_t length;
    uint32_t crc;
    uint32_t commit;
    uint16_t variant;  // 0 standard; see +40 above
};

uint16_t rd16(const uint8_t *p);
uint32_t rd32(const uint8_t *p);
void wr16(uint8_t *p, uint16_t v);
void wr32(uint8_t *p, uint32_t v);

// False when the magic or the header version is wrong, or the version text is not printable ASCII NUL-padded.
bool parseHeader(const uint8_t p[kHeaderSize], Header &h);
// The 64 header bytes (reserved zero). version is cut to 16 characters.
void buildHeader(const Header &h, uint8_t out[kHeaderSize]);

// zlib CRC-32 (reflected, polynomial 0xEDB88320, init and final XOR 0xFFFFFFFF; "123456789" -> 0xCBF43926).
uint32_t crc32(const uint8_t *p, size_t n, uint32_t prev = 0);

// The image CRC: zlib CRC-32 over the image's `length` bytes with the header's CRC and commit fields counted as 0xFF
// bytes, so neither the CRC itself nor the loader's commit marker changes it. Feed the image in order (any piece sizes).
class ImageCrc
{
  public:
    void add(const uint8_t *p, size_t n);
    uint32_t value() const { return ~c_; }
    uint32_t offset() const { return off_; }

  private:
    uint32_t c_   = 0xFFFFFFFFu;
    uint32_t off_ = 0;
};

// Where an image must run (the loader's HELLO says it): the board and the app area.
struct Target
{
    uint16_t boardId;
    uint32_t appBase;  // absolute address of the image's first byte
    uint32_t appMax;   // bytes available from appBase
};

enum class Check : uint8_t
{
    Ok,
    NoHeader,       // shorter than a header, or no magic / unknown header version at kHeaderOffset
    WrongBoard,     // built for another board
    TooBig,         // longer than the app area
    BadLength,      // header length differs from the file, is not a multiple of 4 or shorter than a header
    BadVectors,     // initial stack not in RAM or reset vector not inside the image at appBase (e.g. a loader+app image)
    BadCrc,         // the image CRC does not match the header
};
const char *checkName(Check c);

// The header's own fields against a target (no CRC, no vectors).
Check checkHeader(const Header &h, const Target &t);
// The end of the board's SRAM (the highest initial SP): 0x2000C000 for the Robin E3 (3001, F103RC 48 KB), else
// 0x20020000 (128 KB, the largest of the OAFE boards). Same numbers: tools/robin_image.py RAM_END.
uint32_t ramEnd(uint16_t boardId);
// The first 8 image bytes: initial SP in the board's SRAM (above 0x20000000, at most ramEnd(board)), reset vector a
// Thumb address inside [appBase + kMinImage, appBase + length).
bool vectorsOk(const uint8_t first8[8], uint32_t appBase, uint32_t length, uint16_t boardId);
// A whole image file in memory: header, length == n, vectors, CRC. `h` is filled whenever a header parsed.
Check checkImage(const uint8_t *img, size_t n, const Target &t, Header &h);
}  // namespace oafe
