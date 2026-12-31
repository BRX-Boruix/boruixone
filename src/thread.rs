//! `thread` —— 同一 task 内的执行单元。

use alloc::boxed::Box;
use libsys::Error;

use crate::memory;

/// 线程栈大小（1 MiB）。
const STACK_SIZE: u64 = 1024 * 1024;

/// 一个 thread 的句柄。
pub struct Thread {
    id: Option<u64>,
}

impl Thread {
    pub fn id(&self) -> Option<u64> {
        self.id
    }

    /// 等线程结束。**成功即消费句柄**。
    pub fn join(&mut self) -> Result<u64, Error> {
        let tid = self.id.ok_or(Error::InvalidParam)?;
        let code = libsys::thread_join(tid)?;
        self.id = None;
        Ok(code)
    }
}

type Job = Box<dyn FnOnce() + Send + 'static>;

/// 在同一 task 里开一个新执行单元（栈由 SDK 分配）。
pub fn spawn<F: FnOnce() + Send + 'static>(f: F) -> Result<Thread, Error> {
    let job: Job = Box::new(f);
    let starter = Box::into_raw(Box::new(job)) as u64;
    let base = memory::map(STACK_SIZE)?;
    let top = base + STACK_SIZE;
    match libsys::thread_spawn_with_starter(entry as *const () as usize as u64, top, starter) {
        Ok(tid) => Ok(Thread { id: Some(tid) }),
        Err(e) => {
            let _ = memory::unmap(base, STACK_SIZE);
            // 线程没起来：把装箱的闭包收回，别泄漏。
            unsafe { drop(Box::from_raw(starter as *mut Job)) };
            Err(e)
        }
    }
}

extern "C" fn run(starter: u64) {
    let job = unsafe { *Box::from_raw(starter as *mut Job) };
    job();
}

extern "C" fn thread_exit_bridge() -> ! {
    libsys::thread_exit(0)
}

/// 线程入口蹦床：内核把 `rsp` 设成 `stack_top`（16 对齐）后直跳，而 SysV ABI 要求
/// 函数体入口 `rsp % 16 == 8`——差这 8 字节时线程里一跑大函数就可能因对齐 SSE 搬运
/// `#GP`（2026-12-24 实测踩过）。故先 `and rsp, -16` 再 `call`。
#[unsafe(naked)]
unsafe extern "C" fn entry() -> ! {
    core::arch::naked_asm!(
        "and rsp, -16",
        "call {run}",
        "call {exit}",
        "ud2",
        run = sym run,
        exit = sym thread_exit_bridge,
    );
}

/// 当前线程 id（tid）。
pub fn current() -> Result<u64, Error> {
    libsys::gettid()
}
