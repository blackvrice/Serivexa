#pragma once
// 사용자 타입 ↔ DataModel Value (Archive 모듈). 모든 텍스트 포맷의 읽기가 이 경로를 쓴다 (파싱 → Value → T).
//
//   auto v = serivexa::toValue(player);                    // SerializationResult<Value>
//   auto p = serivexa::fromValue<Player>(*v);               // SerializationResult<Player>
//
// 읽기 규칙 (ValueSource)
//   정수 필드 ← Int/UInt (범위 검사). Float 은 받지 않는다 (10.0 → 정수 필드는 TypeMismatch).
//   f64 필드  ← Float, 또는 |v| ≤ 2^53 인 정수.   f32 필드 ← 위와 같고, 유한한 값이 f32 범위를 넘으면 OutOfRange,
//              정수는 |v| ≤ 2^24 만 (그 밖 PrecisionLoss). f64 → f32 는 가장 가까운 값으로 반올림한다.
//   Binary 필드 ← Binary. 옵션 acceptBase64Binary 가 켜져 있으면 base64 문자열도 (JSON 의 Base64 정책과 짝).
//   string_view 필드 ← 빌린 읽기 (allowBorrowedStrings) 일 때만. 뷰는 원본 Value 가 살아 있는 동안 유효하다.
//   알 수 없는 필드 · 없는 필드 ← SerializationOptions::unknownFields · missingFields.

#include <cmath>
#include <format>
#include <limits>
#include <string>
#include <vector>

#include <serivexa/archive/Archive.hpp>
#include <serivexa/base/Base64.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

// T → Value 를 만드는 Sink
class ValueSink {
public:
    static constexpr bool kNeedsFieldCount = false;

    explicit ValueSink(SerializationContext& context) noexcept : m_ctx(context) {}

    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] Status writeNull() { return put(Value()); }
    [[nodiscard]] Status writeBool(bool v) { return put(Value(v)); }
    [[nodiscard]] Status writeInt(i64 v) { return put(Value(v)); }
    [[nodiscard]] Status writeUInt(u64 v) { return put(Value(v)); }
    [[nodiscard]] Status writeF32(f32 v) { return put(Value(static_cast<f64>(v))); }
    [[nodiscard]] Status writeF64(f64 v) { return put(Value(v)); }
    [[nodiscard]] Status writeString(std::string_view v) { return put(Value(v)); }
    [[nodiscard]] Status writeBinary(std::span<const u8> v) { return put(Value::binary(v)); }

    [[nodiscard]] Status beginArray(usize n, ArrayKind) {
        Array a;
        a.reserve(n);
        m_stack.push_back(Frame{Value(std::move(a)), {}});
        return {};
    }
    [[nodiscard]] Status endArray() { return pop(); }
    [[nodiscard]] Status beginObject(usize n, ObjectKind) {
        Object o;
        o.reserve(n);
        m_stack.push_back(Frame{Value(std::move(o)), {}});
        return {};
    }
    [[nodiscard]] Status writeKey(std::string_view key) {
        if (m_stack.empty() || !m_stack.back().value.isObject()) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "writeKey outside an object");
        }
        m_stack.back().key.assign(key);
        return {};
    }
    [[nodiscard]] Status endObject() { return pop(); }

    [[nodiscard]] Value take() noexcept { return std::move(m_root); }

private:
    struct Frame {
        Value value;
        std::string key;
    };

    Status put(Value v) {
        if (m_stack.empty()) {
            m_root = std::move(v);
            return {};
        }
        Frame& top = m_stack.back();
        if (Array* a = top.value.getArray()) {
            a->push_back(std::move(v));
            return {};
        }
        auto r = top.value.getObject()->insert(std::move(top.key), std::move(v));
        if (!r) {
            return std::unexpected(m_ctx.annotate(std::move(r.error())));
        }
        return {};
    }
    Status pop() {
        if (m_stack.empty()) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "unbalanced end of container");
        }
        Value v = std::move(m_stack.back().value);
        m_stack.pop_back();
        return put(std::move(v));
    }

    SerializationContext& m_ctx;
    std::vector<Frame> m_stack;
    Value m_root;
};

struct ValueReadOptions {
    bool allowBorrowedStrings = true; // string_view 필드를 원본 Value 를 가리키게 읽어도 되는가
    bool acceptBase64Binary = false;  // Binary 필드에 base64 문자열 (RFC 4648, 패딩 필수) 을 받는가
};

// Value → T 를 읽는 Source
class ValueSource {
public:
    ValueSource(const Value& root, DeserializationContext& context, ValueReadOptions options = {}) noexcept
        : m_ctx(context), m_options(options) {
        m_nodes.push_back(Node{&root, {}});
    }

    [[nodiscard]] DeserializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] SerializationResult<bool> peekNull() const { return cur().isNull(); }
    [[nodiscard]] Status readNull() const {
        return cur().isNull() ? Status{} : typeError("null");
    }
    [[nodiscard]] Status readBool(bool& out) const { return assign(cur().asBool(), out); }
    [[nodiscard]] Status readInt(i64& out) const { return assign(cur().asInt(), out); }
    [[nodiscard]] Status readUInt(u64& out) const { return assign(cur().asUInt(), out); }
    [[nodiscard]] Status readF64(f64& out) const { return assign(cur().asDouble(), out); }
    [[nodiscard]] Status readF32(f32& out) const {
        const Value& v = cur();
        if (v.isInteger()) {
            auto d = v.asDouble();
            if (!d) {
                return fail(std::move(d.error()));
            }
            if (std::fabs(*d) > 16777216.0) {
                return m_ctx.fail(SerializationErrorCode::PrecisionLoss, "integer is not exactly representable as f32");
            }
            out = static_cast<f32>(*d);
            return {};
        }
        auto d = v.asDouble();
        if (!d) {
            return fail(std::move(d.error()));
        }
        if (std::isfinite(*d) && std::fabs(*d) > static_cast<f64>(std::numeric_limits<f32>::max())) {
            return m_ctx.fail(SerializationErrorCode::OutOfRange, std::format("{} out of range for f32", *d));
        }
        out = static_cast<f32>(*d);
        return {};
    }
    [[nodiscard]] Status readString(std::string& out) const {
        auto s = cur().asString();
        if (!s) {
            return fail(std::move(s.error()));
        }
        out.assign(*s);
        return {};
    }
    [[nodiscard]] Status readStringView(std::string_view& out) const {
        if (!m_options.allowBorrowedStrings) {
            return m_ctx.fail(SerializationErrorCode::Unsupported,
                              "std::string_view fields need a borrowing read (fromValue on a Value that outlives the "
                              "object); this API owns its temporary data");
        }
        return assign(cur().asString(), out);
    }
    [[nodiscard]] Status readBinary(std::vector<u8>& out) const {
        const Value& v = cur();
        if (const Bytes* b = v.getBinary()) {
            out = *b;
            return {};
        }
        if (m_options.acceptBase64Binary && v.isString()) {
            auto decoded = decodeBase64(*v.getString());
            if (!decoded) {
                return fail(std::move(decoded.error()));
            }
            out = std::move(*decoded);
            return {};
        }
        return typeError("binary");
    }
    [[nodiscard]] Status readDataValue(Value& out) const {
        out = cur();
        return {};
    }

    [[nodiscard]] SerializationResult<usize> beginArray(ArrayKind kind, usize fixedSize) const {
        const Array* a = cur().getArray();
        if (a == nullptr) {
            return typeError("array");
        }
        if (kind == ArrayKind::Fixed && a->size() != fixedSize) {
            return m_ctx.fail(SerializationErrorCode::TypeMismatch,
                              std::format("expected an array of {} elements, got {}", fixedSize, a->size()));
        }
        return a->size();
    }
    [[nodiscard]] Status enterElement(usize index) {
        const Value* e = cur().at(index);
        if (e == nullptr) {
            return m_ctx.fail(SerializationErrorCode::OutOfRange, "array index out of range");
        }
        m_nodes.push_back(Node{e, {}});
        return {};
    }
    void leaveElement() noexcept { m_nodes.pop_back(); }
    [[nodiscard]] Status endArray() const { return {}; }

    [[nodiscard]] Status beginStruct() {
        const Object* o = cur().getObject();
        if (o == nullptr) {
            return typeError("object");
        }
        m_nodes.back().consumed.assign(o->size(), 0);
        return {};
    }
    [[nodiscard]] SerializationResult<bool> enterField(std::string_view name) {
        Node& node = m_nodes.back();
        const Object* o = node.value->getObject();
        if (o == nullptr) {
            return typeError("object");
        }
        for (usize i = 0; i < o->size(); ++i) {
            if (o->at(i).first == name) {
                if (i < node.consumed.size()) {
                    node.consumed[i] = 1;
                }
                m_nodes.push_back(Node{&o->at(i).second, {}});
                return true;
            }
        }
        return false;
    }
    void leaveField() noexcept { m_nodes.pop_back(); }
    [[nodiscard]] Status endStruct() {
        Node& node = m_nodes.back();
        if (m_ctx.options().unknownFields == UnknownFieldPolicy::Error) {
            const Object* o = node.value->getObject();
            for (usize i = 0; i < node.consumed.size(); ++i) {
                if (node.consumed[i] == 0) {
                    const std::string& key = o->at(i).first;
                    m_ctx.path().pushKey(key);
                    auto e = m_ctx.fail(SerializationErrorCode::UnknownField, std::format("unknown field \"{}\"", key));
                    m_ctx.path().pop();
                    return e;
                }
            }
        }
        node.consumed.clear();
        return {};
    }

    [[nodiscard]] SerializationResult<usize> beginMap() const {
        const Object* o = cur().getObject();
        if (o == nullptr) {
            return typeError("object");
        }
        return o->size();
    }
    [[nodiscard]] Status enterEntry(usize index, std::string& key) {
        const Object* o = cur().getObject();
        if (o == nullptr || index >= o->size()) {
            return m_ctx.fail(SerializationErrorCode::OutOfRange, "map entry out of range");
        }
        key = o->at(index).first;
        m_nodes.push_back(Node{&o->at(index).second, {}});
        return {};
    }
    void leaveEntry() noexcept { m_nodes.pop_back(); }
    [[nodiscard]] Status endMap() const { return {}; }

private:
    struct Node {
        const Value* value;
        std::vector<u8> consumed; // 구조체 읽기 중: 멤버마다 읽었는가
    };

    [[nodiscard]] const Value& cur() const noexcept { return *m_nodes.back().value; }

    [[nodiscard]] std::unexpected<SerializationError> typeError(std::string_view expected) const {
        return m_ctx.fail(SerializationErrorCode::TypeMismatch,
                          std::format("expected {}, got {}", expected, valueTypeName(cur().type())));
    }
    [[nodiscard]] std::unexpected<SerializationError> fail(SerializationError e) const {
        return std::unexpected(m_ctx.annotate(std::move(e)));
    }
    template <class R, class T>
    [[nodiscard]] Status assign(R&& r, T& out) const {
        if (!r) {
            return fail(std::move(r.error()));
        }
        out = static_cast<T>(*r);
        return {};
    }

    DeserializationContext& m_ctx;
    ValueReadOptions m_options;
    std::vector<Node> m_nodes;
};

// --- 드라이버 --------------------------------------------------------------------

template <class T>
[[nodiscard]] SerializationResult<Value> toValue(const T& object, const SerializationOptions& options = {}) {
    SerializationContext ctx(options);
    ValueSink sink(ctx);
    if (auto s = writeValue(sink, object); !s) {
        return std::unexpected(std::move(s.error()));
    }
    Value v = sink.take();
    if (options.deterministic) {
        v.sortKeysRecursive();
    }
    return v;
}

template <class T>
[[nodiscard]] Status fromValue(const Value& value, T& out, const SerializationOptions& options = {},
                               ValueReadOptions readOptions = {}) {
    DeserializationContext ctx(options);
    ValueSource source(value, ctx, readOptions);
    return readValue(source, out);
}

template <class T>
[[nodiscard]] SerializationResult<T> fromValue(const Value& value, const SerializationOptions& options = {},
                                               ValueReadOptions readOptions = {}) {
    static_assert(std::is_default_constructible_v<T>, "fromValue<T> needs a default-constructible T (use the out "
                                                      "parameter overload otherwise)");
    T out{};
    if (auto s = fromValue(value, out, options, readOptions); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

} // namespace serivexa
