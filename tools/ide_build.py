"""Build only. Resolve the PlatformIO extension's Core or a Core from PATH."""
from pathlib import Path
import argparse, os, shutil, subprocess, sys
from package import PROFILES, make

parser = argparse.ArgumentParser()
parser.add_argument("profile", choices=[*PROFILES, "all"])
option = parser.parse_args().profile
root = Path(__file__).resolve().parents[1]
core = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home()/".platformio"))
ext = core/"penv"/("Scripts/platformio.exe" if os.name=="nt" else "bin/platformio")
pio = str(ext) if ext.is_file() else shutil.which("pio") or shutil.which("platformio")
if not pio:
    sys.exit("Wait for PlatformIO Core to initialize or add Core to PATH.")
targets = list(PROFILES) if option == "all" else [option]
cmd = [pio, "run"]
for profile in targets:
    cmd.extend(["-e", profile])
subprocess.run(cmd, check=True, cwd=root)
for profile in targets:
    make(profile, root/".pio"/"build"/profile)
print("Build only. No serial ports accessed.")
