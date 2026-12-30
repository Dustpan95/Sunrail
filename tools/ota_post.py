"""PlatformIO post-build hook. No upload or serial access."""
Import("env")
import subprocess
import sys
from pathlib import Path

def package_ota(source, target, env):
    root = Path(env.subst("$PROJECT_DIR"))
    subprocess.run([sys.executable, str(root/"tools"/"package.py"),
                    env.subst("$PIOENV"), "--build-dir", env.subst("$BUILD_DIR")],
                   cwd=str(root), check=True)

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", package_ota)
