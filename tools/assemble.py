"""Validate CI results before combining them. Never rebuild an OTA binary."""
from hashlib import sha256
from pathlib import Path
import re
from variants import validate
from package import HEADER
import zlib

root = Path("dist/firmware")
updates = Path("dist/radio")
manifest = root/"SHA256SUMS"

def checksums():
    return "".join(f"{sha256(p.read_bytes()).hexdigest()}  {p.relative_to(root).as_posix()}\n"
                   for p in sorted(root.rglob("*")) if p.is_file() and p != manifest)

def has_dashboard(app, page):
    for member in re.finditer(rb"\x1f\x8b\x08", app):
        try:
            if zlib.decompress(app[member.start():], 31) == page:
                return True
        except zlib.error:
            continue
    return False

if checksums() != manifest.read_text():
    raise ValueError("The four-profile bundle changed in transit")
if (root/"radio").exists():
    raise ValueError("Already assembled")
tag = "v" + re.search(r'constexpr char Version\[\] = "([^"]+)";',Path("include/BuildProfile.h").read_text())[1]
files = {"radio/"+p.name:p.read_bytes() for p in updates.glob("*.sru")}
remaining = files.copy()
validate(remaining, tag)
if remaining:
    raise ValueError("Unexpected optional firmware")
for image in (root/"heltec-v3/Sunrail-heltec-v3.sru", updates/"Sunrail-heltec-v3-matter.sru"):
    if b"sunrail-sx1262-v1" not in image.read_bytes()[HEADER.size:]:
        raise ValueError(f"Missing Heltec Meshtastic capability in {image}")
page = Path("web/index.html").read_bytes()
(root/"radio").mkdir()
for key, data in files.items():
    if not has_dashboard(data[HEADER.size:], page):
        raise ValueError(f"Dashboard mismatch for {key}")
    (root/key).write_bytes(data)
    print(f"{key}  {len(data)} bytes  {sha256(data).hexdigest()}")
manifest.write_text(checksums())
