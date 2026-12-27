#!/usr/bin/env python3
"""Differential and speed checks for behaviour-preserving changes to FTLC.

  verify.py reference OUT            build the frozen baseline compiler into OUT/ftlc
  verify.py compare REF CAND         both compilers must emit byte-identical programs
  verify.py timing REF CAND          CAND must not compile slower than REF
  verify.py units CXX                every source compiles as a translation unit of its own

The baseline is the unity build of BASELINE. Compare compilers built by the same
host compiler: output can depend on it (an LLVM-built ftlc differs on one case).
"""
import argparse
import concurrent.futures as futures
import os
import pathlib
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

BASELINE = "9100b97"  # ftlc 0.4.25, as imported from upstream
ROOT = pathlib.Path(__file__).resolve().parent.parent
FLAGS = ["-std=c++23", "-O3", "-Wall", "-Wextra", "-Wno-unused-parameter"]
ENV = dict(os.environ, FTLC_NOCACHE="1")


def run(cmd, **kw):
    print("+", " ".join(map(str, cmd)), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, env=ENV, **kw)


def baseline_tree(work: pathlib.Path) -> pathlib.Path:
    """The sources of BASELINE, extracted once into work/baseline."""
    tree = work / "baseline"
    if not (tree / "src").is_dir():
        tree.mkdir(parents=True, exist_ok=True)
        tar = subprocess.run(["git", "-C", str(ROOT), "archive", BASELINE, "src"], check=True,
                             capture_output=True).stdout
        subprocess.run(["tar", "-x", "-C", str(tree)], input=tar, check=True)
    return tree


def reference(args):
    out = pathlib.Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    src = baseline_tree(out) / "src"
    gen = out / "gen"
    cxx = os.environ.get("CXX") or shutil.which("x86_64-linux-musl-g++") or "g++"
    run([cxx, "-std=c++23", "-O2", "-static", src / "tools/mkembed.cpp", "-o", out / "mkembed"])
    run([out / "mkembed", src, gen])
    run([cxx, "-std=c++23", "-O1", "-static", f"-I{src}", f"-I{gen}", src / "tools/mkimage.cpp", "-o", out / "mkimage"])
    run([out / "mkimage", gen / "libimage.bin", gen / "libimage_embed.cpp"])
    unity = [f"-I{src}", f"-I{gen}", src / "unity.cpp", "-static"]
    run([cxx, "-std=c++23", "-O0", "-w", *unity, "-o", out / "stage0"])
    run([out / "stage0", *FLAGS, *unity, "-o", out / "ftlc"])


def corpus(work: pathlib.Path):
    """(name, arguments) of every program both compilers build."""
    src = baseline_tree(work) / "src"
    train = sorted([*(src / "tools/train").glob("*.c"), *(src / "tools/train").glob("*.cpp")])
    for f in train:
        for opt in ("-O0", "-O3"):
            yield f"{f.name}{opt}", [opt, str(f)]


def self_compile(work: pathlib.Path, gen: pathlib.Path):
    src = baseline_tree(work) / "src"
    return ["-std=c++23", "-O3", f"-I{src}", f"-I{gen}", str(src / "unity.cpp"), "-static"]


def baseline_gen(work: pathlib.Path, compiler: str) -> pathlib.Path:
    """Generated sources of the baseline, built by the compiler under test."""
    gen = work / "gen"
    if not (gen / "libimage_embed.cpp").is_file():
        src = baseline_tree(work) / "src"
        run([compiler, "-std=c++23", "-O2", src / "tools/mkembed.cpp", "-o", work / "mkembed"])
        run([work / "mkembed", src, gen])
        run([compiler, "-std=c++23", "-O2", f"-I{src}", f"-I{gen}", src / "tools/mkimage.cpp", "-o", work / "mkimage"])
        run([work / "mkimage", gen / "libimage.bin", gen / "libimage_embed.cpp"])
    return gen


def compile_one(compiler, args, out):
    p = subprocess.run([compiler, *args, "-o", str(out)], env=ENV, capture_output=True)
    return p.returncode, (out.read_bytes() if p.returncode == 0 else p.stderr)


def compare(args):
    ref, cand = (str(pathlib.Path(p).resolve()) for p in (args.ref, args.cand))
    with tempfile.TemporaryDirectory(prefix="ftlc-verify.") as tmp:
        work = pathlib.Path(tmp)
        cases = list(corpus(work))
        if not args.no_self:
            cases.append(("ftlc-self-compile", self_compile(work, baseline_gen(work, ref))))

        def check(i_case):
            i, (name, argv) = i_case
            a = compile_one(ref, argv, work / f"{i}.ref")
            b = compile_one(cand, argv, work / f"{i}.cand")
            return name, a[0] == 0, a == b

        with futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = list(pool.map(check, enumerate(cases)))
    broken = [n for n, ok, _ in results if not ok]
    differ = [n for n, _, same in results if not same]
    print(f"compare: {len(results) - len(differ)}/{len(results)} identical")
    for n in broken:
        print("  reference failed to compile:", n)
    for n in differ:
        print("  differs:", n)
    return 1 if differ or broken else 0


def timing(args):
    ref, cand = (str(pathlib.Path(p).resolve()) for p in (args.ref, args.cand))
    with tempfile.TemporaryDirectory(prefix="ftlc-timing.") as tmp:
        work = pathlib.Path(tmp)
        argv = self_compile(work, baseline_gen(work, ref))
        times = {ref: [], cand: []}
        for _ in range(args.runs):
            for c in (ref, cand):  # alternate, so that drift hits both
                start = time.monotonic()
                run_ok = subprocess.run([c, *argv, "-o", str(work / "a.out")], env=ENV)
                times[c].append(time.monotonic() - start)
                if run_ok.returncode:
                    return run_ok.returncode
    a, b = statistics.median(times[ref]), statistics.median(times[cand])
    print(f"timing: reference {a:.3f}s, candidate {b:.3f}s, ratio {b / a:.3f} (limit {args.limit})")
    return 0 if b <= a * args.limit else 1


def target_of(source: str):
    """Defines that select the target a source belongs to; nothing for the host's."""
    if "wasm/" in source or "wasi/" in source or "flowgraph" in source:
        return ["-DFTL_ARCH_WASM32", "-DFTL_OS_WASI"]
    if "macos/" in source or "host_names" in source:
        return ["-DFTL_ARCH_A64", "-DFTL_OS_MACOS"]
    if "a64/" in source or "target_ops" in source:
        return ["-DFTL_ARCH_A64"]
    return []


def units(args):
    cxx = shutil.which(args.cxx) or args.cxx
    src = ROOT / "src"
    listed = re.findall(r'^#include "([^"]+\.cpp)"', (src / "unity.cpp").read_text(), re.M)
    sources = [s for s in dict.fromkeys(listed) if not s.endswith("_embed.cpp")]
    with tempfile.TemporaryDirectory(prefix="ftlc-units.") as tmp:
        work = pathlib.Path(tmp)
        run([cxx, "-std=c++23", "-O1", "-static", src / "tools/mkembed.cpp", "-o", work / "mkembed"])
        run([work / "mkembed", src, work / "gen"], stdout=subprocess.DEVNULL)

        def check(source):
            argv = [cxx, "-std=c++23", "-fsyntax-only", "-w", f"-I{src}", f"-I{work / 'gen'}", *target_of(source)]
            p = subprocess.run([*argv, str(src / source)], env=ENV, capture_output=True, text=True)
            return source, p.returncode, p.stderr

        with futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            failed = [r for r in pool.map(check, sources) if r[1]]
    for source, _, said in failed:
        print(f"== {source}\n" + "\n".join(said.splitlines()[:6]))
    print(f"units: {len(sources) - len(failed)}/{len(sources)} compile alone")
    return 1 if failed else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(required=True)
    r = sub.add_parser("reference")
    r.add_argument("out")
    r.set_defaults(fn=reference)
    c = sub.add_parser("compare")
    c.add_argument("ref")
    c.add_argument("cand")
    c.add_argument("--jobs", type=int, default=4)
    c.add_argument("--no-self", action="store_true", help="skip compiling the baseline compiler itself")
    c.set_defaults(fn=compare)
    t = sub.add_parser("timing")
    t.add_argument("ref")
    t.add_argument("cand")
    t.add_argument("--runs", type=int, default=5)
    t.add_argument("--limit", type=float, default=1.05)
    t.set_defaults(fn=timing)
    u = sub.add_parser("units")
    u.add_argument("cxx")
    u.add_argument("--jobs", type=int, default=os.cpu_count())
    u.set_defaults(fn=units)
    args = p.parse_args()
    sys.exit(args.fn(args) or 0)


if __name__ == "__main__":
    main()
