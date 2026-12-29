// Apache License 2.0, see LICENSE-APACHE
// Copyright (c) 2026 mcpp-community

// Language rules that `mcpp` and its tests rely on. Each program prints what it computed.
import std;
import mcpplibs.mtest;
import mcpplibs.mtest.e2e;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

// [over.match.list]: an initializer-list constructor that the braces cannot convert to is not viable, so the
// braces are then the constructor's arguments. Here the elements are classes of the library.
constexpr std::string_view nested_braces = R"(#include <array>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
using Q = std::pair<int, int>;
struct S {
    int n;
    S(std::initializer_list<Q> l) : n(int(l.size())) {}
};
struct V {
    int n;
    V(std::initializer_list<std::vector<Q>> l) : n(0) { for (auto& v : l) n = n * 10 + int(v.size()); }
};
struct M {
    int n;
    M(std::initializer_list<std::map<int, std::string>> l) : n(0) { for (auto& m : l) n = n * 10 + int(m.size()); }
};
struct A {
    int n;
    A(std::initializer_list<std::array<Q, 2>> l) : n(int(l.size())) {}
};
struct O {
    int n;
    O(std::initializer_list<std::optional<Q>> l) : n(int(l.size())) {}
};
struct T {
    int n;
    T(std::initializer_list<std::tuple<std::pair<int, int>, std::string>> l) : n(int(l.size())) {}
};
struct Two {
    const char* which;
    explicit Two(std::initializer_list<std::pair<std::string_view, std::string_view>> = {}) : which("list") {}
    Two(int, std::initializer_list<std::pair<std::string_view, std::string_view>>) : which("two") {}
};
int main() {
    S s{{{1, 2}, {3, 4}, {5, 6}, {7, 8}}};
    S s2{{{1, 2}, {3, 4}}};
    S s3{{1, 2}, {3, 4}, {5, 6}};
    V v{{{1, 2}, {3, 4}}, {{5, 6}}};
    M m{{{1, "a"}, {2, "b"}}, {{3, "c"}}};
    A a{{{{1, 2}, {3, 4}}}, {{{5, 6}, {7, 8}}}};
    O o{{{1, 2}}, {{3, 4}}, {}};
    T t{{{1, 2}, "x"}, {{3, 4}, "y"}};
    Two two{{{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}}};
    Two two2{{{"a", "1"}, {"b", "2"}}};
    std::vector<std::pair<Q, Q>> w{{{1, 2}, {3, 4}}, {{5, 6}, {7, 8}}};
    std::printf("%d %d %d %d %d %d %d %d %s %s %zu\n", s.n, s2.n, s3.n, v.n, m.n, a.n, o.n, t.n, two.which, two2.which, w.size());
}
)";

// std::to_underlying takes enumerations only, so a requires-expression can ask whether a value is one.
constexpr std::string_view enum_only = R"(#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
enum class E : unsigned char { a = 3 };
struct S {};
template <class T> const char* kind(const T& v) {
    if constexpr (requires { std::to_underlying(v); }) return "enum";
    else return "other";
}
int main() {
    std::vector<int> x;
    std::printf("%s %s %s %d\n", kind(E::a), kind(x), kind(S{}), int(std::to_underlying(E::a)));
}
)";

// A pointer to a member of a class that is named through decltype and a member type.
constexpr std::string_view nested_member = R"(#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
int main() {
    const std::vector<std::pair<std::string, int>> env{{"a", 1}, {"b", 2}};
    const auto at = std::ranges::find(env, "b", &decltype(env)::value_type::first);
    auto m = &decltype(env)::value_type::second;
    std::printf("%d %d\n", at->second, env[0].*m);
}
)";

// What an unevaluated operand asks of a copy or a move has one answer however often it is asked, also for a class that
// is a member of another one.
constexpr std::string_view repeated_copies = R"(#include <cstdio>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
struct Plain { int a; std::string s; };
struct Throwing {
    Throwing() = default;
    Throwing(const Throwing&) noexcept(false) {}
    Throwing& operator=(const Throwing&) noexcept(false) { return *this; }
};
struct Wrap { Throwing t; std::string s; };
struct Wrap2 { Wrap w; Plain p; };
struct Outer { Wrap2 a; Plain p; std::vector<Plain> v; };
struct MoveOnly {
    MoveOnly() = default;
    MoveOnly(MoveOnly&&) noexcept = default;
    MoveOnly& operator=(MoveOnly&&) noexcept = default;
};
struct Holder { MoveOnly m; std::string s; };
struct Holder2 { Holder h; Plain p; };
template <class T> void ask(const char* name) {
    std::printf("%s", name);
    if constexpr (std::is_copy_assignable_v<T>) {
        T* p = nullptr;
        const T* c = nullptr;
        std::printf(" %d%d%d", noexcept(*p = *c), noexcept(*p = std::move(*p)), noexcept(T(*c)));
    }
    std::printf(" %d%d %d%d%d%d\n", requires(T& a) { T(a); }, requires(T& a, const T& b) { a = b; },
                std::is_nothrow_copy_constructible_v<T>, std::is_nothrow_move_constructible_v<T>,
                std::is_nothrow_copy_assignable_v<T>, std::is_nothrow_swappable_v<T>);
}
// An assignment gives an lvalue also when what is assigned to is not one.
template <class T> void kinds() {
    using L = decltype(std::declval<T&>() = std::declval<const T&>());
    using R = decltype(std::declval<T>() = std::declval<const T&>());
    using C = decltype(T(std::declval<const T&>()));
    std::printf("%d%d%d\n", std::is_lvalue_reference_v<L>, std::is_lvalue_reference_v<R>, std::is_reference_v<C>);
}
int main() {
    for (int round = 0; round < 2; ++round) {
        ask<Plain>("Plain"), ask<Wrap>("Wrap"), ask<Wrap2>("Wrap2"), ask<Outer>("Outer");
        ask<MoveOnly>("MoveOnly"), ask<Holder>("Holder"), ask<Holder2>("Holder2");
        kinds<Plain>(), kinds<Wrap>(), kinds<Outer>();
    }
}
)";

// C gives each unit its own types: two headers may name different anonymous structs alike, as liblzma's encoder and
// decoder do. A function passed through a pointer from one unit to another must still be reached.
constexpr std::pair<std::string_view, std::string_view> same_name_units[] = {
    {"encoder.c", R"(typedef struct { long before; long size; } options;
long encoder_size(const options* o) { return o->size; }
)"},
    {"decoder.h", R"(typedef struct { int size; } options;
typedef int (*init_fn)(options*);
int run(init_fn f);
)"},
    {"caller.c", R"(#include <stdio.h>
#include "decoder.h"
static int init(options* o) { o->size = 42; return 3; }
int main(void) { printf("%d\n", run(&init)); return 0; }
)"},
    {"callee.c", R"(#include "decoder.h"
int run(init_fn f) { options o = {1}; int r = f(&o); return r * 100 + o.size; }
)"},
};

std::string run_c_units() {
    const fs::path dir = temp_dir() / "same-name";
    fs::create_directories(dir);
    for (const auto& [name, text] : same_name_units) std::ofstream(dir / name, std::ios::binary) << text;
    // The unit that passes the function comes before the one that calls it.
    const auto built = e2e::run({.argv = {e2e::program("ftlc"), "-std=c11", "encoder.c", "caller.c", "callee.c", "-o",
                                          "app"},
                                 .cwd = dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
    expect(fatal(e2e::succeeded(built))) << built.err;
    return e2e::run({.argv = {(dir / "app").string()}, .cwd = dir, .timeout = 120s}).out;
}

// A dependency scan names an embedded file without reading it, and finds the same module declarations; a build reads it.
void check_embed() {
    const fs::path dir = temp_dir() / "embed";
    fs::create_directories(dir);
    std::ofstream(dir / "data.bin", std::ios::binary) << "abc";
    std::ofstream(dir / "data.cppm", std::ios::binary) << R"(export module data;
export constexpr unsigned char bytes[] = {
#embed "data.bin"
};
)";
    std::ofstream(dir / "main.cpp", std::ios::binary) << R"(#include <cstdio>
import data;
int main() {
    int sum = 0;
    for (unsigned char b : bytes) sum += b;
    std::printf("%d\n", sum);
}
)";
    const auto ftlc = [&](std::vector<std::string> args) {
        std::vector<std::string> argv{e2e::program("ftlc"), "-std=c++23", "-fmodules"};
        argv.insert(argv.end(), args.begin(), args.end());
        const auto r = e2e::run({.argv = argv, .cwd = dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
        expect(fatal(e2e::succeeded(r))) << r.err;
        return r.out;
    };
    const std::string scan = ftlc({"-M", "-MM", "-fdeps-format=p1689r5", "-fdeps-file=data.ddi", "-fdeps-target=data.o",
                                   "-x", "c++", "-E", "data.cppm"});
    expect(scan.contains("data.bin")) << scan;
    std::ifstream ddi(dir / "data.ddi");
    const std::string rules{std::istreambuf_iterator<char>(ddi), {}};
    expect(rules.contains("\"data\"")) << rules;
    ftlc({"data.cppm", "main.cpp", "-o", "app"});
    expect(eq(e2e::run({.argv = {(dir / "app").string()}, .cwd = dir, .timeout = 120s}).out, std::string("294\n")));
}

// A #line names the lines after it in its own file only, before and after an include that has its own.
void check_line_directives() {
    const fs::path dir = temp_dir() / "line-directives";
    fs::create_directories(dir);
    std::ofstream(dir / "h.h", std::ios::binary) << "int c = undefined_c;\n#line 50 \"inside.h\"\nint b = undefined_b;\n";
    std::ofstream(dir / "main.c", std::ios::binary)
        << "#line 100 \"virtual.c\"\n#include \"h.h\"\nint a = undefined_a;\nint main(void) { return a + b + c; }\n";
    const auto r = e2e::run({.argv = {e2e::program("ftlc"), "main.c", "-o", "app"}, .cwd = dir,
                             .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
    expect(r.status != 0);
    for (const char* at : {"h.h:1:9: error", "inside.h:50:9: error", "virtual.c:101:9: error"})
        expect(r.err.contains(at)) << at << "\n" << r.err;
}

std::string run(std::string_view name, std::string_view source) {
    const fs::path dir = temp_dir() / name;
    fs::create_directories(dir);
    std::ofstream(dir / "main.cpp", std::ios::binary) << source;
    const auto built = e2e::run({.argv = {e2e::program("ftlc"), "-std=c++23", "main.cpp", "-o", "app"}, .cwd = dir,
                                 .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
    expect(fatal(e2e::succeeded(built))) << built.err;
    return e2e::run({.argv = {(dir / "app").string()}, .cwd = dir, .timeout = 120s}).out;
}

}  // namespace

E2E language{"language rules", [] {
    "braces around braces for a list of library classes"_test = [] {
        expect(eq(run("nested-braces", nested_braces), std::string("4 2 3 21 21 2 3 2 list list 2\n")));
    };
    "to_underlying is not there for what is not an enumeration"_test = [] {
        expect(eq(run("enum-only", enum_only), std::string("enum other other 3\n")));
    };
    "a member pointer through decltype and a member type"_test = [] {
        expect(eq(run("nested-member", nested_member), std::string("2 1\n")));
    };
    "a copy asked about more than once gets the same answer"_test = [] {
        const std::string round = "Plain 010 11 0101\nWrap 000 11 0000\nWrap2 000 11 0000\nOuter 000 11 0000\n"
                                  "MoveOnly 00 0101\nHolder 00 0101\nHolder2 00 0101\n110\n110\n110\n";
        expect(eq(run("repeated-copies", repeated_copies), round + round));
    };
    "#embed in a dependency scan and in a build"_test = [] { check_embed(); };
    "a #line names the lines after it in its own file"_test = [] { check_line_directives(); };
    "a function pointer across C units that name different structs alike"_test = [] {
        expect(eq(run_c_units(), std::string("342\n")));
    };
}};
