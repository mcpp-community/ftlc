#!/usr/bin/env python3
# Apache License 2.0, see LICENSE-APACHE
# Copyright (c) 2026 mcpp-community

"""Lay out an mcpp toolchain directory around an ftlc.

  toolchain.py FTLC DIR

Then `[toolchain] default = { path = "DIR" }` in mcpp.toml, or MCPP_TOOLCHAIN=path:DIR.
"""
import pathlib
import shutil
import sys

# mcpp takes the family from the driver's name; ftlc answers as GCC under these names.
DRIVERS = ("g++", "gcc", "c++")
# Where mcpp looks for the sources of `import std;`, which FTLC itself provides.
VERSION = "16.2.0"
STD = {"std.cc": "export module std;\n", "std.compat.cc": "export module std.compat;\nexport import std;\n"}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    ftlc, root = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2])
    if not ftlc.is_file():
        sys.exit(f"{ftlc}: no such compiler")
    bits = root / "include" / "c++" / VERSION / "bits"
    for directory in (root / "bin", bits):
        directory.mkdir(parents=True, exist_ok=True)
    for name in DRIVERS:
        link = root / "bin" / name
        link.unlink(missing_ok=True)
        link.symlink_to(ftlc)
    for name, text in STD.items():
        (bits / name).write_text(text)
    if ar := shutil.which("ar"):
        link = root / "bin" / "ar"
        link.unlink(missing_ok=True)
        link.symlink_to(ar)


if __name__ == "__main__":
    main()
