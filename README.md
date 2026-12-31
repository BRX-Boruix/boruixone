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
| `examples/selftest` | Rust 机内自测（23 项） |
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

## 已修的内核缺口（P1，2027-01-01）

- **argv 里带空格的参数** → `SYS_TASK_SPAWN`/`EXEC` 的 `a6` 参数域带 argv 数组（精确参数，不拆词）；
- **spawn 时指定 stdio** → `a6` 的 `stdin/stdout/stderr`（父进程的 fd 号，`SPAWN_INHERIT` = 继承）；
- **spawn 时指定 cwd** → `a6` 的 `cwd`。

仍缺：`task_exit_t.signal` 恒 0（`wait` 不区分「被信号杀」与「正常退出」）。

**管道读的语义**：读端暂时没数据时 `Stream::read` 回 `ERR_WOULD_BLOCK`（EAGAIN）——按设计 SDK
**不隐式重试**，调用方让出后自己重试。

## 异步模型（设计 §1.5）

Promise 心智，去掉会吞错的那部分：会阻塞的动词有「先发起、后取结果」的形态；取结果只有一条路；
`Cancel` 之后 `Await` 得到 `ERR_INTERRUPTED`（「没等到」，如实）。

| 侧 | 发起 | 取结果 | 一起等 | 取消 |
|---|---|---|---|---|
| Rust | `Future::new(|| ...)` | `f.await_()`（`await` 是关键字，故加下划线） | `future::await_all(vec)` | `f.cancel()` |
| C | `TaskWaitAsync(t, timeout, &f)` | `Await(f, &ex)` | `AwaitAll(futs, n, exits)` | `FutureCancel(f)` |

v1 的 future 是 SDK 层的：worker 线程去跑阻塞调用（内核没有异步 syscall 面）。

未观察的 future 是契约违反：SDK 记账，进程退出时由入口包装检查 —— 非零退出（70）+ stderr 报数：

- Rust：`boruixone::main!(my_main);`（生成 `user_main` 并接上检查）
- C：`BORUIXONE_MAIN(user_main)`（生成 `main` 并接上检查）

env 继承（Rust 侧）：入口包装把本进程环境抄下来；`Spec.env = None` 就等于继承它
（自动滤掉内核保留键 PATH / PWD —— 那两者内核每次 exec 自己给）。

## 测试

```
python tools/checks/boruixone/run.py --sysroot <sysroot>   # 构建 → 铺盘 → 起机 → 判红绿
python tools/checks/boruixone/run.py --log-only <log>      # 只判既有日志
```

判据：`BORUIXONE-SELFTEST pass=23 fail=0`、`BORUIXONE-C-SELFTEST pass=28 fail=0`、`ls` 列得出 `/`、`cat` 读出 `welcome.txt`；
反向断言：日志里不得出现 `  FAIL ` 与用户态致命异常。

## 状态

P0（2026-12-31）。未做的：异步 future（设计 §1.5 的 `Await`/`AwaitAll`）、跨进程句柄传递、权限位。
