# FTLC 迁移到 mcpp + C++ Modules：设计方案

**日期：** 2026-12-27 · **状态：** 待评审 · **基线：** `9100b97`（FTLC 0.4.25）
**配套：** [实施计划](2026-12-27-mcpp-modules-implementation-plan.md) · [FTLC 模块支持验证补丁](2026-12-27-ftlc-module-spike.patch)

## 0. 要点

1. **一套模块源码，两个后端，都由 mcpp 驱动。** 快速后端用 `build.mcpp` 调 FTLC 编译，负责发布和保持秒级构建；标准后端由 mcpp 用 GCC / LLVM 原生构建模块，负责合规校验、IDE、增量开发和从零引导。
2. **先让 FTLC 支持具名模块，再转源码。** 否则源码一换成模块，FTLC 就编不了自己，只能退回分钟级构建。
3. **头文件全部换成模块**，唯一例外是公开插件 API 的注册宏头。
4. **宏尽量换成 `constexpr` / `consteval`**；生成枚举值或结构体成员的 X-macro 在 C++23 里无法替换，限定在单个模块单元内。
5. **验收靠差分**：同一后端下，新旧编译器对同一批输入的输出必须逐字节一致。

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
| FTLC 编译自身 | 2.6–2.7 s | ≤ 基线 × 1.10（快速后端） |
| 发布版编译用户程序 | `iostream`+`map` 小程序中位 14 ms | ≤ 基线 × 1.05 |
| 标准后端全量构建（unity，经 mcpp） | GCC `-O2` 4 分 59 秒；LLVM 2 分 27 秒 | 不慢于现状 |
| 标准后端改一个实现单元 | 等于全量 | 只重编该单元再链接 |

模块化之后标准后端的实际耗时**尚未测量**，试点任务里给第一个数字。标准后端达不到 FTLC 的秒级速度，秒级指标只由快速后端承担。

**非目标：** 改编译器行为或优化；模块化 `src/rt`（它是用户程序的标准库，作为数据嵌入，其宏属于语言标准）；让 mcpp 把 FTLC 当作原生工具链（需要 mcpp 引擎支持 BMI 协议）。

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
                        同一套模块源码  src/**/*.cppm, *.cpp
                       ┌──────────────┴───────────────┐
              快速后端 │                              │ 标准后端
      mcpp + build.mcpp action                 mcpp 原生模块构建
      seed ftlc 一次编全部单元                  GCC 16.1 / LLVM 23，BMI + 并行
      秒级；发布二进制                          合规校验 / clangd / 增量 / 引导
                       └──────────────┬───────────────┘
                          差分验证：同后端新旧输出逐字节一致
```

### 3.1 快速后端

独立包 `ftlc-fast`：一个空 `main` 的占位目标，加 `build.mcpp` 声明的 action。原型已验证（小型模块示例）：首次 1.0 s，无改动 0.01 s，改单元后自动重建。

```cpp
import std;
import mcpp;
int main() {
    const char* seed = std::getenv("FTLC_SEED");
    mcpp::rerun_if_env_changed("FTLC_SEED");
    if (!seed) return 1;                       // 正式版要给出提示
    const std::string root = std::string(std::getenv("MCPP_MANIFEST_DIR")) + "/../src/";
    const std::string out  = std::string(mcpp::out_dir()) + "/fast/program.bin";
    mcpp::action a;
    a.id = "ftlc:fast";
    a.role = mcpp::roles::source;
    a.arg(seed).arg("-x").arg("c++").arg("-std=c++23").arg("-O3");
    for (const char* unit : { /* 原型里手写依赖序；F-4 后由 FTLC 排序 */ "hash.cppm", "main.cpp" }) {
        const std::string p = root + unit;
        a.arg(p.c_str()).input(p.c_str());
    }
    a.arg("-o").arg(out.c_str()).input(seed).output(out.c_str()).submit();
}
```

待落实：用 `mcpp::deploy` 把产物放到目标旁（未验证）；用 `-MD -MF` 给 action 提供 depfile。FTLC 是整程序编译，任何改动都全量重编，但只要几秒。

### 3.2 标准后端

`build.mcpp` 做四件事：

1. 用 host tool `mkembed`、`mkimage`（`mcpp::dep_bin`）生成嵌入数据。
2. 生成配置模块 `ftlc.config`（§6）。
3. 按目标架构和系统选择源文件。
4. 设置链接形态（`x86_64-linux-musl` 静态）。

`release` 配置开 `lto = true`：拆成多翻译单元后丢失的跨单元内联靠它补回。打包版 GCC 可能不带 LTO 插件，需在 C-9 确认。

`mkimage` 依赖 `ftlc.base` 和 `ftlc.lex`，所以这两个模块要能被 host tool 包单独引用。mcpp 包的 `main` 可以指向包目录外的相对路径（单文件已验证，通配符待验证），现有目录结构可以不动。

### 3.3 引导链

```
标准后端(GCC) ──> ftlc-g ──快速后端──> stage2 ──快速后端──> stage3     要求 stage2 == stage3
```

不依赖任何预编译二进制。今天已验证：GCC 编出的编译器再编 FTLC，与自举的 `stage2` 逐字节一致。日常开发可用固定版本的发布二进制当种子，省掉 GCC 那几分钟。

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

## 7. FTLC 的模块支持

### 7.1 已验证

在临时副本里改约 26 行（见补丁），FTLC 能编译含主接口、分区、实现单元、私有片段、跨单元模板的示例，输出与 GCC、LLVM 一致。训练样本 102/102 和自编译结果不变。101 个模块单元与单文件编译耗时无可测差异（全核 0.39 s 对 0.40 s；单线程 2.15 s 对 2.13–2.17 s）。

这只是小示例，真实代码很可能碰到更多单元隔离路径。

### 7.2 正式实现要做的

| 项 | 原型现状 |
|---|---|
| 解析 `module`、`import`、`export` 声明 | 已做；`export { }` 块未支持 |
| 单元结束时保留接口和分区单元的声明 | 已做 |
| `import` 决定可见性（FTLC 有按单元的视图过滤） | 原型直接对接口单元关掉过滤；应改为把被导入单元的行记为已读 |
| 驱动扫描模块声明、拓扑排序、识别 `.cppm`、报缺失和环 | 未做（原型手工排序加 `-x c++`） |
| `-c` 对象、缓存、`--facts`、`ftlc run` | 未验证 |

### 7.3 语义边界

先做**宽松子集**：接受合法的模块程序，不强制 `export` 可见性和模块链接（未导出的名字外部仍能用，两个模块的同名未导出实体会冲突）。违规由 GCC/LLVM 后端在 CI 里拦截。建议放在开关 `-fftl-modules` 后面，避免终端用户的错误代码被静默接受；完整语义另立任务。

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
| 去掉匿名命名空间、拆单元影响编译器性能 | G4；快速后端合并编译，优化条件与 unity 接近，仍需实测 |
| `parser_impl` 分区一改，标准后端要重编整个 front | 接受；之后可按需拆分 `Parser` |
| 与上游分叉 | 上游 25 小时发了 4 版，每版改 41–58 个文件；头文件改名后合并必然冲突 |
| fork 的 `release.yml` 在 push `master` 时发布版本：只改文档会照常发布，改了 `src/` 则校验和失败。fork 目前没有登记任何 workflow，启用 Actions 后生效 | M0-1 先改 |
| 名称 | `readme.md` 写明 FTLC 是 Rysana 的商标，修改版请换名；对外分发前要处理 |

## 10. 请评审拍板

| 编号 | 问题 | 建议 |
|---|---|---|
| D-A | 与上游的关系：硬分叉，还是持续跟踪 | 硬分叉（R2 与跟踪基本不兼容）；M1 的清理可以向上游提 |
| D-B | 发布二进制由哪个后端产出 | 快速后端（FTLC），保留自举和可复现性 |
| D-C | 种子从哪来 | 默认由标准后端从源码引导；固定版本二进制作为可选加速 |
| D-D | FTLC 模块支持是否默认开启 | 放开关后面 |
| D-E | 宏的保留范围 | 插件注册宏头 + 生成枚举值的 X-macro |
| D-F | R4 是否两项指标都要 | 两项都要；若只要编译器速度，F 可以后移 |
