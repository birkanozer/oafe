#pragma once

#ifdef OAFE_SESSIONTEST

// Bench run of imaging sessions (-DOAFE_SESSIONTEST only; firmware/esp32/CLAUDE.md "Self-test"): formats the card, checks the
// session interlocks and a stop, then runs a fixed list of sessions and leaves them on the card.
namespace bridge::sessionrun
{
void begin();  // end of setup()
}  // namespace bridge::sessionrun

#endif
