//! `power` —— 关机 / 重启（终结性操作）。

use libsys::Error;

pub fn off() -> Result<(), Error> {
    libsys::power_off()
}

pub fn reboot() -> Result<(), Error> {
    libsys::reboot()
}
