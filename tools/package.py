"""Build a Sunrail OTA package from a classic ESP32 application and its partition table."""
import hashlib
from pathlib import Path
import struct
import sys

SLOT = 0x140000
FLASH = 0x400000
HEADER = struct.Struct("<12sI32s")


def check_layout(table):
    """Enforce the flash layout used by the bootloader, Preferences and receiver."""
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


def pack(data):
    if not 65536 <= len(data) <= SLOT:
        raise ValueError("Image does not fit the application slot")
    if (data[0] != 0xe9 or not 1 <= data[1] <= 16 or data[12:14] != bytes(2)
            or data[23] != 1 or data[32:36] != bytes.fromhex("3254cdab")
            or b"SR-WROOM-V1!" not in data):
        raise ValueError("Expected a Sunrail WROOM application, not a combined flash image")
    if hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError("Invalid ESP-IDF image digest")
    return HEADER.pack(b"SR-WROOM-V1!", len(data), hashlib.sha256(data).digest()) + data


if __name__ == "__main__":
    path = Path(sys.argv[1] if len(sys.argv) > 1 else ".pio/build/esp32dev/firmware.bin")
    output = path.with_name("Sunrail-WROOM.sru")
    check_layout(path.with_name("partitions.bin").read_bytes())
    raw = path.read_bytes()
    output.write_bytes(pack(raw))
    print(f"{output}: {len(raw):,} application bytes, {SLOT-len(raw):,} spare in EACH OTA slot")
    print(hashlib.sha256(output.read_bytes()).hexdigest(), output.name)
