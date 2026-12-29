# Command line

```sh
ftlc [options] <file.c|file.cpp|file.o>...
ftlc run [options] <file> [args]...      # several files: ftlc run <files>... -- [args]...
ftlc upgrade [<version>] [--check] [--force]
ftlc help [<topic>]
```

Options follow GCC's spelling, so most build systems work with `CC=ftlc CXX=ftlc`. `ftlc help all` lists the main
ones.

## Output

```sh
ftlc -o app main.c util.c   # a static executable (default name: a.out)
ftlc -pie -o app main.c     # Linux: a static PIE, loaded at a random address
ftlc -c util.c              # an object, for a later ftlc link only
ftlc -S main.c              # writes main.s, an assembly listing for reading (needs objdump)
ftlc -E main.c              # preprocess only
ftlc -MD -MF dep.d main.c   # make dependencies (also -MMD -MT -MP)
```

`-lm`, `-lpthread`, `-lstdc++` need nothing; any other library: add its sources.

An object file (`-c`) and an archive of them hold the source text, absolute paths and the `-D` definitions:
treat them as source; only `ftlc` can link them. To share a program without its source, ship the linked executable.

A program is optimized as one: a link takes the highest `-O` level of its objects and of its own command. The objects
of `std` and `std.compat`, which are FTLC's own, do not count.

## Speed

```sh
ftlc main.c                 # optimized: -O3 is the default
ftlc -O0 main.c             # no optimization; -g alone also picks -O0
ftlc -Os main.c             # smaller code
ftlc -j 8 main.c            # threads (default: one per core)
ftlc --cache main.c         # reuse unchanged compiles (FTLC_CACHE=1: always)
ftlc --pgo-train='{exe} input.txt' main.c   # profile-guided, in one step
ftlc --diff-opt main.c      # run at -O0 and -O3 and compare the output
ftlc --facts=facts.json main.c   # what the optimizer did, as JSON
```

On Linux, `FTLC_UNIT_JOBS=4 ftlc -j8 -c a.c b.c c.c d.c` compiles up to four of the sources at once (largest
first), each with its share of the threads (here two); `-fsyntax-only` too. The default is one source at a time.
Diagnostics show in the order the command names the sources, and the exit status is the worst. Each source
compiling at once takes its own memory. A command that writes other files (`-o` with `-c`, `-MD`, `--fix`,
`--plugin-out`), reads standard input or names one object twice (`a/x.c b/x.c`) compiles one source at a time.

A link of object files keeps its last two outputs, without `--cache` being asked for, and writes one again when the objects
changed only where the program reads no position: in comments, and in indentation and empty lines after the last
line that `__LINE__`, `std::source_location` or the like reads in that file. So a comment edit under a build system
ends in a link of some milliseconds. With `-g`, `-fsanitize` or a diagnostic from the link, the objects have to be
the same bytes. It does not apply to `-MD`, `-v` or `--plugin-out`. `FTLC_CACHE=0` or `--cache=off` turns it off,
and `--cache=stats` shows what it holds.

`-g` adds debug information. On x86-64 Linux at `-O0`, gdb stops at a function or a `file:line`, `bt` shows
names and lines, and locals, arguments and class members print; library types such as `std::string` show their
raw fields.

`--facts=<file>` writes one JSON object, `{"ftlc_facts": 1, "opt": 3, "functions": [...]}`, with an entry for
each function in the program: its `name`, where it is defined (`at`, as `file:line`), its size before and after
optimization (`ir_before`, `ir_after`) and in machine code (`code_bytes`), the calls it inlined (`inlined`), the
calls left and why each was not inlined (`calls`, e.g. `"callee too large (76 > 60 IR instructions)"`), its loops
and whether each was vectorized, or why not (`loops`), and whether it may throw, allocate or make a system call
(`may_throw`, `allocates`, `syscall`: `null`, or the call or instruction that does). `runtime` is `true` for the
standard library's own functions. The program is the same as without `--facts`. The file is written at the link:
with `-c` there is nothing to write.

## Language and target

```sh
ftlc -std=c17 main.c                    # C standard (default gnu23)
ftlc -std=c++26 main.cpp                # C++ is C++23; c++26 adds contracts
ftlc -I inc -D NAME=1 main.c            # headers from inc; define NAME as 1
ftlc -march=x86-64 main.c               # any x86-64 CPU (default: haswell)
ftlc -fsanitize=undefined main.c        # check for undefined behavior at run time
```

## C++ modules

```sh
ftlc -fmodules app.cpp shape.cppm shape_impl.cpp -o app   # one command: any order
ftlc -fmodules -c shape.cppm                              # or unit by unit, interfaces first
ftlc -fmodules -c app.cpp && ftlc app.o shape.o -o app
```

With `-c`, an interface unit also writes its compiled interface to `gcm.cache/<module>.gcm`, or where
`-fmodule-mapper=<file>` says, and importers read it. A compiled interface is the interface's source and
options, not a parsed form, and the link compiles every unit together, as for any objects.

Installed as `g++`, ftlc answers a build system as GCC does, so [mcpp](https://github.com/mcpp-community/mcpp)
can use it as a toolchain: `tools/toolchain.py <ftlc> <dir>` makes the directory, and
`MCPP_TOOLCHAIN=path:<dir>` or `[toolchain] default = { path = "<dir>" }` selects it.

### Deferred checks

A build checks each file when `-c` compiles it, then parses all of them again at the link. To build faster, `-c`
can leave the check to the link:

```sh
ftlc -fdefer-check -c app.cpp        # preprocess only: writes the object, the .d file and the compiled interface
ftlc -fdefer-check=fast -c app.cpp   # and do not check it by itself at the link either
```

With `-fdefer-check` the link checks each such file by itself, several at once, so it accepts and rejects what
`-c` would have, and a file that passed is not checked again until something its check reads changes. The checks
run while the link does its own work, and the link writes nothing unless they all pass. Errors and warnings come
from the link. With `-fdefer-check=fast` a file is only checked as part of the program: faster, but what another
file happens to supply, such as a declaration whose `#include` this file lacks or the definition of a class it
only declares, goes unreported.
`FTLC_ACCEL=off` turns deferred checks off; the program built is the same either way.

### Resident link

On Linux, `FTLC_RESIDENT=1` speeds up the link that follows an edit. A link that finds a file changed since the last
link of the same command leaves a process behind, which holds what was parsed before that file. The next such link
hands itself to it, and parses only from there on. The program is the same as a whole link writes; a change in an
earlier file, a header of one, a flag, an `FTLC_` variable or the compiler, and any error, make the link run as a whole.

```sh
export FTLC_RESIDENT=1
```

The process keeps the parsed program in memory (0.8 GB for the compiler itself). It exits after
`FTLC_RESIDENT_TIMEOUT` seconds (600) without a link. `FTLC_RESIDENT_LOG=<file>` records what it did and why a link
ran as a whole.

## Warnings and diagnostics

```sh
ftlc -Wall -Wextra main.c       # more warnings
ftlc -Wno-sign-compare main.c   # one warning off, by the [-W...] name it prints
ftlc -Werror main.c             # warnings as errors
ftlc --fix main.c               # apply the suggested fixes, build nothing (--fix-dry-run: a diff)
ftlc --diagnostics-format=json main.c   # one JSON object per diagnostic
```

See [diagnostics](diagnostics.md).

## Other commands

```sh
ftlc upgrade                    # install the newest release (x86-64 or arm64 Linux, macOS on Apple silicon)
ftlc upgrade --check            # only say whether there is one
```

`ftlc upgrade <version>` installs that release, newer or older. `--force` reinstalls this version, or installs
the latest release when it is older than this one.
