#pragma once

#ifdef OAC_SESSIONTEST

// Bench run of imaging sessions (-DOAC_SESSIONTEST only; firmware/iris/CLAUDE.md "Self-test"): formats the card, checks the
// session interlocks and a stop, then runs a fixed list of sessions and leaves them on the card.
namespace iris::sessionrun
{
void begin();  // end of setup()
}  // namespace iris::sessionrun

#endif
