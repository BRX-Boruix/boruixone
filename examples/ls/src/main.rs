//! `ls` —— 用 boruixone 重写的 coreutils 小工具（验收件；不碰 POSIX）。
//!
//! 用法：`ls [路径]`（默认 `/`）。输出：`大小  类型  名字`，末行 `total N`。

use boruixone::{fs, stream};

#[unsafe(no_mangle)]
pub extern "C" fn user_main(argc: isize, argv: *const *const u8) -> i32 {
    let line = unsafe { libsys::cmdline(argc, argv) }.unwrap_or(b"");
    let text = core::str::from_utf8(line).unwrap_or("").trim();
    let path = if text.is_empty() {
        "/"
    } else {
        text.split_whitespace().next().unwrap_or("/")
    };

    let mut o = stream::stdout();
    let list = match fs::list(path) {
        Ok(l) => l,
        Err(e) => {
            let _ = stream::print(&mut o, "ls: ");
            let _ = stream::print(&mut o, ErrorStr(e));
            let _ = stream::print(&mut o, "\n");
            return 1;
        }
    };

    let _ = stream::print(&mut o, path);
    let _ = stream::print(&mut o, ":\n");
    for i in 0..list.len() {
        let _ = stream::print(&mut o, "  ");
        let _ = stream::print_num(&mut o, list.size(i).unwrap_or(0));
        let _ = stream::print(&mut o, "  ");
        let _ = stream::print(&mut o, list.kind(i).unwrap_or("?"));
        let _ = stream::print(&mut o, "  ");
        let _ = stream::print(&mut o, list.name(i).unwrap_or("?"));
        let _ = stream::print(&mut o, "\n");
    }
    let _ = stream::print(&mut o, "total ");
    let _ = stream::print_num(&mut o, list.len() as u64);
    let _ = stream::print(&mut o, "\n");
    0
}

/// 错误码 → 文案（SDK 只给数值；这里够用）。
fn ErrorStr(e: libsys::Error) -> &'static str {
    match e {
        libsys::Error::NotFound => "not found",
        libsys::Error::PermissionDenied => "permission denied",
        libsys::Error::NotDirectory => "not a directory",
        libsys::Error::IsDirectory => "is a directory",
        _ => "error",
    }
}
