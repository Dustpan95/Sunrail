"""Build one optional radio OTA image for an existing 8 MiB Sunrail profile."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from package import make

root = Path(__file__).resolve().parents[1]
PLATFORM = "https://github.com/pioarduino/platform-espressif32/releases/download/61.04.00/platform-espressif32.zip"
C6 = "esp32-c6-victron"
S3 = "heltec-v3"
flags = {
    "zigbee": "-DSUNRAIL_ZB -DZIGBEE_MODE_ED -lesp-zigbee-core.zed.release -lesp-zigbee-idf.native.release -lesp-zigbee.release",
    "matter": "-DSUNRAIL_MATTER",
}

def build(profile, radio):
    if radio == "zigbee" and profile != C6:
        raise ValueError("Only C6 has IEEE 802.15.4")
    ini = (root / "platformio.ini").read_text()
    ini = ini.replace("lib_ignore = Zigbee, Matter", "lib_ignore = "+("Matter" if radio=="zigbee" else "Zigbee"))
    if radio == "zigbee":
        print("Isolated size check for both Zigbee and Matter. Never publish this trial.",flush=True)
        ini=ini.replace("lib_ignore = Matter","").replace(flags.get("test","-DSUNRAIL_C6"),"-DSUNRAIL_C6 -DSUNRAIL_MATTER")
    ini = ini.replace("    h2zero/NimBLE-Arduino@2.6.1\n", "")
    ini = ini.replace("-DSUNRAIL_BLE", flags[radio])
    ini = "\n".join("platform = "+PLATFORM if l.startswith("platform = ") else l for l in ini.splitlines())+"\n"
    with tempfile.TemporaryDirectory() as temp:
        config = Path(temp)/"radio.ini"
        config.write_text(ini)
        path = root/".pio"/radio
        subprocess.run(["pio", "run", "-c", str(config), "-e", profile], cwd=root,
                       env=dict(os.environ, PLATFORMIO_BUILD_DIR=str(path)), check=True)
        update = make(profile, path/profile)
        subprocess.run(["node", "tests/rc5ui.js", str(update), profile], check=True, cwd=root)
        dest = root/"dist"/"radio"
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(update, dest/f"Sunrail-{profile}-{radio}.sru")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("profile",choices=[C6,S3])
    parser.add_argument("radio",choices=flags)
    args = parser.parse_args()
    build(args.profile,args.radio)
