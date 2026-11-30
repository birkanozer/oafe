#pragma once

#ifdef OAE_SESSIONTEST

// Bench run of imaging sessions (-DOAE_SESSIONTEST only; bridge/CLAUDE.md "Self-test"): formats the card, checks the
// session interlocks and a stop, then runs a fixed list of sessions and leaves them on the card.
namespace bridge::sessionrun
{
void begin();  // end of setup()
}  // namespace bridge::sessionrun

#endif
