#!/usr/bin/env python3
"""C++ module tests.

  run.py FTLC [--gxx G++] [--mcpp TOOLCHAIN]...

Each case directory lists its units in dependency order (`units`) and the output its program prints
(`expected`). FTLC builds it in one command with the units reversed, then unit by unit with -c and
a link. The other builds keep the cases honest: --gxx compiles them with GCC (cases with a file
`skip-gxx` say why not), and --mcpp builds each as an mcpp project with that MCPP_TOOLCHAIN, for
example gcc@16.1.0, llvm@23.1.6 or path:DIR (see tools/toolchain.py). The directories under
errors/ must fail with the message in their `expected`.
"""
import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ENV = dict(os.environ, FTLC_NOCACHE="1")


def sh(cmd, cwd):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=ENV, capture_output=True, text=True, timeout=300)


def build_and_run(steps, work):
    """Run the build steps, then ./a.out: (ok, what happened)."""
    for step in steps:
        p = sh(step, work)
        if p.returncode:
            return False, " ".join(map(str, step[1:])) + "\n" + p.stderr
    p = sh(["./a.out"], work)
    return p.returncode == 0, p.stdout + p.stderr


def mcpp_build(toolchain, case, units, work):
    """Build the case as an mcpp project and run it: (ok, output)."""
    (work / "src").mkdir()
    (work / "mcpp.toml").write_text('[package]\nname = "a"\nversion = "0.1.0"\n\n[language]\nstandard = "c++23"\n')
    for unit in units:
        (work / "src" / unit).write_text((case / unit).read_text())
    env = dict(os.environ, MCPP_TOOLCHAIN=toolchain)
    p = subprocess.run(["mcpp", "build"], cwd=work, env=env, capture_output=True, text=True, timeout=900)
    if p.returncode:
        return False, p.stdout + p.stderr
    programs = [f for f in (work / "target").rglob("bin/a") if f.is_file()]
    p = sh([programs[0]], work)
    return p.returncode == 0, p.stdout + p.stderr


def one_command(ftlc, units):
    return [[ftlc, "-fmodules", "-std=c++23", *reversed(units), "-o", "a.out"]]


def separate(compiler, units, link_flags=()):
    steps, objects = [], []
    for unit in units:
        obj = pathlib.Path(unit).stem + ".o"
        steps.append([compiler, "-fmodules", "-std=c++23", "-x", "c++", "-c", unit, "-o", obj])
        objects.append(obj)
    return [*steps, [compiler, *link_flags, *reversed(objects), "-o", "a.out"]]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ftlc")
    parser.add_argument("--gxx", help="also build each case with this GCC")
    parser.add_argument("--mcpp", action="append", default=[], help="also build each case with mcpp and this toolchain")
    args = parser.parse_args()
    ftlc = str(pathlib.Path(args.ftlc).resolve())
    failed, total = [], 0

    for case in sorted(p for p in HERE.iterdir() if (p / "units").is_file()):
        units = (case / "units").read_text().split()
        expected = (case / "expected").read_text()
        ways = {"ftlc one command": lambda u: one_command(ftlc, u), "ftlc -c": lambda u: separate(ftlc, u)}
        if args.gxx and not (case / "skip-gxx").exists():
            ways["g++"] = lambda u: separate(args.gxx, u, ["-static"])
        for way, steps in ways.items():
            total += 1
            with tempfile.TemporaryDirectory(prefix="ftlc-modules.") as tmp:
                work = pathlib.Path(tmp)
                for unit in units:
                    (work / unit).write_text((case / unit).read_text())
                ok, output = build_and_run(steps(units), work)
            if not ok or output != expected:
                failed.append(f"{case.name} ({way}):\n{output}")
        for toolchain in args.mcpp:
            total += 1
            with tempfile.TemporaryDirectory(prefix="ftlc-modules.") as tmp:
                ok, output = mcpp_build(toolchain, case, units, pathlib.Path(tmp))
            if not ok or output != expected:
                failed.append(f"{case.name} (mcpp {toolchain}):\n{output}")

    for case in sorted((HERE / "errors").iterdir()):
        total += 1
        expected = (case / "expected").read_text().strip()
        with tempfile.TemporaryDirectory(prefix="ftlc-modules.") as tmp:
            sources = sorted(p for p in case.iterdir() if p.suffix in (".cpp", ".cppm"))
            p = sh([ftlc, "-fmodules", "-std=c++23", *sources, "-o", "a.out"], tmp)
        if p.returncode == 0 or expected not in p.stderr:
            failed.append(f"errors/{case.name}: expected '{expected}', got\n{p.stderr}")

    for failure in failed:
        print("FAIL", failure)
    print(f"modules: {total - len(failed)}/{total} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
