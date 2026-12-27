#!/usr/bin/env python3
"""C++ module tests, arranged by the clause of the standard each one checks.

  run.py FTLC [--gxx G++] [--clang CLANG++] [--mcpp TOOLCHAIN]... [--only TEXT]

A case is a directory module/<clause>/<name>/ with:
  rule        the rule it states
  units       its translation units, in dependency order; other files are headers
  expected    the output of the program, which must exit with 0; or
  error       the program must be rejected: the file the diagnostic must be in, and on a second line the message
FTLC builds each case in one command with the units reversed (unless `one-command` alone applies, the file says
why), unit by unit with -c and a link, and so with -fdefer-check, which must give the same program. --mcpp builds the programs that run as mcpp projects with that
MCPP_TOOLCHAIN, for example llvm@23.1.6 or path:DIR (see tools/toolchain.py). --gxx and --clang check the
expectations themselves; `skip-gxx` and `skip-clang` say why a case is not built with one.

known-failures lists the cases FTLC does not pass yet. A case missing from it must pass, and a case in it must
fail, so that the list only shrinks.
"""
import argparse
import concurrent.futures
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import threading

HERE = pathlib.Path(__file__).resolve().parent
ENV = dict(os.environ, FTLC_NOCACHE="1")
MCPP_BUILDS = threading.Semaphore(4)


class Case:
    def __init__(self, path: pathlib.Path):
        self.dir = path
        self.name = f"{path.parent.name}/{path.name}"
        self.units = (path / "units").read_text().split()
        self.expected = (path / "expected").read_text() if (path / "expected").exists() else None
        lines = (path / "error").read_text().split("\n") if self.expected is None else ["", ""]
        self.error_file, self.message = lines[0].strip(), lines[1].strip() if len(lines) > 1 else ""

    def skip(self, compiler):
        return (self.dir / f"skip-{compiler}").exists()

    def sources(self):
        return [p for p in self.dir.iterdir()
                if p.name not in ("rule", "units", "expected", "error", "one-command") and not p.name.startswith("skip-")]

    def imports_std(self, which=r"std(\.compat)?"):
        return any(re.search(rf"^(export )?import {which};", (self.dir / u).read_text(), re.M) for u in self.units)

    def declares(self, unit):
        m = re.search(r"^(export )?module ([\w.:]+);", (self.dir / unit).read_text(), re.M)
        return (m.group(2), bool(m.group(1))) if m else (None, False)


def ftlc_one_command(ftlc, case):
    return [[ftlc, "-fmodules", "-std=c++23", *reversed(case.units), "-o", "a.out"]]


def ftlc_separate(ftlc, case):
    steps, objects = [], []
    for unit in case.units:
        obj = unit + ".o"
        lang = [] if unit.endswith(".c") else ["-std=c++23", "-x", "c++"]
        steps.append([ftlc, "-fmodules", *lang, "-c", unit, "-o", obj])
        objects.append(obj)
    return [*steps, [ftlc, *reversed(objects), "-o", "a.out"]]


def ftlc_deferred(ftlc, case):
    return [[step[0], "-fdefer-check", *step[1:]] if "-c" in step else step for step in ftlc_separate(ftlc, case)]


def gxx_steps(gxx, case):
    gcc = re.sub(r"g\+\+(?=[^/]*$)", "gcc", gxx)
    steps, objects = [], []
    if case.imports_std():
        steps.append([gxx, "-std=c++23", "-fmodules", "-fsearch-include-path", "-c", "bits/std.cc"])
        if case.imports_std(r"std\.compat"):
            steps.append([gxx, "-std=c++23", "-fmodules", "-fsearch-include-path", "-c", "bits/std.compat.cc"])
        objects.append("std.o")
    for unit in case.units:
        obj = unit + ".o"
        if unit.endswith(".c"):
            steps.append([gcc, "-c", unit, "-o", obj])
        else:
            steps.append([gxx, "-std=c++23", "-fmodules", "-x", "c++", "-c", unit, "-o", obj])
        objects.append(obj)
    return [*steps, [gxx, *objects, "-static", "-o", "a.out"]]


def clang_steps(clang, case):
    cc = re.sub(r"clang\+\+(?=[^/]*$)", "clang", clang)
    flags = [clang, "-std=c++23", "-fprebuilt-module-path=."]
    steps, objects = [], []
    for unit in case.units:
        obj = unit + ".o"
        objects.append(obj)
        if unit.endswith(".c"):
            steps.append([cc, "-c", unit, "-o", obj])
            continue
        name, exported = case.declares(unit)
        if name and (exported or ":" in name):
            pcm = name.replace(":", "-") + ".pcm"
            steps.append([*flags, "-x", "c++-module", "--precompile", unit, "-o", pcm])
            steps.append([*flags, "-c", pcm, "-o", obj])
        else:
            steps.append([*flags, "-c", unit, "-o", obj])
    return [*steps, [clang, *objects, "-o", "a.out"]]


def run(cmd, cwd, env=ENV, timeout=300):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=env, capture_output=True, text=True, errors="replace",
                          timeout=timeout)


def judge(case, steps, again=()):
    """Build the case with `steps` in a fresh directory: None if it behaves as expected, else what happened. A program
    built a second time with the steps `again` must come out the same."""
    with tempfile.TemporaryDirectory(prefix="ftlc-modules.") as tmp:
        work = pathlib.Path(tmp)
        for f in case.sources():
            shutil.copy(f, work)
        try:
            for step in steps:
                p = run(step, work)
                if p.returncode:
                    if case.expected is not None:
                        return " ".join(step[1:]) + "\n" + p.stderr
                    at = re.escape(case.error_file)
                    here = not at or any(": error" in l and re.match(rf"(.*/)?{at}[:(]", l) for l in p.stderr.splitlines())
                    if here and case.message in p.stderr:
                        return None
                    return f"rejected, but not as expected:\n{p.stderr}"
            if case.expected is None:
                return "accepted, but must be rejected"
            p = run(["./a.out"], work)
            if again:
                first = (work / "a.out").read_bytes()
                for step in again:
                    if (other := run(step, work)).returncode:
                        return "without -fdefer-check:\n" + other.stderr
                if (work / "a.out").read_bytes() != first:
                    return "the program differs from the one built without -fdefer-check"
        except subprocess.TimeoutExpired:
            return "timed out"
        if p.returncode or p.stdout != case.expected:
            return f"exit {p.returncode}: {p.stdout}{p.stderr}"
        return None


def judge_mcpp(case, toolchain):
    with MCPP_BUILDS, tempfile.TemporaryDirectory(prefix="ftlc-modules.") as tmp:
        work = pathlib.Path(tmp)
        (work / "src").mkdir()
        (work / "mcpp.toml").write_text('[package]\nname = "a"\nversion = "0.1.0"\n\n[language]\nstandard = "c++23"\n')
        for f in case.sources():
            shutil.copy(f, work / "src")
        env = dict(ENV, MCPP_TOOLCHAIN=toolchain)
        p = run(["mcpp", "build"], work, env=env, timeout=900)
        if p.returncode:
            return p.stdout + p.stderr
        programs = [f for f in (work / "target").rglob("bin/a") if f.is_file()]
        p = run([programs[0]], work)
        return None if p.returncode == 0 and p.stdout == case.expected else f"exit {p.returncode}: {p.stdout}{p.stderr}"


def known_failures():
    path = HERE / "known-failures"
    if not path.exists():
        return set()
    return {line.split("#")[0].strip() for line in path.read_text().splitlines() if line.split("#")[0].strip()}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ftlc")
    parser.add_argument("--gxx", help="also build each case with this GCC")
    parser.add_argument("--clang", help="also build each case with this Clang")
    parser.add_argument("--mcpp", action="append", default=[], help="also build each program with mcpp and this toolchain")
    parser.add_argument("--only", default="", help="run the cases whose name contains this")
    parser.add_argument("-j", "--jobs", type=int, default=8)
    parser.add_argument("-v", "--verbose", action="store_true", help="show the output of expected failures too")
    args = parser.parse_args()
    ftlc = str(pathlib.Path(args.ftlc).resolve())
    cases = [Case(p.parent) for p in sorted((HERE / "module").glob("*/*/units"))]
    cases = [c for c in cases if args.only in c.name]
    known = known_failures()
    stale = known - {c.name for c in cases} if not args.only else set()

    jobs = {}  # (case, way) -> future
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for c in cases:
            jobs[c, "ftlc one command"] = pool.submit(judge, c, ftlc_one_command(ftlc, c))
            if not (c.dir / "one-command").exists():
                jobs[c, "ftlc -c"] = pool.submit(judge, c, ftlc_separate(ftlc, c))
                jobs[c, "ftlc -c deferred"] = pool.submit(judge, c, ftlc_deferred(ftlc, c), ftlc_separate(ftlc, c))
            if args.gxx and not c.skip("gxx") and not (c.dir / "one-command").exists():
                jobs[c, "g++"] = pool.submit(judge, c, gxx_steps(args.gxx, c))
            if args.clang and not c.skip("clang") and not (c.dir / "one-command").exists():
                jobs[c, "clang++"] = pool.submit(judge, c, clang_steps(args.clang, c))
            for t in args.mcpp:
                if c.expected is not None and not (t.startswith("gcc") and c.skip("gxx")):
                    jobs[c, f"mcpp {t}"] = pool.submit(judge_mcpp, c, t)
        results = {key: f.result() for key, f in jobs.items()}

    def is_ftlc(way):
        return way.startswith("ftlc") or way.startswith("mcpp path:")

    problems = []
    for c in cases:
        ways = {way: result for (case, way), result in results.items() if case is c}
        ftlc_failures = {w: r for w, r in ways.items() if is_ftlc(w) and r is not None}
        for way, result in ways.items():
            if result is not None and not (is_ftlc(way) and c.name in known):
                problems.append(f"{c.name} ({way}): {result}")
            elif result is not None and args.verbose:
                print(f"known {c.name} ({way}): {result}")
        if c.name in known and not ftlc_failures:
            problems.append(f"{c.name}: passes now; remove it from known-failures")
    problems += [f"known-failures names no case: {name}" for name in sorted(stale)]

    for problem in problems:
        print("FAIL", problem.rstrip()[:1500])
    for way in dict.fromkeys(way for _, way in results):
        of_way = [r for (_, w), r in results.items() if w == way]
        print(f"{way:24s} {sum(r is None for r in of_way):3d}/{len(of_way)} pass")
    failing = sum(c.name in known for c in cases)
    print(f"modules: {len(cases)} cases, {failing} known failures, {len(problems)} unexpected results")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
