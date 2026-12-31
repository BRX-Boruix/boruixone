//! boruixone 机内自测：只用 SDK 的公开 API。
//!
//! 每个检查打一行 PASS/FAIL，末尾汇总 `BORUIXONE-SELFTEST pass=N fail=M`。
//! 带 `child` 参数时是子进程模式：打一行并退出 7（给 task.start/wait 用）。

extern crate alloc;

use core::sync::atomic::{AtomicU32, AtomicU64, Ordering};

use boruixone::{fs, identity, memory, stream, sync, task, thread};
use libsys::{Error, OpenFlags};

static PASS: AtomicU32 = AtomicU32::new(0);
static FAIL: AtomicU32 = AtomicU32::new(0);
static SLOT: AtomicU64 = AtomicU64::new(0);

const SELF: &str = "/volumes/BORUIX_DATA/3p/boruixone-selftest.elf";

fn check(name: &str, ok: bool) {
    let mut o = stream::stdout();
    let _ = stream::print(&mut o, if ok { "  PASS " } else { "  FAIL " });
    let _ = stream::print(&mut o, name);
    let _ = stream::print(&mut o, "\n");
    if ok {
        PASS.fetch_add(1, Ordering::Relaxed);
    } else {
        FAIL.fetch_add(1, Ordering::Relaxed);
    }
}

fn rw_create() -> OpenFlags {
    OpenFlags {
        read: true,
        write: true,
        create: true,
        truncate: true,
        append: false,
        directory: false,
        pipe: false,
        cloexec: false,
        exclusive: false,
    }
}

fn ro() -> OpenFlags {
    OpenFlags {
        read: true,
        write: false,
        create: false,
        truncate: false,
        append: false,
        directory: false,
        pipe: false,
        cloexec: false,
        exclusive: false,
    }
}

fn run_tests(argc: isize, argv: *const *const u8) -> i32 {
    // argv 精确数组模式下 cmdline() 是 None（没有「整条命令行」这回事）——一律走 args()。
    let mut words = unsafe { libsys::args(argc, argv) };
    let first = words.next().unwrap_or(b"");
    if first == b"child" {
        let mut o = stream::stdout();
        let w2 = words.next().unwrap_or(b"");
        if w2 == b"a b" {
            let _ = stream::print(&mut o, "SELFTEST-CHILD space-ok\n");
            return 9;
        }
        if w2 == b"pipecheck" {
            // 子进程的 stdout 已被父进程接到管道：写成功 → 21，写失败 → 22。
            let r = stream::print(&mut o, "PIPECHECK");
            return match r {
                Ok(()) => 21,
                Err(_) => 22,
            };
        }
        if w2 == b"envcheck" {
            let v = unsafe { libsys::env::var(argc, argv, b"BORUIXONE_TEST") };
            let ok = matches!(v, Some(x) if x == b"1" || x == b"BORUIXONE_TEST=1");
            return if ok { 31 } else { 32 };
        }
        if w2 == b"envinherit" {
            // env=None：该继承本进程（= 父给的）环境
            let spec = task::Spec::new(SELF).args(&["child", "envcheck"]);
            return match task::start(&spec) {
                Ok(mut t) => match t.wait(0) {
                    Ok(ex) => {
                        if ex.code == 31 {
                            33
                        } else {
                            34
                        }
                    }
                    Err(_) => 35,
                },
                Err(_) => 36,
            };
        }
        if w2 == b"cwd" {
            let ok = matches!(fs::cwd(), Ok(c) if c == "/volumes/BORUIX_DATA");
            let _ = stream::print(
                &mut o,
                if ok { "SELFTEST-CHILD cwd-ok\n" } else { "SELFTEST-CHILD cwd-BAD\n" },
            );
            return if ok { 11 } else { 12 };
        }
        let _ = stream::print(&mut o, "SELFTEST-CHILD ran\n");
        return 7;
    }

    let mut o = stream::stdout();
    let _ = stream::print(&mut o, "boruixone selftest\n");

    /* stream：标准流 + print */
    check("stream.stdout + print", stream::print(&mut o, "  (stdout ok)\n").is_ok());

    /* fs：list / stat / 不存在的路径 */
    match fs::list("/") {
        Ok(l) => check("fs.list / non-empty", l.len() > 0 && l.name(0).is_some_and(|n| !n.is_empty())),
        Err(_) => check("fs.list / non-empty", false),
    }
    check("fs.stat /", fs::stat("/").is_ok());
    check("fs.list missing -> NotFound", matches!(fs::list("/no/such/dir"), Err(Error::NotFound)));

    /* fs：建 / 删 目录 */
    let dir = "/volumes/BORUIX_DATA/3p/boruixone-selftest.dir";
    check("fs.create", fs::create(dir).is_ok());
    check("fs.remove", fs::remove(dir).is_ok());

    /* sync */
    match sync::Sync::create(0) {
        Ok(s) => {
            check("sync.wake", s.wake(1, 1).is_ok());
            check("sync.wait sees new value", s.wait(0, 0) == Ok(1));
            check("sync.destroy", s.destroy().is_ok());
        }
        Err(_) => check("sync.create", false),
    }

    /* thread */
    SLOT.store(0, Ordering::SeqCst);
    match thread::spawn(|| {
        SLOT.store(42, Ordering::SeqCst);
    }) {
        Ok(mut th) => {
            check("thread.join code 0", th.join() == Ok(0));
            check("thread ran (slot == 42)", SLOT.load(Ordering::SeqCst) == 42);
        }
        Err(_) => check("thread.spawn", false),
    }

    /* memory */
    match memory::map(4096) {
        Ok(a) => {
            let p = a as *mut u8;
            unsafe {
                *p = 0xAB;
                *p.add(4095) = 0xCD;
            }
            check("memory.map rw", unsafe { *p == 0xAB && *p.add(4095) == 0xCD });
            check("memory.unmap", memory::unmap(a, 4096).is_ok());
        }
        Err(_) => check("memory.map", false),
    }

    /* stream：文件 round trip */
    let path = "/volumes/BORUIX_DATA/3p/boruixone-selftest.tmp";
    match stream::Stream::open(path, rw_create()) {
        Ok(mut f) => {
            check("stream.write", f.write_all(b"hello boruixone").is_ok());
            drop(f);
            match stream::Stream::open(path, ro()) {
                Ok(mut g) => {
                    let mut buf = [0u8; 64];
                    match g.read(&mut buf) {
                        Ok(n) => check("stream.read roundtrip", &buf[..n] == b"hello boruixone"),
                        Err(_) => check("stream.read roundtrip", false),
                    }
                }
                Err(_) => check("stream.open read", false),
            }
        }
        Err(_) => check("stream.open write", false),
    }
    check("fs.remove tmp file", fs::remove(path).is_ok());

    /* stream：pipe */
    match stream::pipe() {
        Ok((mut rd, mut wr)) => {
            let _ = wr.write_all(b"ping");
            drop(wr);
            let mut buf = [0u8; 8];
            match rd.read(&mut buf) {
                Ok(n) => check("stream.pipe", &buf[..n] == b"ping"),
                Err(_) => check("stream.pipe", false),
            }
        }
        Err(_) => check("stream.pipe", false),
    }

    /* task：spawn 子进程 → wait 拿到退出码 */
    let spec = task::Spec::new(SELF).args(&["child"]);
    match task::start(&spec) {
        Ok(mut t) => match t.wait(0) {
            Ok(ex) => {
                check("task.wait code == 7", ex.code == 7);
                check("task.wait signal == 0", ex.signal == 0);
            }
            Err(e) => {
                let mut o = stream::stdout();
                let _ = stream::print(&mut o, "    wait errno=");
                let _ = stream::print_num(&mut o, e.to_errno() as u64);
                let _ = stream::print(&mut o, "\n");
                check("task.wait", false)
            }
        },
        Err(_) => check("task.start", false),
    }

    /* 新 ABI：带空格的参数（argv 精确数组） */
    {
        let spec = task::Spec::new(SELF).args(&["child", "a b"]);
        match task::start(&spec) {
            Ok(mut t) => match t.wait(0) {
                Ok(ex) => check("task.start space arg -> child saw it (code 9)", ex.code == 9),
                Err(_) => check("task.start space arg -> child saw it (code 9)", false),
            },
            Err(_) => check("task.start space arg -> child saw it (code 9)", false),
        }
    }

    /* 新 ABI：子进程 stdout 接管道 */
    {
        match stream::pipe() {
            Ok((mut rd, wr)) => {
                let started = {
                    let spec = task::Spec::new(SELF).args(&["child", "pipecheck"]).stdout(&wr);
                    task::start(&spec)
                };
                drop(wr);
                match started {
                    Ok(mut t) => {
                        let mut buf = [0u8; 256];
                        let mut got = 0usize;
                        // 管道读在「暂时没数据」时回 WouldBlock（EAGAIN）——按设计 SDK 不隐式重试，
                        // 由调用方让出后重试。
                        let mut spins = 0u32;
                        loop {
                            match rd.read(&mut buf[got..]) {
                                Ok(0) => break,
                                Ok(n) => {
                                    got += n;
                                    break;
                                }
                                Err(Error::WouldBlock) => {
                                    spins += 1;
                                    if spins > 1_000_000 {
                                        break;
                                    }
                                    let _ = libsys::yield_now();
                                }
                                Err(_) => break,
                            }
                        }
                        let text = core::str::from_utf8(&buf[..got]).unwrap_or("");
                        {
                            let mut o = stream::stdout();
                            let _ = stream::print(&mut o, "    pipe got=");
                            let _ = stream::print_num(&mut o, got as u64);
                            let _ = stream::print(&mut o, " text=[");
                            let _ = stream::print(&mut o, text);
                            let _ = stream::print(&mut o, "]\n");
                        }
                        check("task.start stdout->pipe", text.contains("PIPECHECK"));
                        match t.wait(0) {
                            Ok(ex) => {
                                let mut o = stream::stdout();
                                let _ = stream::print(&mut o, "    child exit code=");
                                let _ = stream::print_num(&mut o, ex.code);
                                let _ = stream::print(&mut o, "\n");
                            }
                            Err(_) => {}
                        }
                    }
                    Err(e) => {
                        let mut o = stream::stdout();
                        let _ = stream::print(&mut o, "    pipe start errno=");
                        let _ = stream::print_num(&mut o, e.to_errno() as u64);
                        let _ = stream::print(&mut o, "\n");
                        check("task.start stdout->pipe", false)
                    }
                }
            }
            Err(e) => {
                let mut o = stream::stdout();
                let _ = stream::print(&mut o, "    pipe() errno=");
                let _ = stream::print_num(&mut o, e.to_errno() as u64);
                let _ = stream::print(&mut o, "\n");
                check("task.start stdout->pipe", false)
            }
        }
    }

    /* 新 ABI：子进程 cwd */
    {
        let spec = task::Spec::new(SELF).args(&["child", "cwd"]).cwd("/volumes/BORUIX_DATA");
        match task::start(&spec) {
            Ok(mut t) => match t.wait(0) {
                Ok(ex) => check("task.start cwd -> child saw it (code 11)", ex.code == 11),
                Err(_) => check("task.start cwd -> child saw it (code 11)", false),
            },
            Err(_) => check("task.start cwd -> child saw it (code 11)", false),
        }
    }

    /* 异步模型（§1.5）：future / await_ / cancel */
    {
        match boruixone::future::Future::new(|| Ok::<u64, Error>(7u64)) {
            Ok(f) => check("future await_ -> value 7", f.await_() == Ok(7)),
            Err(_) => check("future await_ -> value 7", false),
        }
        match boruixone::future::Future::new(|| Ok::<u64, Error>(1u64)) {
            Ok(mut f) => {
                f.cancel();
                check("future cancel -> Interrupted", f.await_() == Err(Error::Interrupted));
            }
            Err(_) => check("future cancel -> Interrupted", false),
        }
        let fs: alloc::vec::Vec<_> = (0..2)
            .map(|i| boruixone::future::Future::new(move || Ok::<u64, Error>(i)))
            .filter_map(|r| r.ok())
            .collect();
        let got = boruixone::future::await_all(fs);
        check("future await_all -> 2 results", got.len() == 2 && got[0] == Ok(0) && got[1] == Ok(1));
    }

    /* env 继承（§1.5） */
    {
        let spec = task::Spec::new(SELF).args(&["child", "envcheck"]).env(&["BORUIXONE_TEST=1"]);
        match task::start(&spec) {
            Ok(mut t) => match t.wait(0) {
                Ok(ex) => check("env 显式传递 -> code 31", ex.code == 31),
                Err(_) => check("env 显式传递 -> code 31", false),
            },
            Err(_) => check("env 显式传递 -> code 31", false),
        }
        // 给子进程显式环境；子进程再用 env=None 起孙进程 —— 那条就是「继承」的验证。
        let spec = task::Spec::new(SELF)
            .args(&["child", "envinherit"])
            .env(&["BORUIXONE_TEST=1"]);
        match task::start(&spec) {
            Ok(mut t) => match t.wait(0) {
                Ok(ex) => check("env=None 继承父环境 -> grandchild 31 (33)", ex.code == 33),
                Err(_) => check("env=None 继承父环境 -> grandchild 31 (33)", false),
            },
            Err(_) => check("env=None 继承父环境 -> grandchild 31 (33)", false),
        }
    }

    /* identity */
    match identity::get() {
        Ok(id) => {
            let mut o = stream::stdout();
            let _ = stream::print(&mut o, "    identity uid=");
            let _ = stream::print_num(&mut o, id.uid as u64);
            let _ = stream::print(&mut o, " gid=");
            let _ = stream::print_num(&mut o, id.gid as u64);
            let _ = stream::print(&mut o, " caps=");
            let _ = stream::print_num(&mut o, id.caps as u64);
            let _ = stream::print(&mut o, "\n");
            check("identity.get uid == 1 (init/System)", id.uid == 1)
        }
        Err(_) => check("identity.get", false),
    }

    let _ = stream::print(&mut o, "BORUIXONE-SELFTEST pass=");
    let _ = stream::print_num(&mut o, PASS.load(Ordering::Relaxed) as u64);
    let _ = stream::print(&mut o, " fail=");
    let _ = stream::print_num(&mut o, FAIL.load(Ordering::Relaxed) as u64);
    let _ = stream::print(&mut o, "\n");
    if FAIL.load(Ordering::Relaxed) == 0 { 0 } else { 1 }
}

boruixone::main!(run_tests);
