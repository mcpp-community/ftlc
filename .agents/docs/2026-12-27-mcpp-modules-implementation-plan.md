# FTLC mcpp + C++ Modules：实施计划

**日期：** 2026-12-27 · **状态：** 实施中 · **设计：** [设计方案](2026-12-27-mcpp-modules-design.md) · **PR：** mcpp-community/ftlc#2

## 原则

- 按检查点提交到同一个 PR，每个提交单独可构建。
- 门禁：**G1** 差分一致、**G2** `stage2 == stage3`、**G3** GCC 与 LLVM 构建通过、**G4** 速度不退化（定义见设计 §8、§1）。
- `unity.cpp` 在阶段 2 收尾前一直可用。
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

## 阶段 1：FTLC 支持模块

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| S1-1 | 以 `g++` 名调用时的身份和查询；接受 mcpp 传的选项 | — | S | 不含模块的工程经 mcpp 用 FTLC 构建成功；以 `ftlc` 调用行为不变 |
| S1-2 | `-fmodules`；`module` / `export` / `import` / 分区 / `export { }` 解析；接口声明跨单元保留 | — | M | 语法用例通过；不带开关行为不变 |
| S1-3 | 整程序模式：扫描、拓扑排序、`.cppm`、缺失与环的诊断；`import` 决定可见性 | S1-2 | M | 任意文件顺序结果一致 |
| S1-4 | 分离编译：P1689 扫描、mapper、BMI 清单、导入单元只取声明 | S1-1、S1-2 | M | mcpp 构建模块工程成功，改接口后依赖方重编 |
| S1-5 | `std.cc` 与工具链目录脚本；`mcpp.toml` 示例 | S1-4 | S | `import std;` 工程经 mcpp 构建成功 |
| S1-6 | 模块测试集（整程序、分离、mcpp 三种方式，对照 GCC 与 LLVM）；差分验证；更新 `differences.md` | S1-3、S1-5 | M | 全部通过 |

## 阶段 2：迁移到 C++ Modules + mcpp

### 基建

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| M-1 | mcpp 工作区：根包 + `mkembed` / `mkimage` host tool + `build.mcpp`，先编现有 unity | 阶段 1 | M | GCC、LLVM、FTLC 三种工具链都构建成功 |
| M-2 | 参照与差分工具（`tools/verify.py`）、CI 接入 | M-1 | M | PR 上自动运行 |

M-1 的 GCC / LLVM 部分已有原型：GCC 4 分 59 秒、LLVM 2 分 27 秒。

### 结构清理（仍是头文件）

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| C-1 | 拆掉 `.cpp` 互相 `#include` 的链 | M-1 | M | `.cpp` 只包含头文件 |
| C-2 | `Parser`、`FuncGen` 移出匿名命名空间，处理另外几个头 | M-1 | S | G1、G4 |
| C-3..C-7 | base、lex、ir、front、codegen、driver 逐层自包含 | C-1、C-2 | L | 每个 `.cpp` 单独语法检查通过 |
| C-8 | 消除设计 §4 的 4 组反向依赖 | M-1 | M | 依赖图无环 |
| C-9 | mcpp 多翻译单元构建，目标相关源选择 | C-3..C-8 | M | 链接通过，G1–G4 |

### 宏治理

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| K-1 | 配置常量（先用头文件形态）与生成器 | M-1 | S | 各工具链用同一份生成结果 |
| K-2 | 目标、系统开关改 `constexpr` 或按目标选源 | K-1 | M | x64-linux 过 G1 |
| K-3 | `FTL_CHECKED` 改 `if constexpr` | K-1 | M | 普通与 checked 两种构建都过 |
| K-4 | 函数式宏改 `consteval` / `constexpr` | 对应层的 C | M | G1 |
| K-5 | X-macro 逐个处理 | 对应层的 C | M | G1；保留项在单元内闭合 |

### 模块转换

每个任务的验收都是 G1、G3、G4。转换时接口可先用 `export extern "C++"`，允许上层仍是头文件。

| ID | 任务 | 依赖 | 规模 |
|---|---|---|---|
| P-1 | `support/*` 转成 `ftlc.base`；记录三种工具链耗时 | C-9 | M |
| T-2 | `ftlc.x64enc` | P-1 | S |
| T-3 | `ftlc.lex` | P-1、本层的 K | M |
| T-4 | `ftlc.ir` | T-3 | M |
| T-5 | `ftlc.front`：接口分区、`parser_impl`、实现单元、插件桥接 | T-4、T-2 | L |
| T-6 | `ftlc.lower` | T-5 | S |
| T-7 | `ftlc.codegen` | T-5 | M |
| T-8 | `ftlc.driver`、生成的嵌入数据、`mkimage` | T-6、T-7 | M |

**P-1 是是否继续的判断点。** 若 FTLC 或 GCC 的模块支持在真实代码上问题太多，这里停下来重新评审；C、K 的成果仍然有用。

### 收尾

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| E-1 | 删 `unity.cpp`、`extern "C++"`、过渡守卫 | T-8 | M | G1、G3、G4 |
| E-2 | 插件与 `plugins/build.sh` 适配 | E-1 | M | 插件示例通过 |
| E-3 | 更新 `docs/build.md` 等 | E-2 | S | 照文档能从零构建 |

## 阶段 3：mcpp + FTLC + C++ Modules 自举

| ID | 任务 | 依赖 | 规模 | 验收 |
|---|---|---|---|---|
| B-1 | mcpp 以 FTLC 工具链构建模块化 FTLC | E-1 | M | 构建成功，产物通过 G1 |
| B-2 | 不动点：stage1 → stage2 → stage3 | B-1 | S | `stage2 == stage3` |
| B-3 | 测全量与增量耗时；超预算时优化导入解析或改用整程序 action | B-2 | M | 设计 §1 的指标 |
| B-4 | CI 与发布：引导链、运行时缓存、交叉目标、新校验和 | B-3 | L | 两次构建字节一致 |

## 回退

阶段 1 是独立有价值的改动，开关默认关闭。阶段 2 每层一个提交，失败时回退到上一层；过渡写法保证上层仍能按头文件使用。
