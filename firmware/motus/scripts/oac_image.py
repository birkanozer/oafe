# Post-link step of an env with `custom_oac_loader = 1` (the app behind the OAC loader, docs/loader-protocol.md):
# pads firmware.bin to a multiple of 4 and writes the image length and CRC into its header at 0x200
# (tools/motus_image.py patch). Upload (board_upload.offset_address set: PlatformIO uploads the .bin), the installer and
# tools/build_release.sh all take this patched file. The .elf keeps length and CRC 0: a debug session that loads the
# .elf leaves an app the loader does not start (flash the .bin, or the combined image).
Import("env")  # noqa: F821 (SCons)
import os
import sys

if env.GetProjectOption("custom_oac_loader", "0").strip() == "1":  # noqa: F821
    sys.path.insert(0, os.path.join(env.subst("$PROJECT_DIR"), "..", "..", "tools"))  # noqa: F821
    import motus_image  # noqa: E402

    def patch(source, target, env):  # noqa: ARG001
        path = target[0].get_abspath()
        info = motus_image.patch_file(path)
        print("oac_image.py: %s patched: %d bytes, %s, board %d, CRC %08X" % (os.path.basename(path), info["length"],
                                                                             info["version"], info["board"], info["crc"]))

    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", patch)  # noqa: F821

    # `pio run -t upload` writes the app alone at 0x08004000. On a board without the OAC loader (anything flashed before
    # v0.16) that leaves the old image's vectors at 0x08000000 pointing into overwritten code: the board no longer boots.
    # So the upload first reads the loader's id at 0x08000040 over the ST-Link and refuses without it.
    # OAC_SKIP_LOADER_CHECK=1 skips the check (a board known to have the loader, e.g. one flashed with an older loader).
    LOADER_ID = motus_image.LOADER_ID
    LOADER_ID_AT = motus_image.LOADER_ID_AT

    def full_image_help(env):
        root = os.path.normpath(os.path.join(env.subst("$PROJECT_DIR"), "..", ".."))
        return (
            "\n  Write loader + app once at 0x08000000 instead (docs/wiki/Manual-Installation.md, step 6), from %s:\n"
            "    .venv/Scripts/pio.exe run -d firmware/loader -e robin_e3_loader\n"
            "    .venv/Scripts/python.exe tools/motus_image.py combine firmware/loader/.pio/build/robin_e3_loader/firmware.bin"
            " firmware/motus/.pio/build/%s/firmware.bin motus-robin_e3-full.bin\n"
            "    .pio-core/packages/tool-openocd/bin/openocd -s .pio-core/packages/tool-openocd/openocd/scripts"
            " -f interface/stlink.cfg -c \"transport select swd\" -f target/stm32f1x.cfg"
            " -c \"program {motus-robin_e3-full.bin} 0x08000000 verify reset; shutdown\"\n"
            "  or run the installer (tools/installer.py), which does the same."
            % (root, env.subst("$PIOENV"))
        )

    def loader_check(source, target, env):  # noqa: ARG001
        import subprocess

        if os.environ.get("OAC_SKIP_LOADER_CHECK") == "1":
            print("oac_image.py: loader check skipped (OAC_SKIP_LOADER_CHECK=1)")
            return
        pkg = env.PioPlatform().get_package_dir("tool-openocd") or ""
        exe = os.path.join(pkg, "bin", "openocd.exe" if os.name == "nt" else "openocd")
        cmd = [exe, "-s", os.path.join(pkg, "openocd", "scripts"), "-f", "interface/stlink.cfg", "-c",
               "transport select swd", "-f", "target/stm32f1x.cfg", "-c",
               "init", "-c", "mdw 0x%08X 2" % LOADER_ID_AT, "-c", "shutdown"]  # in one -c, OpenOCD 0.12+dev prints no value
        try:
            out = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
            text = out.stdout + out.stderr
        except (OSError, subprocess.TimeoutExpired) as e:
            text = str(e)
        found = motus_image.loader_id_from_mdw(text)
        if found is None:
            sys.stderr.write("oac_image.py: could not read 0x%08X over the ST-Link (board on its 12/24 V supply? ST-Link"
                             " plugged in?), upload refused.\n%s\n" % (LOADER_ID_AT, text.strip()[-600:]))
            env.Exit(1)
        if found != LOADER_ID:
            sys.stderr.write("oac_image.py: NO OAC LOADER on this board (0x%08X holds %s, not %r). Uploading the app"
                             " alone at 0x08004000 would leave it unbootable; upload refused.%s\n"
                             % (LOADER_ID_AT, found.hex(), LOADER_ID.decode(), full_image_help(env)))
            env.Exit(1)
        print("oac_image.py: OAC loader found at 0x08000000, uploading the app at 0x08004000")

    env.AddPreAction("upload", loader_check)  # noqa: F821
