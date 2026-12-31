//! `task` —— 进程（线程组）的生命周期。


use libsys::Error;

use crate::stream::Stream;

/// 进程规格：`Spec::new(image)` 起手，再按需加参数 / 环境 / 流。
pub struct Spec<'a> {
    pub image: &'a str,
    pub args: &'a [&'a str],
    pub env: Option<&'a [&'a str]>,
    pub stdin: Option<&'a Stream>,
    pub stdout: Option<&'a Stream>,
    pub stderr: Option<&'a Stream>,
    pub cwd: Option<&'a str>,
}

impl<'a> Spec<'a> {
    pub const fn new(image: &'a str) -> Self {
        Spec {
            image,
            args: &[],
            env: None,
            stdin: None,
            stdout: None,
            stderr: None,
            cwd: None,
        }
    }

    pub const fn args(mut self, args: &'a [&'a str]) -> Self {
        self.args = args;
        self
    }

    pub const fn env(mut self, env: &'a [&'a str]) -> Self {
        self.env = Some(env);
        self
    }

    pub const fn cwd(mut self, cwd: &'a str) -> Self {
        self.cwd = Some(cwd);
        self
    }

    pub const fn stdin(mut self, s: &'a Stream) -> Self {
        self.stdin = Some(s);
        self
    }

    pub const fn stdout(mut self, s: &'a Stream) -> Self {
        self.stdout = Some(s);
        self
    }

    pub const fn stderr(mut self, s: &'a Stream) -> Self {
        self.stderr = Some(s);
        self
    }
}

/// 退出结果。`signal == 0` 表示正常退出。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Exit {
    pub pid: u64,
    pub code: u64,
    pub signal: u32,
}

/// 一个 task 的句柄。
pub struct Task {
    id: Option<u64>,
}

impl Task {
    pub fn pid(&self) -> Option<u64> {
        self.id
    }

    /// 等它退出。**成功即消费句柄**；超时（`WouldBlock`）不消费，可以再等。
    pub fn wait(&mut self, timeout_ns: u64) -> Result<Exit, Error> {
        let pid = self.id.ok_or(Error::InvalidParam)?;
        let w = libsys::waitpid(pid, timeout_ns)?;
        self.id = None;
        Ok(Exit {
            pid: w.pid,
            code: w.code,
            signal: 0,
        })
    }

    /// 向它发信号。
    pub fn signal(&self, sig: u32) -> Result<(), Error> {
        let pid = self.id.ok_or(Error::InvalidParam)?;
        libsys::kill(pid, sig as u64).map(|_| ())
    }
}

/// spec 里的 stdio 句柄 → 内核要的 fd 数组（`SPAWN_INHERIT` = 继承父同号 fd）。
fn stdio_of(spec: &Spec<'_>) -> Result<[u64; 3], Error> {
    let mut out = [libsys::SPAWN_INHERIT; 3];
    if let Some(s) = spec.stdin {
        out[0] = s.id().ok_or(Error::InvalidParam)?;
    }
    if let Some(s) = spec.stdout {
        out[1] = s.id().ok_or(Error::InvalidParam)?;
    }
    if let Some(s) = spec.stderr {
        out[2] = s.id().ok_or(Error::InvalidParam)?;
    }
    Ok(out)
}

/// 子进程的环境：显式给了就用；`None` ⇒ 继承本进程入口环境（剔除内核保留键）。
fn child_env<'a>(spec: &'a Spec<'_>) -> alloc::vec::Vec<&'a [u8]> {
    match spec.env {
        Some(list) => list.iter().map(|s| s.as_bytes()).collect(),
        None => crate::env::inherited()
            .iter()
            .filter(|e| !crate::env::is_reserved(e))
            .map(|e| e.as_slice())
            .collect(),
    }
}

/// 按规格造一个进程并启动。
///
/// argv 精确数组（带空格的参数也照样是**一个**参数）、stdio 映射、cwd 都走内核的
/// 新参数域（`SYS_TASK_SPAWN` 的 a6）。
pub fn start(spec: &Spec<'_>) -> Result<Task, Error> {
    let args: alloc::vec::Vec<&[u8]> = spec.args.iter().map(|s| s.as_bytes()).collect();
    let envv = child_env(spec);
    let stdio = stdio_of(spec)?;
    let pid = libsys::exec_path_spec(spec.image, &args, &envv, stdio, spec.cwd)?;
    Ok(Task { id: Some(pid) })
}

/// 同一个 task 换映像（不换 pid）。成功不返回。
pub fn replace(spec: &Spec<'_>) -> Result<core::convert::Infallible, Error> {
    let args: alloc::vec::Vec<&[u8]> = spec.args.iter().map(|s| s.as_bytes()).collect();
    let envv = child_env(spec);
    let stdio = stdio_of(spec)?;
    libsys::exec_replace_spec(spec.image, &args, &envv, stdio, spec.cwd)
}

/// 终止自己（不返回）。
pub fn exit(code: i32) -> ! {
    libsys::exit(code)
}

/// 自己是哪个 task（线程组组长 pid）。
pub fn current() -> Result<u64, Error> {
    libsys::getpid()
}
