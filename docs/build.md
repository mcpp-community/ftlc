# Build from source

FTLC's sources are C++ modules, so the compiler that builds them must compile modules: an `ftlc` built from this
source, or LLVM through [mcpp](#with-mcpp). From the top directory:

```sh
flags="-std=c++23 -fmodules -O3 -Wall -Wextra -Wno-unused-parameter"
native="-DFTL_ARCH_X64 -DFTL_OS_LINUX"  # the target being built for
mkdir -p build/gen
ftlc -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed && build/mkembed src build/gen
ftlc $flags $native -DFTLC_MKIMAGE -Isrc -Ibuild/gen $(tools/sources.sh lex) src/tools/mkimage.cpp -o build/mkimage
build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
sources="$(tools/sources.sh) build/gen/runtime_embed.cpp build/gen/libimage_embed.cpp"
ftlc $flags $native -Isrc -Ibuild/gen $sources -static -o build/stage1
```

`build/stage1` is a working compiler. `tools/sources.sh` lists the translation units: one command compiles them
all, ordering the interfaces before their importers. The published binary also carries a cache of precompiled
runtime code, recorded by compiling the programs in `src/tools/train`, and is built twice:

```sh
top=$PWD; mkdir -p build/rtmemo && n=0
for f in src/tools/train/*.c src/tools/train/*.cpp; do for o in -O0 -O3; do n=$((n+1)); mkdir -p build/rtmemo/$n
  (cd build/rtmemo && FTLC_RTMEMO_RECORD="$PWD/$n" FTLC_NOCACHE=1 "$top/build/stage1" $o "$top/$f" -o /dev/null); done; done
build/mkembed --rtmemo build/rtmemo build/gen
memo=-DFTLC_RTMEMO_IMAGE=$(sha256sum build/gen/rtmemo.inc | cut -c1-64)
build/stage1 $flags $native $memo -Isrc -Ibuild/gen $sources -static -o build/stage2
build/stage2 $flags $native $memo -Isrc -Ibuild/gen $sources -static -o build/stage3 && cmp build/stage2 build/stage3
```

`build/stage2` is `ftlc-x64-linux`. Without an `ftlc` that compiles modules, build the first one with mcpp and
LLVM (below) and use it for stage 1.

## Other targets

Targets: `x64-linux`, `a64-linux`, `a64-macos`, `x64-windows`, `wasm64-wasi`, `wasm32-wasi`. The same source list
serves every target: the files that belong to other targets compile to nothing. For example `a64-linux`:

```sh
defines="-DFTL_ARCH_A64 -DFTL_OS_LINUX"; target=a64-linux; gen=build/gen/$target
build/mkembed src $gen $target
build/stage2 $flags -DFTLC_MKIMAGE $defines -Isrc -I$gen $(tools/sources.sh lex) src/tools/mkimage.cpp \
  -o build/mkimage-$target
build/mkimage-$target $gen/libimage.bin $gen/libimage_embed.cpp
sources="$(tools/sources.sh) $gen/runtime_embed.cpp $gen/libimage_embed.cpp"
build/stage2 $flags $defines -Isrc -I$gen $sources -static -o build/cross-$target   # a cross compiler
mkdir -p build/$target
build/cross-$target $flags $defines -fsigned-char -Isrc -I$gen $sources -o build/$target/ftlc   # runs there
```

`-fsigned-char` is needed for a compiler that runs on arm64 Linux: `build/a64-linux/ftlc` is `ftlc-a64-linux`.
With `target=a64-macos` (`-DFTL_ARCH_A64 -DFTL_OS_MACOS`, no `-fsigned-char`), `build/a64-macos/ftlc` is
`ftlc-a64-macos`. The other cross compilers take `-DFTL_ARCH_X64 -DFTL_OS_WINDOWS` (`x64-windows`),
`-DFTL_ARCH_WASM64 -DFTL_OS_WASI` (`wasm64-wasi`) and `-DFTL_ARCH_WASM32 -DFTL_OS_WASI` (`wasm32-wasi`).

## With mcpp

[`mcpp build`](https://github.com/mcpp-community/mcpp) builds FTLC for x86-64 Linux from `mcpp.toml`, with LLVM or
with an ftlc laid out as a toolchain directory:

```sh
MCPP_TOOLCHAIN=llvm@23.1.6 mcpp build --release

tools/toolchain.py build/stage2 build/toolchain
MCPP_TOOLCHAIN=path:$PWD/build/toolchain mcpp build --release
```

GCC 16.1 and 16.2 do not build these sources yet: their modules support fails on them (implicit members reported
deleted, unreadable module files, internal compiler errors).

## Tests

The tests are in [mtest](https://github.com/mcpp-community/mtest)'s layout: `tests/unit` (FTLC's modules on their
own), `tests/e2e` (ftlc as it is run), `tests/cts` (C++ modules, by clause of the standard) and `tests/bench`. mcpp
builds and runs them, against the `ftlc` it builds or against the one `MCPP_BIN_FTLC` names:

```sh
MCPP_TOOLCHAIN=llvm@23.1.6 mcpp test
MCPP_TOOLCHAIN=llvm@23.1.6 MCPP_BIN_FTLC=$PWD/build/stage2 mcpp test --no-programs
```

`FTLC_TEST_CLANG` and `FTLC_TEST_GXX` also check the module tests' expectations with those compilers,
`FTLC_TEST_MCPP` builds their programs with an mcpp toolchain such as `path:$PWD/build/toolchain`, and
`FTLC_BENCH=1` runs the benchmarks. `tests/cts/cppiso/known-failures` lists the module cases that do not pass yet.

## Benchmark

`tests/bench/run.py` compares FTLC with other compilers: it times their builds and their programs, checks that all of
them print the same and writes `report.md` (with the raw samples beside it).

```sh
python3 tests/bench/run.py --config bench.json --out bench-report
```

The configuration names the compilers of the machine, so it stays out of the repository;
`tests/bench/config.example.json` shows its form. Suites (`--suites`, all by default):

- `kernels`: the programs of `tests/bench/kernels`, compile time and run time;
- `single`: one source file, release and debug, clean and after an edit;
- `project`: a generated project of `project_sizes` modules, as headers, as C++ modules built by mcpp and in Blood,
  through the edits `tests/bench/gen.py` lists;
- `real`: the projects under `real`, and each compiler of `self_build` compiling its own sources.

A sample counts if the machine was at least 90% idle just before it, and the candidate is measured twice; read a
difference only if it is larger than the one between those two columns.

## Self-hosting

`tools/selfhost.sh` builds FTLC with mcpp and FTLC three times over and checks that stages 2 and 3 are the same
bytes. It takes an ftlc that compiles modules as the first compiler; without one, mcpp builds it with LLVM:

```sh
tools/selfhost.sh               # or: tools/selfhost.sh build/stage2
```
