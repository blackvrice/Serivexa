#pragma once
// Genesyra (Sandbox) BinaryCodec 호환 코덱 — ★ 동결 (Binary 모듈). docs/FORMAT_SPECIFICATION.md 4장.
//
// Sandbox core/serialization/BinaryCodec.hpp 의 BinaryWriteVisitor · BinaryReadVisitor 와 **같은 바이트** 를 만든다
// (컴포넌트 복제 와이어 · 세이브 데이터). 바이트 층은 Axiontela ByteWriter · ByteReader (★ 동결) 를 그대로 쓴다.
// 헤더 · magic · 타입 태그가 없다 (위치 기반) — SVXB (Binary.hpp) 와 섞지 않는다: 어느 쪽인지는 호출하는 API 가 정한다.
//
//   bool 1 바이트 (0/1, 읽을 때 2 이상 거절) · 부호 없는 정수 LEB128 · 부호 있는 정수 zigzag LEB128 · enum = 바탕 타입 ·
//   f32 4 바이트 / f64 8 바이트 리틀 엔디안 IEEE 비트 · FixedString = 길이 + 바이트 (용량 초과 거절) ·
//   std::array = 원소 N 개 (개수 없음) · SmallVector = 개수 + 원소 (개수 > 4096 거절) · 구조체 = 필드를 선언 순서대로
// Sandbox 에 없던 타입의 확장 (같은 규칙): std::string · std::string_view = FixedString 규칙, std::vector = SmallVector 규칙
// (상한 maxVectorElements). 그 밖의 타입 (optional · variant · map · Binary · null) 은 컴파일 오류다 — Sandbox 에 없는
// 표현을 만들어 내지 않는다. Genesyra 전용 타입 (Vec2 · EntityId 등) 은 TypeAdapter/CustomSerializer 로 Genesyra 쪽에서
// 붙인다 (EntityRefCodec 같은 실행 시 상태는 Options::userData 로 넘긴다).
// 읽기는 Sandbox 처럼 관대하다: 과잉 길이 varint 를 받고, 문자열 UTF-8 을 검사하지 않는다 (같은 입력을 같게 받기 위해).
//
//   std::vector<u8> out;
//   serivexa::binary::legacy::serializeTo(component, out);              // 덧붙인다 (componentToBinary 와 같다)
//   auto s = serivexa::binary::legacy::deserializeInto(out, component); // 바이트를 정확히 다 써야 성공

#include <format>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <axiontela/serialization/ByteStream.hpp>

#include <serivexa/archive/Archive.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary::legacy {

inline constexpr usize kMaxSmallVectorElements = 4096; // Sandbox kMaxBinarySequence

struct Options {
    usize maxSmallVectorElements = kMaxSmallVectorElements;
    usize maxVectorElements = usize{1} << 20;
    usize maxStringBytes = usize{1} << 20; // Axiontela ByteReader::string 의 기본 상한과 같다
    usize maxDepth = 128;
    const void* userData = nullptr; // CustomSerializer 가 archive.userData() 로 꺼낸다 (예: EntityRefCodec)
    std::string_view source{};
};

namespace detail {

inline SerializationOptions toSerializationOptions(const Options& o) {
    SerializationOptions s;
    s.limits.maxDepth = o.maxDepth;
    s.source = o.source;
    return s;
}

} // namespace detail

class OutputArchive;
class InputArchive;

template <class T>
[[nodiscard]] Status write(OutputArchive& archive, const T& value);
template <class T>
[[nodiscard]] Status read(InputArchive& archive, T& value);

class OutputArchive {
public:
    static constexpr bool kIsInput = false;
    static constexpr bool kIsOutput = true;

    OutputArchive(std::vector<u8>& out, const Options& options)
        : m_writer(out), m_options(options), m_serialization(detail::toSerializationOptions(options)),
          m_ctx(m_serialization) {}
    OutputArchive(const OutputArchive&) = delete;
    OutputArchive& operator=(const OutputArchive&) = delete;

    template <class F>
    OutputArchive& field(std::string_view name, const F& value, const FieldOptions& = {}) {
        if (m_status) {
            m_ctx.path().pushKey(name);
            m_status = serivexa::detail::annotate(m_ctx, binary::legacy::write(*this, value));
            m_ctx.path().pop();
        }
        return *this;
    }
    template <class F, class D>
    OutputArchive& fieldOr(std::string_view name, const F& value, const D&) {
        return field(name, value);
    }
    template <class F>
    [[nodiscard]] Status write(const F& value) {
        return binary::legacy::write(*this, value);
    }

    [[nodiscard]] axiontela::ByteWriter& writer() noexcept { return m_writer; }
    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }
    [[nodiscard]] const void* userData() const noexcept { return m_options.userData; }
    [[nodiscard]] const Status& status() const noexcept { return m_status; }
    [[nodiscard]] bool ok() const noexcept { return m_status.has_value(); }

private:
    axiontela::ByteWriter m_writer;
    Options m_options;
    SerializationOptions m_serialization;
    SerializationContext m_ctx;
    Status m_status;
};

class InputArchive {
public:
    static constexpr bool kIsInput = true;
    static constexpr bool kIsOutput = false;

    InputArchive(std::span<const u8> data, const Options& options)
        : m_reader(data), m_options(options), m_serialization(detail::toSerializationOptions(options)),
          m_ctx(m_serialization) {}
    InputArchive(const InputArchive&) = delete;
    InputArchive& operator=(const InputArchive&) = delete;

    template <class F>
    InputArchive& field(std::string_view name, F& value, const FieldOptions& = {}) {
        if (m_status) {
            m_ctx.path().pushKey(name);
            m_status = serivexa::detail::annotate(m_ctx, binary::legacy::read(*this, value));
            m_ctx.path().pop();
        }
        return *this;
    }
    // 위치 기반 형식에는 "없는 필드" 가 없다 — 기본값은 쓰이지 않는다
    template <class F, class D>
    InputArchive& fieldOr(std::string_view name, F& value, const D&) {
        return field(name, value);
    }
    template <class F>
    [[nodiscard]] Status read(F& value) {
        return binary::legacy::read(*this, value);
    }

    [[nodiscard]] axiontela::ByteReader& reader() noexcept { return m_reader; }
    [[nodiscard]] DeserializationContext& context() noexcept { return m_ctx; }
    [[nodiscard]] const Options& options() const noexcept { return m_options; }
    [[nodiscard]] const void* userData() const noexcept { return m_options.userData; }
    [[nodiscard]] const Status& status() const noexcept { return m_status; }
    [[nodiscard]] bool ok() const noexcept { return m_status.has_value(); }

    // 현재 위치의 오류 (바이트 오프셋 포함)
    [[nodiscard]] std::unexpected<SerializationError> fail(SerializationErrorCode code, std::string message,
                                                           usize at) const {
        SerializationError e;
        e.code = code;
        e.message = std::move(message);
        e.byteOffset = at;
        return std::unexpected(m_ctx.annotate(std::move(e)));
    }

private:
    axiontela::ByteReader m_reader;
    Options m_options;
    SerializationOptions m_serialization;
    DeserializationContext m_ctx;
    Status m_status;
};

template <class T>
Status write(OutputArchive& ar, const T& value) {
    using U = std::remove_cv_t<T>;
    namespace sd = serivexa::detail;
    auto& w = ar.writer();
    if constexpr (sd::HasCustomSerializer<U>) {
        return CustomSerializer<U>::write(ar, value);
    } else if constexpr (sd::HasTypeAdapter<U>) {
        return write(ar, TypeAdapter<U>::toSurrogate(value));
    } else if constexpr (std::is_same_v<U, bool>) {
        w.u8v(value ? 1 : 0);
        return {};
    } else if constexpr (sd::kIsInteger<U>) {
        if constexpr (std::is_signed_v<U>) {
            w.varI(static_cast<i64>(value));
        } else {
            w.varU(static_cast<u64>(value));
        }
        return {};
    } else if constexpr (std::is_enum_v<U>) {
        static_assert(!sd::kIsCharType<std::underlying_type_t<U>>, "legacy codec: char-based enum is not portable");
        return write(ar, static_cast<std::underlying_type_t<U>>(value));
    } else if constexpr (std::is_same_v<U, f32>) {
        w.f32le(value);
        return {};
    } else if constexpr (std::is_same_v<U, f64>) {
        w.f64le(value);
        return {};
    } else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>) {
        w.string(value);
        return {};
    } else if constexpr (sd::IsFixedString<U>::value) {
        w.string(value.view());
        return {};
    } else if constexpr (sd::IsStdArray<U>::value) {
        for (usize i = 0; i < value.size(); ++i) {
            ar.context().path().pushIndex(i);
            Status s = sd::annotate(ar.context(), write(ar, value[i]));
            ar.context().path().pop();
            if (!s) {
                return s;
            }
        }
        return {};
    } else if constexpr (sd::IsSmallVector<U>::value || sd::IsVector<U>::value) {
        w.varU(value.size());
        usize i = 0;
        for (const auto& e : value) {
            ar.context().path().pushIndex(i++);
            Status s = sd::annotate(ar.context(), write(ar, e));
            ar.context().path().pop();
            if (!s) {
                return s;
            }
        }
        return {};
    } else if constexpr (sd::HasMemberSerialize<U> || sd::HasFreeSerialize<U>) {
        DepthGuard guard(ar.context());
        if (!guard.status()) {
            return guard.status();
        }
        sd::invokeSerialize(ar, const_cast<U&>(value)); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        return ar.status();
    } else {
        static_assert(sizeof(U) == 0,
                      "legacy codec: unsupported type (bool, integers, enum, f32, f64, std::string, FixedString, "
                      "std::array, std::vector, SmallVector, structs, TypeAdapter/CustomSerializer only)");
        return {};
    }
}

template <class T>
Status read(InputArchive& ar, T& value) {
    using U = std::remove_cv_t<T>;
    namespace sd = serivexa::detail;
    auto& r = ar.reader();
    const usize at = r.position();
    const auto truncated = [&] { return ar.fail(SerializationErrorCode::UnexpectedEnd, "unexpected end of data", at); };
    if constexpr (sd::HasCustomSerializer<U>) {
        return CustomSerializer<U>::read(ar, value);
    } else if constexpr (sd::HasTypeAdapter<U>) {
        typename TypeAdapter<U>::Surrogate surrogate{};
        if (auto s = read(ar, surrogate); !s) {
            return s;
        }
        auto converted = TypeAdapter<U>::fromSurrogate(std::move(surrogate));
        if constexpr (std::is_same_v<decltype(converted), SerializationResult<U>>) {
            if (!converted) {
                return std::unexpected(ar.context().annotate(std::move(converted.error())));
            }
            value = std::move(*converted);
        } else {
            value = std::move(converted);
        }
        return {};
    } else if constexpr (std::is_same_v<U, bool>) {
        const u8 b = r.u8v();
        if (r.error()) {
            return truncated();
        }
        if (b > 1) {
            return ar.fail(SerializationErrorCode::InvalidValue, std::format("bool byte {} (expected 0 or 1)", b), at);
        }
        value = b != 0;
        return {};
    } else if constexpr (sd::kIsInteger<U>) {
        if constexpr (std::is_signed_v<U>) {
            const i64 x = r.varI();
            if (r.error()) {
                return truncated();
            }
            if (x < static_cast<i64>(std::numeric_limits<U>::min()) ||
                x > static_cast<i64>(std::numeric_limits<U>::max())) {
                return ar.fail(SerializationErrorCode::OutOfRange,
                               std::format("{} out of range for {}", x, sd::integerName<U>()), at);
            }
            value = static_cast<U>(x);
        } else {
            const u64 x = r.varU();
            if (r.error()) {
                return truncated();
            }
            if (x > static_cast<u64>(std::numeric_limits<U>::max())) {
                return ar.fail(SerializationErrorCode::OutOfRange,
                               std::format("{} out of range for {}", x, sd::integerName<U>()), at);
            }
            value = static_cast<U>(x);
        }
        return {};
    } else if constexpr (std::is_enum_v<U>) {
        std::underlying_type_t<U> raw{};
        if (auto s = read(ar, raw); !s) {
            return s;
        }
        value = static_cast<U>(raw);
        return {};
    } else if constexpr (std::is_same_v<U, f32> || std::is_same_v<U, f64>) {
        if constexpr (std::is_same_v<U, f32>) {
            value = r.f32le();
        } else {
            value = r.f64le();
        }
        return r.error() ? Status(truncated()) : Status{};
    } else if constexpr (std::is_same_v<U, std::string> || sd::IsFixedString<U>::value) {
        const u64 n = r.varU();
        if (r.error()) {
            return truncated();
        }
        if constexpr (sd::IsFixedString<U>::value) {
            if (n > U::kCapacity) {
                return ar.fail(SerializationErrorCode::OutOfRange,
                               std::format("string of {} bytes exceeds capacity {}", n, U::kCapacity), at);
            }
        } else if (n > ar.options().maxStringBytes) {
            return ar.fail(SerializationErrorCode::LimitExceeded, std::format("string of {} bytes exceeds limit", n),
                           at);
        }
        const u8* p = r.take(static_cast<usize>(n));
        if (p == nullptr) {
            return truncated();
        }
        const std::string_view sv(reinterpret_cast<const char*>(p), static_cast<usize>(n)); // NOLINT
        if constexpr (sd::IsFixedString<U>::value) {
            (void)value.assign(sv);
        } else {
            value.assign(sv);
        }
        return {};
    } else if constexpr (sd::IsStdArray<U>::value) {
        for (usize i = 0; i < value.size(); ++i) {
            ar.context().path().pushIndex(i);
            Status s = sd::annotate(ar.context(), read(ar, value[i]));
            ar.context().path().pop();
            if (!s) {
                return s;
            }
        }
        return {};
    } else if constexpr (sd::IsSmallVector<U>::value || sd::IsVector<U>::value) {
        const u64 n = r.varU();
        if (r.error()) {
            return truncated();
        }
        const usize limit = sd::IsSmallVector<U>::value ? ar.options().maxSmallVectorElements
                                                        : ar.options().maxVectorElements;
        if (n > limit) {
            return ar.fail(SerializationErrorCode::LimitExceeded,
                           std::format("sequence of {} elements exceeds limit {}", n, limit), at);
        }
        if (n > r.remaining()) { // 원소마다 최소 1 바이트
            return truncated();
        }
        value.clear();
        if constexpr (sd::IsVector<U>::value) {
            value.reserve(static_cast<usize>(n));
        }
        for (usize i = 0; i < static_cast<usize>(n); ++i) {
            typename U::value_type e{};
            ar.context().path().pushIndex(i);
            Status s = sd::annotate(ar.context(), read(ar, e));
            ar.context().path().pop();
            if (!s) {
                return s;
            }
            value.push_back(std::move(e));
        }
        return {};
    } else if constexpr (sd::HasMemberSerialize<U> || sd::HasFreeSerialize<U>) {
        DepthGuard guard(ar.context());
        if (!guard.status()) {
            return guard.status();
        }
        sd::invokeSerialize(ar, value);
        return ar.status();
    } else {
        static_assert(sizeof(U) == 0, "legacy codec: unsupported type (see LegacyCodec.hpp)");
        return {};
    }
}

// --- 드라이버 --------------------------------------------------------------------

// out 끝에 덧붙인다 (Sandbox componentToBinary 와 같다). 실패하면 out 은 원래 길이로 돌아간다
template <class T>
[[nodiscard]] Status serializeTo(const T& object, std::vector<u8>& out, const Options& options = {}) {
    const usize start = out.size();
    OutputArchive ar(out, options);
    Status s = write(ar, object);
    if (!s) {
        out.resize(start);
    }
    return s;
}

template <class T>
[[nodiscard]] SerializationResult<std::vector<u8>> serialize(const T& object, const Options& options = {}) {
    std::vector<u8> out;
    if (auto s = serializeTo(object, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

// 바이트를 정확히 다 써야 성공 (남으면 TrailingData — Sandbox componentFromBinary 의 atEnd). 실패하면 object 는 일부만
// 바뀌었을 수 있다 (Sandbox 와 같다) — 그대로 두어야 하면 복사본에 읽는다.
template <class T>
[[nodiscard]] Status deserializeInto(std::span<const u8> bytes, T& object, const Options& options = {}) {
    InputArchive ar(bytes, options);
    if (auto s = read(ar, object); !s) {
        return s;
    }
    if (!ar.reader().atEnd()) {
        return ar.fail(SerializationErrorCode::TrailingData,
                       std::format("{} bytes left after the value", ar.reader().remaining()), ar.reader().position());
    }
    return {};
}

template <class T>
[[nodiscard]] SerializationResult<T> deserialize(std::span<const u8> bytes, const Options& options = {}) {
    T out{};
    if (auto s = deserializeInto(bytes, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

} // namespace serivexa::binary::legacy
