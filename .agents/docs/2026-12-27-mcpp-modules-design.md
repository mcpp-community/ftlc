# FTLC 迁移到 mcpp + C++ Modules：设计方案

**日期：** 2026-12-27 · **状态：** 实施中 · **基线：** `9100b97`（FTLC 0.4.25）
**配套：** [实施计划](2026-12-27-mcpp-modules-implementation-plan.md) · [FTLC 模块支持验证补丁](2026-12-27-ftlc-module-spike.patch)

## 0. 要点

1. **三个阶段：** ① FTLC 支持具名模块；② FTLC 源码迁移到 C++ Modules + mcpp；③ mcpp + FTLC + C++ Modules 自举。
2. **FTLC 作为 mcpp 的自定义工具链**（`[toolchain] default = { path = ... }`），实测可行，只缺驱动层的少量选项。
3. **同一套源码也由 GCC / LLVM 经 mcpp 原生构建**，负责合规校验、IDE 和从零引导。
4. **头文件全部换成模块**，唯一例外是公开插件 API 的注册宏头。
5. **宏尽量换成 `constexpr` / `consteval`**；生成枚举值或结构体成员的 X-macro 限定在单个模块单元内。
6. **验收靠差分**：同一后端下，新旧编译器对同一批输入的输出必须逐字节一致。

## 1. 需求与验收指标

| 编号 | 需求 |
|---|---|
| R1 | 用 mcpp 构建（允许 `build.mcpp`），GCC 16.1 或 LLVM 23 |
| R2 | 项目头文件换成 C++ Modules |
| R3 | 项目里的宏尽量换成 `constexpr` 变量或函数 |
| R4 | 保持 FTLC 的构建速度 |

R4 有两种读法，本方案两项都当硬指标：FTLC **作为编译器**的速度，以及**构建 FTLC 本身**的耗时。

| 指标 | 现状实测（本机 32 核） | 目标 |
|---|---|---|
| FTLC 编译自身 | 2.6–2.7 s | ≤ 基线 × 1.10（FTLC 工具链全量构建） |
| 发布版编译用户程序 | `iostream`+`map` 小程序中位 14 ms | ≤ 基线 × 1.05 |
| GCC / LLVM 全量构建（unity，经 mcpp） | GCC `-O2` 4 分 59 秒；LLVM 2 分 27 秒 | 不慢于现状 |
| GCC / LLVM 改一个实现单元 | 等于全量 | 只重编该单元再链接 |

模块化之后两种工具链的实际耗时**尚未测量**，试点任务里给第一个数字。GCC / LLVM 达不到 FTLC 的秒级速度，秒级指标只由 FTLC 承担。

**非目标：** 改编译器优化；模块化 `src/rt`（它是用户程序的标准库，作为数据嵌入，其宏属于语言标准）；与 GCC / Clang 的 BMI 互通。

## 2. 现状（实测）

| 项目 | 事实 |
|---|---|
| 构建 | 单一翻译单元 `src/unity.cpp`；先跑代码生成器 `mkembed`、`mkimage` |
| 自举 | `stage2 == stage3`；按 `docs/build.md` 可复现官方 SHA-256 |
| 模块 | 只认 `import std;` / `import std.compat;`：文本扫描后纳入全部标准库头 |
| 多文件编译 | 合并成一条 token 流，用 `__ftl_tu_end` 分隔，单元结束时撤销该单元的局部名字；宏按文件隔离，**头文件声明会跨单元泄漏** |
| 自包含性 | 102 个 `.cpp` 中只有 39 个能单独通过 GCC 语法检查 |
| 被其他文件调用的内部链接函数 | 1558 个：`Parser` 成员 1074、其中的 lambda 与 `FuncGen` 的 lambda 202、`FuncGen` 成员 20、其他匿名命名空间实体 127、其他 lambda 119、`static` 函数 16 |
| 匿名命名空间的头文件 | 5 个：`parser_impl.h`、`ir/util.h`、`isa.h`、`isa_bits.h`、`diag_state.h` |
| `#define`（不含 `src/rt`） | 100 处 |
| `.cpp` 互相 `#include` | 例如 `lexer → preprocess → lexer_raw → predef → plugin` |
| 宿主编译器相关性 | GCC 编出的 `ftlc` 与自举版输出一致；LLVM 编出的在训练样本上 101/102 一致（`containers.cpp -O3` 不同），第二代收敛 |

`Parser` 和 `FuncGen` 写在匿名命名空间里，是 1558 个里 1296 个的成因，改法很小；其余约 260 个要逐个核对、补声明。

## 3. 总体架构

```
              同一套模块源码 src/**/*.cppm, *.cpp  +  mcpp.toml
        ┌────────────────────────┴────────────────────────┐
  FTLC 作 mcpp 自定义工具链                        GCC 16.1 / LLVM 23
  -c 解析检查，链接时整程序编译                    原生模块构建
  发布二进制与自举（阶段 3）                       合规校验 / clangd / 引导
        └────────────────────────┬────────────────────────┘
                差分验证：同后端新旧输出逐字节一致
```

### 3.1 FTLC 作 mcpp 工具链

工具链目录：

```
<tree>/bin/g++, gcc                     → ftlc（按程序名进入 GCC 驱动身份）
<tree>/include/c++/16.2.0/bits/std.cc   内容为 `export module std;`
```

用法：`[toolchain] default = { path = "<tree>" }` 或环境变量 `MCPP_TOOLCHAIN=path:<tree>`。

已实现并实测：模块工程经 mcpp 构建 0.5 s、增量约 0.25 s；FTLC 自身（unity）经 mcpp 用 FTLC 构建约 5 s，产物与基线输出 103/103 一致、自编译耗时 0.99×。需要补的都在驱动层：

| mcpp 的调用 | FTLC 现状 | 处理 |
|---|---|---|
| `--version` 首行须含 `g++` / `gcc` | `ftlc 0.4.25` | 以 `g++` 名调用时改答 |
| `-dumpmachine` | 答 `x86_64-linux-gnu`，mcpp 随之要求内核头和 glibc | 以 `g++` 名调用时答 `x86_64-linux-musl` |
| `-print-sysroot`、`-isysroot`、`-dumpdir`、`-dumpbase`、`-gsplit-dwarf` | 拒绝 | 接受 |
| 链接时的 `-B`、`-static-libstdc++`、`-Wl,-rpath` 等 | 拒绝 | 接受并忽略 |
| `-fmodules` | 拒绝 | 开启模块支持 |
| `-###`、`-shared` 能力探测 | 拒绝 | 保持拒绝，mcpp 自动退化 |
| `-fdeps-*` 扫描 | 只写空规则 | 写出 `provides` / `requires` |
| `-idirafter` 目录 | 盖过内置头（mcpp 借它传 glibc 头） | 排到内置头之后，与 GCC 一致 |

身份只由程序名决定；以 `ftlc` 调用时行为不变。

### 3.2 分离编译（已实现）

FTLC 的 `-c` 目标文件本来就不含机器码，而是一份**单元记录**（源文件、选项、头文件摘要、定义与未定义的符号），链接时把全部单元一起整程序编译。模块直接套用这个模型：

- **BMI 就是接口单元的单元记录**，写到 mapper 指定处或 `gcm.cache/<模块名>.gcm`。
- **`-c` 导入方**：读入所导入接口的记录，排在本单元前面一起解析；只为本单元写记录。
- **链接**：按模块依赖对单元排序，整程序编译。每个单元只编一次代码。
- **静态库**：记录里把 `module:名字` 记作定义或未定义符号，成员选择自然跟随导入关系。

优化质量和链接耗时与现有的整程序编译相同。代价只在 `-c`：每个单元要重新解析它的导入闭包。

### 3.3 GCC / LLVM 后端

`build.mcpp` 做四件事：

1. 用 host tool `mkembed`、`mkimage`（`mcpp::dep_bin`）生成嵌入数据。
2. 生成配置模块 `ftlc.config`（§6）。
3. 按目标架构和系统选择源文件。
4. 设置链接形态（`x86_64-linux-musl` 静态）。

`release` 配置开 `lto = true`，补回拆单元后丢失的跨单元内联。打包版 GCC 是否带 LTO 插件需确认。

`mkimage` 依赖 `ftlc.base` 和 `ftlc.lex`，这两个模块要能被 host tool 包单独引用。mcpp 包的 `main` 可以指向包目录外的相对路径（单文件已验证，通配符待验证）。

### 3.4 引导链

```
GCC/LLVM ──mcpp──> ftlc ──mcpp + ftlc 工具链──> stage2 ──同样──> stage3     要求 stage2 == stage3
```

不依赖任何预编译二进制。今天已验证：GCC 编出的编译器再编 FTLC，与自举的 `stage2` 逐字节一致。日常开发可用固定版本的发布二进制当种子。

## 4. 模块划分

| 模块 | 内容 | 规模（行） | 依赖 |
|---|---|---|---|
| `ftlc.config` | 生成：目标、开关、摘要 | 生成 | 无 |
| `ftlc.base` | `support/*`、`targets.h`、`version.h` | 5.6k | config |
| `ftlc.x64enc` | `arch/x64/x64_asm.h` | 0.6k | base |
| `ftlc.lex` | 词法、预处理、预定义、libimage、插件注册与 API、`hooks.h`、`intarith.h` | 12.6k | base |
| `ftlc.ir` | `ir/*`（不含 lower）、`isa_bits.h`、`facts` | 39.7k | base, lex |
| `ftlc.front` | parser、sema、诊断、lint、插件桥接、`att_asm`、`include_report` | 91.9k | base, lex, x64enc, ir |
| `ftlc.lower` | `ir/lower`、`host_names` | 3.4k | front, ir |
| `ftlc.codegen` | `backend/`、`arch/`、`os/` | 20.2k | ir, front, x64enc |
| `ftlc.driver` | `driver/*`、`main`、生成的嵌入数据 | 5.9k | 全部 |

```
base ─┬─> x64enc ───────────────┐
      └─> lex ──> ir ──> front ─┼─> lower ───┐
                                └─> codegen ─┴─> driver
```

按层分大模块，而不是一个文件一个模块：`Parser` 一个类的方法分布在 20 多个 `.cpp` 里，只能是“一个内部分区声明类，多个实现单元定义方法”。

**要先消除的反向依赖**（由调用图和 include 图得出；类型和变量依赖未覆盖，以编译为准）：

| 反向依赖 | 处理 |
|---|---|
| lex → front：`hook_name`、`int_op`，`preprocess.cpp` 包含 `ast.h` | `hooks.h`、`intarith.h` 归入 lex；核查 `ast.h` 的用途 |
| front → codegen：`att_asm.cpp` 用 `x64_asm.h` | 独立为 `ftlc.x64enc` |
| ir → codegen：`driver/facts.cpp` 调 `code_facts` | 拆分 facts，机器码部分归 codegen |
| ir → codegen：`ir/pipeline.cpp` 包含 `arch/wasm/structure.h` | 改为由 codegen 注入的接口 |

## 5. 源码规范

### 5.1 三种单元

```cpp
// ① 主接口 front/front.cppm
export module ftlc.front;
export import :ast;
export import :lexer_setup;

// ② 分区（原头文件）front/ast.cppm；不导出的内部分区写 module ftlc.front:parser_impl;
module;
#include <cerrno>                 // 只有需要宏的头放在全局模块片段
export module ftlc.front:ast;
import std;
import ftlc.base;
export namespace Ftl { struct Type; /* … */ }

// ③ 实现单元（原 .cpp，文件名不变）front/sema_deduce.cpp
module ftlc.front;
import :parser_impl;
import std;
namespace Ftl { /* … */ }
```

单文件叶子模块按 mcpp 惯例写成一个 `.cppm` 加 `module :private;`。

### 5.2 实测约束

| 写法 | GCC 16.1 | LLVM 23.1.6 | 规则 |
|---|---|---|---|
| `#if` 里写 `module` 声明 | 接受 | **拒绝** | 模块声明一律无条件 |
| `module :private;`（经 mcpp） | 可用（mcpp 拆成独立单元） | 可用 | 只用于单单元模块 |
| 同上，且接口部分有 `#include`/`#define` | **失败**（`module already declared`） | 可用 | 私有片段之前不写预处理指令 |
| 导出的内联函数引用匿名命名空间实体 | 报错 | 警告 | 接口和模板不用 TU 局部实体 |
| 跨模块前向声明后定义 | 报错 | 报错 | 前向声明只在模块内 |
| `export extern "C++"` | 可用 | 可用 | 过渡期使用，实体仍属全局模块 |

此外，带分区或实现单元的模块按语言规则不能使用私有片段。

### 5.3 其他

- 保留目录和主文件名（`front/ast.h` → `front/ast.cppm`），让 git 能识别改名。
- 默认 `import std;`。FTLC 实测它与按需 `#include` 耗时相同（101 单元：0.39 s 对 0.39 s）。
- `errno`、`INT_MAX`、`assert` 这类宏仍需在全局模块片段里 `#include`。FTLC 的 `import std;` 会泄漏宏，漏写只有 GCC/LLVM 能发现。
- 生成的 `runtime_embed.cpp`、`libimage_embed.cpp` 改为由生成器写出 `module ftlc.driver;` 开头。

## 6. 宏治理

| 类别 | 数量 | 替换方式 |
|---|---|---|
| 函数式表达式（多为操作码位集合，如 `FTL_COMM(b)`） | 44 | `consteval` 函数 + `inline constexpr` 变量 |
| 常量 | 4 | `inline constexpr` |
| 目标与配置开关（`FTL_ARCH_*`、`FTL_OS_*`、`FTL_CHECKED` 等） | 定义 7，条件引用约 135 | `ftlc.config` + `if constexpr`；无法跨目标编译的分支改为按目标选源文件 |
| X-macro 及辅助（关键字、符号、hook、IR 操作码、告警、状态字段） | 约 40 | 纯数据表改 `constexpr` 数组；生成枚举值的保留在单元内；生成结构体成员的（`FTL_SAVED_STATE` 等）改为结构体 |
| 插件注册（`FTLC_PLUGIN` 及记号拼接，依赖 `__COUNTER__`） | 4 | 保留，作为唯一的宏头 |

```cpp
// 生成的 ftlc.config
export module ftlc.config;
export namespace Ftl::config {
    enum class Arch { X64, A64, Wasm32, Wasm64 };
    inline constexpr Arch arch    = Arch::X64;
    inline constexpr bool checked = false;
    inline constexpr bool plugins = false;
}
```

`FTL_CHECKED` 占条件引用的 51 处，并且 `codegen_check.h` 是在 `class FuncGen` 体内 `#include` 的，需要改成基类或成员对象。改之前先确认 checked 构建现在能编过（本次未试）。

## 7. FTLC 的模块支持（阶段 1）

### 7.1 现状

已实现（见 PR）：模块语法、按导入排序、BMI 与 mapper、P1689 扫描、工具链身份。测试在 `tests/cppiso/`（按标准条款分目录）：同一批用例用 FTLC（单命令乱序、逐个 `-c`）、GCC 直接编译、mcpp 配 FTLC / GCC / LLVM 构建，38/38 通过。原型阶段另测过：101 个模块单元与单文件编译耗时无可测差异。

接口单元的声明在单元结束后保留给后面的单元，因此无需单独处理“导入”的可见性。

### 7.2 两种编译方式

| 方式 | 命令 | 顺序与可见性 |
|---|---|---|
| 整程序 | `ftlc -fmodules a.cppm b.cpp -o x` | 驱动扫描模块声明并拓扑排序；`import` 决定可见性 |
| 分离 | `g++ -fmodules -c`（mcpp 调用） | 经 BMI / mapper 只加载导入闭包 |

### 7.3 开关

模块支持由 `-fmodules` 开启（沿用 GCC 的名字，`-fmodules-ts` 同义）。不带开关时行为与现在一致。

### 7.4 语义边界

先做**宽松子集**：接受合法的模块程序，不强制 `export` 可见性和模块链接。具体限制：

- 未导出的名字，导入方仍可能看到；两个模块的同名未导出实体会冲突。
- 模块名不进入符号修饰，FTLC 的目标文件不能与 GCC / Clang 跨模块边界混合链接。
- 模块级动态初始化按链接顺序执行（mcpp 按拓扑序给出链接顺序）。

违规代码由 GCC / LLVM 在 CI 里拦截；完整语义另立任务。

## 8. 验证

| 门 | 内容 |
|---|---|
| G1 差分 | 候选与参照由**同一后端**构建，编译语料（`src/tools/train` 的 102 组、插件示例、冻结的 0.4.25 源码），输出逐字节一致 |
| G2 不动点 | `stage2 == stage3` |
| G3 合规 | GCC 16.1 与 LLVM 23 的模块构建都通过 |
| G4 速度 | §1 的指标，与同机参照比较 |

参照固定为 `9100b97` 的 unity 构建。`checksums.txt` 不再能作为验收依据：`src/` 下任何改动都会改变内嵌的源码摘要（实测摘要变化不影响编译输出）。

## 9. 风险

| 风险 | 对策 |
|---|---|
| FTLC 模块支持在真实代码上暴露更多问题 | F 完成后先拿 `ftlc.base` 试点，再批量转换 |
| GCC 16.1 模块缺陷 | 试点同时跑 GCC 和 LLVM；必要时合并分区 |
| 去掉匿名命名空间、拆单元影响编译器性能 | G4；GCC / LLVM 后端开 LTO，FTLC 实测 |
| `parser_impl` 分区一改，整个 front 要重编 | 接受；之后可按需拆分 `Parser` |
| 与上游分叉 | 上游 25 小时发了 4 版，每版改 41–58 个文件；头文件改名后合并必然冲突 |
| fork 的 `release.yml` 在 push `master` 时发布版本：只改文档会照常发布，改了 `src/` 则校验和失败。fork 目前没有登记任何 workflow，启用 Actions 后生效 | M0-1 先改 |
| 名称 | `readme.md` 写明 FTLC 是 Rysana 的商标，修改版请换名；对外分发前要处理 |

## 10. 默认决策（评审时可推翻）

| 编号 | 问题 | 建议 |
|---|---|---|
| D-A | 与上游的关系：硬分叉，还是持续跟踪 | 硬分叉（R2 与跟踪基本不兼容）；M1 的清理可以向上游提 |
| D-B | 发布二进制由哪个后端产出 | FTLC，保留自举和可复现性 |
| D-C | 种子从哪来 | 默认由 GCC / LLVM 从源码引导；固定版本二进制作为可选加速 |
| D-D | FTLC 模块支持是否默认开启 | 放在 `-fmodules` 后面 |
| D-E | 宏的保留范围 | 插件注册宏头 + 生成枚举值的 X-macro |
| D-F | R4 是否两项指标都要 | 两项都要；若只要编译器速度，F 可以后移 |
