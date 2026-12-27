# FTLC mcpp + C++ Modules：实施计划

**日期：** 2026-12-27 · **状态：** 三个阶段的主线已完成，见下表与“遗留项” · **设计：** [设计方案](2026-12-27-mcpp-modules-design.md) · **PR：** mcpp-community/ftlc#2

## 原则

- 按检查点提交到同一个 PR，每个提交单独可构建。
- 门禁：**G1** 差分一致、**G2** `stage2 == stage3`、**G3** GCC 与 LLVM 构建通过、**G4** 速度不退化（定义见设计 §8、§1）。
- `unity.cpp` 在模块转换前一直可用，转换提交中删除。
- 规模：**S** 少量文件；**M** 一层或一个子系统；**L** 前端级别（约 9 万行）或整条流水线。不给工期。

## 阶段

| 阶段 | 目标 | 出口条件 |
|---|---|---|
| 1 | FTLC 支持具名模块（宽松子集），能当 mcpp 工具链 | mcpp 用 FTLC 构建模块测试工程，结果与 GCC、LLVM 一致；G1 |
| 2 | FTLC 源码迁移到 C++ Modules + mcpp | 项目头文件只剩插件宏头；GCC、LLVM、FTLC 都能构建；G1、G3、G4 |
| 3 | mcpp + FTLC + C++ Modules 自举 | mcpp 用 FTLC 构建模块化 FTLC，`stage2 == stage3`，耗时达标 |

## 依赖关系

```mermaid
graph TD
  subgraph S1[阶段 1]
    A1[S1-1 工具链身份与选项] --> A4
    A2[S1-2 模块语法] --> A3[S1-3 整程序排序与可见性]
    A2 --> A4[S1-4 分离编译与 BMI]
    A4 --> A5[S1-5 std 模块与工具链目录]
    A3 --> A6[S1-6 测试集与差分]
    A5 --> A6
  end
  A6 --> M0[M-1 mcpp 骨架]
  M0 --> C[C 结构清理]
  M0 --> K[K 宏治理]
  C --> P[P 试点 ftlc.base]
  P --> T[T 逐层转换]
  K --> T
  T --> E[E 收尾]
  E --> B1[B-1 FTLC 工具链自构建] --> B2[B-2 不动点] --> B3[B-3 速度] --> B4[B-4 CI 与发布]
```

## 阶段 1：FTLC 支持模块（已完成）

| ID | 任务 | 状态 |
|---|---|---|
| S1-1 | 以 `g++` 名调用时的身份和查询；接受 mcpp 传的选项 | 完成 |
| S1-2 | `-fmodules` 与模块语法；接口声明跨单元保留 | 完成 |
| S1-3 | 按导入排序、缺失与环的诊断 | 完成；`import` 控制可见性未做（宽松子集） |
| S1-4 | P1689 扫描、mapper、BMI（单元记录）、静态库 | 完成 |
| S1-5 | `std.cc` 与工具链目录脚本；FTLC 自身的 `mcpp.toml` | 完成 |
| S1-6 | 模块测试集、差分验证、用户文档 | 完成：38/38；103/103；0.99× |

## 阶段 2：迁移到 C++ Modules + mcpp（主线已完成）

实际做法与原计划的差别：逐层转换改为一次性脚本转换（先把每个 `.cpp` 变成独立翻译单元、消除反向依赖，再整体转模块），因为过渡形态下各层无法单独验收。

| ID | 任务 | 状态 |
|---|---|---|
| M-1 | mcpp 构建 | 完成：根包、两个 host tool、`build.mcpp` |
| M-2 | CI 接入 `verify.py` 与模块测试 | **未做** |
| C-1..C-9 | 头文件形态下的结构清理、多翻译单元构建 | 完成 |
| P、T | 模块 `ftlc.base`、`x64enc`、`lex`、`ir`、`front`、`codegen`、`driver`（lowering 并入 `front`） | 完成：自成一体的头文件全部改为分区，原 `.cpp` 为实现单元；保留的头文件见下 |
| K-1..K-5 | 宏治理 | 完成可改写部分：30 个操作集合宏改为 `constexpr OpSet`（输出一致，编译速度不变）；编译器源码（不含 `src/rt`）的 `#define` 由 98 降至 68，保留原因见下 |
| E-1 | 删 `unity.cpp`、`extern "C++"` | 部分：`unity.cpp` 已删；`extern "C++"` 保留（下层仍前向声明上层定义的实体） |
| E-2 | 插件适配 | 完成：`plugin/builtin.cpp` 作为导入方编译内置插件，插件源码不变 |
| E-3 | 文档 | 完成：`docs/build.md` 的命令逐条执行通过 |

### 保留的头文件与宏

| 保留项 | 原因 |
|---|---|
| `config.h`、`version.h`、`support/diag_macros.h`、`support/sanity.h`、`lex/keywords.h`、`ir/ops.h`、`front/saved_state.h`、`plugin/macros.h` | 只定义宏或宏列表，模块不导出宏 |
| `arch/x64/isa.h`、`codegen_check.h`、`win64.h`、`os/windows/pe.h` | 在类体或文件中部包含的片段，不能独立成单元 |
| `plugin/plugin.h`、`load.h` | 保持插件源码兼容 |
| `support/sha256.h`、`tools/embed.h` | 与构建期工具共用 |
| X-macro 列表与展开、字符串化（`GATED`、`HookId` 名称） | 语言内没有替代 |
| 目标与系统条件、CPU 门槛宏、`FTLC_PLUGIN`、`FTLC_VERSION_FULL` | 预处理期决定 |
| `FTL_CHECKED` / `FTL_CK` | 改成函数后检查代码在每种构建中都要编译 |

### 验证结果

| 项目 | 结果 |
|---|---|
| G1 差分（基线 `9100b97`） | x64：FTLC 构建与 LLVM 构建（同后端基线）103/103；a64-linux、a64-macos、x64-windows、wasm32、wasm64 交叉编译器各 102/102 |
| G2 | `stage2 == stage3`（`docs/build.md` 步骤与 `tools/selfhost.sh` 两种方式） |
| G3 | LLVM 23.1.6 通过；**GCC 16.1 / 16.2 不通过** |
| G4 | 编译器速度 0.98–1.01×；机器有其他负载时单次测量波动到 1.10 |
| 模块测试 | FTLC 单命令与 `-c`、GCC 直接编译、mcpp（LLVM、GCC、FTLC 三个工具链）44/44 |

GCC 的问题都在其模块实现上：隐式特殊成员被判为删除、BMI 读取失败、`operator<=>` 改编名冲突、`cc1plus` 段错误。已做的规避（`extern constinit thread_local`、预处理器改为内部分区、去掉全局模块片段中的 `<cmath>`）让 162/173 个单元通过，剩余部分未继续投入。

### 转换中修复的 FTLC 缺陷

| 缺陷 | 表现 |
|---|---|
| 多单元可见性过滤作用于接口单元 | 导入方丢失非模板重载、类型别名后找不到类型、模板实例化时丢失 using 指令 |
| `-c` 要求未启用的 `#if` 中 `import` 的接口 | mcpp 依赖扫描按预处理结果，不会先构建该接口 |
| 接口单元和分区里未写 `inline` 的 `const` / `constexpr` 变量被当作内部链接 | 导入方报未声明的标识符 |

## 阶段 3：mcpp + FTLC + C++ Modules 自举（已完成）

| ID | 任务 | 状态 |
|---|---|---|
| B-1 | mcpp 以 FTLC 工具链构建模块化 FTLC | 完成 |
| B-2 | 不动点 | 完成：`tools/selfhost.sh` 从 LLVM 引导，`stage2 == stage3`，约 50 s |
| B-3 | 耗时 | 已测量，全量构建**未达标**（见下） |
| B-4 | CI 与发布 | **部分**：`release.yml` 已改为模块形态但未实际运行；`checksums.txt` 对应上游二进制，未更新 |

| 场景（32 核） | 耗时 |
|---|---|
| 单命令编译全部模块源码 / 基线 unity | 2.04–2.19 s / 1.98–2.00 s |
| mcpp + FTLC 全量（含生成器） | 8.1 s（原 mcpp + unity 约 5 s） |
| mcpp + LLVM 全量 `--release` | 20.6 s |
| mcpp + FTLC：无改动 / 改一个实现单元 / 改一个接口分区 | 0.33 s / 2.5 s / 5.6 s |

## 遗留项

1. 去掉 `extern "C++"`，让声明归属各自模块。
2. FTLC 全量构建耗时：`-c` 时导入方重新解析接口单元。
3. GCC 支持：随 GCC 版本复查。
4. CI（M-2、B-4）与发布校验和。
