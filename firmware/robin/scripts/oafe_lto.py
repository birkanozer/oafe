# Link-time optimisation for the OAFE STM32 envs: `custom_oafe_lto = 1` in the env (platformio.ini) compiles every
# object (sketch, Arduino core, libraries) with -flto and links with -flto at the same -O level as the compile. Set it to
# 0 to build without LTO. Debug builds (pio debug) never use it.
Import("env")  # noqa: F821 (SCons)
import re

if env.GetProjectOption("custom_oafe_lto", "0").strip() == "1" and "debug" not in env.GetBuildType():  # noqa: F821
    # The env's own -O (build_flags; [env] unflags the framework's -Os), so the link step optimises like the compile.
    flags = env.GetProjectOption("build_flags", "")  # noqa: F821
    flags = " ".join(flags) if isinstance(flags, list) else flags
    levels = re.findall(r"(?<!\S)-O\w*", flags)
    env.Append(CCFLAGS=["-flto"], LINKFLAGS=["-flto"] + levels[-1:])  # noqa: F821
    print("oafe_lto.py: LTO on (%s)" % (levels[-1] if levels else "compile -O level"))
