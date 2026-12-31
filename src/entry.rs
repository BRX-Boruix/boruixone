//! `entry` —— 入口包装：跑用户 main，退出前检查未观察的 future（设计 §1.5）。
//!
//! 「未观察的 future」是契约违反：SDK 记账，退出时**非零退出码 + 指名道姓**（不是 warning）。

use crate::{stream};

/// 跑 `f`，然后检查未观察的 future。有未观察的 ⇒ 打一行并返回非零（70）。
pub fn run(argc: isize, argv: *const *const u8, f: fn(isize, *const *const u8) -> i32) -> i32 {
    // 先把入口环境抄下来：`Spec.env = None` 的继承靠它。
    crate::env::init(argc, argv);
    let rc = f(argc, argv);
    let n = crate::future::unobserved();
    if n > 0 {
        let mut o = stream::stderr();
        let _ = stream::print(&mut o, "boruixone: ");
        let _ = stream::print_num(&mut o, n as u64);
        let _ = stream::print(&mut o, " future(s) never awaited/cancelled\n");
        return 70;
    }
    rc
}

/// 入口包装宏：`boruixone::main!(my_main);`（生成 `user_main` 并接上退出检查）。
#[macro_export]
macro_rules! main {
    ($f:path) => {
        #[unsafe(no_mangle)]
        pub extern "C" fn user_main(argc: isize, argv: *const *const u8) -> i32 {
            $crate::entry::run(argc, argv, $f)
        }
    };
}
