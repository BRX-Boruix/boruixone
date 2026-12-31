//! `signal` —— 信号。

use libsys::Error;

/// 装 / 查 handler。
pub fn on(sig: u32, handler: u64, flags: u32) -> Result<u64, Error> {
    libsys::signal::action(sig, handler, flags)
}

/// 阻塞 / 解除信号。
pub fn mask(how: u32, set: u64) -> Result<u64, Error> {
    libsys::signal::mask(how, set)
}

/// 查待决信号。
pub fn pending() -> Result<u64, Error> {
    libsys::signal::pending()
}

/// 等信号。
pub fn suspend(mask: u64) -> Result<u64, Error> {
    libsys::signal::suspend(mask)
}

/// 定时信号。
pub fn alarm(seconds: u32) -> Result<u64, Error> {
    libsys::signal::alarm(seconds)
}

/// 装替代信号栈。
pub fn altstack(base: u64, size: u64) -> Result<(u64, u64), Error> {
    libsys::signal::altstack_set(base, size)
}
