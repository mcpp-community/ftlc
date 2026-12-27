#!/usr/bin/env python3
"""Tests of deferred checks (-fdefer-check) on the native target.

  run.py FTLC

Acceleration may change when something is reported, never what is accepted or the program built.
tests/cppiso/run.py checks that over the module tests; these check what it does not: static libraries, what the link
reports, a missing #include, what is checked again, what makes a unit stale, dependency files, and FTLC_ACCEL=off.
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
    # other.cpp lacks the #include that gives.cpp has: -c rejects it, and a link that only parses the whole program
    # does not notice when gives.cpp comes first.
    "helper.h": "inline int helper() { return 0; }\n",
    "gives.cpp": '#include "helper.h"\nint other();\nint main() { return helper() + other(); }\n',
    "other.cpp": "int other() { return helper(); }\n",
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

# A missing #include that another unit supplies.
with tempfile.TemporaryDirectory(prefix="ftlc-accel.") as tmp:
    tree = Tree(pathlib.Path(tmp) / "t")
    for mode, rejected in (("-fdefer-check", True), ("-fdefer-check=fast", False)):
        tree.compile("gives.cpp", mode), tree.compile("other.cpp", mode)
        p = tree.run(FTLC, "gives.o", "other.o", "-o", "app")
        expect(f"{mode} {'finds' if rejected else 'does not look for'} a missing #include",
               bool(p.returncode) == rejected and ("other.cpp:1:22: error" in p.stderr) == rejected, p.stderr)

# What passed is not checked again: one summary is kept for each unit checked, and only a changed unit adds one.
with tempfile.TemporaryDirectory(prefix="ftlc-accel.") as tmp:
    tree = Tree(pathlib.Path(tmp) / "t")
    cached = dict(FTLC_CACHE_DIR=str(pathlib.Path(tmp) / "cache"), FTLC_NOCACHE="0")
    kept = lambda: sum(1 for f in pathlib.Path(cached["FTLC_CACHE_DIR"]).glob("k/*/*") if f.is_file())

    def link():
        return tree.run(FTLC, "m.o", "twice.o", "unused.o", "main.o", "-o", "app", **cached)

    for unit in MODULE_UNITS:
        tree.compile(unit, "-fdefer-check")
    first, second = link(), None
    after_first = kept()
    second = link()
    expect("a link keeps what it checked", not first.returncode and not second.returncode and after_first == 4
           and kept() == 4, f"{after_first}, {kept()} kept\n{first.stderr}{second.stderr}")
    (tree.dir / "unused.cpp").write_text("int unused_thing() { return 8; }\n")
    tree.compile("unused.cpp", "-fdefer-check")
    p = link()
    expect("only what changed is checked", not p.returncode and kept() == 5, f"{kept()} kept\n{p.stderr}")
    (tree.dir / "unused.cpp").write_text("int unused_thing() { return nope; }\n")
    tree.compile("unused.cpp", "-fdefer-check")
    p, again = link(), link()
    expect("a failure is not kept", p.returncode and again.returncode and "nope" in again.stderr and kept() == 5,
           again.stderr)
    # With libraries the symbols are kept too, to choose members without checking again.
    (tree.dir / "unused.cpp").write_text(FILES["unused.cpp"])
    tree.compile("unused.cpp", "-fdefer-check")
    tree.run("ar", "rcs", "libx.a", "twice.o", "unused.o")
    for n in (1, 2):
        p = tree.run(FTLC, "m.o", "main.o", "-L.", "-lx", "-o", "from-library", **cached)
        out = tree.run("./from-library").stdout if not p.returncode else ""
        expect(f"a library links with the cache ({n})", out == "24\n", p.stderr)
    p = tree.run(FTLC, "--cache=clear", **cached)
    expect("--cache=clear removes them", not p.returncode and kept() == 0, p.stderr)

print(f"accel: {len(failures)} failures")
sys.exit(bool(failures))
