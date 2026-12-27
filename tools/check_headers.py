#!/usr/bin/env python3
"""What the module units may still include.

  check_headers.py            fail unless the includes outside the allow list are the ones header-debt records
  check_headers.py --update   record what is there now
  check_headers.py --list     each of them, by file

Allowed: X-macro lists (.def); <setjmp.h> in a unit that calls setjmp, which only a macro provides; and anything in
src/ext/sys, the one module for system headers. tools/header-debt may only shrink.
"""
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEBT = ROOT / "tools/header-debt"
MODULE = re.compile(r"^(export )?module [\w.]+(:[\w.]+)?;", re.M)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"][^>"\n]+[>"])', re.M)


def offences():
    """(file, header) of every include a module unit may not keep."""
    for f in sorted((ROOT / "src").rglob("*")):
        rel = f.relative_to(ROOT).as_posix()
        # src/rt is the library that user programs include.
        if f.suffix not in (".cpp", ".cppm") or rel.startswith(("src/rt/", "src/ext/sys/")):
            continue
        text = f.read_text(errors="replace")
        if not MODULE.search(text):
            continue
        calls_setjmp = re.search(r"\bsetjmp\s*\(", text)
        for header in INCLUDE.findall(text):
            if header.endswith('.def"') or (header in ("<setjmp.h>", "<csetjmp>") and calls_setjmp):
                continue
            yield rel, header


def main():
    found = list(offences())
    if "--list" in sys.argv[1:]:
        for rel, header in found:
            print(rel, header)
        return 0
    count = collections.Counter(header for _, header in found)
    if "--update" in sys.argv[1:]:
        DEBT.write_text("".join(f"{n} {header}\n" for header, n in sorted(count.items())))
        print(f"header-debt: {len(found)} includes of {len(count)} headers")
        return 0
    records = DEBT.read_text().splitlines() if DEBT.exists() else []
    debt = {header: int(n) for n, header in (line.split(" ", 1) for line in records)}
    wrong = [h for h in sorted(count.keys() | debt.keys()) if count[h] != debt.get(h, 0)]
    for header in wrong:
        n, was = count[header], debt.get(header, 0)
        print(f"{header}: {n} includes, {was} recorded" + (" (run --update)" if n < was else ""))
        if n > was:
            for rel, h in found:
                if h == header:
                    print("   ", rel)
    print(f"headers: {len(found)} includes left to remove" + (f", {len(wrong)} differ from header-debt" if wrong else ""))
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
