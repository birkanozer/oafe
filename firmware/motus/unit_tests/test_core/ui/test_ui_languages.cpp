// The screens the full walk (test_ui_flows AllScreensFitInEveryLanguage) does not reach, in French, German and
// Spanish as the first LCD language: Settings > Drivers with every result word, Settings > Motors with every row selected
// and edited at its widest value. FakeCanvas counts any text past its row.
#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include "UiHarness.hpp"
#include "core/ui/UiProtocol.hpp"
#include "core/ui/lang/de.hpp"
#include "core/ui/lang/en.hpp"
#include "core/ui/lang/es.hpp"
#include "core/ui/lang/fr.hpp"
#include "core/ui/lang/tr.hpp"

using core::SettingId;
using core::UiSettings;

namespace {

const core::LangTable *const kOthers[] = {&core::lang::fr, &core::lang::de, &core::lang::es};

// Status -> Settings -> the row `row` (two LCD languages: Setup 0, Language 1 .. Supply 4, Network 5, Drivers 6,
// Motors 7).
void settingsRow(Ui &u, int row)
{
    u.click();
    u.turn(4);
    u.click();
    u.turn(static_cast<int8_t>(row));
    u.click();
}

// Every Motors row at its widest value (the largest magnitude in its range).
void widest(Ui &u)
{
    UiSettings s;
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const auto id = static_cast<SettingId>(i);
        const core::SettingRow &r = core::settingRow(id);
        if (r.group == core::SettingGroup::Motors)
            s.set(id, -r.min > r.max ? r.min : r.max);
    }
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    u.tick();
}

struct LangGuard
{
    explicit LangGuard(const core::LangTable *first) { core::setLcdLanguages(first, &core::lang::tr); }
    ~LangGuard() { core::setLcdLanguages(&core::lang::en, &core::lang::tr); }
};

}  // namespace

TEST(UiLanguagesTest, DriversPageFitsEveryResultWord)
{
    for (const core::LangTable *xx : kOthers)
    {
        LangGuard g(xx);
        Ui u;
        u.m.state = MountState::Idle;
        u.tick();
        settingsRow(u, 6);
        for (int h = 0; h < 15; ++h)
        {
            for (int a = 0; a < 5; ++a)
                u.m.drvHealth[a] = static_cast<uint8_t>(h);
            u.tick(10);
            EXPECT_EQ(0, u.c.violations) << static_cast<int>(xx->lang) << " " << h;
        }
        EXPECT_TRUE(u.drew(xx->text[static_cast<int>(core::TextId::HdrDrivers)]));
    }
}

TEST(UiLanguagesTest, MotorPagesFitEveryRowAndEdit)
{
    for (const core::LangTable *xx : kOthers)
    {
        for (int motor = 0; motor < 4; ++motor)
        {
            LangGuard g(xx);
            Ui u;
            u.m.state = MountState::Idle;
            u.m.stepsPerDeg[0] = 881.24f;
            u.m.stepsPerDeg[1] = 2000.0f;
            u.tick();
            widest(u);
            settingsRow(u, 7);  // Motors
            u.turn(static_cast<int8_t>(motor));
            u.click();
            for (int r = 0; r <= core::kMotorRows[motor] + (motor >= 2 ? 1 : 0); ++r)  // AZ and ALT: their limit row too
            {
                if (r)
                    u.turn(1, 600);
                const int before = u.c.violations;
                u.click();  // an Int row opens its edit (">value"), a choice cycles
                u.tick(10);
                EXPECT_EQ(before, u.c.violations) << static_cast<int>(xx->lang) << " motor " << motor << " row " << r;
                u.click();  // saves the edit or cycles the choice back
                u.tick(10);
            }
            EXPECT_EQ(0, u.c.violations) << static_cast<int>(xx->lang) << " motor " << motor;
        }
    }
}

TEST(UiLanguagesTest, LoadCheckScreensFitEveryText)
{
    for (const core::LangTable *xx : kOthers)
    {
        LangGuard g(xx);
        Ui u;
        const auto text = [xx](core::TextId id) { return xx->text[static_cast<int>(id)]; };
        u.m.state = MountState::Idle;
        u.tick();
        settingsRow(u, 6);
        u.turn(4);  // Load check
        u.turn(1);  // Save as baseline, nothing to save
        u.click(600);
        EXPECT_TRUE(u.drew(text(core::TextId::LoadNothing)));
        u.turn(-1, 2500);
        u.click(600);  // the Load check page, no run yet
        u.ui.loadRefused(u.t);
        u.tick(10);
        u.m.load.state = core::LoadState::Ra;
        u.tick(2500);
        u.m.load.state = core::LoadState::Done;
        u.m.load.legs = 0xF;
        for (uint16_t &m : u.m.load.mean)
            m = 1220;
        u.m.load.at = core::loadStart(true, 0, 0, 41, true);
        u.tick(10);  // no baseline
        ASSERT_TRUE(u.ui.saveLoadBaseline());
        for (uint16_t mean : {1220, 90, 900, 1600, 65535})  // normal, near stall, high, low, the widest percent
        {
            u.m.load.mean[0] = mean;
            u.tick(10);
        }
        u.m.load.at.supply = 24;  // other supply
        u.tick(10);
        u.m.load.at.atHome = false;  // profile only
        u.tick(10);
        u.m.load.at.pose[0] = true;
        for (uint16_t mean : {1220, 900, 1600})  // the three balance words
        {
            u.m.load.mean[0] = mean;
            u.tick(10);
        }
        u.m.load.state = core::LoadState::Cancelled;
        for (char why : {'s', 'm', 't', 'l', 'f'})
        {
            u.m.load.why = why;
            u.tick(10);
        }
        EXPECT_TRUE(u.drew(text(core::TextId::HdrLoadCheck)));
        u.hold();
        u.turn(1);
        u.m.load.state = core::LoadState::Done;
        u.m.load.at.atHome = true;
        u.tick(10);
        u.click(600);  // the question
        EXPECT_TRUE(u.drew(text(core::TextId::LoadSaveAsk)));
        u.click(600);
        EXPECT_TRUE(u.drew(text(core::TextId::LoadSaved)));
        u.click(2500);  // ask again, and another run ends meanwhile
        ++u.m.load.seq;
        u.tick(10);
        u.click(600);
        EXPECT_TRUE(u.drew(text(core::TextId::LoadNewRun)));
        EXPECT_EQ(0, u.c.violations) << static_cast<int>(xx->lang);
    }
}

// The phone's rows stay ASCII and complete whatever the LCD languages: English labels, the Turkish slot English when
// Turkish is not built, the language names in ASCII.
TEST(UiLanguagesTest, SettingRowsStayAsciiInEveryBuild)
{
    const core::LangTable *const builds[][2] = {{&core::lang::fr, &core::lang::de},
                                                {&core::lang::es, nullptr},
                                                {&core::lang::de, &core::lang::fr}};
    for (const auto &b : builds)
    {
        core::setLcdLanguages(b[0], b[1]);
        UiSettings s;
        char out[127];
        for (uint8_t id = 0; id < static_cast<uint8_t>(SettingId::Count); ++id)
        {
            ASSERT_GT(core::formatSettingRow(out, sizeof out, id, s), 0u) << int(id);
            for (const char *p = out; *p; ++p)
                ASSERT_TRUE(*p >= 0x20 && *p <= 0x7E && *p != '#') << int(id) << " " << out;
        }
        core::formatSettingRow(out, sizeof out, 1, s);
        EXPECT_NE(nullptr, strstr(out, "|Min alt|Min alt|")) << out;  // no Turkish built: English in its slot
    }
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
}
