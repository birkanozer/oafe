#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

// The LCD's languages: one table per language in core/ui/lang/<code>.hpp. A build links one or two of them
// (OAC_LCD_LANG1 / OAC_LCD_LANG2 in the board config, handed over by the adapter with setLcdLanguages) plus English,
// which the :XCL rows always carry.
enum class Lang : uint8_t
{
    EN,
    TR,
    FR,
    DE,
    ES
};

enum class TextId : uint8_t
{
    // Short labels
    LabelRa,
    LabelDec,
    LabelAlt,
    LabelAz,
    // Menu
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
    // Settings
    LangName,
    MinAlt,
    // Editor sub-labels
    SubHours,
    SubMinutes,
    SubSeconds,
    SubSign,
    SubDegrees,
    SubDay,
    SubMonth,
    SubYear,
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
    Back,
    FootMenu,
    FootStop,
    FootOk,
    FootSetTime,
    FootNextBack,
    AlertDateTime,
    AlertDate,
    AlertTime,
    AlertRebooted,
    AlertBelowMinAlt,
    AlertNotSaved,  // a settings change waits for the flash write (boards without an I2C EEPROM)
    MsgDateTimeFirst,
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
    FootAxes,  // Adjust, Axes state
    FootStep,  // Adjust, Step state
    FootMove,  // Adjust, Move state
    MsgStopFirst,
    MsgPastLimit,  // a step refused by the AZ or ALT software limit
    AxisRow,  // format: %s = the axis name
    Options,  // the Adjust strip's options cell (header)
    // Settings > Network
    NetworkRow,
    HdrNetwork,
    ModeRow,
    NetHotspot,
    NetOwnWifi,
    NetConnecting,
    NetNoIris,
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
    LoadCheckRow,  // Settings > Drivers: the load check (m20)
    HdrLoadCheck,
    LoadSaveRow,
    Experimental,
    LoadNormal,  // the verdict words, in LoadVerdict order
    LoadHigh,
    LoadLow,
    LoadStall,
    LoadNoBase,
    LoadProfile,
    LoadOtherSupply,
    LoadBalanced,  // the balance words, in LoadBalance order
    LoadHeavyPlus,
    LoadHeavyMinus,
    LoadAdvice,  // under a high, low or near stall verdict
    LoadWhyStop,  // why a run was cancelled
    LoadWhyMotion,
    LoadWhyTime,
    LoadWhyLimit,
    LoadWhyFault,
    LoadRefused,
    LoadSaveAsk,
    LoadSaved,
    LoadNothing,
    LoadNewRun,
    // Setup
    PolarAlt,  // read-only row: |latitude|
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
    MotBacklash,  // Settings > Motors: gear backlash, slew microsteps
    LtrNorth,     // the hemisphere letters of a typed latitude / longitude (TR K/G/D/B)
    LtrSouth,
    LtrEast,
    LtrWest,
    // Settings > Motors: the RA / DEC software limit rows (the user's setup, stored on the board)
    LimLeft,
    LimRight,
    LimTrack,
    LimPhys,
    LimUp,
    LimDown,
    LimAxis,  // the AZ and ALT limit rows, degrees each way from home
    LoadPlus,  // the RA and DEC load check baseline, one row per direction
    LoadMinus,
    // Settings > System: the start-up and knob rows, then the firmware's build (also the boot splash)
    SystemRow,
    HdrSystem,
    TrackBootRow,
    KnobInvRow,
    Official,     // an official release build (tools/build_release.sh, OAC_RELEASE)
    CustomBuild,  // anything else: official updates over WiFi are refused, update with the installer
    // The setup locks (v0.20): after MsgDateTimeFirst, the other two things GoTo, tracking and syncing wait for
    MsgSiteFirst,
    MsgHomeFirst,
    // v0.20: the main menu's Set home row (Go home once home is set) and its Status row, the setup bars and row tags
    SetHome,
    StatusRow,
    AlertSite,
    AlertHome,
    TagSite,
    TagHome,
    ConnectingIris,  // v0.20 B3: the boot step after the splash
    FootSkip,
    // Settings > Network: Iris's saved networks (the second click bar, its list), Settings > System: the update channel
    NetSaved,
    NetNoneSaved,
    NetJoinAsked,
    UpdatesRow,
    UpdStable,
    UpdBeta,
    NetIrisOld,  // Iris answers but sends no saved networks or channel (older than this Motus)
    Count
};

// One language's texts, indexed by TextId. A language file lists {id, text} pairs so every line names its id;
// makeLang() keeps only the texts and textOrderOk() proves at compile time that the pairs are complete and in order.
struct LangText
{
    TextId id;
    const char *s;
};

struct LangTable
{
    Lang lang;
    const char *text[static_cast<size_t>(TextId::Count)];
};

template <size_t N>
constexpr bool textOrderOk(const LangText (&t)[N])
{
    if (N != static_cast<size_t>(TextId::Count))
        return false;
    for (size_t i = 0; i < N; ++i)
        if (t[i].id != static_cast<TextId>(i) || t[i].s == nullptr || t[i].s[0] == '\0')
            return false;
    return true;
}

template <size_t N>
constexpr LangTable makeLang(Lang lang, const LangText (&t)[N])
{
    static_assert(N == static_cast<size_t>(TextId::Count), "a language needs one text per TextId");
    LangTable r{lang, {}};
    for (size_t i = 0; i < N; ++i)
        r.text[i] = t[i].s;
    return r;
}

// The LCD's languages, in the order of the Language setting's values (0 = first). second == nullptr (or the same table
// as first): one language, the Language row is hidden on the LCD. first == nullptr keeps English. Also sets the
// Language row's range. Until called: English only.
void setLcdLanguages(const LangTable *first, const LangTable *second);
// Up to kMaxLcdLangs tables in the Language row's order (official images: en, tr, fr, de, es; slots 0 and 1 keep their
// meaning from the two-language builds, so a stored Language value survives an update). nullptr entries and repeats
// are skipped; none at all keeps English.
constexpr uint8_t kMaxLcdLangs = 5;
void setLcdLanguages(const LangTable *const *tables, uint8_t n);
uint8_t lcdLangCount();  // 1..kMaxLcdLangs
Lang lcdLang(uint8_t slot);  // the language of a Language value; an unknown slot is the first language

// The text in lang when lang is one of the LCD's languages or English, else English. "" for an out-of-range id.
const char *uiText(TextId id, Lang lang);

}  // namespace core
