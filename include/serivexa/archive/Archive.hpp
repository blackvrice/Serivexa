#pragma once
// 포맷 독립 직렬화 인터페이스 (Archive 모듈). docs/API.md "Archive", docs/ARCHITECTURE.md 4장.
//
//   struct Player {
//       u64 id; std::string name; i32 level;
//       template <class Archive>
//       void serialize(Archive& archive) {
//           archive.field("id", id);
//           archive.field("name", name);
//           archive.field("level", level);
//       }
//   };
//
// 구조
//   writeValue(sink, value)  — 타입 규칙 (Traits.hpp) 에 따라 Sink 프로토콜 호출로 바꾼다 (직렬화 visitor)
//   readValue(source, value) — Source 프로토콜에서 값을 읽는다
//   OutputArchive / InputArchive — 사용자 serialize() 가 받는 객체. field() 는 첫 오류를 기억하고 (sticky) 그 뒤 호출은
//   아무것도 하지 않는다 — serialize() 가 void 여도 오류가 사라지지 않는다. 드라이버가 끝에 status() 를 확인한다.
//
// Sink 프로토콜 (포맷 Writer 가 구현 — ValueSink, json::JsonSink, binary::BinarySink, binary::legacy::LegacySink):
//   static constexpr bool kNeedsFieldCount;          구조체 필드 수를 beginObject 전에 알아야 하는가
//   SerializationContext& context();
//   Status writeNull() · writeBool(bool) · writeInt(i64) · writeUInt(u64) · writeF32(f32) · writeF64(f64)
//   Status writeString(std::string_view) · writeBinary(std::span<const u8>)
//   Status beginArray(usize n, ArrayKind) · endArray()
//   Status beginObject(usize n, ObjectKind) · writeKey(std::string_view) · endObject()
// Source 프로토콜 (포맷 Reader 가 구현 — ValueSource, binary::legacy::LegacySource):
//   DeserializationContext& context();
//   SerializationResult<bool> peekNull() · Status readNull()
//   Status readBool(bool&) · readInt(i64&) · readUInt(u64&) · readF32(f32&) · readF64(f64&)
//   Status readString(std::string&) · readStringView(std::string_view&) · readBinary(std::vector<u8>&)
//   SerializationResult<usize> beginArray(ArrayKind, usize fixedSize) · Status enterElement(usize) · leaveElement() · endArray()
//   Status beginStruct() · SerializationResult<bool> enterField(std::string_view) · leaveField() · Status endStruct()
//   SerializationResult<usize> beginMap() · Status enterEntry(usize, std::string& key) · leaveEntry() · Status endMap()
//   (선택) Status readDataValue(Value&)
//
// 표준 타입의 표현 (모든 포맷 공통 — docs/FORMAT_SPECIFICATION.md 2장)
//   bool · 정수 · 실수 · 문자열        그대로            enum            바탕 정수
//   std::optional<T>                 null 또는 T       std::variant    [index, 값] (고정 길이 2)
//   std::pair · tuple · std::array   고정 길이 배열    vector · SmallVector · span · set   배열
//   map/unordered_map<std::string,V> 객체 (Map)        map<K,V> (K ≠ string)        [[k, v], …]
//   unordered_map 은 항상 키 정렬 순서로 쓴다 (결정론). 구조체 = 객체 (Struct, 필드 선언 순서).
//
// 스레드 안전: Archive · Sink · Source 객체는 한 스레드가 쓴다.

#include <algorithm>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <serivexa/archive/Traits.hpp>
#include <serivexa/base/Context.hpp>
#include <serivexa/base/Error.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

struct FieldOptions {
    bool optional = false;   // 읽을 때 없어도 된다 (현재 값 유지)
    bool required = false;   // true 이면 MissingFieldPolicy::KeepDefault 여도 반드시 있어야 한다
    bool deprecated = false; // 폐기 예정 필드 표시 (메타데이터 · 스키마 진단용)
    std::span<const std::string_view> aliases{}; // 읽기 시 주 이름이 없을 때 대체로 조회할 별칭 목록
    FieldId id{};            // 태그 기반 포맷 · Reflection 용
};

template <class Sink, class T>
[[nodiscard]] Status writeValue(Sink& sink, const T& value);
template <class Source, class T>
[[nodiscard]] Status readValue(Source& source, T& value);

namespace detail {

template <class A, class T>
void invokeSerialize(A& archive, T& object) {
    if constexpr (HasMemberSerialize<T>) {
        object.serialize(archive);
    } else {
        serialize(archive, object);
    }
}

// 구조체 필드 수 (사전 순회). 값은 보지 않는다
struct FieldCounter {
    static constexpr bool kIsInput = false;
    static constexpr bool kIsOutput = true;
    usize count = 0;
    template <class F>
    FieldCounter& field(std::string_view, const F&, const FieldOptions& = {}) {
        ++count;
        return *this;
    }
    template <class F, class D>
    FieldCounter& fieldOr(std::string_view, const F&, const D&, const FieldOptions& = {}) {
        ++count;
        return *this;
    }
};

template <class Ctx>
[[nodiscard]] Status annotate(Ctx& ctx, Status s) {
    if (!s) {
        return std::unexpected(ctx.annotate(std::move(s.error())));
    }
    return s;
}

template <class T>
[[nodiscard]] std::string_view integerName() noexcept {
    if constexpr (std::is_same_v<T, i8>) {
        return "i8";
    } else if constexpr (std::is_same_v<T, u8>) {
        return "u8";
    } else if constexpr (std::is_same_v<T, i16>) {
        return "i16";
    } else if constexpr (std::is_same_v<T, u16>) {
        return "u16";
    } else if constexpr (std::is_same_v<T, i32>) {
        return "i32";
    } else if constexpr (std::is_same_v<T, u32>) {
        return "u32";
    } else if constexpr (std::is_signed_v<T>) {
        return "i64";
    } else {
        return "u64";
    }
}

} // namespace detail

// --- OutputArchive ---------------------------------------------------------------

template <class Sink>
class OutputArchive {
public:
    static constexpr bool kIsInput = false;
    static constexpr bool kIsOutput = true;

    explicit OutputArchive(Sink& sink) noexcept : m_sink(sink) {}

    template <class F>
    OutputArchive& field(std::string_view name, const F& value, const FieldOptions& = {}) {
        if (!m_status) {
            return *this;
        }
        if (auto s = m_sink.writeKey(name); !s) {
            m_status = detail::annotate(m_sink.context(), std::move(s));
            return *this;
        }
        auto& path = m_sink.context().path();
        path.pushKey(name);
        m_status = detail::annotate(m_sink.context(), writeValue(m_sink, value));
        path.pop();
        return *this;
    }
    // 읽을 때 없으면 defaultValue (쓰기는 field 와 같다)
    template <class F, class D>
    OutputArchive& fieldOr(std::string_view name, const F& value, const D&, const FieldOptions& options = {}) {
        return field(name, value, options);
    }
    // 값 하나를 쓴다 (CustomSerializer 에서)
    template <class F>
    [[nodiscard]] Status write(const F& value) {
        return writeValue(m_sink, value);
    }

    [[nodiscard]] Sink& sink() noexcept { return m_sink; }
    [[nodiscard]] const Status& status() const noexcept { return m_status; }
    [[nodiscard]] bool ok() const noexcept { return m_status.has_value(); }

private:
    Sink& m_sink;
    Status m_status;
};

// --- InputArchive ----------------------------------------------------------------

template <class Source>
class InputArchive {
public:
    static constexpr bool kIsInput = true;
    static constexpr bool kIsOutput = false;

    explicit InputArchive(Source& source) noexcept : m_source(source) {}

    template <class F>
    InputArchive& field(std::string_view name, F& value, const FieldOptions& options = {}) {
        (void)readField(name, value, options);
        return *this;
    }
    template <class F, class D>
    InputArchive& fieldOr(std::string_view name, F& value, const D& defaultValue, const FieldOptions& options = {}) {
        FieldOptions opt = options;
        opt.optional = true;
        opt.required = false;
        if (m_status && !readField(name, value, opt) && m_status) {
            value = static_cast<F>(defaultValue);
        }
        return *this;
    }
    template <class F>
    [[nodiscard]] Status read(F& value) {
        return readValue(m_source, value);
    }

    [[nodiscard]] Source& source() noexcept { return m_source; }
    [[nodiscard]] const Status& status() const noexcept { return m_status; }
    [[nodiscard]] bool ok() const noexcept { return m_status.has_value(); }

private:
    // 필드를 읽었으면 true, 없었으면 false (오류는 m_status)
    template <class F>
    bool readField(std::string_view name, F& value, const FieldOptions& options) {
        if (!m_status) {
            return false;
        }
        auto& ctx = m_source.context();
        auto& path = ctx.path();
        std::string_view matchedName = name;
        auto found = m_source.enterField(name);
        if (!found) {
            path.pushKey(name);
            m_status = std::unexpected(ctx.annotate(std::move(found.error())));
            path.pop();
            return false;
        }
        if (!*found && !options.aliases.empty()) {
            for (const std::string_view alias : options.aliases) {
                auto af = m_source.enterField(alias);
                if (!af) {
                    path.pushKey(alias);
                    m_status = std::unexpected(ctx.annotate(std::move(af.error())));
                    path.pop();
                    return false;
                }
                if (*af) {
                    found = true;
                    matchedName = alias;
                    break;
                }
            }
        }
        if (!*found) {
            const bool mustExist =
                options.required || (!options.optional && ctx.options().missingFields == MissingFieldPolicy::Error);
            if (mustExist) {
                path.pushKey(name);
                m_status = ctx.fail(SerializationErrorCode::MissingField, std::format("missing field \"{}\"", name));
                path.pop();
            }
            return false;
        }
        path.pushKey(matchedName);
        m_status = detail::annotate(ctx, readValue(m_source, value));
        path.pop();
        m_source.leaveField();
        return true;
    }

    Source& m_source;
    Status m_status;
};

// --- writeValue ------------------------------------------------------------------

namespace detail {

template <class Sink, class E>
[[nodiscard]] Status writeElement(Sink& sink, usize index, const E& element) {
    auto& path = sink.context().path();
    path.pushIndex(index);
    Status s = annotate(sink.context(), writeValue(sink, element));
    path.pop();
    return s;
}

template <class Sink>
[[nodiscard]] Status writeDataValue(Sink& sink, const Value& v) {
    switch (v.type()) {
    case ValueType::Null: return sink.writeNull();
    case ValueType::Bool: return sink.writeBool(*v.getBool());
    case ValueType::Int: return sink.writeInt(*v.getInt());
    case ValueType::UInt: return sink.writeUInt(*v.getUInt());
    case ValueType::Float: return sink.writeF64(*v.getFloat());
    case ValueType::String: return sink.writeString(*v.getString());
    case ValueType::Binary: return sink.writeBinary(std::span<const u8>(*v.getBinary()));
    case ValueType::Array: {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        const Array& a = *v.getArray();
        if (auto s = sink.beginArray(a.size(), ArrayKind::Dynamic); !s) {
            return s;
        }
        for (usize i = 0; i < a.size(); ++i) {
            if (auto s = writeElement(sink, i, a[i]); !s) {
                return s;
            }
        }
        return sink.endArray();
    }
    case ValueType::Object: {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        const Object& o = *v.getObject();
        if (auto s = sink.beginObject(o.size(), ObjectKind::Map); !s) {
            return s;
        }
        for (const auto& m : o) {
            if (auto s = sink.writeKey(m.first); !s) {
                return s;
            }
            auto& path = sink.context().path();
            path.pushKey(m.first);
            Status s = annotate(sink.context(), writeDataValue(sink, m.second));
            path.pop();
            if (!s) {
                return s;
            }
        }
        return sink.endObject();
    }
    }
    return sink.context().fail(SerializationErrorCode::InvalidValue, "corrupt value");
}

template <class Sink, class Range>
[[nodiscard]] Status writeRange(Sink& sink, const Range& range, usize n, ArrayKind kind) {
    DepthGuard guard(sink.context());
    if (!guard.status()) {
        return guard.status();
    }
    if (auto s = sink.beginArray(n, kind); !s) {
        return s;
    }
    usize i = 0;
    for (const auto& e : range) {
        if (auto s = writeElement(sink, i++, e); !s) {
            return s;
        }
    }
    return sink.endArray();
}

// 정렬된 원소 포인터 (unordered 컨테이너의 결정론적 순서)
template <class Map>
[[nodiscard]] auto sortedEntries(const Map& map) {
    std::vector<const typename Map::value_type*> entries;
    entries.reserve(map.size());
    for (const auto& e : map) {
        entries.push_back(&e);
    }
    if constexpr (IsUnorderedMap<Map>::value) {
        std::sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) { return a->first < b->first; });
    }
    return entries;
}

template <class Sink, class Tuple, usize... I>
[[nodiscard]] Status writeTupleElements(Sink& sink, const Tuple& t, std::index_sequence<I...>) {
    Status s;
    ((s ? (s = writeElement(sink, I, std::get<I>(t))) : s), ...);
    return s;
}

} // namespace detail

template <class Sink, class T>
Status writeValue(Sink& sink, const T& value) {
    using U = std::remove_cv_t<T>;
    constexpr TypeKind kind = SerializationTraits<U>::kind;
    static_assert(kind != TypeKind::Unsupported,
                  "Serivexa: type is not serializable — add serialize(), TypeAdapter<T> or CustomSerializer<T> "
                  "(pointers and char are not supported; see archive/Traits.hpp)");

    if constexpr (kind == TypeKind::Custom) {
        OutputArchive<Sink> ar(sink);
        return CustomSerializer<U>::write(ar, value);
    } else if constexpr (kind == TypeKind::Adapter) {
        return writeValue(sink, TypeAdapter<U>::toSurrogate(value));
    } else if constexpr (kind == TypeKind::DataValue) {
        return detail::writeDataValue(sink, value);
    } else if constexpr (kind == TypeKind::Null) {
        (void)value;
        return sink.writeNull();
    } else if constexpr (kind == TypeKind::Bool) {
        return sink.writeBool(value);
    } else if constexpr (kind == TypeKind::Integer) {
        if constexpr (std::is_signed_v<U>) {
            return sink.writeInt(static_cast<i64>(value));
        } else {
            return sink.writeUInt(static_cast<u64>(value));
        }
    } else if constexpr (kind == TypeKind::Enum) {
        using R = std::underlying_type_t<U>;
        static_assert(!detail::kIsCharType<R>, "Serivexa: enum with a char underlying type is not portable");
        return writeValue(sink, static_cast<R>(value));
    } else if constexpr (kind == TypeKind::Float) {
        if constexpr (std::is_same_v<U, f32>) {
            return sink.writeF32(value);
        } else {
            return sink.writeF64(value);
        }
    } else if constexpr (kind == TypeKind::String) {
        if constexpr (std::is_same_v<U, std::string>) {
            return sink.writeString(value);
        } else {
            return sink.writeString(value.view());
        }
    } else if constexpr (kind == TypeKind::StringView) {
        return sink.writeString(value);
    } else if constexpr (kind == TypeKind::Binary) {
        if constexpr (std::is_same_v<U, ByteBuffer>) {
            return sink.writeBinary(std::span<const u8>(value.bytes));
        } else {
            return sink.writeBinary(
                std::span<const u8>(reinterpret_cast<const u8*>(value.data()), value.size())); // NOLINT
        }
    } else if constexpr (kind == TypeKind::Optional) {
        if (!value.has_value()) {
            return sink.writeNull();
        }
        return writeValue(sink, *value);
    } else if constexpr (kind == TypeKind::Variant) {
        if (value.valueless_by_exception()) {
            return sink.context().fail(SerializationErrorCode::InvalidValue, "variant is valueless");
        }
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        if (auto s = sink.beginArray(2, ArrayKind::Fixed); !s) {
            return s;
        }
        if (auto s = detail::writeElement(sink, 0, static_cast<u64>(value.index())); !s) {
            return s;
        }
        if (auto s = std::visit([&](const auto& alt) { return detail::writeElement(sink, 1, alt); }, value); !s) {
            return s;
        }
        return sink.endArray();
    } else if constexpr (kind == TypeKind::Tuple) {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        constexpr usize n = std::tuple_size_v<U>;
        if (auto s = sink.beginArray(n, ArrayKind::Fixed); !s) {
            return s;
        }
        if (auto s = detail::writeTupleElements(sink, value, std::make_index_sequence<n>{}); !s) {
            return s;
        }
        return sink.endArray();
    } else if constexpr (kind == TypeKind::FixedArray) {
        return detail::writeRange(sink, value, value.size(), ArrayKind::Fixed);
    } else if constexpr (kind == TypeKind::DynamicArray || kind == TypeKind::Set) {
        if constexpr (detail::IsUnorderedSet<U>::value) {
            // 해시 순서는 구현 · 버킷 수마다 다르다 — 결정론을 위해 원소 순서로 쓴다
            std::vector<typename U::value_type> sorted(value.begin(), value.end());
            std::sort(sorted.begin(), sorted.end());
            return detail::writeRange(sink, sorted, sorted.size(), ArrayKind::Dynamic);
        } else {
            return detail::writeRange(sink, value, value.size(), ArrayKind::Dynamic);
        }
    } else if constexpr (kind == TypeKind::StringMap) {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        if (auto s = sink.beginObject(value.size(), ObjectKind::Map); !s) {
            return s;
        }
        for (const auto* e : detail::sortedEntries(value)) {
            if (auto s = sink.writeKey(e->first); !s) {
                return s;
            }
            auto& path = sink.context().path();
            path.pushKey(e->first);
            Status s = detail::annotate(sink.context(), writeValue(sink, e->second));
            path.pop();
            if (!s) {
                return s;
            }
        }
        return sink.endObject();
    } else if constexpr (kind == TypeKind::PairMap) {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        if (auto s = sink.beginArray(value.size(), ArrayKind::Dynamic); !s) {
            return s;
        }
        usize i = 0;
        for (const auto* e : detail::sortedEntries(value)) {
            const std::pair<const typename U::key_type&, const typename U::mapped_type&> kv{e->first, e->second};
            auto& path = sink.context().path();
            path.pushIndex(i++);
            Status s = detail::annotate(sink.context(), [&]() -> Status {
                if (auto b = sink.beginArray(2, ArrayKind::Fixed); !b) {
                    return b;
                }
                if (auto k = detail::writeElement(sink, 0, kv.first); !k) {
                    return k;
                }
                if (auto v = detail::writeElement(sink, 1, kv.second); !v) {
                    return v;
                }
                return sink.endArray();
            }());
            path.pop();
            if (!s) {
                return s;
            }
        }
        return sink.endArray();
    } else if constexpr (kind == TypeKind::Struct) {
        DepthGuard guard(sink.context());
        if (!guard.status()) {
            return guard.status();
        }
        U& object = const_cast<U&>(value); // NOLINT(cppcoreguidelines-pro-type-const-cast) — 쓰기 Archive 는 바꾸지 않는다
        usize count = 0;
        if constexpr (Sink::kNeedsFieldCount) {
            detail::FieldCounter counter;
            detail::invokeSerialize(counter, object);
            count = counter.count;
        }
        if (auto s = sink.beginObject(count, ObjectKind::Struct); !s) {
            return s;
        }
        OutputArchive<Sink> ar(sink);
        detail::invokeSerialize(ar, object);
        if (!ar.ok()) {
            return ar.status();
        }
        return sink.endObject();
    }
}

// --- readValue -------------------------------------------------------------------

namespace detail {

template <class Source, class E>
[[nodiscard]] Status readElement(Source& source, usize index, E& element) {
    auto& ctx = source.context();
    ctx.path().pushIndex(index);
    Status s = source.enterElement(index);
    if (s) {
        s = readValue(source, element);
        source.leaveElement();
    }
    s = annotate(ctx, std::move(s));
    ctx.path().pop();
    return s;
}

template <class Source>
[[nodiscard]] SerializationResult<usize> beginSequence(Source& source, ArrayKind kind, usize fixed) {
    return source.beginArray(kind, fixed);
}

template <class Source, class Tuple, usize... I>
[[nodiscard]] Status readTupleElements(Source& source, Tuple& t, std::index_sequence<I...>) {
    Status s;
    ((s ? (s = readElement(source, I, std::get<I>(t))) : s), ...);
    return s;
}

template <class Source, class Variant, usize... I>
[[nodiscard]] Status readVariantAlternative(Source& source, Variant& v, u64 index, std::index_sequence<I...>) {
    Status s;
    const bool matched = ((index == I ? (v.template emplace<I>(), s = readElement(source, 1, std::get<I>(v)), true)
                                      : false) ||
                          ...);
    if (!matched) {
        return source.context().fail(SerializationErrorCode::InvalidValue,
                                     std::format("variant index {} out of range", index));
    }
    return s;
}

template <class Source, class E>
[[nodiscard]] Status reserveFor(Source& source, usize n) {
    constexpr usize kElem = sizeof(E) > 0 ? sizeof(E) : 1;
    if (n > std::numeric_limits<usize>::max() / kElem) {
        return source.context().fail(SerializationErrorCode::LimitExceeded, "element count overflows memory size");
    }
    return source.context().allocate(n * kElem);
}

} // namespace detail

template <class Source, class T>
Status readValue(Source& source, T& value) {
    using U = std::remove_cv_t<T>;
    constexpr TypeKind kind = SerializationTraits<U>::kind;
    static_assert(kind != TypeKind::Unsupported,
                  "Serivexa: type is not serializable — add serialize(), TypeAdapter<T> or CustomSerializer<T>");
    static_assert(!std::is_const_v<T>, "Serivexa: cannot read into a const object");
    auto& ctx = source.context();

    if constexpr (kind == TypeKind::Custom) {
        InputArchive<Source> ar(source);
        return CustomSerializer<U>::read(ar, value);
    } else if constexpr (kind == TypeKind::Adapter) {
        typename TypeAdapter<U>::Surrogate surrogate{};
        if (auto s = readValue(source, surrogate); !s) {
            return s;
        }
        auto converted = TypeAdapter<U>::fromSurrogate(std::move(surrogate));
        if constexpr (std::is_same_v<decltype(converted), SerializationResult<U>>) {
            if (!converted) {
                return std::unexpected(ctx.annotate(std::move(converted.error())));
            }
            value = std::move(*converted);
        } else {
            value = std::move(converted);
        }
        return {};
    } else if constexpr (kind == TypeKind::DataValue) {
        if constexpr (requires { source.readDataValue(value); }) {
            return source.readDataValue(value);
        } else {
            return ctx.fail(SerializationErrorCode::Unsupported, "this format cannot read a dynamic Value");
        }
    } else if constexpr (kind == TypeKind::Null) {
        (void)value;
        return source.readNull();
    } else if constexpr (kind == TypeKind::Bool) {
        return source.readBool(value);
    } else if constexpr (kind == TypeKind::Integer) {
        if constexpr (std::is_signed_v<U>) {
            i64 x = 0;
            if (auto s = source.readInt(x); !s) {
                return s;
            }
            if (x < static_cast<i64>(std::numeric_limits<U>::min()) ||
                x > static_cast<i64>(std::numeric_limits<U>::max())) {
                return ctx.fail(SerializationErrorCode::OutOfRange,
                                std::format("{} out of range for {}", x, detail::integerName<U>()));
            }
            value = static_cast<U>(x);
        } else {
            u64 x = 0;
            if (auto s = source.readUInt(x); !s) {
                return s;
            }
            if (x > static_cast<u64>(std::numeric_limits<U>::max())) {
                return ctx.fail(SerializationErrorCode::OutOfRange,
                                std::format("{} out of range for {}", x, detail::integerName<U>()));
            }
            value = static_cast<U>(x);
        }
        return {};
    } else if constexpr (kind == TypeKind::Enum) {
        using R = std::underlying_type_t<U>;
        static_assert(!detail::kIsCharType<R>, "Serivexa: enum with a char underlying type is not portable");
        R raw{};
        if (auto s = readValue(source, raw); !s) {
            return s;
        }
        value = static_cast<U>(raw);
        return {};
    } else if constexpr (kind == TypeKind::Float) {
        if constexpr (std::is_same_v<U, f32>) {
            return source.readF32(value);
        } else {
            return source.readF64(value);
        }
    } else if constexpr (kind == TypeKind::String) {
        if constexpr (std::is_same_v<U, std::string>) {
            return source.readString(value);
        } else {
            std::string tmp;
            if (auto s = source.readString(tmp); !s) {
                return s;
            }
            if (!value.assign(tmp)) {
                return ctx.fail(SerializationErrorCode::OutOfRange,
                                std::format("string of {} bytes exceeds capacity {}", tmp.size(), U::kCapacity));
            }
            return {};
        }
    } else if constexpr (kind == TypeKind::StringView) {
        return source.readStringView(value);
    } else if constexpr (kind == TypeKind::Binary) {
        if constexpr (std::is_same_v<U, ByteBuffer>) {
            return source.readBinary(value.bytes);
        } else {
            std::vector<u8> tmp;
            if (auto s = source.readBinary(tmp); !s) {
                return s;
            }
            value.resize(tmp.size());
            std::transform(tmp.begin(), tmp.end(), value.begin(), [](u8 b) { return static_cast<std::byte>(b); });
            return {};
        }
    } else if constexpr (kind == TypeKind::Optional) {
        auto isNull = source.peekNull();
        if (!isNull) {
            return std::unexpected(std::move(isNull.error()));
        }
        if (*isNull) {
            value.reset();
            return source.readNull();
        }
        value.emplace();
        return readValue(source, *value);
    } else if constexpr (kind == TypeKind::Variant) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        auto n = source.beginArray(ArrayKind::Fixed, 2);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        u64 index = 0;
        if (auto s = detail::readElement(source, 0, index); !s) {
            return s;
        }
        if (auto s = detail::readVariantAlternative(source, value, index,
                                                    std::make_index_sequence<std::variant_size_v<U>>{});
            !s) {
            return s;
        }
        return source.endArray();
    } else if constexpr (kind == TypeKind::Tuple || kind == TypeKind::FixedArray) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        constexpr usize n = std::tuple_size_v<U>;
        auto got = source.beginArray(ArrayKind::Fixed, n);
        if (!got) {
            return std::unexpected(std::move(got.error()));
        }
        if constexpr (kind == TypeKind::Tuple) {
            if (auto s = detail::readTupleElements(source, value, std::make_index_sequence<n>{}); !s) {
                return s;
            }
        } else {
            for (usize i = 0; i < n; ++i) {
                if (auto s = detail::readElement(source, i, value[i]); !s) {
                    return s;
                }
            }
        }
        return source.endArray();
    } else if constexpr (kind == TypeKind::DynamicArray) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        if constexpr (detail::IsSpan<U>::value) {
            using E = typename U::element_type;
            static_assert(!std::is_const_v<E>, "Serivexa: cannot read into std::span<const T>");
            auto n = source.beginArray(ArrayKind::Dynamic, 0);
            if (!n) {
                return std::unexpected(std::move(n.error()));
            }
            if (*n != value.size()) {
                return ctx.fail(SerializationErrorCode::TypeMismatch,
                                std::format("expected {} elements for span, got {}", value.size(), *n));
            }
            for (usize i = 0; i < *n; ++i) {
                if (auto s = detail::readElement(source, i, value[i]); !s) {
                    return s;
                }
            }
        } else {
            using E = typename U::value_type;
            auto n = source.beginArray(ArrayKind::Dynamic, 0);
            if (!n) {
                return std::unexpected(std::move(n.error()));
            }
            if (auto s = detail::reserveFor<Source, E>(source, *n); !s) {
                return s;
            }
            if constexpr (detail::IsStaticVector<U>::value) {
                if (*n > U::capacity()) {
                    return ctx.fail(SerializationErrorCode::OutOfRange,
                                    std::format("array of {} elements exceeds StaticVector capacity {}", *n, U::capacity()));
                }
            }
            value.clear();
            if constexpr (detail::IsVector<U>::value) {
                value.reserve(*n);
            }
            for (usize i = 0; i < *n; ++i) {
                E e{};
                if (auto s = detail::readElement(source, i, e); !s) {
                    return s;
                }
                if constexpr (detail::IsStaticVector<U>::value) {
                    if (!value.tryPushBack(std::move(e))) {
                        return ctx.fail(SerializationErrorCode::OutOfRange, "StaticVector capacity exceeded");
                    }
                } else {
                    value.push_back(std::move(e));
                }
            }
        }
        return source.endArray();
    } else if constexpr (kind == TypeKind::Set) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        using E = typename U::value_type;
        auto n = source.beginArray(ArrayKind::Dynamic, 0);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (auto s = detail::reserveFor<Source, E>(source, *n); !s) {
            return s;
        }
        value.clear();
        for (usize i = 0; i < *n; ++i) {
            E e{};
            if (auto s = detail::readElement(source, i, e); !s) {
                return s;
            }
            if (!value.insert(std::move(e)).second) {
                ctx.path().pushIndex(i);
                auto err = ctx.fail(SerializationErrorCode::InvalidValue, "duplicate set element");
                ctx.path().pop();
                return err;
            }
        }
        return source.endArray();
    } else if constexpr (kind == TypeKind::StringMap) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        using V = typename U::mapped_type;
        auto n = source.beginMap();
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (auto s = detail::reserveFor<Source, typename U::value_type>(source, *n); !s) {
            return s;
        }
        value.clear();
        for (usize i = 0; i < *n; ++i) {
            std::string key;
            if (auto s = source.enterEntry(i, key); !s) {
                return s;
            }
            ctx.path().pushKey(key);
            V v{};
            Status s = detail::annotate(ctx, readValue(source, v));
            source.leaveEntry();
            if (s) {
                bool inserted = false;
                if constexpr (detail::IsFlatMap<U>::value) {
                    inserted = value.tryEmplace(key, std::move(v)).second;
                } else {
                    inserted = value.emplace(key, std::move(v)).second;
                }
                if (!inserted) {
                    s = ctx.fail(SerializationErrorCode::DuplicateKey, std::format("duplicate key \"{}\"", key));
                }
            }
            ctx.path().pop();
            if (!s) {
                return s;
            }
        }
        return source.endMap();
    } else if constexpr (kind == TypeKind::PairMap) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        using K = typename U::key_type;
        using V = typename U::mapped_type;
        auto n = source.beginArray(ArrayKind::Dynamic, 0);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        value.clear();
        for (usize i = 0; i < *n; ++i) {
            std::pair<K, V> kv{};
            if (auto s = detail::readElement(source, i, kv); !s) {
                return s;
            }
            bool inserted = false;
            if constexpr (detail::IsFlatMap<U>::value) {
                inserted = value.tryEmplace(std::move(kv.first), std::move(kv.second)).second;
            } else {
                inserted = value.emplace(std::move(kv.first), std::move(kv.second)).second;
            }
            if (!inserted) {
                ctx.path().pushIndex(i);
                auto err = ctx.fail(SerializationErrorCode::DuplicateKey, "duplicate map key");
                ctx.path().pop();
                return err;
            }
        }
        return source.endArray();
    } else if constexpr (kind == TypeKind::Struct) {
        DepthGuard guard(ctx);
        if (!guard.status()) {
            return guard.status();
        }
        if (auto s = source.beginStruct(); !s) {
            return s;
        }
        InputArchive<Source> ar(source);
        detail::invokeSerialize(ar, value);
        if (!ar.ok()) {
            return ar.status();
        }
        return source.endStruct();
    }
}

} // namespace serivexa
