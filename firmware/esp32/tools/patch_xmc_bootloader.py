# Shared by firmware/esp32/platformio.ini and firmware/esp32/spike/platformio.ini (post-build extra_script).
# This board's flash (JEDEC 20 70 18, SFDP vendor 0x20, an XMC XM25QH128A look-alike) is not in the
# IDF bootloader's "strict XMC" id list, so bootloader_flash_xmc_startup() runs its power-down flow, re-reads the id,
# still sees a non-strict id and fails -> "XMC flash startup fail ... reboot!" forever (no app, no AP, no USB serial).
# Fix: turn the `beqz a10` after the first is_xmc_chip_strict() call into an unconditional jump to the early
# `return ESP_OK`, in the finished bootloader.bin, then redo the image checksum and SHA-256.
import hashlib, re
Import("env")  # noqa: F821

PAT = re.compile(rb"\x36\x41\x00\x71..\x82\x27\x00\xa2\x28\x00\x25..\x16\x3a\x00", re.S)


def patch(source, target, env):
    path = str(target[0])
    d = bytearray(open(path, "rb").read())
    ms = list(PAT.finditer(d))
    if len(ms) != 1:  # explicit raise, not assert: must still fail the build under python -O
        raise RuntimeError("patch_xmc_bootloader: xmc startup pattern found %d times (want 1) in %s; "
                           "the bootloader layout changed, update the pattern" % (len(ms), path))
    o = ms[0].end() - 3
    d[o:o + 3] = b"\xc6\xff\xff"  # j to `movi.n a2, 0 ; retw.n`
    # image layout: 8 B header, 16 B extended header, segments (addr, len, data), pad, checksum, [sha256]
    nseg, hashed = d[1], d[23]
    p, x = 24, 0xEF
    for _ in range(nseg):
        ln = int.from_bytes(d[p + 4:p + 8], "little")
        for b in d[p + 8:p + 8 + ln]:
            x ^= b
        p += 8 + ln
    cs = p + (15 - p % 16)  # checksum is the last byte of the 16-byte block
    d[cs] = x
    if hashed:
        d[cs + 1:cs + 33] = hashlib.sha256(d[:cs + 1]).digest()
    open(path, "wb").write(d)
    print("patch_xmc_bootloader: patched %s" % path)


env.AddPostAction("$BUILD_DIR/bootloader.bin", patch)  # noqa: F821
