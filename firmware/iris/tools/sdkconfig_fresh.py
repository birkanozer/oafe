# PlatformIO pre-script (esp32s3cam): the ESP-IDF build writes the full configuration to sdkconfig.<env> on its first
# run and from then on keeps that file's values over sdkconfig.defaults, so an edit to the committed defaults would be
# silently ignored. Delete the generated file whenever the defaults are newer; the build then writes it again from them.
import os

Import("env")  # noqa: F821 (SCons)

project = env.subst("$PROJECT_DIR")  # noqa: F821
defaults = os.path.join(project, "sdkconfig.defaults")
generated = os.path.join(project, "sdkconfig." + env.subst("$PIOENV"))  # noqa: F821
if os.path.isfile(generated) and os.path.getmtime(defaults) > os.path.getmtime(generated):
    print("sdkconfig_fresh: sdkconfig.defaults is newer, %s is written again" % os.path.basename(generated))
    os.remove(generated)
