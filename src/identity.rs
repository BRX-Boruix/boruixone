//! `identity` —— 身份（uid / gid / 能力位）与补充组。

use alloc::vec::Vec;
use libsys::Error;

/// 能力位（ADR-040 §2.3：固定 5 个，无预留位）。
pub const CAP_SYSTEM: u32 = 1 << 0;
pub const CAP_DEVICE: u32 = 1 << 1;
pub const CAP_MEMORY: u32 = 1 << 2;
pub const CAP_KILL: u32 = 1 << 3;
pub const CAP_OWNER: u32 = 1 << 4;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Identity {
    pub uid: u32,
    pub gid: u32,
    pub caps: u32,
}

/// 取身份。
pub fn get() -> Result<Identity, Error> {
    let i = libsys::identity_query()?;
    Ok(Identity { uid: i.uid, gid: i.gid, caps: i.caps })
}

/// 设身份（进程组级；无 `CAP_SYSTEM` 只能降权或不变，否则 `PermissionDenied`）。
pub fn set(uid: u32, gid: u32, caps: u32) -> Result<(), Error> {
    libsys::identity_set(uid, gid, caps)
}

/// 取补充组。
pub fn groups() -> Result<Vec<u32>, Error> {
    let mut buf = [0u32; 32];
    let n = libsys::groups_get(&mut buf)?;
    Ok(buf[..n].to_vec())
}

/// 设补充组（无 `CAP_SYSTEM` 只能收缩）。
pub fn set_groups(gids: &[u32]) -> Result<(), Error> {
    libsys::groups_set(gids).map(|_| ())
}
