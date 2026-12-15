#pragma once
// 비소유 Value 뷰 (DataModel 모듈): ConstValueView (= ValueView) · MutableValueView.
//
// 수명 규칙 (반드시 준수):
// - ValueView / ConstValueView / MutableValueView 는 원본 Value 에 대한 비소유 포인터 래퍼다.
// - 원본 Value 가 파괴되거나 재할당(예: 부모 Array::push_back, Object::set/erase)되면 뷰가 무효화(dangling)된다.
// - 소유권이 필요한 경우 명시적으로 toOwned() 를 호출해 깊은 복사본(Value)을 만든다 — 복사와 뷰를 명확히 구분한다.
//
//   serivexa::ConstValueView view(doc);
//   auto level = view["player"]["level"].asInt();  // 복사 없음, 없는 경로는 빈 뷰(Null 동작)

#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

class ConstValueView {
public:
    constexpr ConstValueView() noexcept = default;
    constexpr explicit ConstValueView(const Value* ptr) noexcept : m_ptr(ptr) {}
    constexpr ConstValueView(const Value& ref) noexcept : m_ptr(&ref) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] constexpr bool valid() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] const Value* raw() const noexcept { return m_ptr; }

    [[nodiscard]] ValueType type() const noexcept { return m_ptr != nullptr ? m_ptr->type() : ValueType::Null; }
    [[nodiscard]] bool isNull() const noexcept { return m_ptr == nullptr || m_ptr->isNull(); }
    [[nodiscard]] bool isBool() const noexcept { return m_ptr != nullptr && m_ptr->isBool(); }
    [[nodiscard]] bool isInteger() const noexcept { return m_ptr != nullptr && m_ptr->isInteger(); }
    [[nodiscard]] bool isFloat() const noexcept { return m_ptr != nullptr && m_ptr->isFloat(); }
    [[nodiscard]] bool isNumber() const noexcept { return m_ptr != nullptr && m_ptr->isNumber(); }
    [[nodiscard]] bool isString() const noexcept { return m_ptr != nullptr && m_ptr->isString(); }
    [[nodiscard]] bool isBinary() const noexcept { return m_ptr != nullptr && m_ptr->isBinary(); }
    [[nodiscard]] bool isArray() const noexcept { return m_ptr != nullptr && m_ptr->isArray(); }
    [[nodiscard]] bool isObject() const noexcept { return m_ptr != nullptr && m_ptr->isObject(); }

    [[nodiscard]] SerializationResult<bool> asBool() const { return valueOrNull().asBool(); }
    [[nodiscard]] SerializationResult<i64> asInt() const { return valueOrNull().asInt(); }
    [[nodiscard]] SerializationResult<u64> asUInt() const { return valueOrNull().asUInt(); }
    [[nodiscard]] SerializationResult<f64> asDouble() const { return valueOrNull().asDouble(); }
    [[nodiscard]] SerializationResult<std::string_view> asString() const { return valueOrNull().asString(); }
    [[nodiscard]] SerializationResult<std::span<const u8>> asBinary() const { return valueOrNull().asBinary(); }
    template <std::integral T>
        requires(!std::is_same_v<T, bool>)
    [[nodiscard]] SerializationResult<T> as() const {
        return valueOrNull().as<T>();
    }

    [[nodiscard]] ConstValueView find(std::string_view key) const noexcept {
        return ConstValueView(m_ptr != nullptr ? m_ptr->find(key) : nullptr);
    }
    [[nodiscard]] ConstValueView at(usize index) const noexcept {
        return ConstValueView(m_ptr != nullptr ? m_ptr->at(index) : nullptr);
    }
    [[nodiscard]] ConstValueView operator[](std::string_view key) const noexcept { return find(key); }
    [[nodiscard]] ConstValueView operator[](const char* key) const noexcept { return find(key); }
    [[nodiscard]] ConstValueView operator[](usize index) const noexcept { return at(index); }

    [[nodiscard]] usize size() const noexcept { return m_ptr != nullptr ? m_ptr->size() : 0; }
    [[nodiscard]] u64 hash() const noexcept { return valueOrNull().hash(); }

    // 명시적 소유권 복사 (깊은 복사)
    [[nodiscard]] Value toOwned() const { return valueOrNull().clone(); }

    template <class Visitor>
    decltype(auto) visit(Visitor&& visitor) const {
        return valueOrNull().visit(std::forward<Visitor>(visitor));
    }

    friend bool operator==(ConstValueView a, ConstValueView b) { return a.valueOrNull() == b.valueOrNull(); }

private:
    [[nodiscard]] const Value& valueOrNull() const noexcept { return m_ptr != nullptr ? *m_ptr : Value::nullValue(); }

    const Value* m_ptr = nullptr;
};

using ValueView = ConstValueView;

class MutableValueView {
public:
    constexpr MutableValueView() noexcept = default;
    constexpr explicit MutableValueView(Value* ptr) noexcept : m_ptr(ptr) {}
    constexpr MutableValueView(Value& ref) noexcept : m_ptr(&ref) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] constexpr bool valid() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] Value* raw() const noexcept { return m_ptr; }
    [[nodiscard]] ConstValueView asConst() const noexcept { return ConstValueView(m_ptr); }

    [[nodiscard]] ValueType type() const noexcept { return m_ptr != nullptr ? m_ptr->type() : ValueType::Null; }
    [[nodiscard]] bool isNull() const noexcept { return m_ptr == nullptr || m_ptr->isNull(); }
    [[nodiscard]] bool isObject() const noexcept { return m_ptr != nullptr && m_ptr->isObject(); }
    [[nodiscard]] bool isArray() const noexcept { return m_ptr != nullptr && m_ptr->isArray(); }
    [[nodiscard]] usize size() const noexcept { return m_ptr != nullptr ? m_ptr->size() : 0; }

    [[nodiscard]] MutableValueView find(std::string_view key) const noexcept {
        return MutableValueView(m_ptr != nullptr ? m_ptr->find(key) : nullptr);
    }
    [[nodiscard]] MutableValueView at(usize index) const noexcept {
        return MutableValueView(m_ptr != nullptr ? m_ptr->at(index) : nullptr);
    }

    [[nodiscard]] Status assign(Value value) const {
        if (m_ptr == nullptr) {
            return makeError(SerializationErrorCode::InvalidArgument, "cannot assign to an empty MutableValueView");
        }
        *m_ptr = std::move(value);
        return {};
    }

    [[nodiscard]] SerializationResult<MutableValueView> set(std::string key, Value value) const {
        if (m_ptr == nullptr) {
            return makeError(SerializationErrorCode::InvalidArgument, "cannot set key on an empty MutableValueView");
        }
        auto r = m_ptr->set(std::move(key), std::move(value));
        if (!r) {
            return std::unexpected(std::move(r.error()));
        }
        return MutableValueView(*r);
    }

    [[nodiscard]] SerializationResult<MutableValueView> pushBack(Value value) const {
        if (m_ptr == nullptr) {
            return makeError(SerializationErrorCode::InvalidArgument, "cannot pushBack on an empty MutableValueView");
        }
        auto r = m_ptr->pushBack(std::move(value));
        if (!r) {
            return std::unexpected(std::move(r.error()));
        }
        return MutableValueView(*r);
    }

    bool erase(std::string_view key) const { return m_ptr != nullptr && m_ptr->erase(key); }

    [[nodiscard]] Value toOwned() const { return asConst().toOwned(); }

    template <class Visitor>
    decltype(auto) visit(Visitor&& visitor) const {
        return m_ptr != nullptr ? m_ptr->visit(std::forward<Visitor>(visitor))
                                : Value::nullValue().visit(std::forward<Visitor>(visitor));
    }

private:
    Value* m_ptr = nullptr;
};

} // namespace serivexa
