#pragma once

#include <cstddef>

// The pure parts of hw/BayerFix's BAYERPAT walk (old binned FITS, core/Fits fitsBayerFix): which names it walks and
// what one file counts as.
namespace bridge::bayerwalk
{
enum class Level : unsigned char
{
    Night,  // an entry of /OAFE/NIGHTS
    Run,    // an entry of a night's RAWS or DARKRUNS
    File,   // an entry of /OAFE/DARKS or of a run folder
};
// Only names the layout scan (core/SdCheck) takes as the Link's: a night folder (core/Nights nightOk), a run folder
// (parseLeaf), a *.fits file (any case). Anything else on a "Use anyway" card is never opened.
bool walkName(Level lv, const char *name, bool dir);

enum class Outcome : unsigned char
{
    NotOurs,    // shorter than one FITS block, or gone since the folder was listed: skipped
    Kept,       // read, nothing to change
    Rewritten,  // the 4 bytes written back and the file closed
    Failed,     // could not be opened, read, written or closed
};
// One file: size of the opened file (-1 = it could not be opened; gone = that failed with ENOENT), got = bytes of the first block read,
// at = fitsBayerFix's offset (-1 = nothing to change), wrote = the 4 bytes written, closed = fclose succeeded.
Outcome outcome(long size, bool gone, size_t got, long at, bool wrote, bool closed);

struct Counts
{
    unsigned checked = 0;  // Kept + Rewritten
    unsigned rewritten = 0;
    unsigned failed = 0;
    void add(Outcome o);
};
}  // namespace bridge::bayerwalk
