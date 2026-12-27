#!/usr/bin/env python3
"""Tests of deferred checks (-fdefer-check) on the native target.

  run.py FTLC

Acceleration may change when something is reported, never the program built. tests/cppiso/run.py checks that over
the module tests; these check what it does not: static libraries, what the link reports, what makes a unit stale,
dependency files, and FTLC_ACCEL=off.
"""
import os
import pathlib
import subprocess
import sys
import tempfile

FTLC = str(pathlib.Path(sys.argv[1]).resolve())
ENV = dict(os.environ, FTLC_NOCACHE="1")
ENV.pop("FTLC_ACCEL", None)

FILES = {
    "scale.h": "#define SCALE 3\n",
    "m.cppm": 'module;\n#include "scale.h"\n#include <cstdio>\nexport module m;\n'
              "export int f(int x) { return x * SCALE; }\n"
              'export void say(int v) { std::printf("%d\\n", v); }\n',
    "twice.cpp": "import m;\nint twice(int x) { return f(x) + f(x); }\n",
    "unused.cpp": "int unused_thing() { return 7; }\n",
    "main.cpp": "import m;\nint twice(int);\nint main() { say(twice(4)); }\n",
    "bad.cpp": "int bad() { return nope; }\n",
    "warns.cpp": "int warns() { int never; return 0; }\n",
    "calls.cpp": "int warns();\nint main() { return warns(); }\n",
}
MODULE_UNITS = ["m.cppm", "twice.cpp", "unused.cpp", "main.cpp"]

failures = []


def expect(name, ok, detail=""):
    print(f"{name}: {'ok' if ok else 'FAIL'}")
    if not ok:
        failures.append(name)
        print(detail[:2000])


class Tree:
    def __init__(self, root: pathlib.Path):
        self.dir = root
        root.mkdir()
        for name, text in FILES.items():
            (root / name).write_text(text)

    def run(self, *args, **env):
        return subprocess.run([str(a) for a in args], cwd=self.dir, env=dict(ENV, **env), capture_output=True,
                              text=True, errors="replace", timeout=300)

    def compile(self, unit, *flags, **env):
        return self.run(FTLC, "-std=c++23", "-fmodules", "-MMD", *flags, "-c", unit, "-o",
                        unit.rsplit(".", 1)[0] + ".o", **env)

    def modules(self, *flags):
        """The module program, linked from objects and again with a library; (the two programs, what went wrong)."""
        for unit in MODULE_UNITS:
            if (p := self.compile(unit, *flags)).returncode:
                return None, p.stderr
        for step in (["ar", "rcs", "libx.a", "twice.o", "unused.o"],
                     [FTLC, "m.o", "twice.o", "unused.o", "main.o", "-o", "from-objects"],
                     [FTLC, "m.o", "main.o", "-L.", "-lx", "-o", "from-library"]):
            if (p := self.run(*step)).returncode:
                return None, p.stderr
        for program in ("from-objects", "from-library"):
            if (out := self.run(f"./{program}").stdout) != "24\n":
                return None, f"{program} printed {out!r}"
        return [(self.dir / p).read_bytes() for p in ("from-objects", "from-library")], ""

    def dependencies(self, unit):
        words = (self.dir / f"{unit.rsplit('.', 1)[0]}.d").read_text().replace("\\\n", " ").split()
        return {(self.dir / w).resolve() for w in words[1:]}


with tempfile.TemporaryDirectory(prefix="ftlc-accel.") as tmp:
    checked, deferred = Tree(pathlib.Path(tmp) / "checked"), Tree(pathlib.Path(tmp) / "deferred")
    a, why_a = checked.modules()
    b, why_b = deferred.modules("-fdefer-check")
    expect("objects and libraries link", a is not None and b is not None, why_a or why_b)
    if a and b:
        expect("the same programs", a == b)
        # Each tree has its own paths: compare what they name in it.
        named = lambda tree, unit: {p.name for p in tree.dependencies(unit)}
        expect("the same dependencies", all(named(checked, u) == named(deferred, u) for u in MODULE_UNITS),
               str({u: (named(checked, u), named(deferred, u)) for u in MODULE_UNITS}))

    (deferred.dir / "scale.h").write_text("#define SCALE 5\n")
    p = deferred.run(FTLC, "m.o", "twice.o", "unused.o", "main.o", "-o", "stale")
    expect("a changed header stops the link", p.returncode and "compile it again" in p.stderr, p.stderr)
    (deferred.dir / "scale.h").write_text(FILES["scale.h"])

    p = deferred.compile("bad.cpp", "-fdefer-check")
    expect("-c leaves the check to the link", p.returncode == 0, p.stderr)
    p = deferred.run(FTLC, "m.o", "twice.o", "main.o", "bad.o", "-o", "bad")
    expect("the link reports the error", p.returncode and "bad.cpp:1:20: error" in p.stderr, p.stderr)
    deferred.run("ar", "rcs", "libbad.a", "twice.o", "bad.o")
    p = deferred.run(FTLC, "m.o", "main.o", "-L.", "-lbad", "-o", "bad")
    expect("so does a library member", p.returncode and "bad.cpp:1:20: error" in p.stderr, p.stderr)
    p = deferred.compile("bad.cpp", "-fdefer-check", FTLC_ACCEL="off")
    expect("FTLC_ACCEL=off checks at once", p.returncode and "bad.cpp:1:20: error" in p.stderr, p.stderr)

    deferred.compile("calls.cpp", "-fdefer-check")
    for flags, fails, said in ((["-Wall"], False, "warning: unused variable"),
                               (["-Wall", "-Werror"], True, "error: unused variable"),
                               (["-w"], False, "")):
        deferred.compile("warns.cpp", "-fdefer-check", *flags)
        p = deferred.run(FTLC, "warns.o", "calls.o", "-o", "warned")
        heard = said in p.stderr if said else "never" not in p.stderr
        expect(f"the link applies {' '.join(flags)}", bool(p.returncode) == fails and heard, p.stderr)

print(f"accel: {len(failures)} failures")
sys.exit(bool(failures))
