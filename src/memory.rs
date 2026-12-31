//! `memory` —— 虚拟内存。

use libsys::Error;

pub use libsys::{PROT_DEFAULT, PROT_EXEC, PROT_READ, PROT_WRITE};

/// 映射一段匿名可读写内存，返回地址。
pub fn map(size: u64) -> Result<u64, Error> {
    libsys::mmap(size)
}

/// 映射一段匿名内存并指定保护位。
pub fn map_prot(size: u64, prot: u64) -> Result<u64, Error> {
    libsys::mmap_prot(size, prot)
}

/// 解除映射。
pub fn unmap(addr: u64, size: u64) -> Result<(), Error> {
    libsys::munmap(addr, size)
}

/// 改保护位。
pub fn protect(addr: u64, size: u64, prot: u64) -> Result<(), Error> {
    libsys::mprotect(addr, size, prot)
}

/// 查询地址所在区域。
pub fn query(addr: u64) -> Result<u64, Error> {
    libsys::memory_query(addr)
}

/// 调整堆断点（分配器用；`new_break` 是**绝对**断点地址）。
pub fn grow(new_break: u64) -> Result<u64, Error> {
    libsys::brk(new_break)
}
