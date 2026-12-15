#pragma once
// 스트리밍 바이너리 · SVXB 비소유 뷰 · 마이그레이션 연동 (Binary 모듈).
//
// - writeStream / serializeStream / readStream / deserializeStream: ByteInputStream · ByteOutputStream 기반 SVXB 프레임 I/O.
//   연속된 여러 SVXB 프레임이 담긴 스트림에서 정확히 한 프레임 경계만 읽는다.
// - deserializeMigrated<T>: SVXB 헤더의 dataVersion 을 읽어 MigrationRegistry 로 자동 마이그레이션 후 역직렬화.
// - BinaryValueView: SVXB payload 버퍼를 복사 없이 탐색하는 경량 읽기 전용 뷰.
//   수명 규칙: BinaryValueView 는 원본 payload 바이트 span 보다 오래 살아남을 수 없다.

#include <bit>
#include <cstring>
#include <format>
#include <span>
#include <string_view>
#include <vector>

#include <serivexa/archive/Migration.hpp>
#include <serivexa/base/Stream.hpp>
#include <serivexa/binary/Binary.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary {

// --- 스트리밍 SVXB 읽기 · 쓰기 ------------------------------------------------------

[[nodiscard]] inline Status writeStream(ByteOutputStream& out, const Value& value, const WriteOptions& options = {}) {
    if (options.serialization.cancel.isCancelled()) {
        return makeError(SerializationErrorCode::Cancelled, "binary stream write cancelled");
    }
    auto bytes = encode(value, options);
    if (!bytes) {
        return std::unexpected(std::move(bytes.error()));
    }
    if (auto s = writeAll(out, *bytes, options.serialization.cancel); !s) {
        return s;
    }
    return out.flush();
}

template <class T>
[[nodiscard]] Status serializeStream(ByteOutputStream& out, const T& object, const WriteOptions& options = {}) {
    if (options.serialization.cancel.isCancelled()) {
        return makeError(SerializationErrorCode::Cancelled, "binary stream write cancelled");
    }
    auto bytes = serialize(object, options);
    if (!bytes) {
        return std::unexpected(std::move(bytes.error()));
    }
    if (auto s = writeAll(out, *bytes, options.serialization.cancel); !s) {
        return s;
    }
    return out.flush();
}

namespace detail {

[[nodiscard]] inline SerializationResult<u64> readVarUFromStream(BufferedInputStream& in, std::vector<u8>& raw,
                                                                 CancelToken cancel) {
    u64 result = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "binary stream read cancelled");
        }
        u8 b = 0;
        auto ok = in.readByte(b);
        if (!ok) {
            return std::unexpected(std::move(ok.error()));
        }
        if (!*ok) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "truncated varint in SVXB stream header");
        }
        raw.push_back(b);
        if (i == 9 && b > 1) {
            return makeError(SerializationErrorCode::InvalidValue, "varint overflow in SVXB stream header");
        }
        result |= static_cast<u64>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) {
            return result;
        }
        shift += 7;
    }
    return makeError(SerializationErrorCode::InvalidValue, "varint exceeds 10 bytes");
}

} // namespace detail

// ByteInputStream 에서 SVXB 프레임 하나를 정확히 경계까지 읽어 디코딩한다 (options.header == true 전용).
// 스트림에 여러 SVXB 프레임이 연속으로 들어 있어도 다음 프레임의 바이트를 소비하지 않는다.
[[nodiscard]] inline SerializationResult<Decoded> readStream(ByteInputStream& in, const ReadOptions& options = {}) {
    if (!options.header) {
        return makeError(SerializationErrorCode::InvalidArgument,
                         "binary::readStream requires header=true to determine frame boundaries");
    }
    if (options.serialization.cancel.isCancelled()) {
        return makeError(SerializationErrorCode::Cancelled, "binary stream read cancelled");
    }

    // 1바이트씩 정확히 헤더만 읽기 위해 버퍼 크기 1이 아니라 readExact 로 직접 읽는다
    std::vector<u8> frame;
    frame.reserve(64);

    // 고정 6바이트: magic(4) + formatVersion(1) + flags(1)
    u8 prefix[6]{};
    if (auto s = readExact(in, prefix, options.serialization.cancel); !s) {
        return std::unexpected(std::move(s.error()));
    }
    if (std::memcmp(prefix, kMagic.data(), 4) != 0) {
        return makeError(SerializationErrorCode::InvalidHeader, "invalid SVXB magic in stream");
    }
    const u8 flags = prefix[5];
    frame.insert(frame.end(), std::begin(prefix), std::end(prefix));

    // varU 두 개 (dataVersion, payloadLength) 를 바이트 단위로 읽기 (다음 프레임 바이트를 미리 읽지 않도록)
    auto readVarDirect = [&]() -> SerializationResult<u64> {
        u64 result = 0;
        unsigned shift = 0;
        for (unsigned i = 0; i < 10; ++i) {
            u8 b = 0;
            if (auto s = readExact(in, std::span<u8>(&b, 1), options.serialization.cancel); !s) {
                return std::unexpected(std::move(s.error()));
            }
            frame.push_back(b);
            if (i == 9 && b > 1) {
                return makeError(SerializationErrorCode::InvalidValue, "varint overflow in SVXB header");
            }
            result |= static_cast<u64>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) {
                return result;
            }
            shift += 7;
        }
        return makeError(SerializationErrorCode::InvalidValue, "varint exceeds 10 bytes");
    };

    auto dataVer = readVarDirect();
    if (!dataVer) {
        return std::unexpected(std::move(dataVer.error()));
    }
    auto payloadLen = readVarDirect();
    if (!payloadLen) {
        return std::unexpected(std::move(payloadLen.error()));
    }

    const usize checksumBytes = (flags & kFlagChecksum) != 0 ? 8 : 0;
    const usize limit = options.serialization.limits.maxInputBytes;
    if (*payloadLen > limit || frame.size() + checksumBytes > limit ||
        *payloadLen > limit - frame.size() - checksumBytes) {
        return makeError(SerializationErrorCode::LimitExceeded,
                         std::format("SVXB frame size exceeds maxInputBytes ({})", limit));
    }

    const usize remaining = static_cast<usize>(*payloadLen) + checksumBytes;
    const usize offset = frame.size();
    frame.resize(offset + remaining);
    if (remaining > 0) {
        if (auto s = readExact(in, std::span<u8>(frame.data() + offset, remaining), options.serialization.cancel); !s) {
            return std::unexpected(std::move(s.error()));
        }
    }
    return decode(frame, options);
}

template <class T>
[[nodiscard]] SerializationResult<T> deserializeStream(ByteInputStream& in, const ReadOptions& options = {}) {
    static_assert(std::is_default_constructible_v<T>, "deserializeStream<T> needs a default-constructible T");
    auto decoded = readStream(in, options);
    if (!decoded) {
        return std::unexpected(std::move(decoded.error()));
    }
    T out{};
    if (auto s = fromValue(decoded->value, out, options.serialization, ValueReadOptions{.allowBorrowedStrings = false});
        !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

// --- SVXB dataVersion + MigrationRegistry 연동 -------------------------------------

template <class T>
[[nodiscard]] SerializationResult<T> deserializeMigrated(std::span<const u8> bytes, const MigrationRegistry& registry,
                                                         TypeId typeId, DataVersion targetVersion,
                                                         const ReadOptions& options = {}) {
    static_assert(std::is_default_constructible_v<T>, "deserializeMigrated<T> needs a default-constructible T");
    auto decoded = decode(bytes, options);
    if (!decoded) {
        return std::unexpected(std::move(decoded.error()));
    }
    auto mig = registry.migrate(typeId, decoded->value, decoded->dataVersion, targetVersion);
    if (!mig) {
        return std::unexpected(std::move(mig.error()));
    }
    T out{};
    if (auto s = fromValue(decoded->value, out, options.serialization, ValueReadOptions{.allowBorrowedStrings = false});
        !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

template <class T>
[[nodiscard]] SerializationResult<T> deserializeMigrated(std::span<const u8> bytes, const MigrationRegistry& registry,
                                                         std::string_view typeName, DataVersion targetVersion,
                                                         const ReadOptions& options = {}) {
    return deserializeMigrated<T>(bytes, registry, TypeId::fromName(typeName), targetVersion, options);
}

// --- 비소유 SVXB 바이너리 뷰 (BinaryValueView) --------------------------------------
// SVXB payload 버퍼를 복사 없이 탐색한다.
// 수명 규칙: 원본 바이트 버퍼가 살아 있는 동안만 유효하다.

class BinaryValueView {
public:
    BinaryValueView() noexcept = default;

    // SVXB 프레임(헤더 포함) 또는 순수 payload 에서 루트 뷰를 연다.
    [[nodiscard]] static SerializationResult<BinaryValueView> fromFrame(std::span<const u8> bytes) {
        auto h = readHeader(bytes);
        if (!h) {
            return std::unexpected(std::move(h.error()));
        }
        return BinaryValueView(bytes.subspan(h->payloadOffset, h->payloadSize));
    }

    [[nodiscard]] static BinaryValueView fromPayload(std::span<const u8> payload) noexcept {
        return BinaryValueView(payload);
    }

    [[nodiscard]] bool valid() const noexcept { return !m_slice.empty(); }
    [[nodiscard]] std::span<const u8> rawPayload() const noexcept { return m_slice; }

    [[nodiscard]] SerializationResult<Tag> tag() const {
        if (m_slice.empty()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "empty binary value view");
        }
        return static_cast<Tag>(m_slice[0]);
    }

    [[nodiscard]] bool isNull() const noexcept { return !m_slice.empty() && m_slice[0] == static_cast<u8>(Tag::Null); }

    [[nodiscard]] SerializationResult<bool> asBool() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t == Tag::False) {
            return false;
        }
        if (*t == Tag::True) {
            return true;
        }
        return makeError(SerializationErrorCode::TypeMismatch, "expected bool in BinaryValueView");
    }

    [[nodiscard]] SerializationResult<u64> asUInt() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t != Tag::UInt) {
            return makeError(SerializationErrorCode::TypeMismatch, "expected uint in BinaryValueView");
        }
        usize pos = 1;
        return readVarU(pos);
    }

    [[nodiscard]] SerializationResult<i64> asInt() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        usize pos = 1;
        if (*t == Tag::UInt) {
            auto u = readVarU(pos);
            if (!u) {
                return std::unexpected(std::move(u.error()));
            }
            if (*u > static_cast<u64>(std::numeric_limits<i64>::max())) {
                return makeError(SerializationErrorCode::OutOfRange, "uint does not fit in i64");
            }
            return static_cast<i64>(*u);
        }
        if (*t == Tag::NegInt) {
            auto n = readVarU(pos);
            if (!n) {
                return std::unexpected(std::move(n.error()));
            }
            if (*n > static_cast<u64>(std::numeric_limits<i64>::max())) {
                return makeError(SerializationErrorCode::OutOfRange, "negative integer out of i64 range");
            }
            return -1 - static_cast<i64>(*n);
        }
        return makeError(SerializationErrorCode::TypeMismatch, "expected integer in BinaryValueView");
    }

    [[nodiscard]] SerializationResult<f64> asDouble() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t == Tag::F64) {
            if (m_slice.size() < 9) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated f64 in BinaryValueView");
            }
            return std::bit_cast<f64>(loadLE<u64>(m_slice.data() + 1));
        }
        if (*t == Tag::F32) {
            if (m_slice.size() < 5) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated f32 in BinaryValueView");
            }
            return static_cast<f64>(std::bit_cast<f32>(loadLE<u32>(m_slice.data() + 1)));
        }
        return makeError(SerializationErrorCode::TypeMismatch, "expected float in BinaryValueView");
    }

    // 복사 없는 문자열 뷰 (원본 버퍼 수명 종속)
    [[nodiscard]] SerializationResult<std::string_view> asString() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t != Tag::String) {
            return makeError(SerializationErrorCode::TypeMismatch, "expected string in BinaryValueView");
        }
        usize pos = 1;
        auto len = readVarU(pos);
        if (!len) {
            return std::unexpected(std::move(len.error()));
        }
        if (*len > m_slice.size() - pos) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "truncated string in BinaryValueView");
        }
        return std::string_view(reinterpret_cast<const char*>(m_slice.data() + pos), static_cast<usize>(*len));
    }

    // 복사 없는 바이너리 뷰 (원본 버퍼 수명 종속)
    [[nodiscard]] SerializationResult<std::span<const u8>> asBinary() const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t != Tag::Binary) {
            return makeError(SerializationErrorCode::TypeMismatch, "expected binary in BinaryValueView");
        }
        usize pos = 1;
        auto len = readVarU(pos);
        if (!len) {
            return std::unexpected(std::move(len.error()));
        }
        if (*len > m_slice.size() - pos) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "truncated binary in BinaryValueView");
        }
        return m_slice.subspan(pos, static_cast<usize>(*len));
    }

    // 객체 필드 탐색 (복사 없이 해당 필드의 BinaryValueView 반환)
    [[nodiscard]] SerializationResult<BinaryValueView> find(std::string_view key, usize maxDepth = 128) const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t != Tag::Object) {
            return makeError(SerializationErrorCode::TypeMismatch, "expected object in BinaryValueView::find");
        }
        usize pos = 1;
        auto count = readVarU(pos);
        if (!count) {
            return std::unexpected(std::move(count.error()));
        }
        for (u64 i = 0; i < *count; ++i) {
            auto klen = readVarU(pos);
            if (!klen) {
                return std::unexpected(std::move(klen.error()));
            }
            if (*klen > m_slice.size() - pos) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated object key in BinaryValueView");
            }
            const std::string_view curKey(reinterpret_cast<const char*>(m_slice.data() + pos),
                                          static_cast<usize>(*klen));
            pos += static_cast<usize>(*klen);
            const usize valStart = pos;
            if (auto s = skipValue(pos, maxDepth); !s) {
                return std::unexpected(std::move(s.error()));
            }
            if (curKey == key) {
                return BinaryValueView(m_slice.subspan(valStart, pos - valStart));
            }
        }
        return makeError(SerializationErrorCode::NotFound, std::format("key \"{}\" not found in BinaryValueView", key));
    }

    // 배열 원소 탐색 (복사 없이 해당 인덱스의 BinaryValueView 반환)
    [[nodiscard]] SerializationResult<BinaryValueView> at(usize index, usize maxDepth = 128) const {
        auto t = tag();
        if (!t) {
            return std::unexpected(std::move(t.error()));
        }
        if (*t != Tag::Array) {
            return makeError(SerializationErrorCode::TypeMismatch, "expected array in BinaryValueView::at");
        }
        usize pos = 1;
        auto count = readVarU(pos);
        if (!count) {
            return std::unexpected(std::move(count.error()));
        }
        if (index >= *count) {
            return makeError(SerializationErrorCode::OutOfRange, "array index out of range in BinaryValueView");
        }
        for (u64 i = 0; i <= index; ++i) {
            const usize elemStart = pos;
            if (auto s = skipValue(pos, maxDepth); !s) {
                return std::unexpected(std::move(s.error()));
            }
            if (i == index) {
                return BinaryValueView(m_slice.subspan(elemStart, pos - elemStart));
            }
        }
        return makeError(SerializationErrorCode::OutOfRange, "array index out of range");
    }

private:
    explicit BinaryValueView(std::span<const u8> slice) noexcept : m_slice(slice) {}

    [[nodiscard]] SerializationResult<u64> readVarU(usize& pos) const {
        u64 result = 0;
        unsigned shift = 0;
        for (unsigned i = 0; i < 10; ++i) {
            if (pos >= m_slice.size()) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated varint in BinaryValueView");
            }
            const u8 b = m_slice[pos++];
            if (i == 9 && b > 1) {
                return makeError(SerializationErrorCode::InvalidValue, "varint overflow");
            }
            result |= static_cast<u64>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) {
                return result;
            }
            shift += 7;
        }
        return makeError(SerializationErrorCode::InvalidValue, "varint exceeds 10 bytes");
    }

    [[nodiscard]] Status skipValue(usize& pos, usize depthLeft) const {
        if (pos >= m_slice.size()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "truncated value in BinaryValueView");
        }
        const auto t = static_cast<Tag>(m_slice[pos++]);
        switch (t) {
        case Tag::Null:
        case Tag::False:
        case Tag::True: return {};
        case Tag::NegInt:
        case Tag::UInt: {
            auto v = readVarU(pos);
            return v ? Status{} : std::unexpected(std::move(v.error()));
        }
        case Tag::F32:
            if (m_slice.size() - pos < 4) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated f32");
            }
            pos += 4;
            return {};
        case Tag::F64:
            if (m_slice.size() - pos < 8) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated f64");
            }
            pos += 8;
            return {};
        case Tag::String:
        case Tag::Binary: {
            auto len = readVarU(pos);
            if (!len) {
                return std::unexpected(std::move(len.error()));
            }
            if (*len > m_slice.size() - pos) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "truncated string/binary");
            }
            pos += static_cast<usize>(*len);
            return {};
        }
        case Tag::Array: {
            if (depthLeft == 0) {
                return makeError(SerializationErrorCode::LimitExceeded, "depth limit exceeded in BinaryValueView");
            }
            auto count = readVarU(pos);
            if (!count) {
                return std::unexpected(std::move(count.error()));
            }
            for (u64 i = 0; i < *count; ++i) {
                if (auto s = skipValue(pos, depthLeft - 1); !s) {
                    return s;
                }
            }
            return {};
        }
        case Tag::Object: {
            if (depthLeft == 0) {
                return makeError(SerializationErrorCode::LimitExceeded, "depth limit exceeded in BinaryValueView");
            }
            auto count = readVarU(pos);
            if (!count) {
                return std::unexpected(std::move(count.error()));
            }
            for (u64 i = 0; i < *count; ++i) {
                auto klen = readVarU(pos);
                if (!klen) {
                    return std::unexpected(std::move(klen.error()));
                }
                if (*klen > m_slice.size() - pos) {
                    return makeError(SerializationErrorCode::UnexpectedEnd, "truncated object key");
                }
                pos += static_cast<usize>(*klen);
                if (auto s = skipValue(pos, depthLeft - 1); !s) {
                    return s;
                }
            }
            return {};
        }
        }
        return makeError(SerializationErrorCode::InvalidValue, "unknown SVXB tag in BinaryValueView");
    }

    std::span<const u8> m_slice;
};

} // namespace serivexa::binary
