"""Simulator-only: compile C sources as gnu17.

GCC 15 defaults C to C23, where `bool`, `true` and `false` are keywords.
ricmoo/QRCode 0.0.1 typedefs `bool` in qrcode.h for C, which C23 rejects.
CFLAGS reach the project and every library builder; C++ flags are unchanged.
"""

Import("env")  # noqa: F821 -- provided by PlatformIO

env.Append(CFLAGS=["-std=gnu17"])  # noqa: F821
