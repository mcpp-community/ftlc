# Upstream ports

Upstream is `rysana-os/ftlc`. This tree started at its 0.4.28 (`1786465`). Each port is recorded here: what was taken,
what was adapted to this tree's layout, what was left out, and the measured effect.

## 0.5.3 (`48c7655`)

Taken: everything from 0.4.28 to 0.5.3 (193 files, about 25k lines added and 6k removed): the loop vectorizer passes,
value tables, state threading, preprocessor and lexer speedups, the parser state structs, arm64 additions, the
container conformance fixes, three plugins.

One commit, not one per area as the performance design planned: the changes cross areas (the representation of
template arguments, the saved parser state, the pass pipeline) and do not build area by area.

Adapted to this tree:

- New passes are module units (`state_threads`, `value_tables`, `vectorize_lanes`, `vectorize_permute`,
  `loopcarry`); `neon_vops` and `lane_shuffle` are partitions of `ftlc.ir`.
- The container changes are applied to the cache-line table in `modules/opt/containers`.
- System macros come from `ftlc.sys` and `ftlc.base:limits`; `ftlc.sys:simd` gained the intrinsics upstream started
  to use.
- The template `Parser::declare_all` moved to the parser's partition, as several units instantiate it.
- The path that checks modules at link time passes the new scan results to the ISA helpers.

Kept from this tree where upstream differs:

- The main unit is the last one (imported modules come first), where upstream takes the first.
- The vectorizer names its intermediate values, so that the order of instructions does not depend on the order the
  host compiler evaluates arguments in.
- Huge pages are withheld when free memory is fragmented (`SmallPages` follows that).

Left out:

- `src/unity.cpp`: this tree builds modules. Its `static_assert` on the library image's layout is covered by the
  hash that loading the image checks.
