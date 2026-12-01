# PlatformIO pre-script (extra_scripts = pre:../../tools/pio_strip_paths.py): keeps the build machine's folders out of
# the images. GCC writes __FILE__ (asserts, log macros of the Arduino cores) and debug info with absolute paths, so an
# image built in D:\Users\<name>\... carries that path. These flags rewrite every such path that starts with the project,
# the PlatformIO packages (frameworks, cores), the downloaded libraries or the repo root to ".". They go into CCFLAGS of
# the main environment before the framework and the libraries are set up, so those sources get them too.
# tools/leak_scan.py checks the result (docs/releasing.md).
Import("env")  # noqa: F821 (SCons)

import os

root = os.path.dirname(os.path.dirname(env.subst("$PROJECT_DIR")))  # noqa: F821 firmware/<project> -> repo root
dirs = {
    env.subst("$PROJECT_DIR"),  # noqa: F821
    os.path.join(env.subst("$PROJECT_CORE_DIR"), "packages"),  # noqa: F821
    env.subst("$PROJECT_LIBDEPS_DIR"),  # noqa: F821
    root,
}
flags = []
# GCC tries the LAST matching map first: shortest first, so a folder inside another (libdeps inside the project) wins.
for d in sorted((os.path.normpath(d) for d in dirs if d), key=len):
    flags += [f"-ffile-prefix-map={d}=.", f"-fmacro-prefix-map={d}=.", f"-fdebug-prefix-map={d}=."]
env.Append(CCFLAGS=flags)  # noqa: F821
