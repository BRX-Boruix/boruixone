# boruixone

BORUIX 原生 API SDK —— 对象 / 句柄 / 动词。设计见 docs 仓 `docs/DESIGN/DESIGN-native-api.md`。

## 这是什么

给 BORUIX 自己的程序一条 1:1 落在对象-动词 syscall 上的开发路径：

- **命名空间 = 对象**：`task` / `thread` / `stream` / `fs` / `sync` / `memory` / `identity` / `signal` / `power`；
- **动词短、闭合**：`start / wait / open / read / write / list / stat / create / remove / rename`；
- **错误沿用 `libsys::Error`**（C 侧 `err_t` 数值 = errno）；
- **句柄是不透明对象**（C：`typedef struct boruixone_task *task_t`，`NULL` = 无效；Rust：自带方法的值）；
- **只做 1:1 包装**：一次调用 ≤ 一次 syscall，不做缓冲、不做隐式重试；内核做不到的**如实** `NotSupported`。

不依赖 libc：C 侧自带 syscall 桩（`c/boruixone.c`），Rust 侧依赖 `libsys`。

## 布局

| 路径 | 内容 |
|---|---|
| `src/` | Rust crate（`libsys` 之上的 1:1 包装） |
| `include/boruixone.h` | C 头（不透明句柄、`err_t`、常量、函数声明） |
| `c/boruixone.c` | C 实现（syscall 桩 + 句柄池 + 目录 JSON 解析） |
| `examples/selftest` | Rust 机内自测（22 项） |
| `examples/ls` | 用 SDK 重写的 coreutils 小工具（验收件） |
| `c-examples/selftest.c` | C 机内自测（26 项） |
| `c-examples/cat.c` | C 例：`cat`（读文件/stdin 写到 stdout） |

## 用 Rust

```toml
[dependencies]
boruixone = { path = "../boruixone" }
```

```rust
use boruixone::{fs, stream};

let list = fs::list("/")?;
let mut out = stream::stdout();
stream::print(&mut out, list.name(0).unwrap_or("?"))?;
```

## 用 C

```c
#include <boruixone.h>

stream_t out;
StreamStdout(&out);
fs_list_t list;
if (FsList("/", &list) == ERR_OK) {
    Print(out, FsName(list, 0));
    FsListFree(list);
}
```

编译：`boruix-clang prog.c <boruixone>/c/boruixone.c -o prog.elf`（`<boruixone.h>` 由 sysroot include 提供）。

## 现在实现了什么（P0）

- **task**：`Spec`（image/args/env/stdin/stdout/stderr/cwd）、`start`、`Task::wait`（成功即消费句柄）、`signal`、`exit`、`replace`、`current`；
- **thread**：`spawn`（闭包 / 函数指针 + 参数，栈由 SDK 分配）、`join`、`current`；
- **stream**：`open / read / write / seek / stat / close / pipe / truncate / sync / lock / mode / owner / flags / dup_to`，标准流 `stdin/stdout/stderr`，文本辅助 `print / print_num`；
- **fs**：`list`（list 对象：`count/name/size/kind/ino`）、`stat / create / remove / rename / mode / owner / link / symlink / readlink / cwd / chdir`；
- **sync**：`create / wait / wake / destroy`；
- **memory**：`map / unmap / protect / query / grow`；
- **identity**：`get / set / groups / set_groups`（`CAP_*` 常量）；
- **power**：`off / reboot`；
- **signal**：仅 Rust 侧（`on / mask / pending / suspend / alarm / altstack`）。

## 内核还做不到的（如实 `NotSupported`，不是 bug）

- **argv 里带空格的参数**（缺口 1：内核只接一条命令行、按空白拆词、无引号语义）；
- **spawn 时指定 stdio**（缺口 2：子进程的流表只能从父克隆）；
- **spawn 时指定 cwd**（缺口 6：spawn 没有 cwd 参数）；
- `task_exit_t.signal` 目前恒 0（缺口 3：`wait` 不区分「被信号杀」与「正常退出」）。

## 测试

```
python tools/checks/boruixone/run.py --sysroot <sysroot>   # 构建 → 铺盘 → 起机 → 判红绿
python tools/checks/boruixone/run.py --log-only <log>      # 只判既有日志
```

判据：`BORUIXONE-SELFTEST pass=22 fail=0`、`BORUIXONE-C-SELFTEST pass=26 fail=0`、`ls` 列得出 `/`、`cat` 读出 `welcome.txt`；
反向断言：日志里不得出现 `  FAIL ` 与用户态致命异常。

## 状态

P0（2026-12-31）。未做的：异步 future（设计 §1.5 的 `Await`/`AwaitAll`）、跨进程句柄传递、权限位。
