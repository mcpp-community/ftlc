// A function pointer handed to assembly that calls or jumps through it is a code address there, although FTLC's
// function pointers are ids everywhere else. A pointer the assembly hands back can be called, too.
import std;
import mcpplibs.mtest;
import mcpplibs.mtest.e2e;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view assembly = R"(	.text
	.globl	apply
apply:                          # long apply(long (*f)(long), long v)
	movq	%rdi, %rax
	movq	%rsi, %rdi
	jmp	*%rax
	.globl	apply_twice
apply_twice:                    # long apply_twice(long (*f)(long), long v)
	pushq	%rbx
	movq	%rdi, %rbx
	movq	%rsi, %rdi
	call	*%rbx
	movq	%rax, %rdi
	call	*%rbx
	popq	%rbx
	ret
	.globl	store_with
store_with:                     # void store_with(void (*f)(int*, int), int* p, int v)
	movq	%rdi, %rax
	movq	%rsi, %rdi
	movq	%rdx, %rsi
	jmp	*%rax
	.globl	is_null
is_null:                        # long is_null(void (*f)())
	xorl	%eax, %eax
	testq	%rdi, %rdi
	sete	%al
	ret
	.globl	same
same:                           # long (*same(long (*f)(long)))(long)
	movq	%rdi, %rax
	ret
)";

constexpr std::string_view source = R"(#include <cstdio>
using Step = long (*)(long);
extern "C" long apply(Step f, long v);
extern "C" long apply_twice(Step f, long v);
extern "C" void store_with(void (*f)(int*, int), int* p, int v);
extern "C" long is_null(void (*f)());
extern "C" Step same(Step f);

static long add_one(long v) { return v + 1; }
template <int N> long add(long v) { return v + N; }  // this instance is used by the assembly only
struct S { static long tenfold(long v) { return v * 10; } };
static void store(int* p, int v) { *p = v; }

int main(int argc, char**) {
    int stored = 0;
    store_with(store, &stored, 7);
    Step chosen = argc > 1 ? add<2> : add_one;
    std::printf("%ld %ld %ld %ld %d\n", apply(add_one, 4), apply(add<100>, 1), apply(S::tenfold, 3),
                apply([](long v) { return v - 1; }, 9), stored);
    std::printf("%ld %ld\n", is_null(nullptr), is_null([] {}));
    std::printf("%ld %ld %ld\n", apply_twice(chosen, 40), same(chosen)(10), chosen(1));
}
)";

constexpr std::string_view expected = "5 101 30 8 7\n1 0\n42 11 2\n";

void write(const fs::path& path, std::string_view text) { std::ofstream(path, std::ios::binary) << text; }

struct Tree {
    fs::path dir;

    explicit Tree(std::string_view name) : dir(temp_dir() / name) {
        fs::create_directories(dir);
        write(dir / "calls.s", assembly);
        write(dir / "main.cpp", source);
    }

    e2e::outcome run(std::vector<std::string> argv) const {
        return e2e::run({.argv = std::move(argv), .cwd = dir, .env = {{"FTLC_NOCACHE", "1"}}, .timeout = 120s});
    }

    void ftlc(std::vector<std::string> arguments) const {
        arguments.insert(arguments.begin(), e2e::program("ftlc"));
        const auto r = run(std::move(arguments));
        expect(fatal(e2e::succeeded(r))) << r.err;
    }
};

}  // namespace

E2E function_pointers{"function pointers given to assembly", [] {
#if defined(__x86_64__)
    "compiled and linked at once"_test = [] {
        const Tree tree("asm-pointers");
        tree.ftlc({"-std=c++23", "main.cpp", "calls.s", "-o", "app"});
        expect(eq(tree.run({(tree.dir / "app").string()}).out, std::string(expected)));
    };
    "compiled apart, then linked without optimization"_test = [] {
        const Tree tree("asm-pointers-apart");
        tree.ftlc({"-std=c++23", "-O0", "-c", "main.cpp", "-o", "main.o"});
        tree.ftlc({"-O0", "-c", "calls.s", "-o", "calls.o"});
        tree.ftlc({"-O0", "main.o", "calls.o", "-o", "app"});
        expect(eq(tree.run({(tree.dir / "app").string()}).out, std::string(expected)));
    };
#endif
}};
