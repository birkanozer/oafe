#pragma once

#include <cstdint>

// Binned FITS from before v0.22.0-beta.1 carry BAYERPAT BGGR; the binned frames are GRBG. After a mount the SD task
// walks every *.fits in /OAFE/DARKS and /OAFE/NIGHTS/<night>/{RAWS,DARKRUNS}/<run>/ (only names the layout scan takes
// as the Link's, core/BayerWalk) and lets core/Fits fitsBayerFix patch the value in place, keeping the file's modified
// time. Each folder is listed once; the SD task does one file per pass and steps aside for anything else. A walk that
// ends with no failure stores the card's id in NVS (`bayerfix`), so the same card is not walked again (a new or
// reformatted card is). Logs "bayerfix: N checked, M rewritten, F failed" at the end. SD task only.
namespace bridge::bayerfix
{
// After the folder check at a mount: walk from the start, unless `cardId` (CID serial << 32 | FAT volume serial;
// 0 = unknown, always walked) is the one stored by a clean walk.
void arm(uint64_t cardId);
void disarm();   // the card went away (the walk's lists are freed)
bool pending();  // a walk is armed and not finished
// Drops the done mark (after a format: a Link with no clock gives the new FAT the same volume serial).
void forget();
// One unit of the walk: one file, or the listing of the next folder (call only while sd::writable() and nothing
// holds the walk off). `answers` is asked before the done mark is stored. False when the walk ended.
bool step(bool (*answers)());
}  // namespace bridge::bayerfix
