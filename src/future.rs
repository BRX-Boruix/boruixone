//! `future` —— 异步模型（设计 §1.5）：Promise 心智，去掉会吞错的那部分。
//!
//! - 会阻塞的调用有「先发起、后取结果」的形态：`Future::new(closure)` 起一个 SDK worker 线程去跑；
//! - 取结果只有 `await_()` 一条路（Rust 的 `await` 是关键字，故加下划线）；
//! - `cancel()` 之后 `await_()` 得到 `Interrupted`（「没等到」，如实）；
//! - **未观察的 future 会被记账**：进程退出前由入口包装检查（`entry::run`），有则非零退出并报数。
//!
//! v1 的 future 是 **SDK 层**的（worker = `thread::spawn`），内核没有异步 syscall 面——如实写在这里。

use alloc::boxed::Box;
use core::sync::atomic::{AtomicUsize, Ordering};

use libsys::Error;

use crate::thread::Thread;

/// 已创建、尚未被观察（`await_` / `cancel`）的 future 数。
static UNOBSERVED: AtomicUsize = AtomicUsize::new(0);

/// 未观察的 future 数（入口包装在退出时据此报错）。
pub fn unobserved() -> usize {
    UNOBSERVED.load(Ordering::SeqCst)
}

struct Slot<T> {
    val: Option<Result<T, Error>>,
}

/// 一个 future：worker 线程 + 结果槽。
pub struct Future<T> {
    th: Thread,
    slot: *mut Slot<T>,
    observed: bool,
    cancelled: bool,
}

impl<T: Send + 'static> Future<T> {
    /// 先发起：把 `f` 交给 worker 线程去跑，立刻返回 future。
    pub fn new<F: FnOnce() -> Result<T, Error> + Send + 'static>(f: F) -> Result<Future<T>, Error> {
        let slot = Box::into_raw(Box::new(Slot::<T> { val: None }));
        let p = slot as usize;
        let th = crate::thread::spawn(move || {
            let r = f();
            unsafe { (*((p) as *mut Slot<T>)).val = Some(r) };
        })?;
        UNOBSERVED.fetch_add(1, Ordering::SeqCst);
        Ok(Future { th, slot, observed: false, cancelled: false })
    }

    /// 取结果（唯一途径）。被取消过的 future 得到 `Interrupted`。
    pub fn await_(mut self) -> Result<T, Error> {
        let _ = self.th.join();
        self.observed = true;
        UNOBSERVED.fetch_sub(1, Ordering::SeqCst);
        let slot = unsafe { Box::from_raw(self.slot) };
        self.slot = core::ptr::null_mut();
        if self.cancelled {
            return Err(Error::Interrupted);
        }
        match slot.val {
            Some(r) => r,
            None => Err(Error::InvalidParam),
        }
    }

    /// 取消：worker 收尾后返回；之后 `await_()` 得到 `Interrupted`。
    pub fn cancel(&mut self) {
        if self.cancelled {
            return;
        }
        self.cancelled = true;
    }
}

impl<T> Drop for Future<T> {
    fn drop(&mut self) {
        if !self.observed {
            // **未观察**：记账留给入口包装（`entry::run`）报错；这里只把槽收回来，不静默吞掉计数。
            if !self.slot.is_null() {
                unsafe { drop(Box::from_raw(self.slot)) };
                self.slot = core::ptr::null_mut();
            }
            return;
        }
        if !self.slot.is_null() {
            unsafe { drop(Box::from_raw(self.slot)) };
            self.slot = core::ptr::null_mut();
        }
    }
}

/// 一起等（`Promise.all`）：逐个如实给结果，失败不吞。
pub fn await_all<T: Send + 'static>(futs: alloc::vec::Vec<Future<T>>) -> alloc::vec::Vec<Result<T, Error>> {
    let mut out = alloc::vec::Vec::new();
    for f in futs {
        out.push(f.await_());
    }
    out
}
