#include <gtest/gtest.h>
#include "core/TlsFails.hpp"

using bridge::TlsFails;

namespace
{
// A session compares its own task's count before and after; another task's failure in between does not change it.
TEST(TlsFailsTest, CountsPerTaskAndInTotal)
{
    TlsFails f;
    const uintptr_t gh = 0x1000, wifi = 0x2000;
    const uint32_t before = f.of(gh);
    f.note(wifi);
    f.note(wifi);
    EXPECT_EQ(f.of(gh), before);
    EXPECT_EQ(f.of(wifi), 2u);
    f.note(gh);
    EXPECT_EQ(f.of(gh), before + 1);
    EXPECT_EQ(f.total(), 3u);
    EXPECT_EQ(f.of(0x3000), 0u);
}

TEST(TlsFailsTest, TheLeastRecentTaskMakesRoom)
{
    TlsFails f;
    for (uintptr_t t = 1; t <= TlsFails::kSlots; ++t)
        f.note(t * 16);
    f.note(16);                        // task 1 again: now task 2 is the least recent
    f.note(0x9990);                    // a new task takes task 2's slot
    EXPECT_EQ(f.of(32), 0u);
    EXPECT_EQ(f.of(16), 2u);
    EXPECT_EQ(f.of(0x9990), 1u);
    EXPECT_EQ(f.of(TlsFails::kSlots * 16), 1u);
    EXPECT_EQ(f.total(), TlsFails::kSlots + 2);
}
}  // namespace
