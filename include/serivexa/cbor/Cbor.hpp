#pragma once
// CBOR (Concise Binary Object Representation, RFC 8949) 포맷 모듈 (Cbor 모듈, v0.3.0).
//
// 포맷 독립 DataModel::Value 와 RFC 8949 CBOR 바이트열 간 양방향 변환, 그리고 serialize() 를 가진
// C++ 객체의 CBOR 직렬화/역직렬화를 제공한다.
// - 지원 Major Type: 0 (Unsigned Int), 1 (Negative Int), 2 (Byte String), 3 (UTF-8 Text String),
//   4 (Array), 5 (Map — 문자열 키), 7 (False/True/Null/Float16/Float32/Float64).
// - 보안: SerializationLimits 및 UTF-8 검증, CancelToken 적용.
//
// 스레드 안전: 모든 함수는 상태 없는 순수 함수로 다중 스레드에서 동시에 호출할 수 있다.

#include <span>
#include <vector>

#include <serivexa/archive/ValueArchive.hpp>
#include <serivexa/base/Options.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::cbor {

enum class DuplicateKeyPolicy : u8 { Reject = 0, KeepLast, KeepFirst };

struct WriteOptions {
    SerializationOptions base{};
    bool sortKeys = false;
    bool allowNonFinite = false;
};

struct ReadOptions {
    SerializationOptions base{};
    bool allowNonFinite = false;
    DuplicateKeyPolicy duplicateKey = DuplicateKeyPolicy::Reject;
};

// Value 를 RFC 8949 CBOR 바이트열로 인코딩한다.
[[nodiscard]] SerializationResult<std::vector<u8>> encode(const Value& value, const WriteOptions& options = {});
[[nodiscard]] Status encodeTo(std::vector<u8>& out, const Value& value, const WriteOptions& options = {});

// RFC 8949 CBOR 바이트열을 Value 로 디코딩한다.
[[nodiscard]] SerializationResult<Value> decode(std::span<const u8> bytes, const ReadOptions& options = {});

// serialize() 를 가진 C++ 객체 T 를 CBOR 바이트열로 직렬화한다.
template <class T>
[[nodiscard]] SerializationResult<std::vector<u8>> serialize(const T& object, const WriteOptions& options = {}) {
    auto val = toValue(object, options.base);
    if (!val) {
        return std::unexpected(val.error());
    }
    return encode(*val, options);
}

// CBOR 바이트열을 C++ 객체 T 로 역직렬화한다.
template <class T>
[[nodiscard]] SerializationResult<T> deserialize(std::span<const u8> bytes, const ReadOptions& options = {}) {
    auto val = decode(bytes, options);
    if (!val) {
        return std::unexpected(val.error());
    }
    return fromValue<T>(*val, options.base);
}

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::cbor
