//! The types of `include/nightjar_ps4.h` and the functions it declares.

use std::ffi::{CStr, CString, c_char, c_int, c_void};

use nightjar_core::session::Session;

use crate::stream;

#[repr(C)]
pub struct NjConfig {
    address: *const c_char,
    data_dir: *const c_char,
    app: *const c_char,
    width: c_int,
    height: c_int,
    fps: c_int,
    bitrate_kbps: c_int,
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
    pub found: extern "C" fn(*mut c_void),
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

pub struct Settings {
    pub address: String,
    pub data_dir: String,
    pub app: String,
    pub width: i32,
    pub height: i32,
    pub fps: i32,
    pub bitrate_kbps: i32,
}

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
/// The pointers must be valid as `nightjar_ps4.h` describes them.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_connect(
    config: *const NjConfig,
    callbacks: *const Callbacks,
    error: *mut c_char,
    error_capacity: usize,
) -> *mut NjStream {
    let (config, callbacks) = unsafe { (&*config, *callbacks) };
    // A panic ends the app at once; say why in the log first.
    std::panic::set_hook(Box::new(move |panic| {
        let thread = std::thread::current();
        let name = thread.name().unwrap_or("?");
        callbacks.log(&format!("The engine stopped in thread {name}: {panic}"));
    }));
    let settings = unsafe {
        Settings {
            address: string(config.address),
            data_dir: string(config.data_dir),
            app: string(config.app),
            width: config.width,
            height: config.height,
            fps: config.fps,
            bitrate_kbps: config.bitrate_kbps,
        }
    };
    match stream::connect(&settings, callbacks) {
        Ok(session) => Box::into_raw(Box::new(NjStream(session))),
        Err(message) => {
            if error_capacity > 0 {
                let length = message.len().min(error_capacity - 1);
                unsafe {
                    std::ptr::copy_nonoverlapping(message.as_ptr(), error.cast::<u8>(), length);
                    *error.add(length) = 0;
                }
            }
            std::ptr::null_mut()
        }
    }
}

/// # Safety
/// `stream` must come from [`nj_connect`] and not be disconnected.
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
/// `stream` must come from [`nj_connect`]; it is freed here.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nj_disconnect(stream: *mut NjStream) {
    if !stream.is_null() {
        unsafe { Box::from_raw(stream) }.0.stop();
    }
}
