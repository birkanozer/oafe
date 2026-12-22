#pragma once

#ifdef OAC_SELFTEST

// On-device self-test, compiled only with -DOAC_SELFTEST (firmware/iris/CLAUDE.md "Self-test"). Its own task waits a few
// seconds after boot, then drives the running Iris through its real interfaces over loopback (HTTPS :443 with the live
// view, the port 80 redirect, LX200 TCP :4030, WebSocket /ws) and the card's VFS, and prints "ST PASS|FAIL <name> <detail>" lines. A health
// task prints heap, PSRAM and every task's stack high-water mark every 5 s, reprints the whole result table every 30 s,
// and once the tests end a summary line every 5 s ("ST DONE" after the 2-minute leak watch).
namespace iris::selftest
{
void begin();  // end of setup()
}  // namespace iris::selftest

#endif
