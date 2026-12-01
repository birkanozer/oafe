# The OAFE product version for the controller firmware: one source, firmware/esp32/src/core/Version.hpp (the release
# tag, also what tools/sign_release.py signs), as OAFE_FW_VERSION for :XNV# and the image header (adapters/LoaderLink.cpp).
Import("env")  # noqa: F821 (SCons)
import os
import re

path = os.path.join(env.subst("$PROJECT_DIR"), "..", "esp32", "src", "core", "Version.hpp")  # noqa: F821
m = re.search(r'#define OAFE_BRIDGE_VERSION "([0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}(?:-beta\.[0-9]{1,3})?)"',
              open(path, encoding="utf-8").read())
# The image header's version field holds 15 characters (LoaderLink.cpp static_assert), the same cap as sign_release.py.
if not m or len(m.group(1)) > 15:
    raise SystemExit("oafe_version.py: no OAFE_BRIDGE_VERSION x.y.z or x.y.z-beta.N (<= 15 characters) in " + path)
env.Append(CPPDEFINES=[("OAFE_FW_VERSION", '\\"%s\\"' % m.group(1))])  # noqa: F821
