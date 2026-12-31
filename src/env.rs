//! `env` —— 本进程入口环境的记录与继承（设计 §1.5 的 env 继承）。
//!
//! 入口包装（`entry::run` / `boruixone::main!`）先把本进程环境抄一份下来；
//! 之后 `Spec.env = None` 就把它交出去（剔除内核保留键 PATH / PWD）。
//! **内核语义**：每次 exec 都由内核重建 PATH/PWD（`build_exec_env`），用户条目只能追加
//! 非保留键 —— 所以继承时滤掉这两个，其余原样传。

use alloc::boxed::Box;
use alloc::vec::Vec;
use core::sync::atomic::{AtomicPtr, Ordering};

static ENV: AtomicPtr<Vec<Vec<u8>>> = AtomicPtr::new(core::ptr::null_mut());

/// 记录入口环境（`entry::run` 调用；可重复调用，只第一次生效）。
pub fn init(argc: isize, argv: *const *const u8) {
    if !ENV.load(Ordering::Acquire).is_null() {
        return;
    }
    let mut v: Vec<Vec<u8>> = Vec::new();
    if let Some(ptrs) = unsafe { libsys::envp(argc, argv) } {
        for &p in ptrs.iter() {
            if let Some(s) = unsafe { libsys::auxv::cstr(p) } {
                v.push(s.to_vec());
            }
        }
    }
    let b = Box::into_raw(Box::new(v));
    if ENV
        .compare_exchange(
            core::ptr::null_mut(),
            b,
            Ordering::AcqRel,
            Ordering::Acquire,
        )
        .is_err()
    {
        unsafe { drop(Box::from_raw(b)) };
    }
}

/// 入口环境的条目（`KEY=VALUE`）。入口包装没跑过时为空。
pub fn inherited() -> &'static [Vec<u8>] {
    let p = ENV.load(Ordering::Acquire);
    if p.is_null() {
        return &[];
    }
    unsafe { &*p }
}

/// 该条目是不是内核保留键（PATH / PWD）——继承时要滤掉（内核自己每次给）。
pub fn is_reserved(entry: &[u8]) -> bool {
    entry.starts_with(b"PATH=") || entry.starts_with(b"PWD=")
}
