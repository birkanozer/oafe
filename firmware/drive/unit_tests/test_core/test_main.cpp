#include <gtest/gtest.h>
#include "core/ui/UiText.hpp"
#include "core/ui/lang/en.hpp"
#include "core/ui/lang/tr.hpp"

int main(int argc, char **argv)
{
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);  // the default build's LCD languages
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
