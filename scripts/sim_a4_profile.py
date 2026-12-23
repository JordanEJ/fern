"""Simulator-only: give the simulated EEGO A4 the real board's screen margins.

The pinned simulator fills BoardProfile by position and predates two fields, so
its status bar offset reads 80 (off the panel), and its insets differ from the
SDK's. src/fern/BoardCheck.cpp fails the A4 build if these numbers go stale.
"""

import os
import re

Import("env")  # noqa: F821 -- provided by PlatformIO

HEADER = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env["PIOENV"], "simulator", "src", "BoardConfig.h")  # noqa: F821
ENTRY = re.compile(r"\{24, \d+, \d+, \d+\},(\s*768,\s*552,\s*\{TouchController::Gslx680\},)[^}]*\};")
REAL = r"{24, 8, 16, 8},\1 6, 24, 40, 6, 8, 80, 80, 60};"

with open(HEADER, encoding="utf-8") as f:
    source = f.read()
fixed, count = ENTRY.subn(REAL, source)
if count != 1:
    raise SystemExit("sim_a4_profile.py: the simulator's EEGO A4 profile changed; update this script")
if fixed != source:
    with open(HEADER, "w", encoding="utf-8") as f:
        f.write(fixed)
