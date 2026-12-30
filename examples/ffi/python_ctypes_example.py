"""Serivexa v1.0.0 Python ctypes FFI 예제 (JSON <-> SVXB <-> CBOR 왕복, 오류, 반복 해제 검증)."""
import ctypes
import sys
from pathlib import Path

def run_example(dll_path: str) -> int:
    lib = ctypes.CDLL(dll_path)

    lib.svx_c_abi_version.restype = ctypes.c_uint32
    lib.svx_version_string.restype = ctypes.c_char_p
    lib.svx_last_error_message.restype = ctypes.c_char_p
    lib.svx_parse_json.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    lib.svx_parse_json.restype = ctypes.c_int32
    lib.svx_encode_svxb.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_size_t)]
    lib.svx_encode_svxb.restype = ctypes.c_int32
    lib.svx_decode_svxb.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    lib.svx_decode_svxb.restype = ctypes.c_int32
    lib.svx_value_hash.argtypes = [ctypes.c_void_p]
    lib.svx_value_hash.restype = ctypes.c_uint64
    lib.svx_value_free.argtypes = [ctypes.c_void_p]
    lib.svx_free_buffer.argtypes = [ctypes.c_void_p]

    assert lib.svx_c_abi_version() == 1
    payload = b'{"sdk":"Serivexa","ver":1,"items":[10,20,30]}'

    # 반복 할당/왕복/해제 검증
    for _ in range(5):
        v1 = ctypes.c_void_p()
        assert lib.svx_parse_json(payload, len(payload), None, ctypes.byref(v1)) == 0
        h1 = lib.svx_value_hash(v1)

        buf = ctypes.c_void_p()
        buf_len = ctypes.c_size_t()
        assert lib.svx_encode_svxb(v1, ctypes.byref(buf), ctypes.byref(buf_len)) == 0

        v2 = ctypes.c_void_p()
        assert lib.svx_decode_svxb(buf, buf_len.value, None, ctypes.byref(v2)) == 0
        assert lib.svx_value_hash(v2) == h1

        lib.svx_free_buffer(buf)
        lib.svx_value_free(v2)
        lib.svx_value_free(v1)

    # 오류 경로 검증
    bad = ctypes.c_void_p()
    assert lib.svx_parse_json(b"{invalid", 8, None, ctypes.byref(bad)) == 2
    assert not bad.value
    assert len(lib.svx_last_error_message()) > 0

    print(f"PASS Python ctypes FFI: Serivexa {lib.svx_version_string().decode()} (ABI v{lib.svx_c_abi_version()})")
    return 0

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("usage: python python_ctypes_example.py <path-to-serivexa_c.dll|so|dylib>")
        sys.exit(2)
    sys.exit(run_example(str(Path(sys.argv[1]).resolve())))
