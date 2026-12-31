//! boruixone —— BORUIX 原生 API SDK（对象 / 句柄 / 动词）。
//!
//! 设计：docs 仓 `docs/DESIGN/DESIGN-native-api.md`。
//!
//! 三条规则：
//! - **命名空间 = 对象**：`task` / `thread` / `stream` / `fs` / `sync` / `memory` / `identity` / `signal` / `power`；
//! - **动词短、闭合**：`start / wait / open / read / write / list / stat / create / remove / rename`；
//! - **错误沿用 `libsys::Error`**——不 invent 新错误码。
//!
//! 只做 1:1 包装：一次调用 ≤ 一次 syscall，不做缓冲、不做隐式重试。
//! 内核还做不到的，**如实**返回 `Error::NotSupported`（公理 A4）。

extern crate alloc;

pub use libsys::Error;

pub mod entry;
pub mod env;
pub mod fs;
pub mod future;
pub mod identity;
pub mod memory;
pub mod power;
pub mod signal;
pub mod stream;
pub mod sync;
pub mod task;
pub mod thread;
