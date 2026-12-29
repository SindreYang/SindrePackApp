use std::ffi::c_char;

// These two functions are the deliberately tiny C ABI boundary consumed by
// the Qt GUI. They expose status only; no packer process is started here.
static VERSION: &[u8] = b"pack-core/0.1.0\0";
static BACKENDS: &[u8] =
    b"{\"sfx\":\"interface-only\",\"enigma_virtual_box\":\"interface-only\"}\0";

#[no_mangle]
pub extern "C" fn pack_core_version() -> *const c_char {
    VERSION.as_ptr().cast()
}

#[no_mangle]
pub extern "C" fn pack_core_backend_summary() -> *const c_char {
    BACKENDS.as_ptr().cast()
}

