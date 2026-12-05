/**
 * @file MeadeParserSyncControl.cpp
 * @brief SyncControl-family (`:C...`) dispatcher for the Meade LX200 parser.
 */

#include "MeadeParser.hpp"
#include "MeadeParserHelpers.hpp"

namespace oat
{
namespace core
{
namespace meade
{

void handleMeadeSyncControl(MeadeResponse &r, const char *suffix, IMeadeSyncControlHandlers &h)
{
    if (suffix != nullptr && suffix[0] == 'M' && suffix[1] == '\0')
    {
        writeCString(r, h.onSyncToTarget() ? "NONE" : "FAIL");  // refused (OAFE setup locks): FAIL#, the same shape
    }
    else
    {
        writeCString(r, "FAIL");
    }
}

}  // namespace meade
}  // namespace core
}  // namespace oat
