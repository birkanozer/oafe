#pragma once

#ifdef OAFE_SELFTEST

// On-device self-test, compiled only with -DOAFE_SELFTEST (firmware/esp32/CLAUDE.md "Self-test"). Its own task waits a few
// seconds after boot, then drives the running bridge through its real interfaces over loopback (HTTP :80, live view
// :81, LX200 TCP :4030, WebSocket /ws) and the card's VFS, and prints "ST PASS|FAIL <name> <detail>" lines. A health
// task prints heap, PSRAM and every task's stack high-water mark every 5 s, reprints the whole result table every 30 s,
// and once the tests end a summary line every 5 s ("ST DONE" after the 2-minute leak watch).
namespace bridge::selftest
{
void begin();  // end of setup()
}  // namespace bridge::selftest

#endif
