"""Exercise actual build outputs and out-of-bounds layout variants."""
from pathlib import Path
import struct
from tools.package import check_layout, pack, SLOT, HEADER


def rejected(fn, data):
    try:
        fn(data)
    except ValueError:
        return
    raise AssertionError("Invalid input accepted")


root = Path(".pio/build/esp32dev")
table = (root / "partitions.bin").read_bytes()
check_layout(table)
app = (root / "firmware.bin").read_bytes()
package = (root / "Sunrail-WROOM.sru").read_bytes()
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
    (5, 8, 0x11000),    # exceeds 4 MiB
]:
    changed = bytearray(table)
    struct.pack_into("<I", changed, entry*32 + field, value)
    rejected(check_layout, changed)
rejected(pack, app[:-1])
rejected(pack, bytes(SLOT+1))
rejected(pack, package)
print("Partition ranges, application limits and package identity passed.")
