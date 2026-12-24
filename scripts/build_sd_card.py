#!/usr/bin/env python3
"""Make the zip for the SD card: the apps, and the files of sdcard/ at the top. Only files in Git are used.

  python3 scripts/build_sd_card.py fern-0.1-sd-card.zip
"""

import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> None:
    names = subprocess.check_output(["git", "ls-files", "-z", "apps", "sdcard"], cwd=ROOT, text=True)
    with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as out:
        for name in filter(None, names.split("\0")):
            # A fixed date, so that the same files always make the same zip.
            info = zipfile.ZipInfo(name.removeprefix("sdcard/"), (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            out.writestr(info, (ROOT / name).read_bytes())


if __name__ == "__main__":
    main()
