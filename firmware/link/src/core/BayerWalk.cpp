#include "core/BayerWalk.hpp"

#include <cstring>

#include "core/Fits.hpp"
#include "core/Nights.hpp"

namespace bridge::bayerwalk
{
bool walkName(Level lv, const char *name, bool dir)
{
    const size_t n = std::strlen(name);
    nights::Leaf leaf;
    switch (lv)
    {
    case Level::Night:
        return dir && nights::nightOk(name, n);
    case Level::Run:
        return dir && nights::parseLeaf(name, leaf);
    case Level::File:
    {
        if (dir || n <= 5 || name[0] == '.')
            return false;
        for (size_t i = 0; i < 5; ++i)  // ".fits", ASCII case folded (FAT finds either)
            if ((name[n - 5 + i] | 0x20) != ".fits"[i])
                return false;
        return true;
    }
    }
    return false;
}

Outcome outcome(long size, bool gone, size_t got, long at, bool wrote, bool closed)
{
    if (gone || (size >= 0 && size < static_cast<long>(kFitsBlock)))
        return Outcome::NotOurs;
    if (size < 0 || got != kFitsBlock)
        return Outcome::Failed;
    if (at < 0)
        return Outcome::Kept;  // opened for update but nothing written: a close result changes nothing on the card
    return wrote && closed ? Outcome::Rewritten : Outcome::Failed;
}

void Counts::add(Outcome o)
{
    checked += o == Outcome::Kept || o == Outcome::Rewritten;
    rewritten += o == Outcome::Rewritten;
    failed += o == Outcome::Failed;
}
}  // namespace bridge::bayerwalk
