#!/bin/sh
# Build the desktop harness and regenerate docs/screens/*.png
set -e
cd "$(dirname "$0")/.."
make -s -C platform/desktop
rm -rf /tmp/picoharbor_shots_sd
PICOHARBOR_SD=/tmp/picoharbor_shots_sd platform/desktop/picoharbor_host --script tools/shots.txt
python3 - <<'PY'
import glob, os
from PIL import Image
for f in glob.glob("docs/screens/*.ppm"):
    Image.open(f).save(f[:-4] + ".png"); os.remove(f)
PY
