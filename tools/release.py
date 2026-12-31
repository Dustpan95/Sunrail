"""Produce first-install images and matching, profile-bound OTA files. Never access a device."""
import gzip
from hashlib import sha256
import os
from pathlib import Path
import shutil
import struct
from package import PROFILES, make, pack

def verified_bootloader(build, chip):
    boot = (build/"bootloader.bin").read_bytes()
    if len(boot) < 1024 or boot[0] != 0xe9 or struct.unpack_from("<H",boot,12)[0] != chip:
        raise ValueError("Unexpected bootloader family")
    # SPI clock codes are chip-specific. 80 MHz is 0xf on S3 and 0x0 on C6.
    expected = {0: b"\x02\x20", 9: b"\x02\x3f", 13: b"\x02\x30"}
    if boot[2:4] != expected[chip]:
        raise ValueError("Unexpected SPI flash mode, frequency or capacity")
    if boot[23]!=1 or sha256(boot[:-32]).digest()!=boot[-32:]:
        raise ValueError("Invalid bootloader digest")
    return boot

def export(profile, directory, page):
    _, chip, slot, flash = PROFILES[profile]
    build = Path(".pio/build")/profile
    selector = (build/"boot_app0.bin").read_bytes()
    update = make(profile)
    app = (build/"firmware.bin").read_bytes()
    if page not in app or pack(app,profile) != update.read_bytes():
        raise ValueError("Dashboard or OTA does not match firmware")
    boot = verified_bootloader(build,chip)
    parts = (build/"partitions.bin").read_bytes()
    if len(selector)!=8192 or len(parts)>4096:
        raise ValueError("Invalid OTA selector or partition size")
    image = bytearray()
    for offset, block in [(0 if chip in (9,13) else 0x1000,boot),(0x8000,parts),
                          (0xe000,selector),(0x10000,app)]:
        if not block or offset<len(image) or offset+len(block)>flash:
            raise ValueError("Empty or overlapping flash component")
        image.extend(b"\xff"*(offset-len(image)))
        image.extend(block)
    if image[0x9000:0xe000]!=b"\xff"*0x5000:
        raise ValueError("Unexpected NVS data in first-install image")
    folder = directory/profile
    folder.mkdir()
    initial = folder/f"FIRST-INSTALL-ONLY-{profile}.bin"
    initial.write_bytes(image)
    packaged = folder/update.name
    shutil.copyfile(update,packaged)
    print(f"OTA SHA256 {sha256(packaged.read_bytes()).hexdigest()}  {profile}/{update.name}")
    return f"{profile}   app {len(app):,} bytes   slot {slot:,}   spare {slot-len(app):,}\n"

def main():
    os.chdir(Path(__file__).resolve().parents[1])
    page = bytes(map(int,Path("include/Dashboard.h").read_text().split("{")[1].split("}")[0].split(",")))
    if gzip.decompress(page)!=Path("web/index.html").read_bytes():
        raise ValueError("Embedded dashboard differs from web/index.html. Rebuild all profiles.")
    out = Path("dist/firmware")
    if out.exists():
        raise SystemExit("Move dist/firmware before creating a new release.")
    out.mkdir(parents=True)
    sizes = "".join(export(p,out,page) for p in PROFILES)
    (out/"BUILD.txt").write_text(sizes)
    shutil.copyfile("docs/FLASHING.txt",out/"FLASHING.txt")
    notices=out/"licenses"
    notices.mkdir()
    for lib in [*Path(".pio/libdeps/esp32-wroom-full").iterdir(), Path(".pio/libdeps/esp32-c6-victron/NimBLE-Arduino"), Path(".pio/libdeps/heltec-v3/RadioLib")]:
        if lib.is_dir():
            for file in lib.iterdir():
                if file.is_file() and file.name.lower().startswith(("license","copying","notice")):
                    shutil.copyfile(file,notices/(lib.name+"-"+file.name))
    for name in ["LGPL-2.1","Apache-2.0"]:
        file=Path("/usr/share/common-licenses")/name
        if file.is_file(): shutil.copyfile(file,notices/(name+".txt"))
    shutil.copyfile("LICENSE",notices/"Sunrail-LICENSE.txt")
    (out/"SHA256SUMS").write_bytes("".join(
        f"{sha256(file.read_bytes()).hexdigest()}  {file.relative_to(out).as_posix()}\n"
        for file in sorted(out.rglob("*")) if file.is_file()).encode())
    print("Verified and staged dist/firmware")
    print(sizes)

if __name__=="__main__":
    main()
