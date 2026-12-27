#!/usr/bin/env python3
"""Run-time tests of the bundled C library on the native target.

  run.py FTLC

Each NAME.c is built and run in an empty directory and must print NAME.out, which glibc prints too.
"""
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ftlc = pathlib.Path(sys.argv[1]).resolve()
failed = 0
for source in sorted(HERE.glob("*.c")):
    with tempfile.TemporaryDirectory() as tmp:
        built = subprocess.run([ftlc, source, "-o", "a.out"], cwd=tmp, env=dict(os.environ, FTLC_NOCACHE="1"),
                               capture_output=True, text=True)
        out = subprocess.run(["./a.out"], cwd=tmp, capture_output=True, text=True).stdout if not built.returncode else ""
    ok = out == source.with_suffix(".out").read_text()
    failed += not ok
    print(f"{source.name}: {'ok' if ok else 'FAIL'}")
    if not ok:
        print(built.stderr or out)
sys.exit(bool(failed))
