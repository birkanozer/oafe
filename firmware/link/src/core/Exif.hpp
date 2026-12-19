#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Fits.hpp"

// The stack JPEG's EXIF block (APP1), built from the same FitsHeader as its FITS so the two always agree: IFD0 (target
// and pointing in ImageDescription, telescope in Make, optics in Model, Software, DateTime), the Exif IFD (exposure,
// ISO = 100 x gain, focal length, DateTimeOriginal in UTC with OffsetTimeOriginal +00:00, the other FITS cards as
// "KEY=value" text in UserComment) and a GPS IFD only when the header carries a site (the location setting allows it,
// core/Optics opticsSite): latitude and longitude each only when present. Little-endian TIFF, written for this project
// from the Exif 2.32 specification (CIPA DC-008); GPL-3.0-or-later like the rest.
namespace bridge
{
constexpr size_t kExifMax = 1536;  // the fullest block fits (ExifTest.FullestFitsAndTextStaysAscii, EveryKeyInTheComment)

// The whole APP1 segment (FF E1, length, "Exif\0\0", TIFF) in out. Returns its length, 0 when it does not fit `cap` or
// the header has no size. Text outside printable ASCII becomes '?'.
size_t exifApp1(const FitsHeader &h, uint8_t *out, size_t cap);
}  // namespace bridge
