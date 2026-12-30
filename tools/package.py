"""Build a Sunrail OTA package from a profile-specific application and its partition table."""
import hashlib
from pathlib import Path
import struct
import sys

import argparse

# ID, ESP image chip id, OTA slot bytes, physical flash bytes.
PROFILES = {
    "esp32-wroom-victron": (b"SR-VEONLY-1!", 0, 0x140000, 0x400000),
    "esp32-wroom-full": (b"SR-WRFULL-1!", 0, 0x140000, 0x400000),
    "heltec-v3": (b"SR-HTV3RW-1!", 9, 0x330000, 0x800000),
    "esp32-c6-victron": (b"SR-C6VE-001!", 13, 0x330000, 0x800000),
}
HEADER = struct.Struct("<12sI32s")


def check_layout(table, profile):
    """Enforce the flash layout used by the bootloader, Preferences and receiver."""
    _, _, SLOT, FLASH = PROFILES[profile]
    required = {
        (1, 2): (0x9000, 0x5000),  # NVS
        (1, 0): (0xe000, 0x2000),  # OTA selector
        (0, 16): (0x10000, SLOT),
        (0, 17): (0x10000 + SLOT, SLOT),
    }
    if len(table) < 32 or len(table) > 4096 or len(table) % 32:
        raise ValueError("Malformed ESP partition table")
    end = 0x9000
    for pos in range(0, len(table), 32):
        magic, kind, subtype, start, size = struct.unpack_from("<HBBII", table, pos)
        if magic == 0xebeb:
            if hashlib.md5(table[:pos], usedforsecurity=False).digest() != table[pos+16:pos+32]:
                raise ValueError("Invalid partition table checksum")
            if required or table[pos+32:].strip(b"\xff"):
                raise ValueError("Missing partitions or unexpected entries")
            return
        if (magic != 0x50aa or not size or start < end or start + size > FLASH
                or start % 4096 or size % 4096):
            raise ValueError("Invalid partition range")
        end = start + size
        expected = required.pop((kind, subtype), None)
        if expected != (start, size) and (expected or kind == 0 or (kind, subtype) in {(1, 0), (1, 2)}):
            raise ValueError("Incompatible Sunrail partition layout")
    raise ValueError("No partition table checksum")


def pack(data, profile):
    target, chip, SLOT, _ = PROFILES[profile]
    if not 65536 <= len(data) <= SLOT:
        raise ValueError("Image does not fit the application slot")
    if (data[0] != 0xe9 or not 1 <= data[1] <= 16 or int.from_bytes(data[12:14], "little") != chip
            or data[23] != 1 or data[32:36] != bytes.fromhex("3254cdab")
            or target not in data or profile.encode() not in data):
        raise ValueError("Wrong image family or build profile")
    if hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError("Invalid ESP-IDF image digest")
    return HEADER.pack(target, len(data), hashlib.sha256(data).digest()) + data


def make(profile, build=None):
    build = Path(build) if build else Path(".pio/build") / profile
    check_layout((build/"partitions.bin").read_bytes(), profile)
    raw = (build/"firmware.bin").read_bytes()
    update = pack(raw, profile)
    path = build / ("Sunrail-" + profile + ".sru")
    path.write_bytes(update)
    print(f"{path}   {len(raw):,} bytes, {PROFILES[profile][2] - len(raw):,} spare per slot")
    return path


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("profile", choices=PROFILES)
    parser.add_argument("--build-dir")
    args = parser.parse_args()
    make(args.profile, args.build_dir)
