"""Stage the bench bundle on a Debian/Ubuntu build host after tools/test.sh."""
from hashlib import sha256
import gzip
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from package import check_layout, pack, SLOT


def stage(root):
    build = Path(".pio/build/esp32dev")
    core = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home()/".platformio"))
    selector = core/"packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
    app = (build/"firmware.bin").read_bytes()
    ota = (build/"Sunrail-WROOM.sru").read_bytes()
    table = (build/"partitions.bin").read_bytes()
    check_layout(table)
    if pack(app) != ota:
        raise ValueError("OTA package differs from the compiled application")

    # Export only the Git index. Exclude build caches and untracked local files.
    subprocess.run(["git", "diff", "--exit-code", "--quiet"], check=True)
    subprocess.run(["git", "checkout-index", "--all", "--prefix", str(root.resolve())+"/"], check=True)
    header = Path("include/Dashboard.h").read_text()
    page = bytes(map(int, header.split("{")[1].split("}")[0].split(",")))
    if page not in app or gzip.decompress(page) != (root/"web/index.html").read_bytes():
        raise ValueError("Embedded dashboard differs from the source snapshot")

    # Initial USB provisioning only. The erased padding includes the NVS region.
    image = bytearray()
    for offset, data in [(0x1000, (build/"bootloader.bin").read_bytes()),
                         (0x8000, table), (0xe000, selector.read_bytes()), (0x10000, app)]:
        if not data or len(image) > offset:
            raise ValueError("Empty or overlapping flash component")
        image.extend(b"\xff" * (offset - len(image)))
        image.extend(data)

    out = root/"firmware"
    out.mkdir()
    initial = out/"FIRST-INSTALL-ONLY-WROOM-4MB.bin"
    initial.write_bytes(image)
    update = out/"Sunrail-WROOM.sru"
    update.write_bytes(ota)
    shutil.copyfile(root/"docs/FLASHING.txt", out/"FLASHING.txt")
    (out/"SHA256SUMS").write_text("".join(
        f"{sha256(path.read_bytes()).hexdigest()}  {path.name}\n" for path in [initial, update]))
    tree = subprocess.check_output(["git", "write-tree"], text=True).strip()
    (out/"BUILD.txt").write_text(
        f"Git tree {tree}\nApplication {len(app)} bytes\nFree per slot {SLOT-len(app)} bytes\n")
    notices = out/"licenses"
    notices.mkdir()
    for lib in ("ArduinoJson", "PubSubClient"):
        shutil.copyfile(Path(".pio/libdeps/esp32dev")/lib/"LICENSE.txt", notices/(lib+".txt"))
    for library in Path(".pio/libdeps/esp32dev").iterdir():
        if library.is_dir():
            for notice in library.iterdir():
                if notice.is_file() and notice.name.lower().startswith(("license", "copying")):
                    shutil.copyfile(notice, notices/(library.name+"-"+notice.name))
    for license_name in ("LGPL-2.1", "Apache-2.0"):
        shutil.copyfile(Path("/usr/share/common-licenses")/license_name, notices/(license_name+".txt"))
    print((out/"BUILD.txt").read_text(), (out/"SHA256SUMS").read_text(), sep="")


if __name__ == "__main__":
    dest = Path("dist/Sunrail")
    if dest.exists():
        raise SystemExit("Move the previous dist/Sunrail bundle before packaging")
    dest.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
        stage(Path(temp))
        Path(temp).rename(dest)
