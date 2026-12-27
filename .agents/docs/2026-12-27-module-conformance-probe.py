#!/usr/bin/env python3
"""Probe FTLC's conformance to the C++23 module rules, with GCC and Clang as checks of the expectations.

  module-conformance-probe.py FTLC [--gxx G++] [--clang CLANG++]

Each case states one rule and whether a conforming compiler runs it or rejects it. A rejection counts only
when the diagnostic is in the file that breaks the rule. Named modules only: header units are out of scope.
"""
import argparse, concurrent.futures, os, pathlib, re, subprocess, tempfile

C = {}
def case(name, rule, expect, *units): C[name] = (rule, expect, list(units))
I = lambda t: ("m.cppm", t)
M = lambda t: ("main.cpp", t)
case("vis-unexported", "[module.interface] 未导出的名字对导入方不可见", "reject",
     I("export module m;\nint hidden() { return 0; }\nexport int f() { return 0; }\n"), M("import m;\nint main() { return hidden(); }\n"))
case("vis-unexported-type", "未导出的类型名对导入方不可见", "reject",
     I("export module m;\nstruct Hidden { int x = 0; };\nexport int f() { return 0; }\n"), M("import m;\nint main() { Hidden h; return h.x; }\n"))
case("vis-reachable", "[module.reach] 经导出函数返回的未导出类型可达，可用其成员", "run",
     I("export module m;\nstruct R { int x = 0; };\nexport R get() { return {}; }\n"), M("import m;\nint main() { return get().x; }\n"))
case("vis-impl-unit", "实现单元看得到接口里未导出的名字", "run",
     I("export module m;\nint helper() { return 0; }\nexport int f();\n"), ("impl.cpp", "module m;\nint f() { return helper(); }\n"), M("import m;\nint main() { return f(); }\n"))
case("import-not-reexported", "非 export 的 import 不向导入方传递名字", "reject",
     ("a.cppm", "export module a;\nexport int fa() { return 0; }\n"), ("b.cppm", "export module b;\nimport a;\nexport int fb() { return fa(); }\n"),
     M("import b;\nint main() { return fa(); }\n"))
case("export-import", "export import 传递名字", "run",
     ("a.cppm", "export module a;\nexport int fa() { return 0; }\n"), ("b.cppm", "export module b;\nexport import a;\n"), M("import b;\nint main() { return fa(); }\n"))
case("link-same-name", "[basic.link] 两个模块的未导出同名函数互不冲突（模块链接）", "run",
     ("a.cppm", "export module a;\nint helper() { return 1; }\nexport int fa() { return helper(); }\n"),
     ("b.cppm", "export module b;\nint helper() { return 2; }\nexport int fb() { return helper(); }\n"),
     M("import a;\nimport b;\nint main() { return fa() + fb() - 3; }\n"))
case("link-same-class", "两个模块的未导出同名类是不同类型", "run",
     ("a.cppm", "export module a;\nstruct S { int v = 1; };\nexport int fa() { return S{}.v; }\n"),
     ("b.cppm", "export module b;\nstruct S { long w = 2, z = 0; };\nexport int fb() { return int(S{}.w); }\n"),
     M("import a;\nimport b;\nint main() { return fa() + fb() - 3; }\n"))
case("link-global-same-name", "模块内名字与非模块单元的全局同名函数互不冲突", "run",
     I("export module m;\nint helper() { return 1; }\nexport int f() { return helper(); }\n"), ("other.cpp", "int helper() { return 5; }\nint g() { return helper(); }\n"),
     M("import m;\nint g();\nint main() { return f() + g() - 6; }\n"))
case("static-in-partition", "分区里的 static 函数可被类内成员函数使用", "run",
     ("p.cppm", "export module m:p;\nstatic int low() { return 0; }\nexport struct S { int f() { return low(); } };\n"),
     I("export module m;\nexport import :p;\n"), M("import m;\nint main() { return S{}.f(); }\n"))
case("const-linkage", "接口里的 const 变量可被导入方使用", "run",
     I("export module m;\nexport constexpr int N = 0;\n"), M("import m;\nint main() { return N; }\n"))
case("gmf-not-visible", "全局模块片段里的名字对导入方不可见", "reject",
     ("h.h", "inline int from_header() { return 0; }\n"), I("module;\n#include \"h.h\"\nexport module m;\nexport int f() { return from_header(); }\n"),
     M("import m;\nint main() { return from_header(); }\n"))
case("gmf-no-leak-tags", "全局模块片段的类型不影响其他单元单独包含同一头文件", "run",
     ("h.h", "struct Ctx { int a; };\n"), I("module;\n#include \"h.h\"\nexport module m;\nexport int f() { Ctx c{0}; return c.a; }\n"),
     ("other.c", "#include \"h.h\"\nint g(void) { struct Ctx c = {0}; return c.a; }\n"),
     M("import m;\nextern \"C\" int g(void);\nint main() { return f() + g(); }\n"))
case("gmf-macro-private", "接口里的宏不传给导入方", "run",
     I("export module m;\n#define LEAK 1\nexport int f() { return 0; }\n"), M("import m;\n#ifdef LEAK\n#error macro leaked\n#endif\nint main() { return f(); }\n"))
case("private-fragment", "[module.private.frag] 私有片段里的定义对导入方不可达", "reject",
     I("export module m;\nexport struct S;\nexport S* make();\nmodule :private;\nstruct S { int x; };\nS* make() { static S s{0}; return &s; }\n"),
     M("import m;\nint main() { return make()->x; }\n"))
case("partition-from-outside", "模块外不能导入其分区", "reject",
     ("p.cppm", "export module m:p;\nexport int fp() { return 0; }\n"), I("export module m;\nexport import :p;\n"), M("import m:p;\nint main() { return fp(); }\n"))
case("impl-partition", "实现分区的名字对同模块单元可见", "run",
     ("p.cppm", "module m:detail;\nint secret() { return 0; }\n"), I("export module m;\nimport :detail;\nexport int f();\n"),
     ("impl.cpp", "module m;\nimport :detail;\nint f() { return secret(); }\n"), M("import m;\nint main() { return f(); }\n"))
case("export-static", "[module.interface] 不能导出内部链接实体", "reject",
     I("export module m;\nexport static int f() { return 0; }\n"), M("import m;\nint main() { return f(); }\n"))
case("export-in-impl", "实现单元里不能写 export", "reject",
     I("export module m;\nexport int f();\n"), ("impl.cpp", "module m;\nexport int g() { return 0; }\nint f() { return g(); }\n"), M("import m;\nint main() { return f(); }\n"))
case("export-outside-module", "非模块单元里不能写 export", "reject", M("export int f() { return 0; }\nint main() { return f(); }\n"))
case("import-late", "import 必须在其他声明之前（模块单元内）", "reject",
     ("a.cppm", "export module a;\nexport int fa() { return 0; }\n"), I("export module m;\nexport int f() { return 0; }\nimport a;\n"), M("import m;\nint main() { return f(); }\n"))
case("template-adl", "[module.context] 模块模板经 ADL 找到导入方的函数", "run",
     I("export module m;\nexport template <class T> int call(T t) { return look(t); }\n"),
     M("import m;\nnamespace u { struct X {}; int look(X) { return 0; } }\nint main() { return call(u::X{}); }\n"))
case("template-no-leak", "模板不能靠普通查找找到导入方的名字", "reject",
     I("export module m;\nexport template <class T> int call(T t) { return look(t); }\n"),
     M("import m;\nint look(int) { return 0; }\nint main() { return call(0); }\n"))
case("template-internal-helper", "导入方实例化的模板使用模块链接的辅助函数", "run",
     I("export module m;\nint helper() { return 0; }\nexport template <class T> int call(T) { return helper(); }\n"), M("import m;\nint main() { return call(1); }\n"))
case("template-helper-clash", "模板内的辅助函数不受导入方同名函数干扰", "run",
     I("export module m;\nint helper(long) { return 0; }\nexport template <class T> int call(T t) { return helper(t); }\n"),
     M("import m;\nint helper(int) { return 7; }\nint main() { return call(1); }\n"))
case("using-global-variable", "export using ::变量", "run",
     ("h.h", "extern const char ident[];\ninline const char ident[] = \"\";\n"), I("module;\n#include \"h.h\"\nexport module m;\nexport using ::ident;\n"),
     M("import m;\nint main() { return ident[0]; }\n"))
case("using-global-function", "export using ::函数 与类型", "run",
     ("h.h", "struct T { int v; };\ninline int tv(T t) { return t.v; }\n"), I("module;\n#include \"h.h\"\nexport module m;\nexport using ::T;\nexport using ::tv;\n"),
     M("import m;\nint main() { return tv(T{0}); }\n"))
case("enum-anon", "导出的无名枚举的枚举项可见", "run",
     I("export module m;\nexport namespace n { enum { Base = 0 }; }\n"), M("import m;\nint main() { return n::Base; }\n"))
case("std-no-global", "import std 不导出全局命名空间的 C 名字", "reject", M("import std;\nint main() { ::printf(\"\"); }\n"))
case("std-no-macro", "import std 不导出宏", "reject", M("import std;\nint main() { return INT_MAX > 0 ? 0 : 1; }\n"))
case("std-compat-no-macro", "import std.compat 不导出宏", "reject", M("import std.compat;\nint main() { errno = 0; return errno; }\n"))
case("std-compat-global", "import std.compat 导出全局 C 名字", "run", M("import std.compat;\nint main() { return int(::strlen(\"\")); }\n"))
case("default-arg-context", "默认实参在声明处查找", "run",
     I("export module m;\nconstexpr int dflt = 0;\nexport int f(int v = dflt) { return v; }\n"), M("import m;\nint dflt = 9;\nint main() { return f(); }\n"))
case("dmi-context", "默认成员初始值在类处查找，不受使用处同名影响", "run",
     I("export module m;\nexport namespace n {\nenum class res { a, b };\nstruct P { res r = res::a; };\nint res(int);\n}\n"),
     M("import m;\nnamespace o { int res = 1; int main_() { n::P p; return int(p.r); } }\nint main() { return o::main_(); }\n"))
case("local-alias-member", "局部类成员看得到外层函数的命名空间别名（非模块规则）", "run",
     M("namespace a { int v = 0; }\nint main() { namespace b = a; struct C { int get() { return b::v; } }; return C{}.get(); }\n"))

env = dict(os.environ, FTLC_NOCACHE="1")
def run(cmd, d): return subprocess.run(cmd, cwd=d, env=env, capture_output=True, text=True, timeout=200)
AT = {"export-static": "m.cppm", "export-in-impl": "impl.cpp", "import-late": "m.cppm", "template-no-leak": "m.cppm"}
def modname(text):
    m = re.search(r"^(export )?module ([\w.:]+);", text, re.M)
    return (m.group(2), bool(m.group(1))) if m else (None, False)
def steps(compiler, units):
    src = [(f, t) for f, t in units if not f.endswith(".h")]
    out, objs = [], []
    if compiler == "ftlc":
        return [[FTLC, "-fmodules", "-std=c++23", *[f for f, _ in src], "-o", "a.out"]]
    for f, t in src:
        name, exp = modname(t); o = f + ".o"; objs.append(o)
        if f.endswith(".c"):
            out.append([compiler.replace("g++", "gcc") if "g++" in compiler and "clang" not in compiler else compiler.replace("clang++", "clang"), "-c", f, "-o", o]); continue
        if "clang" in compiler:
            flags = [compiler, "-std=c++23", "-fprebuilt-module-path=."]
            if name and (exp or ":" in name):
                pcm = name.replace(":", "-") + ".pcm"
                out.append([*flags, "-x", "c++-module", "--precompile", f, "-o", pcm]); out.append([*flags, "-c", pcm, "-o", o])
            else:
                out.append([*flags, "-c", f, "-o", o])
        else:
            out.append([compiler, "-std=c++23", "-fmodules", "-x", "c++", "-c", f, "-o", o])
            if re.search(r"^import std[;.]", t, re.M):
                out.insert(0, [compiler, "-std=c++23", "-fmodules", "-fsearch-include-path", "-c", "bits/std.cc"])
                if "std.compat" in t: out.insert(1, [compiler, "-std=c++23", "-fmodules", "-fsearch-include-path", "-c", "bits/std.compat.cc"])
    out.append([compiler, *objs, *(["-static"] if "clang" not in compiler else []), "-o", "a.out"])
    return out
def judge(compiler, name):
    rule, expect, units = C[name]
    if compiler == "clang" and any("import std" in t for _, t in units): return "n/a", ""
    with tempfile.TemporaryDirectory() as d:
        for f, t in units: pathlib.Path(d, f).write_text(t)
        for s in steps({"ftlc": "ftlc", "gcc": GXX, "clang": CLANG}[compiler], units):
            try: p = run(s, d)
            except subprocess.TimeoutExpired: return "timeout", ""
            if p.returncode:
                msg = next((l for l in p.stderr.splitlines() if "error" in l), p.stderr[-150:])
                if expect != "reject": return "REJECTS", msg
                at = AT.get(name, "main.cpp")
                here = any(": error" in l and re.match(rf"(.*/)?{re.escape(at)}[:(]", l) for l in p.stderr.splitlines())
                return ("ok" if here else "ELSEWHERE"), msg
        if expect == "reject": return "ACCEPTS", ""
        p = run(["./a.out"], d)
        return ("ok" if p.returncode == 0 else f"WRONG rc={p.returncode}"), ""
if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ftlc")
    parser.add_argument("--gxx")
    parser.add_argument("--clang")
    args = parser.parse_args()
    tools = {"ftlc": args.ftlc, "gcc": args.gxx, "clang": args.clang}
    tools = {k: str(pathlib.Path(v).resolve()) for k, v in tools.items() if v}
    FTLC, GXX, CLANG = tools["ftlc"], tools.get("gcc", ""), tools.get("clang", "")
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        res = {n: {c: ex.submit(judge, c, n) for c in tools} for n in C}
        res = {n: {c: f.result() for c, f in r.items()} for n, r in res.items()}
    print(f"{'case':26s} {'expect':7s} " + " ".join(f"{c:9s}" for c in tools))
    for n, r in res.items():
        print(f"{n:26s} {C[n][1]:7s} " + " ".join(f"{r[c][0]:9s}" for c in tools))
    for c in tools:
        bad = [n for n, r in res.items() if r[c][0] not in ("ok", "n/a")]
        print(f"{c}: {len(res) - len(bad)}/{len(res)} as expected")
    for n, r in res.items():
        for c in tools:
            if r[c][0] not in ("ok", "n/a"): print(f"  [{c}] {n}: {r[c][0]} -- {C[n][0]}")
