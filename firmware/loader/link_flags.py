# The loader has its own startup (src/main.cpp Reset_Handler): no crt0, newlib-nano only for memset/memcpy.
# build_flags reach the compiler; these two must reach the link step too.
Import("env")  # noqa: F821 (SCons)
env.Append(LINKFLAGS=["-nostartfiles", "--specs=nano.specs", "-Wl,--gc-sections"])  # noqa: F821
