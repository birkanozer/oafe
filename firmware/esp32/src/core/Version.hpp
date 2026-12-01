#pragma once

// The bridge's product version (the release tag without its "v"). The macro also builds the image's version marker
// (net/Update.cpp), which tools/sign_release.py reads from the built .bin and signs together with the image.
#define OAFE_BRIDGE_VERSION "0.15.0"

namespace bridge
{
constexpr const char *kBridgeVersion = OAFE_BRIDGE_VERSION;
}  // namespace bridge
