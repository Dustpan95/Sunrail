"""Additional OTA flavors share the existing hardware target and slot geometry."""
from package import HEADER, pack

OPTIONS = {
    "esp32-c6-victron-zigbee": ("esp32-c6-victron", "zigbee"),
    "esp32-c6-victron-matter": ("esp32-c6-victron", "matter"),
    "heltec-v3-matter": ("heltec-v3", "matter"),
}

def validate(files, tag):
    """Consume only the exact expected images and verify their embedded identities."""
    for name, (profile, stack) in OPTIONS.items():
        update = files.pop(f"radio/Sunrail-{name}.sru")
        app = update[HEADER.size:]
        if (pack(app, profile) != update or tag[1:].encode() + b"\0" not in app or
                f"sunrail-radio-{stack}\0".encode() not in app):
            raise ValueError(f"Wrong optional firmware for {name}")
