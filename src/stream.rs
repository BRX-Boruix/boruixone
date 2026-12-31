//! `stream` —— 打开的流（文件、终端、管道、设备）。

use libsys::{Error, OpenFlags, Permissions, StatInfo};

/// 一个流的句柄。`Drop` 会关掉它（标准流除外——它们是借来的）。
pub struct Stream {
    id: Option<u64>,
    owned: bool,
}

impl Stream {
    pub fn id(&self) -> Option<u64> {
        self.id
    }

    fn fd(&self) -> Result<u64, Error> {
        self.id.ok_or(Error::InvalidParam)
    }

    pub fn open(path: &str, flags: OpenFlags) -> Result<Stream, Error> {
        let fd = libsys::open(path, flags, Permissions::read_write())?;
        Ok(Stream {
            id: Some(fd),
            owned: true,
        })
    }

    pub fn read(&mut self, buf: &mut [u8]) -> Result<usize, Error> {
        libsys::read(self.fd()?, buf)
    }

    pub fn write(&mut self, buf: &[u8]) -> Result<usize, Error> {
        libsys::write(self.fd()?, buf)
    }

    pub fn write_all(&mut self, mut buf: &[u8]) -> Result<(), Error> {
        while !buf.is_empty() {
            let n = libsys::write(self.fd()?, buf)?;
            if n == 0 {
                return Err(Error::NoSpace);
            }
            buf = &buf[n..];
        }
        Ok(())
    }

    pub fn seek(&mut self, off: i64, whence: u64) -> Result<u64, Error> {
        libsys::lseek(self.fd()?, off, whence)
    }

    pub fn stat(&self) -> Result<StatInfo, Error> {
        libsys::fstat(self.fd()?)
    }

    pub fn truncate(&mut self, len: u64) -> Result<(), Error> {
        libsys::ftruncate(self.fd()?, len)
    }

    pub fn sync(&mut self) -> Result<(), Error> {
        libsys::fsync(self.fd()?)
    }

    pub fn lock(&mut self, cmd: u64) -> Result<(), Error> {
        libsys::flock(self.fd()?, cmd)
    }

    pub fn mode(&mut self, bits: u32) -> Result<(), Error> {
        libsys::fchmod(self.fd()?, bits)
    }

    pub fn owner(&mut self, uid: u32, gid: u32) -> Result<(), Error> {
        libsys::fchown(self.fd()?, uid, gid)
    }

    pub fn flags(&self) -> Result<u64, Error> {
        libsys::fd_flags(self.fd()?)
    }

    pub fn set_flags(&self, flags: u64) -> Result<(), Error> {
        libsys::fd_set_flags(self.fd()?, flags)
    }

    /// 复制句柄到指定的 fd 号（`dup2` 语义）。
    pub fn dup_to(&self, new_fd: u64) -> Result<Stream, Error> {
        libsys::dup2(self.fd()?, new_fd).map(|fd| Stream {
            id: Some(fd),
            owned: true,
        })
    }

    /// 关句柄（消费）。
    pub fn close(mut self) -> Result<(), Error> {
        let fd = self.id.take().ok_or(Error::InvalidParam)?;
        self.owned = false;
        libsys::close(fd)
    }
}

impl Drop for Stream {
    fn drop(&mut self) {
        if self.owned {
            if let Some(fd) = self.id.take() {
                let _ = libsys::close(fd);
            }
        }
    }
}

/// 造一对匿名管道（读端、写端）。
pub fn pipe() -> Result<(Stream, Stream), Error> {
    let (r, w) = libsys::pipe_create()?;
    Ok((
        Stream { id: Some(r), owned: true },
        Stream { id: Some(w), owned: true },
    ))
}

/// 继承来的三个标准流（借来的句柄——`Drop` 不会关它）。
pub fn stdin() -> Stream {
    Stream { id: Some(libsys::STDIN), owned: false }
}

pub fn stdout() -> Stream {
    Stream { id: Some(libsys::STDOUT), owned: false }
}

pub fn stderr() -> Stream {
    Stream { id: Some(libsys::STDERR), owned: false }
}

/// 写一段文本（顶层辅助，不是 stream 的方法）。
pub fn print(s: &mut Stream, text: &str) -> Result<(), Error> {
    s.write_all(text.as_bytes())
}

/// 写一个十进制数（顶层辅助）。
pub fn print_num(s: &mut Stream, v: u64) -> Result<(), Error> {
    let mut buf = [0u8; 20];
    let mut i = buf.len();
    let mut n = v;
    loop {
        i -= 1;
        buf[i] = b'0' + (n % 10) as u8;
        n /= 10;
        if n == 0 {
            break;
        }
    }
    s.write_all(&buf[i..])
}
