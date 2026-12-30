"""PlatformIO post-build hook. No upload or serial access."""
Import("env")
import subprocess
import sys
import shutil
from pathlib import Path

def package_ota(source, target, env):
    root = Path(env.subst("$PROJECT_DIR"))
    # The Arduino 2 and Arduino 3 frameworks can occupy different package
    # directories. Stage the exact selector used by this profile for release.
    core = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
    selector = core/"tools"/"partitions"/"boot_app0.bin"
    shutil.copyfile(selector,Path(env.subst("$BUILD_DIR"))/"boot_app0.bin")
    subprocess.run([sys.executable, str(root/"tools"/"package.py"),
                    env.subst("$PIOENV"), "--build-dir", env.subst("$BUILD_DIR")],
                   cwd=str(root), check=True)

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", package_ota)
