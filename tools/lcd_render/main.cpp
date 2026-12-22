// LCD screen renderer for the wiki: runs the real core::UiController (firmware/motus/src/core/ui) on the host with U8g2's
// own full-frame ST7920 buffer in memory, drives it with knob inputs like the unit tests' UiHarness, and writes each
// screen as a 128x64 PBM (png.py scales it to the wiki PNGs). Also prints the settings table for the Field Reference.
//
//   lcd_render <outdir>        one <name>.pbm per scene
//   lcd_render --settings-md   the settings table as Markdown rows (docs/wiki/Field-Reference.md)
//   lcd_render --xcl           the :XCL settings rows and :XCA step lists the phone page reads, "XCL<id> <body>" (mocks)
//
// Build and run: tools/lcd_render/render.sh. Not part of any firmware image.

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

extern "C" {
#include "u8g2.h"
}

#include "core/DriverCheck.hpp"
#include "core/ui/UiController.hpp"
#include "core/ui/UiProtocol.hpp"
#include "core/ui/UiSettings.hpp"
#include "core/ui/UiText.hpp"

#if __has_include("core/ui/lang/en.hpp")  // LCD languages chosen at build (feature/robin-size): render the default en + tr
    #include "core/ui/lang/en.hpp"
    #include "core/ui/lang/tr.hpp"
    #define LCD_RENDER_LANGS 1
#endif

using namespace core;

namespace {

// core::Canvas on U8g2's C API: the same calls as firmware/motus/src/adapters/U8g2Canvas.cpp.
struct MemCanvas : Canvas
{
    u8g2_t u;
    MemCanvas()
    {
        u8g2_Setup_st7920_s_128x64_f(&u, U8G2_R0, u8x8_dummy_cb, u8x8_dummy_cb);
        u8g2_SetFontMode(&u, 1);
        u8g2_ClearBuffer(&u);
    }
    void clear() override { u8g2_ClearBuffer(&u); }
    void text(Font f, int16_t x, int16_t y, const char *s, bool inverted) override
    {
        static const uint8_t *const kFonts[] = {u8g2_font_5x7_tf, u8g2_font_6x10_tf, u8g2_font_7x13B_tf, u8g2_font_10x20_tf};
        u8g2_SetFont(&u, kFonts[static_cast<uint8_t>(f)]);
        u8g2_SetFontPosTop(&u);
        if (inverted)
        {
            u8g2_DrawBox(&u, x, y, u8g2_GetUTF8Width(&u, s), fontHeight(f));
            u8g2_SetDrawColor(&u, 2);
        }
        u8g2_DrawUTF8(&u, x, y, s);
        u8g2_SetDrawColor(&u, 1);
    }
    void box(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override { u8g2_DrawBox(&u, x0, y0, x1 - x0 + 1, y1 - y0 + 1); }
    void frame(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override { u8g2_DrawFrame(&u, x0, y0, x1 - x0 + 1, y1 - y0 + 1); }
    void dots(int16_t x0, int16_t x1, int16_t y) override
    {
        for (int16_t x = x0; x <= x1; x += 2)
            u8g2_DrawPixel(&u, x, y);
    }
    // ST7920 full buffer: horizontal layout, 16 bytes per pixel row, MSB = leftmost pixel.
    bool pixel(int x, int y) const { return (u.tile_buf_ptr[y * 16 + x / 8] >> (7 - x % 8)) & 1; }
    void writePbm(const std::string &path) const
    {
        FILE *f = fopen(path.c_str(), "wb");
        if (!f)
        {
            fprintf(stderr, "cannot write %s\n", path.c_str());
            return;
        }
        fprintf(f, "P1\n128 64\n");
        for (int y = 0; y < 64; ++y)
        {
            for (int x = 0; x < 128; ++x)
                fputc(pixel(x, y) ? '1' : '0', f);
            fputc('\n', f);
        }
        fclose(f);
    }
};

// A mount as the snapshot reports it: tracking, clock and site set (Istanbul), RA/DEC/AZ/ALT/Focus fitted, Iris
// on its own access point with one phone, supply sense on a 15 V power bank.
MountSnapshot base()
{
    MountSnapshot m{};
    m.raSeconds = 5 * 3600 + 35 * 60 + 17;  // M42
    m.decArcSec = -(5 * 3600 + 23 * 60 + 28);
    m.targetRaSeconds = m.raSeconds;
    m.targetDecArcSec = m.decArcSec;
    m.hasTarget = true;
    m.lstSeconds = 4 * 3600 + 58 * 60 + 2;
    m.localSeconds = 23 * 3600 + 41 * 60 + 7;
    m.year = 2026;
    m.month = 12;
    m.day = 1;
    m.utcOffsetHours = 3;
    m.latArcSec = 41 * 3600 + 60;
    m.lonArcSec = 28 * 3600 + 58 * 60;
    m.state = MountState::Tracking;
    m.dateSet = m.timeSet = true;
    m.homeSet = 0x1F;  // every axis homed and the site set since boot: setup ready (v0.20 locks)
    m.siteSet = true;
    m.supplyVoltage = 15;
    m.supplySense = true;
    m.supplyMv = 15080;
    m.supplyAuto = 15;
    m.hasAz = m.hasFocus = m.hasAlt = true;
    const int32_t pos[5] = {1234, -560, 0, 2500, 0};
    const float spd[5] = {881.2f, 2000.0f, 20297.0f, 0.0f, 148800.0f};
    for (int i = 0; i < 5; ++i)
    {
        m.axisPos[i] = pos[i];
        m.stepsPerDeg[i] = spd[i];
        m.drvHealth[i] = static_cast<uint8_t>(DriverHealth::Unknown);
    }
    m.net.seen = true;
    m.net.mode = 2;
    m.net.clients = 1;
    m.net.ip[0] = 192, m.net.ip[1] = 168, m.net.ip[2] = 4, m.net.ip[3] = 1;
    strcpy(m.net.ssid, "OAC-Iris");
    m.net.channel = 0;  // Iris reports its channel (Stable) and two saved networks (:XNC, :XNS)
    m.net.tag = 42;
    m.net.nets = 2;
    strcpy(m.net.net[0], "Phone Hotspot");
    strcpy(m.net.net[1], "Home WiFi");
    return m;
}

// Drives the controller like unit_tests/test_core/ui/UiHarness.hpp, with real time between inputs (the 500 ms click
// ignore and the 600 ms GO arm), and keeps Iris's status fresh.
struct Ui
{
    MemCanvas c;
    UiController ui{c};
    MountSnapshot m = base();
    uint32_t t = 1000;
    explicit Ui(bool linkUp = true)
    {
        m.net.seen = linkUp;  // the first tick latches "Iris seen": the Connecting scene starts without it
        tick();
    }
    void tick(uint32_t dt = 0)
    {
        t += dt;
        m.net.atMs = t;
        ui.tick(t, m);
        UiAction a;
        while (ui.popAction(a))
        {
        }
    }
    void click() { ui.onClick(t += 700), tick(); }
    void hold() { ui.onLongPress(t += 700), tick(); }
    void turn(int8_t d) { ui.onTurn(d, t += 700), tick(); }
    void clicks(int n)
    {
        while (n-- > 0)
            click();
    }
    void settle() { tick(3000); }  // transients and footer messages gone, GO armed
};

struct Scene
{
    const char *name;
    std::function<void(Ui &)> run;
};

void toSettings(Ui &u, int row)  // Status > Menu > Settings, cursor on `row`
{
    u.click();
    u.turn(4);
    u.click();
    if (row)
        u.turn(static_cast<int8_t>(row));
}

// A finished load check of both axes at home, 15 V; RA means in SG counts x10.
void loadDone(Ui &u, uint16_t raF, uint16_t raR)
{
    u.m.load.state = LoadState::Done;
    ++u.m.load.seq;
    u.m.load.legs = 0xF;
    u.m.load.mean[0] = raF, u.m.load.mean[1] = raR, u.m.load.mean[2] = 700, u.m.load.mean[3] = 690;
    u.m.load.at = loadStart(true, 0, 0, 41, true);
    u.m.load.at.supply = 15;
    u.tick();
}

const std::vector<Scene> &scenes()
{
    static const std::vector<Scene> s = {
        // Status
        {"status-tracking", [](Ui &) {}},
        {"status-idle", [](Ui &u) { u.m.state = MountState::Idle, u.tick(); }},
        {"status-goto", [](Ui &u) {
             u.m.state = MountState::Slewing;
             u.m.targetRaSeconds = 18 * 3600 + 36 * 60 + 56, u.m.targetDecArcSec = 38 * 3600 + 47 * 60;
             u.tick();
         }},
        {"status-no-clock", [](Ui &u) { u.m.state = MountState::Idle, u.m.dateSet = u.m.timeSet = false, u.tick(); }},
        {"status-low", [](Ui &u) { u.m.decArcSec = -60 * 3600, u.tick(), u.tick(1000); }},
        {"rebooted", [](Ui &u) { u.m.state = MountState::Idle, u.m.rebooted = true, u.m.dateSet = u.m.timeSet = false, u.tick(); }},
        {"fault", [](Ui &u) { u.m.faultCode = 2, u.tick(); }},
        {"saver", [](Ui &u) { u.tick(125000); }},
        {"status-set-site", [](Ui &u) { u.m.state = MountState::Idle, u.m.siteSet = false, u.tick(); }},
        {"status-set-home", [](Ui &u) { u.m.state = MountState::Idle, u.m.homeSet = 0x0F, u.tick(); }},
        {"edit-site", [](Ui &u) { u.m.state = MountState::Idle, u.m.siteSet = false, u.tick(), u.click(); }},
        // Main menu
        {"menu", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(); }},
        {"menu-tracking", [](Ui &u) { u.click(), u.turn(1); }},
        {"menu-locked", [](Ui &u) { u.m.state = MountState::Idle, u.m.dateSet = u.m.timeSet = false, u.tick(), u.click(), u.hold(), u.click(); }},
        {"menu-moving", [](Ui &u) { u.click(), u.m.state = MountState::Slewing, u.tick(); }},
        {"menu-sethome", [](Ui &u) { u.m.state = MountState::Idle, u.m.homeSet = 0x0F, u.tick(), u.click(), u.hold(); }},
        {"menu-status", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(5); }},
        // Point
        {"point-ra", [](Ui &u) { u.click(), u.turn(1), u.click(); }},
        {"point-dec", [](Ui &u) { u.click(), u.turn(1), u.click(), u.clicks(3); }},
        {"point-confirm-go", [](Ui &u) { u.click(), u.turn(1), u.click(), u.clicks(7), u.settle(); }},
        {"point-confirm-sync", [](Ui &u) {
             u.click(), u.turn(1), u.click(), u.click(), u.turn(2), u.clicks(6), u.turn(1), u.settle();
         }},
        {"point-refused", [](Ui &u) {  // prefilled with where the mount points: well below the horizon
             u.m.state = MountState::Idle, u.m.decArcSec = u.m.targetDecArcSec = -60 * 3600, u.tick();
             u.click(), u.turn(1), u.click(), u.clicks(7), u.settle(), u.click();
         }},
        // Adjust
        {"adjust", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(); }},
        {"adjust-alt", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.turn(3); }},
        {"adjust-options-stop", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.turn(5); }},
        {"adjust-options", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.turn(5), u.click(); }},
        {"adjust-options-2", [](Ui &u) {
             u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.turn(5), u.click(), u.turn(5);
         }},
        {"adjust-sethome", [](Ui &u) {
             u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.turn(5), u.click(), u.turn(1), u.click();
         }},
        {"adjust-step", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.click(); }},
        {"adjust-move", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), u.click(), u.turn(2), u.click(), u.clicks(2); }},
        // Settings
        {"settings", [](Ui &u) { toSettings(u, 0); }},
        {"settings-2", [](Ui &u) { toSettings(u, 8); }},
        {"setup", [](Ui &u) { toSettings(u, 0), u.click(); }},
        {"setup-2", [](Ui &u) { toSettings(u, 0), u.click(), u.turn(6); }},
        {"edit-date", [](Ui &u) { toSettings(u, 0), u.click(), u.click(); }},
        {"edit-time", [](Ui &u) { toSettings(u, 0), u.click(), u.turn(1), u.click(); }},
        {"edit-utc", [](Ui &u) { toSettings(u, 0), u.click(), u.turn(2), u.click(); }},
        {"edit-lat", [](Ui &u) { toSettings(u, 0), u.click(), u.turn(3), u.click(); }},
        {"edit-lon", [](Ui &u) { toSettings(u, 0), u.click(), u.turn(5), u.click(); }},
        {"clears-sync", [](Ui &u) {
             u.m.synced = true, u.tick();
             toSettings(u, 0), u.click(), u.turn(2), u.click(), u.click(), u.turn(1), u.click();
         }},
        {"edit-minalt", [](Ui &u) { toSettings(u, 2), u.click(); }},
        {"network", [](Ui &u) { toSettings(u, 5), u.click(); }},
        {"network-hotspot", [](Ui &u) {
             u.m.net.mode = 1, u.m.net.rssi = -58, u.m.net.ip[2] = 43, u.m.net.ip[3] = 117;
             strcpy(u.m.net.ssid, "Phone Hotspot");
             u.tick(), toSettings(u, 5), u.click();
         }},
        {"network-saved", [](Ui &u) { toSettings(u, 5), u.click(), u.turn(1); }},
        {"network-saved-list", [](Ui &u) { toSettings(u, 5), u.click(), u.turn(1), u.click(); }},
        {"network-none", [](Ui &u) { u.m.net.seen = false, u.tick(), toSettings(u, 5), u.click(); }},
        {"drivers", [](Ui &u) {
             u.m.state = MountState::Idle;
             const DriverHealth h[5] = {DriverHealth::Ok, DriverHealth::Ok, DriverHealth::OpenA, DriverHealth::NotFitted,
                                        DriverHealth::NoUart};
             for (int i = 0; i < 5; ++i)
                 u.m.drvHealth[i] = static_cast<uint8_t>(h[i]);
             u.m.drvN[0] = 60, u.m.drvN[2] = 60, u.m.drvOlaN[2] = 60;
             u.tick(), toSettings(u, 6), u.click();
         }},
        {"drivers-2", [](Ui &u) {  // the load check's rows
             u.m.state = MountState::Idle, u.tick(), loadDone(u, 1220, 1210);
             toSettings(u, 6), u.click(), u.turn(5);
         }},
        {"load-check", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 6), u.click(), u.turn(4), u.click(); }},
        {"load-running", [](Ui &u) {
             u.m.state = MountState::Idle, u.tick(), toSettings(u, 6), u.click(), u.turn(4), u.click();
             u.m.state = MountState::Jogging, u.m.load.state = LoadState::Ra, u.tick();
         }},
        {"load-result", [](Ui &u) {  // a saved baseline, then an RA that runs heavier than it
             u.m.state = MountState::Idle, u.tick(), toSettings(u, 6), u.click(), u.turn(4), u.click();
             loadDone(u, 1220, 1210);
             u.ui.saveLoadBaseline();
             loadDone(u, 900, 1180), u.settle();
         }},
        {"load-save", [](Ui &u) {
             u.m.state = MountState::Idle, u.tick(), loadDone(u, 1220, 1210);
             toSettings(u, 6), u.click(), u.turn(5), u.click();
         }},
        {"motors", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(); }},
        {"motor-ra", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(), u.click(); }},
        {"motor-ra-2", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(), u.click(), u.turn(8); }},
        {"motor-ra-edit", [](Ui &u) {
             u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(), u.click(), u.turn(1), u.click(), u.turn(-3);
         }},
        {"motor-alt", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(), u.turn(3), u.click(); }},
        {"motor-ra-limits", [](Ui &u) { u.m.state = MountState::Idle, u.tick(), toSettings(u, 7), u.click(), u.click(), u.turn(12); }},
        {"system", [](Ui &u) {
             u.ui.setFirmware("0.16.0", "MKS Robin E3", true);
             u.m.net.seen = true;  // Iris is up: no Connecting step after the splash
             u.m.state = MountState::Idle, u.tick(UiController::kSplashMs + 10), toSettings(u, 8), u.click();
         }},
        {"splash", [](Ui &u) { u.ui.setFirmware("0.16.0", "MKS Robin E3", true), u.tick(); }},
        {"connecting", [](Ui &u) {
             u.ui.setFirmware("0.16.0", "MKS Robin E3", true);
             u.m.dateSet = u.m.timeSet = false;
             u.tick(), u.tick(UiController::kSplashMs + 10);
         }},
    };
    return s;
}

int settingsMarkdown()
{
    // Group, key, LCD label (English), type, range and default (in display units), unit, choices.
    static const char *const kGroups[] = {"Settings", "Network", "Retired", "Motors", "System"};
    static const char *const kAxis[] = {"RA", "DEC", "AZ", "Focus", "ALT"};
    printf("| Key | Where | Label (LCD and phone) | Type | Range | Default | Unit | Values |\n");
    printf("| --- | --- | --- | --- | --- | --- | --- | --- |\n");
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const SettingId id = static_cast<SettingId>(i);
        const SettingRow &r = settingRow(id);
        if (r.group == SettingGroup::Retired)
            continue;  // kept in the store and :XCL, shown nowhere
        std::string where = kGroups[static_cast<uint8_t>(r.group)];
        std::string label = uiText(r.label, Lang::EN);
        if (r.axis < 5)
        {
            where += std::string(" > ") + kAxis[r.axis];
            label = std::string(kAxis[r.axis]) + " " + label;
        }
        auto num = [&](int v) {
            char b[16];
            if (r.decimals == 2)
                snprintf(b, sizeof b, "%s%d.%02d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 100, (v < 0 ? -v : v) % 100);
            else if (r.decimals == 1)
                snprintf(b, sizeof b, "%s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
            else
                snprintf(b, sizeof b, "%d", v);
            return std::string(b);
        };
        std::string type, range, def, values;
        if (r.type == SettingType::Int)
        {
            type = "number";
            range = num(r.min) + " to " + num(r.max);
            def = num(r.def);
        }
        else
        {
            type = r.type == SettingType::Bool ? "on/off" : "choice";
            for (int v = r.min; v <= r.max; ++v)
                values += (v > r.min ? ", " : "") + std::string(settingChoice(id, v, Lang::EN));
            def = settingChoice(id, r.def, Lang::EN);
        }
        printf("| `%s` | %s | %s | %s | %s | %s | %s | %s |\n", r.key, where.c_str(), label.c_str(), type.c_str(), range.c_str(),
               def.c_str(), r.unit, values.c_str());
    }
    return 0;
}

int xclRows()
{
    UiSettings s;
    char b[192];
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
        if (formatSettingRow(b, sizeof b, i, s))
            printf("XCL%u %s\n", i, b);
    const MountSnapshot m = base();
    for (uint8_t a = 0; a < kAdjustAxes; ++a)
        if (formatAdjustSteps(b, sizeof b, a, m))
            printf("XCA%u %s\n", a, b);
    return 0;
}

}  // namespace

int main(int argc, char **argv)
{
#ifdef LCD_RENDER_LANGS
    setLcdLanguages(&lang::en, &lang::tr);
#endif
    if (argc == 2 && strcmp(argv[1], "--settings-md") == 0)
        return settingsMarkdown();
    if (argc == 2 && strcmp(argv[1], "--xcl") == 0)
        return xclRows();
    if (argc != 2)
    {
        fprintf(stderr, "usage: lcd_render <outdir> | --settings-md | --xcl\n");
        return 2;
    }
    for (const Scene &sc : scenes())
    {
        Ui *u = new Ui(strcmp(sc.name, "connecting") != 0);  // the canvas holds a 1 KB frame buffer and the controller its state: heap, not stack
        sc.run(*u);
        u->tick();
        u->c.writePbm(std::string(argv[1]) + "/lcd-" + sc.name + ".pbm");
        delete u;
    }
    printf("%zu screens\n", scenes().size());
    return 0;
}
