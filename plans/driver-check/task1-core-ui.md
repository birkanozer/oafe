# Task 1: driver check core + Settings > Drivers page (native, TDD)

Repo worktree: `<repo>\.claude\worktrees\driver-check`, branch `feature/driver-check`.
Read `plans/driver-check/design.md` first (bit layout, priorities, decisions). Read `firmware/CLAUDE.md` and the UI
code you touch end to end (`firmware/src/core/ui/*`, tests in `firmware/unit_tests/test_core/ui/`).
Native tests: `bash tools/gate.sh` (runs `pio test -e native` then the robin_e3 build). While iterating you may run
`.venv/Scripts/pio.exe test -e native -d firmware` with `.tools/mingw64/bin` on PATH (see `tools/gate.sh`).
Style: clang-format v12 (`firmware/.clang-format`). This task touches only `core/` and tests, no board code.

## 1. `firmware/src/core/DriverCheck.hpp/.cpp` (new, namespace `core`)

```cpp
enum class DriverHealth : uint8_t { Unknown, NotFitted, Testing, NoUart, Ok, NoSample, Hot, OpenA, OpenB, OpenAB,
                                    Reset, DrvErr, Overtemp, ShortA, ShortB };

// DRV_STATUS samples of one axis during a test move.
struct DriverAccum {
    uint8_t n = 0, olaN = 0, olbN = 0;  // valid open-load samples (stst=0 and stealth=0) and how many had ola / olb
    uint32_t orBits = 0;                 // OR of every sample (short / overtemp bits count from any sample)
    void add(uint32_t drvStatus);
};
DriverHealth decodeDriver(bool uartOk, uint8_t gstat, const DriverAccum &a);
```
Priority exactly as design.md "Result per axis". Open: `olaN*2 >= n && n >= 2` (same for olb); both → OpenAB.
`NoSample` when `n < 2` and nothing of higher priority. Saturate counters at 255.

Sequencer with a port (the Mount implements it in Task 2; tests use a fake):
```cpp
class DriverPort {
  public:
    virtual bool readGstat(uint8_t axis, uint8_t &v) = 0;        // false = no reply / CRC error
    virtual bool readIfcnt(uint8_t axis, uint8_t &v) = 0;
    virtual bool readDrvStatus(uint8_t axis, uint32_t &v) = 0;
    virtual void setTestChopper(uint8_t axis, bool test) = 0;    // true: spreadCycle; false: restore configured mode
    virtual bool startMove(uint8_t axis, int32_t steps) = 0;     // false = refused (axis faulted etc.)
    virtual bool moving(uint8_t axis) = 0;
    virtual int32_t testSteps(uint8_t axis) = 0;                 // 0 = not fitted: skip, report NotFitted
  protected:
    ~DriverPort() = default;
};

class DriverCheck {
  public:
    static constexpr uint8_t kAxes = 5;  // axis ids as the UI: 0 RA, 1 DEC, 2 AZ, 3 Focus (never checked), 4 ALT
    void start(uint32_t nowMs);          // all axes: Unknown -> checked in order RA, DEC, AZ, ALT
    void cancel(DriverPort &p);          // stop: restores the chopper of the axis under test, its result -> Unknown
    void step(DriverPort &p, uint32_t nowMs);  // at most ONE port read/write call per invocation (moving() and
                                               // testSteps() do not count: they are not UART)
    bool running() const;
    uint8_t axis() const;                 // axis under test (valid while running)
    DriverHealth result(uint8_t axis) const;
    uint32_t rawStatus(uint8_t axis) const;  // OR of DRV_STATUS samples of the last check
    uint8_t rawGstat(uint8_t axis) const;
};
```
Per axis, in order: `testSteps` 0 → NotFitted, next axis. Else readGstat (fail → NoUart, next axis, no move) →
readIfcnt (n0) → setTestChopper(true) → readIfcnt (n1; fail or `n1 != uint8_t(n0+1)` → NoUart, restore chopper,
next axis) → startMove(+steps) (refused → result stays Unknown, restore, next) → while `moving()`: one
readDrvStatus per step into the accum (a failed read → NoUart at the end) → when stopped, startMove(-steps), sample
the same way → setTestChopper(false) → decode → next axis. Per-leg timeout 15 s (signed millis difference, like
`UiController::within`): on timeout end the leg as stopped. Result of the axis under test is `Testing` while it runs.
Focus (id 3) is always NotFitted / never touched. `step()` while not running does nothing.

## 2. UI (Settings > Drivers)

- `MountSnapshot`: add `uint8_t drvHealth[5]` (DriverHealth values), `uint32_t drvRaw[5]`, `uint8_t drvGstat[5]`,
  `bool drvChecking`, `uint8_t drvAxis`. Keep the comment style of the struct.
- `UiAction::Kind::DriverCheck` (no args). Existing STOP (`stop()`) already emits `Stop`; Task 2 makes the adapter
  cancel the check on Stop, nothing more here.
- New `Screen::Drivers`; Settings gets a "Drivers" row right after Network (adjust `kNetworkRow`-style constant,
  keep Back last). Text ids EN + TR in `UiText` (ASCII only, test_ui_text checks; TR words without diacritics,
  e.g. "Suruculer", "Acik A", "Kisa B" — keep each within the row width the other rows use).
- Page: header "Drivers"; rows RA, DEC, AZ, ALT (axis ids 0,1,2,4) with right-aligned result word; knob moves the
  selection; footer: while `drvChecking` "Testing DEC" (axis name), else selected axis raw as
  `DS xxxxxxxx G x` (hex), or the hint when that axis is Unknown/NotFitted. Click: if a lock applies show the
  message (reuse `showMessage` and existing TextIds where one fits: moving, tracking, parked, fault), else
  `push(Kind::DriverCheck)`. Click while checking = stop (push Stop). Long press: back to Settings.
- Result words EN: `--` (Unknown), `none` (NotFitted), `test` (Testing), `No UART`, `OK`, `No data` (NoSample),
  `Hot`, `Open A`, `Open B`, `Open A+B`, `Reset`, `Drv err`, `Overtemp`, `Short A`, `Short B`.

## 3. Tests (TDD: failing test first)

- `firmware/unit_tests/test_core/test_driver_check.cpp`: decoder priorities (every enum reachable), debounce
  (1 of 4 samples ola → Ok; 2 of 4 → OpenA; stealth/stst samples ignored for open-load but short bits from them
  count; n<2 → NoSample), sequencer with a fake port: order RA, DEC, AZ, ALT, Focus never touched; one UART call
  per step; IFCNT mismatch → NoUart and chopper restored; GSTAT read fail → NoUart and no move; out-and-back moves
  with +steps then -steps; timeout; cancel restores chopper; NotFitted when testSteps 0.
- UI tests in `test_ui_flows.cpp` (or a new file in `ui/` following `UiHarness.hpp`): Drivers row opens the page,
  rows render result words, click emits DriverCheck, click while checking emits Stop, lock while tracking shows
  message and emits nothing, footer raw hex, long press back.
- Add the new test file to whatever list the native test main uses, if any.

Done: `bash tools/gate.sh` passes (native + robin_e3 build). Commit `feat(ui): driver check page and core`.
