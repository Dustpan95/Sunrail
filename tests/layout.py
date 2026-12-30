"""Exercise actual build outputs and out-of-bounds layout variants."""
from pathlib import Path
import struct
from tools.package import check_layout as layout, pack as encode, PROFILES, HEADER


def rejected(fn, data):
    try:
        fn(data)
    except ValueError:
        return
    raise AssertionError("Invalid input accepted")


for profile, (tag, chip, SLOT, flash) in PROFILES.items():
    root = Path(".pio/build")/profile
    def check_layout(table): return layout(table,profile)
    def pack(data): return encode(data,profile)
    table = (root / "partitions.bin").read_bytes()
    check_layout(table)
    app = (root / "firmware.bin").read_bytes()
    package = (root / f"Sunrail-{profile}.sru").read_bytes()
    assert pack(app) == package and package[HEADER.size:] == app
    assert HEADER.size == 48 and len(app) <= SLOT
    rejected(check_layout, table[:128])
    rejected(check_layout, table[:-1])
    for entry, field, value in [
        (0, 8, 4096),       # shrunk NVS
        (1, 4, 0xd000),     # selector overlaps NVS
        (2, 8, SLOT-4096),  # smaller running app
        (3, 4, 0x10000),    # second app overlaps first
        (3, 8, SLOT+4096),  # extends into filesystem
        (5, 8, flash),    # exceeds 4 MiB
    ]:
        changed = bytearray(table)
        struct.pack_into("<I", changed, entry*32 + field, value)
        rejected(check_layout, changed)
    rejected(pack, app[:-1])
    rejected(pack, bytes(SLOT+1))
    rejected(pack, package)
    print("Partition ranges, application limits and package identity passed.")
    for other in PROFILES:
        if profile!=other:rejected(lambda x:encode(x,other),app)
    print(profile, "wrong-target package construction rejected")
