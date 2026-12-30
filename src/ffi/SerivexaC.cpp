// Serivexa C11 ABI 구현 (v0.9 / v1.0.0).
// 모든 공개 C 함수는 예외가 C 경계를 넘지 않도록 try-catch로 보호한다.

#include <serivexa/serivexa_c.h>

#include <cstdlib>
#include <cstring>
#include <new>
#include <span>
#include <string>
#include <string_view>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>
#include <serivexa/base/Version.hpp>
#include <serivexa/binary/Binary.hpp>
#include <serivexa/datamodel/Value.hpp>
#include <serivexa/json/Json.hpp>
#if defined(SERIVEXA_C_HAS_CBOR)
#include <serivexa/cbor/Cbor.hpp>
#endif

struct svx_value_t {
    serivexa::Value value;
};

namespace {

thread_local std::string g_lastError;

void setLastError(std::string msg) noexcept {
    try {
        g_lastError = std::move(msg);
    } catch (...) {
    }
}

void clearLastError() noexcept {
    g_lastError.clear();
}

svx_status mapError(const serivexa::SerializationError& err) noexcept {
    setLastError(err.describe());
    switch (err.code) {
    case serivexa::SerializationErrorCode::InvalidArgument:
        return SVX_ERR_INVALID_ARGUMENT;
    case serivexa::SerializationErrorCode::InvalidSyntax:
    case serivexa::SerializationErrorCode::UnexpectedEnd:
    case serivexa::SerializationErrorCode::InvalidUtf8:
    case serivexa::SerializationErrorCode::InvalidEscape:
    case serivexa::SerializationErrorCode::InvalidNumber:
    case serivexa::SerializationErrorCode::DuplicateKey:
    case serivexa::SerializationErrorCode::InvalidHeader:
    case serivexa::SerializationErrorCode::TrailingData:
    case serivexa::SerializationErrorCode::InvalidValue:
        return SVX_ERR_PARSE;
    case serivexa::SerializationErrorCode::LimitExceeded:
        return SVX_ERR_LIMIT;
    case serivexa::SerializationErrorCode::TypeMismatch:
        return SVX_ERR_TYPE_MISMATCH;
    case serivexa::SerializationErrorCode::Unsupported:
        return SVX_ERR_UNSUPPORTED;
    case serivexa::SerializationErrorCode::IoError:
        return SVX_ERR_IO;
    default:
        return SVX_ERR_INTERNAL;
    }
}

serivexa::SerializationLimits toLimits(const svx_limits* lim) noexcept {
    serivexa::SerializationLimits out{};
    if (!lim) return out;
    if (lim->max_input_bytes > 0) out.maxInputBytes = lim->max_input_bytes;
    if (lim->max_depth > 0) out.maxDepth = lim->max_depth;
    if (lim->max_string_bytes > 0) out.maxStringBytes = lim->max_string_bytes;
    if (lim->max_container_elements > 0) {
        out.maxArrayElements = lim->max_container_elements;
        out.maxObjectMembers = lim->max_container_elements;
    }
    return out;
}

} // namespace

extern "C" {

uint32_t svx_c_abi_version(void) { return SERIVEXA_C_ABI_VERSION; }
int32_t svx_version_major(void) { return SERIVEXA_VERSION_MAJOR; }
int32_t svx_version_minor(void) { return SERIVEXA_VERSION_MINOR; }
int32_t svx_version_patch(void) { return SERIVEXA_VERSION_PATCH; }
const char* svx_version_string(void) { return SERIVEXA_VERSION_STRING; }

const char* svx_last_error_message(void) {
    return g_lastError.c_str();
}

svx_status svx_parse_json(const char* data, size_t len, const svx_limits* limits, svx_value** out_val) {
    clearLastError();
    if (!out_val || (!data && len > 0)) {
        setLastError("svx_parse_json: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_val = nullptr;
    try {
        serivexa::json::ParseOptions opt;
        opt.serialization.limits = toLimits(limits);
        auto res = serivexa::json::parse(std::string_view(data ? data : "", len), opt);
        if (!res) return mapError(res.error());
        *out_val = new (std::nothrow) svx_value_t{std::move(*res)};
        if (!*out_val) {
            setLastError("svx_parse_json: out of memory");
            return SVX_ERR_OOM;
        }
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        setLastError("svx_parse_json: out of memory");
        return SVX_ERR_OOM;
    } catch (const std::exception& e) {
        setLastError(e.what());
        return SVX_ERR_INTERNAL;
    } catch (...) {
        setLastError("svx_parse_json: unknown exception");
        return SVX_ERR_INTERNAL;
    }
}

svx_status svx_write_json(const svx_value* val, int32_t pretty, char** out_str, size_t* out_len) {
    clearLastError();
    if (!val || !out_str || !out_len) {
        setLastError("svx_write_json: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_str = nullptr;
    *out_len = 0;
    try {
        serivexa::json::WriteOptions opt;
        opt.indent = (pretty != 0) ? 2 : -1;
        auto res = serivexa::json::write(val->value, opt);
        if (!res) return mapError(res.error());
        char* buf = static_cast<char*>(std::malloc(res->size() + 1u));
        if (!buf) {
            setLastError("svx_write_json: out of memory");
            return SVX_ERR_OOM;
        }
        std::memcpy(buf, res->data(), res->size());
        buf[res->size()] = '\0';
        *out_str = buf;
        *out_len = res->size();
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        setLastError("svx_write_json: out of memory");
        return SVX_ERR_OOM;
    } catch (...) {
        setLastError("svx_write_json: internal error");
        return SVX_ERR_INTERNAL;
    }
}

svx_status svx_decode_svxb(const uint8_t* data, size_t len, const svx_limits* limits, svx_value** out_val) {
    clearLastError();
    if (!out_val || (!data && len > 0)) {
        setLastError("svx_decode_svxb: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_val = nullptr;
    try {
        serivexa::binary::ReadOptions opt;
        opt.serialization.limits = toLimits(limits);
        auto res = serivexa::binary::decode(std::span<const serivexa::u8>(data, len), opt);
        if (!res) return mapError(res.error());
        *out_val = new (std::nothrow) svx_value_t{std::move(res->value)};
        if (!*out_val) return SVX_ERR_OOM;
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        return SVX_ERR_OOM;
    } catch (...) {
        setLastError("svx_decode_svxb: internal error");
        return SVX_ERR_INTERNAL;
    }
}

svx_status svx_encode_svxb(const svx_value* val, uint8_t** out_bytes, size_t* out_len) {
    clearLastError();
    if (!val || !out_bytes || !out_len) {
        setLastError("svx_encode_svxb: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_bytes = nullptr;
    *out_len = 0;
    try {
        auto res = serivexa::binary::encode(val->value);
        if (!res) return mapError(res.error());
        uint8_t* buf = static_cast<uint8_t*>(std::malloc(res->size() > 0 ? res->size() : 1u));
        if (!buf) return SVX_ERR_OOM;
        if (!res->empty()) {
            std::memcpy(buf, res->data(), res->size());
        }
        *out_bytes = buf;
        *out_len = res->size();
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        return SVX_ERR_OOM;
    } catch (...) {
        setLastError("svx_encode_svxb: internal error");
        return SVX_ERR_INTERNAL;
    }
}

svx_status svx_decode_cbor(const uint8_t* data, size_t len, const svx_limits* limits, svx_value** out_val) {
    clearLastError();
#if defined(SERIVEXA_C_HAS_CBOR)
    if (!out_val || (!data && len > 0)) {
        setLastError("svx_decode_cbor: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_val = nullptr;
    try {
        serivexa::cbor::ReadOptions opt;
        opt.base.limits = toLimits(limits);
        auto res = serivexa::cbor::decode(std::span<const serivexa::u8>(data, len), opt);
        if (!res) return mapError(res.error());
        *out_val = new (std::nothrow) svx_value_t{std::move(*res)};
        if (!*out_val) return SVX_ERR_OOM;
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        return SVX_ERR_OOM;
    } catch (...) {
        setLastError("svx_decode_cbor: internal error");
        return SVX_ERR_INTERNAL;
    }
#else
    (void)data; (void)len; (void)limits; (void)out_val;
    setLastError("svx_decode_cbor: CBOR module not enabled");
    return SVX_ERR_UNSUPPORTED;
#endif
}

svx_status svx_encode_cbor(const svx_value* val, uint8_t** out_bytes, size_t* out_len) {
    clearLastError();
#if defined(SERIVEXA_C_HAS_CBOR)
    if (!val || !out_bytes || !out_len) {
        setLastError("svx_encode_cbor: invalid argument");
        return SVX_ERR_INVALID_ARGUMENT;
    }
    *out_bytes = nullptr;
    *out_len = 0;
    try {
        auto res = serivexa::cbor::encode(val->value);
        if (!res) return mapError(res.error());
        uint8_t* buf = static_cast<uint8_t*>(std::malloc(res->size() > 0 ? res->size() : 1u));
        if (!buf) return SVX_ERR_OOM;
        if (!res->empty()) {
            std::memcpy(buf, res->data(), res->size());
        }
        *out_bytes = buf;
        *out_len = res->size();
        return SVX_OK;
    } catch (const std::bad_alloc&) {
        return SVX_ERR_OOM;
    } catch (...) {
        setLastError("svx_encode_cbor: internal error");
        return SVX_ERR_INTERNAL;
    }
#else
    (void)val; (void)out_bytes; (void)out_len;
    setLastError("svx_encode_cbor: CBOR module not enabled");
    return SVX_ERR_UNSUPPORTED;
#endif
}

svx_value_kind svx_value_get_kind(const svx_value* val) {
    if (!val) return SVX_KIND_NULL;
    switch (val->value.type()) {
    case serivexa::ValueType::Null:   return SVX_KIND_NULL;
    case serivexa::ValueType::Bool:   return SVX_KIND_BOOL;
    case serivexa::ValueType::Int:    return SVX_KIND_INT64;
    case serivexa::ValueType::UInt:   return SVX_KIND_UINT64;
    case serivexa::ValueType::Float:  return SVX_KIND_DOUBLE;
    case serivexa::ValueType::String: return SVX_KIND_STRING;
    case serivexa::ValueType::Binary: return SVX_KIND_BINARY;
    case serivexa::ValueType::Array:  return SVX_KIND_ARRAY;
    case serivexa::ValueType::Object: return SVX_KIND_OBJECT;
    default:                          return SVX_KIND_NULL;
    }
}

uint64_t svx_value_hash(const svx_value* val) {
    if (!val) return 0;
    try {
        return val->value.hash();
    } catch (...) {
        return 0;
    }
}

void svx_value_free(svx_value* val) {
    delete val;
}

void svx_free_buffer(void* ptr) {
    std::free(ptr);
}

} // extern "C"
