//! The types of `include/nightjar_ps4.h` and the functions it declares.

use std::ffi::{CStr, CString, c_char, c_int, c_void};

use nightjar_core::session::Session;

use crate::stream::Host;

#[repr(C)]
pub struct NjStreamConfig {
    pub width: c_int,
    pub height: c_int,
    pub fps: c_int,
    pub bitrate_kbps: c_int,
    pub host_audio: c_int,
    pub optimize: c_int,
    pub display: c_int,
    pub controller: c_int,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Callbacks {
    pub user: *mut c_void,
    pub log: extern "C" fn(*mut c_void, *const c_char),
    pub pin: extern "C" fn(*mut c_void, *const c_char),
    pub video_setup: extern "C" fn(*mut c_void, u32, c_int, c_int, c_int) -> c_int,
    pub video_frame: extern "C" fn(*mut c_void, *const u8, usize, c_int) -> c_int,
    pub audio_setup:
        extern "C" fn(*mut c_void, c_int, c_int, c_int, c_int, *const u8, c_int) -> c_int,
    pub audio_packet: extern "C" fn(*mut c_void, *const u8, usize),
    pub terminated: extern "C" fn(*mut c_void, c_int),
}

// SAFETY: the header requires callbacks, and their `user` pointer, to work from any thread.
unsafe impl Send for Callbacks {}
unsafe impl Sync for Callbacks {}

impl Callbacks {
    pub fn log(&self, line: &str) {
        if let Ok(line) = CString::new(line) {
            (self.log)(self.user, line.as_ptr());
        }
    }
}

pub struct NjHost(Host);
pub struct NjStream(Session);

/// # Safety
/// `text` must be NULL or NUL-terminated.
unsafe fn string(text: *const c_char) -> String {
    if text.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(text) }
        .to_string_lossy()
        .into_owned()
}

/// # Safety
/// `buffer` must be NULL or hold `capacity` bytes.
unsafe fn report(buffer: *mut c_char, capacity: usize, message: &str) {
    if buffer.is_null() || capacity == 0 {
        return;
    }
    let length = message.len().min(capacity - 1);
    unsafe {
        std::ptr::copy_nonoverlapping(message.as_ptr().cast::<c_char>(), buffer, length);
        *buffer.add(length) = 0;
    }
}

/// # Safety
/// The pointers must be valid as `nightjar_ps4.h` describes them.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_open(
    address: *const c_char,
    data_dir: *const c_char,
    callbacks: *const Callbacks,
    error: *mut c_char,
    error_capacity: usize,
) -> *mut NjHost {
    let callbacks = unsafe { *callbacks };
    // A panic ends the app at once; say why in the log first.
    std::panic::set_hook(Box::new(move |panic| {
        let thread = std::thread::current();
        let name = thread.name().unwrap_or("?");
        callbacks.log(&format!("The engine stopped in thread {name}: {panic}"));
    }));
    let (address, data_dir) = unsafe { (string(address), string(data_dir)) };
    match Host::open(&address, &data_dir, callbacks) {
        Ok(host) => Box::into_raw(Box::new(NjHost(host))),
        Err(message) => {
            unsafe { report(error, error_capacity, &message) };
            std::ptr::null_mut()
        }
    }
}

/// # Safety
/// `host` must come from [`nj_open`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_host_name(host: *const NjHost) -> *const c_char {
    unsafe { &*host }.0.name.as_ptr()
}

/// # Safety
/// `host` must come from [`nj_open`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_app_count(host: *const NjHost) -> c_int {
    unsafe { &*host }.0.apps.len() as c_int
}

/// # Safety
/// `host` must come from [`nj_open`] and `index` be below [`nj_app_count`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_app_name(host: *const NjHost, index: c_int) -> *const c_char {
    unsafe { &*host }.0.apps[index as usize].1.as_ptr()
}

/// # Safety
/// `host` must come from [`nj_open`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_app_running(host: *const NjHost) -> c_int {
    unsafe { &*host }.0.running().map_or(-1, |i| i as c_int)
}

/// # Safety
/// `host` must come from [`nj_open`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_quit(
    host: *mut NjHost,
    error: *mut c_char,
    error_capacity: usize,
) -> c_int {
    match unsafe { &mut *host }.0.quit() {
        Ok(()) => 0,
        Err(message) => {
            unsafe { report(error, error_capacity, &message) };
            -1
        }
    }
}

/// # Safety
/// `host` must come from [`nj_open`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_forget(host: *mut NjHost) {
    unsafe { &*host }.0.forget();
}

/// # Safety
/// `host` must come from [`nj_open`]; it is freed here.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_close(host: *mut NjHost) {
    if !host.is_null() {
        drop(unsafe { Box::from_raw(host) });
    }
}

/// # Safety
/// The pointers must be valid as `nightjar_ps4.h` describes them.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_start(
    host: *mut NjHost,
    app: c_int,
    config: *const NjStreamConfig,
    callbacks: *const Callbacks,
    error: *mut c_char,
    error_capacity: usize,
) -> *mut NjStream {
    let (host, config, callbacks) = unsafe { (&mut *host, &*config, *callbacks) };
    match host.0.start(app.max(0) as usize, config, callbacks) {
        Ok(session) => {
            session.input(|queue| {
                // Every button and analog triggers.
                let _ =
                    queue.send_controller_arrival(0, 1, config.controller as u8, 0x0010_f3ff, 0x01);
            });
            Box::into_raw(Box::new(NjStream(session)))
        }
        Err(message) => {
            unsafe { report(error, error_capacity, &message) };
            std::ptr::null_mut()
        }
    }
}

/// # Safety
/// `stream` must come from [`nj_start`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_controller(
    stream: *mut NjStream,
    buttons: u32,
    left_trigger: u8,
    right_trigger: u8,
    left_x: i16,
    left_y: i16,
    right_x: i16,
    right_y: i16,
) {
    let session = unsafe { &(*stream).0 };
    session.input(|queue| {
        // A full queue drops this state; the next call sends the newer one.
        let _ = queue.send_controller(
            0,
            1,
            buttons,
            left_trigger,
            right_trigger,
            (left_x, left_y),
            (right_x, right_y),
        );
    });
}

/// # Safety
/// `stream` must come from [`nj_start`]; it is freed here.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_disconnect(stream: *mut NjStream) {
    if !stream.is_null() {
        unsafe { Box::from_raw(stream) }.0.stop();
    }
}
