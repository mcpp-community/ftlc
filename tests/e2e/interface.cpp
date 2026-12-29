// Apache License 2.0, see LICENSE-APACHE
// Copyright (c) 2026 mcpp-community

// What a module unit's compiled interface holds: what importers can observe of the unit. A change of a function's
// body, of a comment or of the private module fragment leaves it byte for byte, so a build system need not compile
// the importers again. A change of a declaration does not, and then the link rejects an object compiled against the
// old interface.
import std;
import mcpplibs.mtest;
import mcpplibs.mtest.e2e;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view before = R"(export module m;
export int base() { return 1; }
export struct S {
    int v = 2;
    int get() const { return v; }
    int out() const;
};
int S::out() const { return v + 1; }
module :private;
int unreachable() { return 0; }
)";

// Every body differs, lines are added and there are comments; no declaration changed.
constexpr std::string_view bodies = R"(export module m;  // the module

/* what follows returns more */
export int base() {
    int one = 1;

    return one + 100;
}
export struct S {
    int v = 2;
    int get() const {
        // twice
        return 2 * v;
    }
    int out() const;
};

int S::out() const { return v + 2; }

module :private;  // importers cannot reach what follows
struct Kept { int k; };
int unreachable() { return Kept{7}.k; }
)";

constexpr std::string_view declarations = R"(export module m;
export int base(int more = 0) { return 1 + more; }
export struct S {
    int v = 2;
    int get() const { return v; }
    int out() const;
};
int S::out() const { return v + 1; }
)";

constexpr std::string_view user = R"(#include <cstdio>
import m;
int main() {
    S s;
    std::printf("%d %d %d\n", base(), s.get(), s.out());
}
)";

void write(const fs::path& path, std::string_view text) { std::ofstream(path, std::ios::binary) << text; }

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// A directory holding the two units, both compiled.
struct Tree {
    fs::path dir;

    explicit Tree(std::string_view name) : dir(temp_dir() / name) {
        fs::create_directories(dir);
        write(dir / "m.cppm", before);
        write(dir / "main.cpp", user);
        compile("m.cppm", "m.o");
        compile("main.cpp", "main.o");
    }

    e2e::outcome run(std::vector<std::string> argv) const {
        return e2e::run({.argv = std::move(argv), .cwd = dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
    }

    e2e::outcome ftlc(std::vector<std::string> arguments) const {
        arguments.insert(arguments.begin(), e2e::program("ftlc"));
        return run(std::move(arguments));
    }

    void compile(const std::string& unit, const std::string& object) const {
        const auto r = ftlc({"-std=c++23", "-fmodules", "-MMD", "-x", "c++", "-c", unit, "-o", object});
        expect(fatal(e2e::succeeded(r))) << [&] { return unit + ": " + r.err; };
    }

    std::string interface() const { return read(dir / "gcm.cache" / "m.gcm"); }

    e2e::outcome link() const { return ftlc({"m.o", "main.o", "-o", "app"}); }

    std::string program() const {
        const auto r = link();
        expect(fatal(e2e::succeeded(r))) << r.err;
        return run({(dir / "app").string()}).out;
    }
};

// The same module and its importer in a directory of their own. Only the include directory is mapped to one name,
// as a build system's dependencies have theirs; the sources lie where they are.
struct Placed {
    fs::path dir;

    explicit Placed(std::string_view name) : dir(temp_dir() / name) {
        fs::create_directories(dir / "inc");
        dir = fs::canonical(dir);
        write(dir / "inc" / "seven.h", "inline int seven() { return 7; }\n");
        write(dir / "m.cppm", "module;\n#include \"seven.h\"\nexport module m;\n"
                              "export int base() { return seven(); }\nexport constexpr const char* file = __FILE__;\n");
        write(dir / "main.cpp", "#include <cstdio>\nimport m;\nint main() { std::printf(\"%d %s\\n\", base(), file); }\n");
    }

    void compile(const std::string& unit, const std::string& object) const {
        const auto r = e2e::run({.argv = {e2e::program("ftlc"), "-std=c++23", "-fmodules",
                                          "-ffile-prefix-map=" + (dir / "inc").string() + "=/inc", "-I", (dir / "inc").string(),
                                          "-x", "c++", "-c", (dir / unit).string(), "-o", object},
                                 .cwd = dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
        expect(fatal(e2e::succeeded(r))) << [&] { return unit + ": " + r.err; };
    }
};

}  // namespace

E2E interfaces{"compiled interfaces", [] {
    "bodies, comments and the private fragment leave the interface as it was"_test = [] {
        const Tree tree("interface-bodies");
        const std::string first = tree.interface();
        expect(eq(tree.program(), std::string("1 2 3\n")));
        write(tree.dir / "m.cppm", bodies);
        tree.compile("m.cppm", "m.o");
        expect(tree.interface() == first) << "the interface changed:\n" << tree.interface();
        expect(eq(tree.program(), std::string("101 4 4\n"))) << "with the importer's object from before";
    };
    "the objects of std do not set the program's optimization level"_test = [] {
        const Tree tree("interface-std-level");
        write(tree.dir / "std.cppm", "export module std;\n");
        write(tree.dir / "level.cpp", "import std;\nint main() {\n#ifdef __OPTIMIZE__\n    std::puts(\"optimized\");\n"
                                      "#else\n    std::puts(\"not optimized\");\n#endif\n}\n");
        expect(fatal(e2e::succeeded(tree.ftlc({"-std=c++23", "-fmodules", "-O2", "-x", "c++", "-c", "std.cppm", "-o", "std.o"}))));
        expect(fatal(e2e::succeeded(tree.ftlc({"-std=c++23", "-fmodules", "-O0", "-c", "level.cpp", "-o", "level.o"}))));
        const auto level = [&](std::vector<std::string> link) {
            link.insert(link.end(), {"level.o", "std.o", "-o", "level"});
            const auto r = tree.ftlc(std::move(link));
            expect(fatal(e2e::succeeded(r))) << r.err;
            return tree.run({(tree.dir / "level").string()}).out;
        };
        expect(eq(level({}), std::string("not optimized\n")));
        expect(eq(level({"-O2"}), std::string("optimized\n"))) << "the link's own -O still counts";
    };
    "a changed declaration changes it and stops the link"_test = [] {
        const Tree tree("interface-declarations");
        const std::string first = tree.interface();
        write(tree.dir / "m.cppm", declarations);
        tree.compile("m.cppm", "m.o");
        expect(tree.interface() != first);
        const auto r = tree.link();
        expect(r.status != 0 && r.err.contains("compile it again")) << r.err;
        tree.compile("main.cpp", "main.o");
        expect(eq(tree.program(), std::string("1 2 3\n")));
    };
    "the same interface built elsewhere keeps its identity"_test = [] {
        const Placed here("interface-here"), there("interface-there");
        here.compile("m.cppm", "m.o");
        here.compile("main.cpp", "main.o");
        there.compile("m.cppm", "m.o");
        const auto linked = e2e::run({.argv = {e2e::program("ftlc"), (there.dir / "m.o").string(), "main.o", "-o", "app"},
                                      .cwd = here.dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
        expect(fatal(e2e::succeeded(linked))) << linked.err;
        expect(eq(e2e::run({.argv = {(here.dir / "app").string()}, .cwd = here.dir, .timeout = 120s}).out,
                  "7 " + (there.dir / "m.cppm").string() + "\n"));
    };
    "dependency files name the interface, not its source"_test = [] {
        const Tree tree("interface-depfile");
        const std::string depends = read(tree.dir / "main.d");
        expect(depends.contains("gcm.cache/m.gcm") && !depends.contains("m.cppm")) << depends;
    };
    "an importer's diagnostics give the lines of the source as it is"_test = [] {
        const Tree tree("interface-lines");
        write(tree.dir / "m.cppm", bodies);
        tree.compile("m.cppm", "m.o");
        write(tree.dir / "wrong.cpp", "import m;\nint main() { return S().get(1); }\n");
        const auto r = tree.ftlc({"-std=c++23", "-fmodules", "-c", "wrong.cpp", "-o", "wrong.o"});
        expect(r.status != 0 && r.err.contains("11 │     int get() const")) << r.err;
    };
}};
