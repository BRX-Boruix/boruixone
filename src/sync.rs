//! `sync` —— 内核同步字（跨进程 futex 等待 / 唤醒）。

use libsys::Error;

/// 一个同步字的句柄。
pub struct Sync {
    id: Option<u64>,
}

impl Sync {
    pub fn create(initial: u64) -> Result<Sync, Error> {
        libsys::sync_create(initial).map(|id| Sync { id: Some(id) })
    }

    pub fn id(&self) -> Option<u64> {
        self.id
    }

    /// 等值变化（`timeout_ns == 0` = 一直等；超时 `WouldBlock`）。
    pub fn wait(&self, expected: u64, timeout_ns: u64) -> Result<u64, Error> {
        libsys::sync_wait(self.id.ok_or(Error::InvalidParam)?, expected, timeout_ns)
    }

    /// 改值并唤醒至多 `count` 个等待者。
    pub fn wake(&self, value: u64, count: u64) -> Result<u64, Error> {
        libsys::sync_wake(self.id.ok_or(Error::InvalidParam)?, value, count)
    }

    /// 销毁同步字（有等待者时 `Busy`）。
    pub fn destroy(mut self) -> Result<(), Error> {
        let id = self.id.take().ok_or(Error::InvalidParam)?;
        libsys::sync_delete(id)
    }
}
