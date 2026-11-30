#pragma once

#include <cstdint>

namespace core {

enum class Lang : uint8_t
{
    EN,
    TR
};

enum class TextId : uint8_t
{
    // Status states
    StateIdle,
    StateTracking,
    StateSlewing,
    StateParked,
    // Short labels
    LabelRa,
    LabelDec,
    LabelAlt,
    LabelAz,
    LabelLst,
    LabelDate,
    LabelLat,
    LabelLon,
    LabelSunDist,
    LabelMinAlt,
    // Menu
    Menu,
    Stop,
    StopTracking,
    TrackHere,
    Setup,
    Settings,
    Point,
    Adjust,
    // Home / Park
    GoHome,
    SetHomeAxis,  // format: %s = the axis name
    SetHomeAll,
    // Setup
    Date,
    Time,
    UtcOffset,
    Latitude,
    Longitude,
    SetBeforeSync,
    // Settings
    Language,
    LangName,
    Theme,
    ThemeNight,
    ThemeDay,
    Brightness,
    MinAlt,
    // Jog
    Speed,
    TurnLeftWest,
    TurnRightEast,
    Moving,
    // GoTo / Sync
    Goto,
    Sync,
    Confirm,
    Refused,
    BelowHorizon,
    NearSun,
    TracksOnArrival,
    // Warning
    SetDateTime,
    SetDateTimeWhere,
    // Editor sub-labels
    SubHours,
    SubMinutes,
    SubSeconds,
    SubSign,
    SubDegrees,
    SubDay,
    SubMonth,
    SubYear,
    // Hints
    HintTurnMove,
    HintTurnChange,
    HintClickSelect,
    HintClickMenu,
    HintClickNext,
    HintClickSpeed,
    HintClickGo,
    HintHoldBack,
    HintHoldCancel,
    HintClickOrHoldBack,
    // LCD v2 (status, menu, alerts, fault, saver)
    HdrIdle,
    HdrTracking,
    HdrGoto,
    HdrJogging,
    HdrParking,
    HdrHoming,
    HdrParked,
    HdrFault,
    HdrStopped,
    HdrArrived,
    HdrSynced,
    HdrHomeSet,
    HdrWarning,
    HdrMenu,
    HdrSetupDate,
    ShortAlt,
    SyncOnTarget,
    Back,
    FootMenu,
    FootStop,
    FootOk,
    FootSetTime,
    FootHoldBack,
    FootNextBack,
    AlertDateTime,
    AlertDate,
    AlertTime,
    AlertRebooted,
    AlertBelowMinAlt,
    MsgDateTimeFirst,
    MsgNoTarget,
    TagTime,
    FaultRa,
    FaultDec,
    FaultDriver,
    FaultAlt,  // Adjust: the ALT driver failed its UART test
    FaultMount,
    MotorsStopped,
    DateTimeLost,
    TurnToWake,
    // L3/L4 (flows, jog, home/park, settings)
    HdrSync,
    HdrConfirm,
    HdrPoint,
    ChoiceGo,
    HdrRefused,
    HdrPointRa,
    HdrPointDec,
    HdrSetup,
    HdrSetupTime,
    HdrSetupUtc,
    HdrSetupLat,
    HdrSetupLon,
    HdrHome,
    HdrSettings,
    HdrMinAlt,
    ClickGo,
    ClickSync,
    ClickYes,
    FootCancel,
    FootEdit,
    FootCheck,
    FootSave,
    RefBelow,
    RefSun,
    RefInvalid,
    BigJump,
    ClearsSync,
    ShortSun,
    ShortMove,
    Away,
    ParkPos,
    HomePos,
    SubNorthSouth,
    SubEastWest,
    LangRow,
    BeepRow,
    SupplyRow,
    On,
    Off,
    // Adjust
    HdrAdjust,
    AxisFocus,
    PosRow,
    StepRow,
    FootAdjust,
    MsgStopFirst,
    AxisRow,  // format: %s = the axis name
    Options,  // the Adjust page's Options stop
    FootOptions,
    // Settings > Network
    NetworkRow,
    HdrNetwork,
    ModeRow,
    NetHotspot,
    NetOwnWifi,
    NetConnecting,
    NetNoBridge,
    NetClients,
    Auto,
    SupplyAuto,  // Supply row value, short (TR "Oto")
    // Settings > Drivers
    DriversRow,
    HdrDrivers,
    DrvUnknown,  // the result words, in DriverHealth order
    DrvNotFitted,
    DrvTest,
    DrvNoUart,
    DrvOk,
    DrvNoSample,
    DrvHot,
    DrvOpenA,
    DrvOpenB,
    DrvOpenAB,
    DrvReset,
    DrvDrvErr,
    DrvOvertemp,
    DrvShortA,
    DrvShortB,
    // Setup
    PolarAlt,  // read-only row: |latitude|
    // Settings > Level (MPU-6050 auto-level and RA home)
    LvlAltOfs,  // the three level rows of the settings table
    LvlRaZero,
    LvlTol,
    LevelRow,
    HdrLevel,
    LvlSequence,
    LvlLevelAlt,
    LvlHomeRa,
    LvlCalibrate,
    HdrLvlKnown,  // editor: the polar-axis elevation measured another way
    SubHundredths,
    LvlHomingRa,  // header while a run goes: Home RA, Level ALT
    LvlLevelling,
    LvlNone,  // the outcome words, in LevelResult order
    LvlRunning,
    LvlDone,
    LvlStopped,
    LvlNoSensor,
    LvlTimeout,
    LvlNoProgress,
    LvlBusy,
    LvlNotHome,
    LvlRange,
    LvlNotCal,
    // Settings > Motors (the Motors rows of the settings table, one page per motor)
    MotorsRow,
    HdrMotors,
    MotSteps,
    MotCurrent,
    MotHold,
    MotChop,
    MotStealth,  // MotChop's choices
    MotSpread,
    MotInvert,
    MotSpeed,
    MotAccel,
    // Settings > Level: the optional DEC sensor (second MPU-6050 at 0x69)
    LvlHomeDec,
    LvlCalDec,
    LvlDecZero,
    LvlHomingDec,
    LvlNoDec,
    MotBacklash,  // Settings > Motors: gear backlash, slew microsteps
    Count
};

// Returns "" for an out-of-range id.
const char *uiText(TextId id, Lang lang);

}  // namespace core
