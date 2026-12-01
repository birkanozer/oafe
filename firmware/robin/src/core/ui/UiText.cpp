#include "core/ui/UiText.hpp"

#include "core/ui/UiSettings.hpp"
#include "core/ui/lang/en.hpp"

namespace core {

namespace {

// English is always linked (the :XCL rows carry it); the other tables only when the adapter hands them over.
const LangTable *gSlot[kMaxLcdLangs] = {&lang::en};
uint8_t gCount = 1;

}  // namespace

void setLcdLanguages(const LangTable *const *tables, uint8_t n)
{
    gCount = 0;
    for (uint8_t i = 0; i < n && i < kMaxLcdLangs; ++i)
    {
        bool dup = tables[i] == nullptr;
        for (uint8_t j = 0; j < gCount && !dup; ++j)
            dup = gSlot[j] == tables[i];
        if (!dup)
            gSlot[gCount++] = tables[i];
    }
    if (gCount == 0)
        gSlot[gCount++] = &lang::en;
    for (uint8_t i = gCount; i < kMaxLcdLangs; ++i)
        gSlot[i] = nullptr;
    setRowDefault(SettingId::Language, 0, gCount - 1);
}

void setLcdLanguages(const LangTable *first, const LangTable *second)
{
    const LangTable *const t[2] = {first ? first : &lang::en, second};
    setLcdLanguages(t, 2);
}

uint8_t lcdLangCount()
{
    return gCount;
}

Lang lcdLang(uint8_t slot)
{
    return slot < gCount ? gSlot[slot]->lang : gSlot[0]->lang;
}

const char *uiText(TextId id, Lang lang)
{
    const size_t i = static_cast<size_t>(id);
    if (i >= static_cast<size_t>(TextId::Count))
        return "";
    const LangTable *t = &lang::en;
    for (uint8_t k = 0; k < gCount; ++k)
        if (gSlot[k]->lang == lang)
            t = gSlot[k];
    return t->text[i];
}

}  // namespace core
