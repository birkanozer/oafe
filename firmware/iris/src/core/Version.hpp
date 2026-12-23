#pragma once

// Iris's product version (the release tag without its "v"). The macro also builds the image's version marker
// (net/Update.cpp), which tools/sign_release.py reads from the built .bin and signs together with the image.
#define OAC_IRIS_VERSION "0.25.0-beta.2"

namespace iris
{
constexpr const char *kIrisVersion = OAC_IRIS_VERSION;
// An official release build (tools/build_release.sh sets OAC_RELEASE on GitHub Actions); anything else is a custom
// build: its WiFi updates (GitHub install, .bin + .sig upload, /update) are refused, so an official image never
// replaces a custom configuration by accident. Custom builds update over USB (the installer, pio upload).
#ifdef OAC_RELEASE
constexpr bool kIrisOfficial = true;
#else
constexpr bool kIrisOfficial = false;
#endif
}  // namespace iris
