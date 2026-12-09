#pragma once
// Serivexa Binary Format (SVXB) — 범용 · 자기 기술 바이너리 직렬화 (Binary 모듈).
// 규격: docs/FORMAT_SPECIFICATION.md 3장. Genesyra 의 기존 바이트는 LegacyCodec.hpp (따로, 섞지 않는다).
//
//   auto bytes = serivexa::binary::serialize(player);                  // SerializationResult<std::vector<u8>>
//   auto back  = serivexa::binary::deserialize<Player>(*bytes);        // SerializationResult<Player>
//   auto value = serivexa::binary::decode(*bytes);                     // 스키마 없이 DataModel Value 로
//
// 형식 요약 (모두 리틀 엔디안 · LEB128)
//   헤더    "SVXB" | version u8 (=1) | flags u8 (bit0 = FNV-1a 64 체크섬) | dataVersion varU | payloadLength varU
//   payload 값 하나 (아래 태그) | [체크섬 fixed64 — flags bit0]
//   태그    00 null · 01 false · 02 true · 03 음의 정수 (varU n, 값 = -1-n) · 04 0 이상 정수 (varU) · 05 f64 · 06 f32 ·
//           07 문자열 (varU 길이 + UTF-8) · 08 바이너리 (varU 길이 + 바이트) · 09 배열 (varU 개수 + 값…) ·
//           0A 객체 (varU 개수 + (varU 키 길이 + 키 + 값)…)
// 결정론: 정수는 한 가지 표현만 (0 이상 = 04), varint 는 최소 길이 (읽을 때 과잉 길이 거절), 객체는 쓰는 순서 그대로
// (deterministic/sortKeys 면 키 정렬). 같은 입력 · 옵션 → 같은 바이트.
//
// 읽기는 신뢰할 수 없는 입력을 전제로 한다: 길이 · 개수 · 깊이 · 메모리 예산 (SerializationLimits), UTF-8, 중복 키, 남은 바이트,
// 헤더 · 버전 · 체크섬을 모두 검사한다. 오류에는 바이트 오프셋이 들어 있다.
// 스레드 안전: 함수는 재진입 가능. 객체 (BinarySink 등) 는 한 스레드가 쓴다.

#include <span>
#include <string_view>
#include <vector>

#include <axiontela/serialization/ByteStream.hpp>

#include <serivexa/archive/ValueArchive.hpp>
#include <serivexa/base/Utf8.hpp>
#include <serivexa/binary/Endian.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary {

inline constexpr std::string_view kMagic = "SVXB";
inline constexpr u8 kFormatVersion = 1;
inline constexpr u8 kFlagChecksum = 0x01;
inline constexpr u8 kKnownFlags = kFlagChecksum;

enum class Tag : u8 {
    Null = 0x00,
    False = 0x01,
    True = 0x02,
    NegInt = 0x03,
    UInt = 0x04,
    F64 = 0x05,
    F32 = 0x06,
    String = 0x07,
    Binary = 0x08,
    Array = 0x09,
    Object = 0x0A,
};

struct WriteOptions {
    SerializationOptions serialization{};
    bool header = true;     // false = payload 만 (다른 컨테이너 안에 넣을 때)
    bool checksum = false;  // FNV-1a 64 (무결성 — 보안 서명이 아니다)
    DataVersion dataVersion{};
    bool sortKeys = false;  // 객체 키 정렬 (serialization.deterministic 이면 켜진 것으로 본다)
};

struct ReadOptions {
    SerializationOptions serialization{};
    bool header = true;
    bool requireChecksum = false; // 체크섬 없는 입력을 거절한다
};

struct Header {
    u8 formatVersion = kFormatVersion;
    u8 flags = 0;
    DataVersion dataVersion{};
    usize payloadOffset = 0;
    usize payloadSize = 0;
};

struct Decoded {
    Value value;
    DataVersion dataVersion{};
};

// 헤더만 읽는다 (magic · 버전 · 알 수 없는 플래그 · 길이 · 체크섬 자리 검사). 체크섬 값은 검사하지 않는다
[[nodiscard]] SerializationResult<Header> readHeader(std::span<const u8> bytes);

[[nodiscard]] SerializationResult<std::vector<u8>> encode(const Value& value, const WriteOptions& options = {});
[[nodiscard]] SerializationResult<Decoded> decode(std::span<const u8> bytes, const ReadOptions& options = {});

// --- 스트리밍 Writer (Archive Sink 프로토콜) ---------------------------------------
// 값을 바로 바이트로 쓴다 (중간 Value 없음). 헤더 없이 payload 만 쓴다 — 헤더는 finish() 가 붙인다.
class BinarySink {
public:
    static constexpr bool kNeedsFieldCount = true;

    BinarySink(std::vector<u8>& out, SerializationContext& context) noexcept
        : m_out(out), m_writer(out), m_ctx(context) {}

    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] Status writeNull() { return tag(Tag::Null); }
    [[nodiscard]] Status writeBool(bool v) { return tag(v ? Tag::True : Tag::False); }
    [[nodiscard]] Status writeInt(i64 v) {
        if (v >= 0) {
            return writeUInt(static_cast<u64>(v));
        }
        if (auto s = tag(Tag::NegInt); !s) {
            return s;
        }
        m_writer.varU(static_cast<u64>(-1 - v));
        return {};
    }
    [[nodiscard]] Status writeUInt(u64 v) {
        if (auto s = tag(Tag::UInt); !s) {
            return s;
        }
        m_writer.varU(v);
        return {};
    }
    [[nodiscard]] Status writeF32(f32 v) {
        if (auto s = tag(Tag::F32); !s) {
            return s;
        }
        m_writer.f32le(v);
        return {};
    }
    [[nodiscard]] Status writeF64(f64 v) {
        if (auto s = tag(Tag::F64); !s) {
            return s;
        }
        m_writer.f64le(v);
        return {};
    }
    [[nodiscard]] Status writeString(std::string_view s) {
        if (findInvalidUtf8(s) != kUtf8Valid) {
            return m_ctx.fail(SerializationErrorCode::InvalidUtf8, "string is not valid UTF-8");
        }
        if (s.size() > m_ctx.limits().maxStringBytes) {
            return m_ctx.fail(SerializationErrorCode::LimitExceeded, "string exceeds maxStringBytes");
        }
        if (auto t = tag(Tag::String); !t) {
            return t;
        }
        m_writer.string(s);
        return {};
    }
    [[nodiscard]] Status writeBinary(std::span<const u8> b) {
        if (b.size() > m_ctx.limits().maxBinaryBytes) {
            return m_ctx.fail(SerializationErrorCode::LimitExceeded, "binary value exceeds maxBinaryBytes");
        }
        if (auto t = tag(Tag::Binary); !t) {
            return t;
        }
        m_writer.varU(b.size());
        m_writer.bytes(b);
        return {};
    }
    [[nodiscard]] Status beginArray(usize n, ArrayKind) {
        if (n > m_ctx.limits().maxArrayElements) {
            return m_ctx.fail(SerializationErrorCode::LimitExceeded, "array exceeds maxArrayElements");
        }
        if (auto t = tag(Tag::Array); !t) {
            return t;
        }
        m_writer.varU(n);
        return {};
    }
    [[nodiscard]] Status endArray() noexcept { return {}; }
    [[nodiscard]] Status beginObject(usize n, ObjectKind) {
        if (n > m_ctx.limits().maxObjectMembers) {
            return m_ctx.fail(SerializationErrorCode::LimitExceeded, "object exceeds maxObjectMembers");
        }
        if (auto t = tag(Tag::Object); !t) {
            return t;
        }
        m_writer.varU(n);
        return {};
    }
    [[nodiscard]] Status writeKey(std::string_view key) {
        if (findInvalidUtf8(key) != kUtf8Valid) {
            return m_ctx.fail(SerializationErrorCode::InvalidUtf8, "key is not valid UTF-8");
        }
        m_writer.string(key);
        return {};
    }
    [[nodiscard]] Status endObject() noexcept { return {}; }

private:
    Status tag(Tag t) {
        if (m_out.size() >= m_ctx.limits().maxOutputBytes) {
            return m_ctx.fail(SerializationErrorCode::LimitExceeded, "output exceeds maxOutputBytes");
        }
        m_writer.u8v(static_cast<u8>(t));
        return {};
    }

    std::vector<u8>& m_out;
    axiontela::ByteWriter m_writer;
    SerializationContext& m_ctx;
};

// payload 앞에 헤더 (+ 뒤에 체크섬) 를 붙인다. payload 는 out[payloadStart..] 에 있어야 한다
[[nodiscard]] Status finishFrame(std::vector<u8>& out, usize payloadStart, const WriteOptions& options);

// --- 객체 API --------------------------------------------------------------------

template <class T>
[[nodiscard]] Status serializeTo(const T& object, std::vector<u8>& out, const WriteOptions& options = {}) {
    if (options.sortKeys || options.serialization.deterministic) {
        // 키 정렬은 데이터 모델을 거쳐 한다 (구조체 필드 순서를 바꾸므로)
        auto v = toValue(object, options.serialization);
        if (!v) {
            return std::unexpected(std::move(v.error()));
        }
        auto bytes = encode(*v, options); // encode 가 키를 정렬한다
        if (!bytes) {
            return std::unexpected(std::move(bytes.error()));
        }
        out.insert(out.end(), bytes->begin(), bytes->end());
        return {};
    }
    const usize start = out.size();
    SerializationContext ctx(options.serialization);
    BinarySink sink(out, ctx);
    if (auto s = writeValue(sink, object); !s) {
        out.resize(start);
        return s;
    }
    return finishFrame(out, start, options);
}

template <class T>
[[nodiscard]] SerializationResult<std::vector<u8>> serialize(const T& object, const WriteOptions& options = {}) {
    std::vector<u8> out;
    if (auto s = serializeTo(object, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

// 바이트 → Value → T. 구조체 필드는 이름으로 찾는다 (순서 무관 · 알 수 없는/없는 필드 정책 적용)
template <class T>
[[nodiscard]] Status deserializeInto(std::span<const u8> bytes, T& out, const ReadOptions& options = {}) {
    auto decoded = decode(bytes, options);
    if (!decoded) {
        return std::unexpected(std::move(decoded.error()));
    }
    return fromValue(decoded->value, out, options.serialization, ValueReadOptions{.allowBorrowedStrings = false});
}

template <class T>
[[nodiscard]] SerializationResult<T> deserialize(std::span<const u8> bytes, const ReadOptions& options = {}) {
    static_assert(std::is_default_constructible_v<T>, "deserialize<T> needs a default-constructible T");
    T out{};
    if (auto s = deserializeInto(bytes, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

} // namespace serivexa::binary
