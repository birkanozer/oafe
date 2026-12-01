#include "core/ui/UiText.hpp"

#include "core/ui/UiSettings.hpp"
#include "core/ui/lang/en.hpp"

namespace core {

namespace {

// English is always linked (the :XCL rows carry it); the other tables only when the adapter hands them over.
const LangTable *gSlot[2] = {&lang::en, nullptr};

}  // namespace

void setLcdLanguages(const LangTable *first, const LangTable *second)
{
    gSlot[0] = first ? first : &lang::en;
    gSlot[1] = (second && second != gSlot[0]) ? second : nullptr;
    setRowDefault(SettingId::Language, 0, lcdLangCount() - 1);
}

uint8_t lcdLangCount()
{
    return gSlot[1] ? 2 : 1;
}

Lang lcdLang(uint8_t slot)
{
    return (slot == 1 && gSlot[1]) ? gSlot[1]->lang : gSlot[0]->lang;
}

const char *uiText(TextId id, Lang lang)
{
    const size_t i = static_cast<size_t>(id);
    if (i >= static_cast<size_t>(TextId::Count))
        return "";
    const LangTable *t = &lang::en;
    for (const LangTable *s : gSlot)
        if (s && s->lang == lang)
            t = s;
    return t->text[i];
}

}  // namespace core
