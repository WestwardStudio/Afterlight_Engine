// Copyright (c) 2026 Westward Studio. All Rights Reserved.
//! The PoseDrive plugin's static library: `posedrive_core` (a `no_std` crate) plus what a standalone library of it needs,
//! a panic handler that stops the process. The engine's own build gets that from `ae_rust` instead, so the core crate
//! stays an rlib. The C ABI is the core's `ffi` module, re-exported here so the linker keeps it.
#![no_std]

pub use posedrive_core::ffi::*;

#[cfg(not(test))]
#[panic_handler]
fn on_panic(_info: &core::panic::PanicInfo) -> ! {
    extern "C" {
        fn abort() -> !;
    }
    // SAFETY: `abort` is the C runtime's, takes no arguments and never returns.
    unsafe { abort() }
}

/// `compiler_builtins` still names the unwinding personality routine; the library never unwinds (`panic = "abort"`).
#[cfg(not(test))]
#[no_mangle]
pub extern "C" fn rust_eh_personality() {}
