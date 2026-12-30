// Serivexa v1.0.0 Rust FFI 예제 (serivexa_c 링크 시 실행 가능)
use std::ffi::c_void;

#[link(name = "serivexa_c")]
extern "C" {
    fn svx_c_abi_version() -> u32;
    fn svx_parse_json(data: *const u8, len: usize, limits: *const c_void, out_val: *mut *mut c_void) -> i32;
    fn svx_value_hash(val: *const c_void) -> u64;
    fn svx_value_free(val: *mut c_void);
}

fn main() {
    unsafe {
        assert_eq!(svx_c_abi_version(), 1);
        let json = br#"{"sdk":"Serivexa","ver":1}"#;
        let mut handle: *mut c_void = std::ptr::null_mut();
        let rc = svx_parse_json(json.as_ptr(), json.len(), std::ptr::null(), &mut handle);
        assert_eq!(rc, 0);
        assert!(!handle.is_null());
        let h = svx_value_hash(handle);
        svx_value_free(handle);
        println!("Rust FFI OK: hash={}", h);
    }
}
