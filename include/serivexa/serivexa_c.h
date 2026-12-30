#ifndef SERIVEXA_C_H
#define SERIVEXA_C_H
/*
 * Serivexa C11 ABI 공개 헤더 (v0.9 / v1.0.0).
 * 순수 C11 환경 및 FFI(C#, Python, Rust, Nova)에서 JSON / SVXB / CBOR 직렬화와
 * 공통 DataModel(불투명 핸들 svx_value)을 안전하게 사용한다.
 *
 * 소유권 및 수명 규칙:
 * - svx_parse_json / svx_decode_svxb / svx_decode_cbor 가 반환한 svx_value* 는
 *   반드시 svx_value_free() 로 해제한다.
 * - svx_write_json / svx_encode_svxb / svx_encode_cbor 가 반환한 출력 버퍼는
 *   반드시 svx_free_buffer() 로 해제한다 (할당한 라이브러리에서 해제).
 * - svx_last_error_message() 가 반환하는 문자열은 호출 스레드에 국한되며,
 *   같은 스레드에서 다음 Serivexa C API 를 호출할 때까지 유효하다.
 * - 모든 함수는 NULL 입력을 안전하게 처리하며 C++ 예외를 C 경계 밖으로 전파하지 않는다.
 */

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(SERIVEXA_C_BUILDING_DLL)
#    define SERIVEXA_C_API __declspec(dllexport)
#  elif defined(SERIVEXA_C_STATIC)
#    define SERIVEXA_C_API
#  else
#    define SERIVEXA_C_API __declspec(dllimport)
#  endif
#else
#  define SERIVEXA_C_API __attribute__((visibility("default")))
#endif

#define SERIVEXA_C_ABI_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct svx_value_t svx_value;

typedef enum svx_status_e {
    SVX_OK = 0,
    SVX_ERR_INVALID_ARGUMENT = 1,
    SVX_ERR_PARSE = 2,
    SVX_ERR_LIMIT = 3,
    SVX_ERR_TYPE_MISMATCH = 4,
    SVX_ERR_UNSUPPORTED = 5,
    SVX_ERR_IO = 6,
    SVX_ERR_OOM = 7,
    SVX_ERR_INTERNAL = 8
} svx_status;

typedef enum svx_value_kind_e {
    SVX_KIND_NULL = 0,
    SVX_KIND_BOOL = 1,
    SVX_KIND_INT64 = 2,
    SVX_KIND_UINT64 = 3,
    SVX_KIND_DOUBLE = 4,
    SVX_KIND_STRING = 5,
    SVX_KIND_BINARY = 6,
    SVX_KIND_ARRAY = 7,
    SVX_KIND_OBJECT = 8
} svx_value_kind;

typedef struct svx_limits_s {
    size_t max_input_bytes;
    size_t max_depth;
    size_t max_string_bytes;
    size_t max_container_elements;
} svx_limits;

/* --- 버전 및 ABI 쿼리 --- */
SERIVEXA_C_API uint32_t svx_c_abi_version(void);
SERIVEXA_C_API int32_t svx_version_major(void);
SERIVEXA_C_API int32_t svx_version_minor(void);
SERIVEXA_C_API int32_t svx_version_patch(void);
SERIVEXA_C_API const char* svx_version_string(void);

/* --- 스레드 로컬 마지막 오류 메시지 --- */
SERIVEXA_C_API const char* svx_last_error_message(void);

/* --- JSON 파싱/출력 --- */
SERIVEXA_C_API svx_status svx_parse_json(
    const char* data, size_t len, const svx_limits* limits, svx_value** out_val);
SERIVEXA_C_API svx_status svx_write_json(
    const svx_value* val, int32_t pretty, char** out_str, size_t* out_len);

/* --- SVXB 바이너리 디코딩/인코딩 --- */
SERIVEXA_C_API svx_status svx_decode_svxb(
    const uint8_t* data, size_t len, const svx_limits* limits, svx_value** out_val);
SERIVEXA_C_API svx_status svx_encode_svxb(
    const svx_value* val, uint8_t** out_bytes, size_t* out_len);

/* --- CBOR (RFC 8949) 디코딩/인코딩 --- */
SERIVEXA_C_API svx_status svx_decode_cbor(
    const uint8_t* data, size_t len, const svx_limits* limits, svx_value** out_val);
SERIVEXA_C_API svx_status svx_encode_cbor(
    const svx_value* val, uint8_t** out_bytes, size_t* out_len);

/* --- Value 조회 및 결정론적 해시 --- */
SERIVEXA_C_API svx_value_kind svx_value_get_kind(const svx_value* val);
SERIVEXA_C_API uint64_t svx_value_hash(const svx_value* val);

/* --- 핸들 및 버퍼 해제 (NULL 안전) --- */
SERIVEXA_C_API void svx_value_free(svx_value* val);
SERIVEXA_C_API void svx_free_buffer(void* ptr);

#ifdef __cplusplus
}
#endif

#endif /* SERIVEXA_C_H */
