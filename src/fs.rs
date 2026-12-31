//! `fs` —— 路径与目录项（命名空间）。

use alloc::string::String;
use alloc::vec::Vec;
use libsys::{DirEntry, Error, Permissions, StatInfo};

/// 目录列表对象（`fs.list` 的返回值）。
pub struct List {
    entries: Vec<DirEntry>,
}

impl List {
    pub fn len(&self) -> usize {
        self.entries.len()
    }

    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    pub fn name(&self, i: usize) -> Option<&str> {
        self.entries.get(i).map(|e| e.name.as_str())
    }

    pub fn size(&self, i: usize) -> Option<u64> {
        self.entries.get(i).map(|e| e.size)
    }

    /// 类型标签：`dir` / `file` / `link` / `chardev` / `blkdev` / `fifo` / `sock`。
    pub fn kind(&self, i: usize) -> Option<&str> {
        self.entries.get(i).map(|e| e.node_type.as_str())
    }

    pub fn ino(&self, i: usize) -> Option<u64> {
        self.entries.get(i).map(|e| e.ino)
    }
}

/// 列目录（返回 list 对象，没有固定缓冲）。
pub fn list(path: &str) -> Result<List, Error> {
    libsys::read_dir(path).map(|entries| List { entries })
}

/// 按名取元数据。
pub fn stat(path: &str) -> Result<StatInfo, Error> {
    libsys::stat(path)
}

/// 建目录。
pub fn create(path: &str) -> Result<(), Error> {
    libsys::mkdir(path, Permissions::read_write())
}

/// 删文件 / 空目录。
pub fn remove(path: &str) -> Result<(), Error> {
    libsys::remove(path)
}

/// 改名 / 移动（设计里叫 `fs.move`；`move` 是 Rust 关键字，故用 `rename`）。
pub fn rename(old: &str, new: &str) -> Result<(), Error> {
    libsys::rename(old, new)
}

/// 改权限位。
pub fn mode(path: &str, bits: u32) -> Result<(), Error> {
    libsys::chmod(path, bits)
}

/// 改属主。
pub fn owner(path: &str, uid: u32, gid: u32) -> Result<(), Error> {
    libsys::chown(path, uid, gid)
}

/// 硬链接。
pub fn link(target: &str, at: &str) -> Result<(), Error> {
    libsys::link(target, at)
}

/// 符号链接。
pub fn symlink(target: &str, at: &str) -> Result<(), Error> {
    libsys::symlink(target, at)
}

/// 读链接目标。
pub fn readlink(path: &str) -> Result<String, Error> {
    libsys::readlink(path)
}

/// 取当前工作目录。
pub fn cwd() -> Result<String, Error> {
    libsys::getcwd()
}

/// 改当前工作目录。
pub fn chdir(path: &str) -> Result<(), Error> {
    libsys::chdir(path)
}
