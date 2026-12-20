#pragma once

// The bridge's product version (the release tag without its "v"). The macro also builds the image's version marker
// (net/Update.cpp), which tools/sign_release.py reads from the built .bin and signs together with the image.
#define OAFE_BRIDGE_VERSION "0.22.0-beta.19"

namespace bridge
{
constexpr const char *kBridgeVersion = OAFE_BRIDGE_VERSION;
// An official release build (tools/build_release.sh sets OAFE_RELEASE on GitHub Actions); anything else is a custom
// build: its WiFi updates (GitHub install, .bin + .sig upload, /update) are refused, so an official image never
// replaces a custom configuration by accident. Custom builds update over USB (the installer, pio upload).
#ifdef OAFE_RELEASE
constexpr bool kBridgeOfficial = true;
#else
constexpr bool kBridgeOfficial = false;
#endif
}  // namespace bridge
