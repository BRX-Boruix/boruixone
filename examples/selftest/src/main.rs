//! boruixone 机内自测：只用 SDK 的公开 API。
//!
//! 每个检查打一行 PASS/FAIL，末尾汇总 `BORUIXONE-SELFTEST pass=N fail=M`。
//! 带 `child` 参数时是子进程模式：打一行并退出 7（给 task.start/wait 用）。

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

#[unsafe(no_mangle)]
pub extern "C" fn user_main(argc: isize, argv: *const *const u8) -> i32 {
    let line = unsafe { libsys::cmdline(argc, argv) }.unwrap_or(b"");
    let text = core::str::from_utf8(line).unwrap_or("");
    if text.starts_with("child") {
        let mut o = stream::stdout();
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

    /* 缺口如实拒绝（A4） */
    {
        let out = stream::stdout();
        let s1 = task::Spec::new(SELF).stdout(&out);
        check("task.start stdio -> NotSupported", matches!(task::start(&s1), Err(Error::NotSupported)));
        let s2 = task::Spec::new(SELF).args(&["a b"]);
        check("task.start arg-with-space -> NotSupported", matches!(task::start(&s2), Err(Error::NotSupported)));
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
