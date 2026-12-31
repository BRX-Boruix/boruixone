//! `task` —— 进程（线程组）的生命周期。

use alloc::string::String;
use alloc::vec::Vec;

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

/// 把 spec 变成内核要的 (命令行, envp)。内核还做不到的字段**如实拒绝**（A4）。
fn prepare<'b>(spec: &Spec<'b>) -> Result<(String, Vec<&'b [u8]>), Error> {
    if spec.stdin.is_some() || spec.stdout.is_some() || spec.stderr.is_some() {
        // 缺口 2：子进程的流表只能从父克隆（kernel syscall.rs:4045-4054）
        return Err(Error::NotSupported);
    }
    if spec.cwd.is_some() {
        // 缺口 6：spawn 没有 cwd 参数
        return Err(Error::NotSupported);
    }
    let mut cmd = String::new();
    for (i, a) in spec.args.iter().enumerate() {
        if a.is_empty() || a.contains(' ') {
            // 缺口 1：内核只接一条命令行、按空白拆词、无引号语义
            return Err(Error::NotSupported);
        }
        if i > 0 {
            cmd.push(' ');
        }
        cmd.push_str(a);
    }
    let envv: Vec<&'b [u8]> = match spec.env {
        Some(list) => list.iter().map(|s| s.as_bytes()).collect(),
        None => Vec::new(),
    };
    Ok((cmd, envv))
}

/// 按规格造一个进程并启动。
pub fn start(spec: &Spec<'_>) -> Result<Task, Error> {
    let (cmd, envv) = prepare(spec)?;
    let pid = libsys::exec_path_env(spec.image, cmd.as_bytes(), &envv)?;
    Ok(Task { id: Some(pid) })
}

/// 同一个 task 换映像（不换 pid）。成功不返回。
pub fn replace(spec: &Spec<'_>) -> Result<core::convert::Infallible, Error> {
    let (cmd, envv) = prepare(spec)?;
    libsys::exec_replace_env(spec.image, cmd.as_bytes(), &envv)
}

/// 终止自己（不返回）。
pub fn exit(code: i32) -> ! {
    libsys::exit(code)
}

/// 自己是哪个 task（线程组组长 pid）。
pub fn current() -> Result<u64, Error> {
    libsys::getpid()
}
