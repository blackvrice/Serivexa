#pragma once
// 포맷 독립 데이터 모델 (DataModel 모듈). docs/API.md "DataModel", docs/FORMAT_SPECIFICATION.md 2장 (변환 정책).
//
// 타입: Null · Bool · Int (i64) · UInt (u64) · Float (f64) · String (UTF-8) · Binary (바이트열) · Array · Object.
//
// 규칙
// - Value 는 자기 데이터를 모두 소유한다 (깊은 복사 · 이동). 복사는 명시적으로 clone() 도 쓸 수 있다.
// - Object 는 삽입 순서를 지킨다 (결정론적 필드 순서). 16개 이상이면 내부 해시 색인을 자동 구축해 O(1) 조회한다.
//   키 정렬이 필요하면 sortKeys() · 포맷 Writer 의 sortKeys 옵션.
// - 정수: 음수는 Int, 그 밖은 생성자 타입을 따른다. Int 와 UInt 는 같은 수학적 값이면 같다 (operator== · hash()).
// - 암묵적 손실 변환이 없다: asInt() 는 Float 을 받지 않고, asDouble() 은 2^53 을 넘는 정수를 PrecisionLoss 로 거절하며,
//   asString() 은 Binary 를 받지 않는다 (반대도 같다).
// - 없는 키 · 범위 밖 인덱스의 const operator[] 는 Null 값 (정적 객체) 을 돌려준다 — 체인 접근이 안전하다.
//   쓰기는 Object::set · Value::set · Array::push_back · Value::pushBack 로 한다.
//
// 스레드 안전: 값 타입. 같은 Value 를 여러 스레드가 읽기만 하는 것은 안전하다 (해시 색인이 이미 구축된 경우).
//
//   serivexa::Value v = serivexa::Object{{"name", "Player"}, {"level", 10}};
//   auto level = v["level"].asInt();          // SerializationResult<i64> = 10
//   auto missing = v["nope"]["deep"].isNull(); // true

#include <concepts>
#include <functional>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <serivexa/base/Error.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

class Value;

enum class ValueType : u8 { Null = 0, Bool, Int, UInt, Float, String, Binary, Array, Object };
[[nodiscard]] std::string_view valueTypeName(ValueType type) noexcept;

using Array = std::vector<Value>;
using Bytes = std::vector<u8>;
using Member = std::pair<std::string, Value>;

// 삽입 순서를 지키는 키 → 값 표.
// 원소가 16개 미만이면 선형 탐색, 16개 이상이면 내부 오픈-어드레싱 해시 색인을 자동 구축해 O(1) 조회한다.
class Object {
public:
    Object() = default;
    Object(std::initializer_list<Member> members);

    // 원소 접근 멤버는 Value 가 완전한 타입이 된 뒤 (파일 끝) 에 정의한다
    [[nodiscard]] usize size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;
    void reserve(usize n);
    void clear() noexcept;

    [[nodiscard]] const Value* find(std::string_view key) const noexcept;
    [[nodiscard]] Value* find(std::string_view key) noexcept;
    [[nodiscard]] bool contains(std::string_view key) const noexcept { return find(key) != nullptr; }

    // 키가 있으면 값을 바꾸고 (자리 유지), 없으면 끝에 붙인다
    Value& set(std::string key, Value value);
    // 키가 이미 있으면 DuplicateKey (값은 그대로)
    [[nodiscard]] SerializationResult<Value*> insert(std::string key, Value value);
    // 중복 검사 없이 끝에 붙인다 (파서가 중복 정책을 따로 처리할 때)
    Value& appendUnchecked(std::string key, Value value);
    bool erase(std::string_view key);

    using iterator = std::vector<Member>::iterator;
    using const_iterator = std::vector<Member>::const_iterator;
    [[nodiscard]] iterator begin() noexcept;
    [[nodiscard]] iterator end() noexcept;
    [[nodiscard]] const_iterator begin() const noexcept;
    [[nodiscard]] const_iterator end() const noexcept;
    [[nodiscard]] const Member& at(usize index) const;
    [[nodiscard]] Member& at(usize index);

    // 키를 바이트 순서 (unsigned char) 로 정렬한다. recursive 면 안쪽 객체까지
    void sortKeys(bool recursive = true);

    // 키 순서와 무관한 의미 비교
    friend bool operator==(const Object& a, const Object& b);

private:
    static constexpr usize kHashThreshold = 16;
    static constexpr u32 kEmptySlot = ~u32{0};

    [[nodiscard]] usize findIndex(std::string_view key) const noexcept;
    void rebuildIndex();
    void indexInsert(usize memberIdx);
    void invalidateIndex() noexcept { m_index.clear(); }

    std::vector<Member> m_members;
    std::vector<u32> m_index; // 2의 거듭제곱 크기 오픈-어드레싱 색인 (m_members 인덱스 저장; 변경 시 갱신 → const 읽기 안전)
};

class Value {
public:
    Value() noexcept = default;
    Value(std::nullptr_t) noexcept {} // NOLINT(google-explicit-constructor)
    Value(bool b) noexcept : m_data(b) {} // NOLINT(google-explicit-constructor)
    template <std::integral I>
        requires(!std::is_same_v<I, bool> && !std::is_same_v<I, char> && !std::is_same_v<I, wchar_t> &&
                 !std::is_same_v<I, char8_t> && !std::is_same_v<I, char16_t> && !std::is_same_v<I, char32_t>)
    Value(I v) noexcept { // NOLINT(google-explicit-constructor)
        if constexpr (std::is_signed_v<I>) {
            m_data = static_cast<i64>(v);
        } else {
            m_data = static_cast<u64>(v);
        }
    }
    Value(f64 d) noexcept : m_data(d) {}                  // NOLINT(google-explicit-constructor)
    Value(f32 d) noexcept : m_data(static_cast<f64>(d)) {} // NOLINT(google-explicit-constructor)
    Value(std::string s) noexcept : m_data(std::move(s)) {} // NOLINT(google-explicit-constructor)
    Value(std::string_view s) : m_data(std::string(s)) {}   // NOLINT(google-explicit-constructor)
    Value(const char* s) : m_data(std::string(s)) {}         // NOLINT(google-explicit-constructor)
    Value(Array a) noexcept : m_data(std::move(a)) {}        // NOLINT(google-explicit-constructor)
    Value(Object o) noexcept : m_data(std::move(o)) {}       // NOLINT(google-explicit-constructor)
    Value(Bytes b) noexcept : m_data(std::move(b)) {}        // NOLINT(google-explicit-constructor)

    [[nodiscard]] static Value binary(std::span<const u8> bytes) { return Value(Bytes(bytes.begin(), bytes.end())); }
    [[nodiscard]] static Value array() { return Value(Array{}); }
    [[nodiscard]] static Value object() { return Value(Object{}); }

    [[nodiscard]] Value clone() const { return *this; }

    [[nodiscard]] ValueType type() const noexcept { return static_cast<ValueType>(m_data.index()); }
    [[nodiscard]] bool isNull() const noexcept { return type() == ValueType::Null; }
    [[nodiscard]] bool isBool() const noexcept { return type() == ValueType::Bool; }
    [[nodiscard]] bool isInteger() const noexcept { return type() == ValueType::Int || type() == ValueType::UInt; }
    [[nodiscard]] bool isFloat() const noexcept { return type() == ValueType::Float; }
    [[nodiscard]] bool isNumber() const noexcept { return isInteger() || isFloat(); }
    [[nodiscard]] bool isString() const noexcept { return type() == ValueType::String; }
    [[nodiscard]] bool isBinary() const noexcept { return type() == ValueType::Binary; }
    [[nodiscard]] bool isArray() const noexcept { return type() == ValueType::Array; }
    [[nodiscard]] bool isObject() const noexcept { return type() == ValueType::Object; }

    // --- 안전한 변환 (Result) -------------------------------------------------
    [[nodiscard]] SerializationResult<bool> asBool() const;
    [[nodiscard]] SerializationResult<i64> asInt() const;      // Int, 또는 i64 범위의 UInt
    [[nodiscard]] SerializationResult<u64> asUInt() const;     // UInt, 또는 0 이상의 Int
    [[nodiscard]] SerializationResult<f64> asDouble() const;   // Float, 또는 |v| ≤ 2^53 인 정수
    [[nodiscard]] SerializationResult<std::string_view> asString() const; // Value 가 살아 있는 동안 유효
    [[nodiscard]] SerializationResult<std::span<const u8>> asBinary() const;

    // 정수 타입 T 로 범위 검사 변환 (i8 … u64). 범위 밖이면 OutOfRange
    template <std::integral T>
        requires(!std::is_same_v<T, bool>)
    [[nodiscard]] SerializationResult<T> as() const {
        if constexpr (std::is_signed_v<T>) {
            auto v = asInt();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            if (*v < static_cast<i64>(std::numeric_limits<T>::min()) ||
                *v > static_cast<i64>(std::numeric_limits<T>::max())) {
                return makeError(SerializationErrorCode::OutOfRange, "integer does not fit the target type");
            }
            return static_cast<T>(*v);
        } else {
            auto v = asUInt();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            if (*v > static_cast<u64>(std::numeric_limits<T>::max())) {
                return makeError(SerializationErrorCode::OutOfRange, "integer does not fit the target type");
            }
            return static_cast<T>(*v);
        }
    }

    // --- 직접 접근 (타입이 다르면 nullptr) --------------------------------------
    [[nodiscard]] const bool* getBool() const noexcept { return std::get_if<bool>(&m_data); }
    [[nodiscard]] bool* getBool() noexcept { return std::get_if<bool>(&m_data); }
    [[nodiscard]] const i64* getInt() const noexcept { return std::get_if<i64>(&m_data); }
    [[nodiscard]] i64* getInt() noexcept { return std::get_if<i64>(&m_data); }
    [[nodiscard]] const u64* getUInt() const noexcept { return std::get_if<u64>(&m_data); }
    [[nodiscard]] u64* getUInt() noexcept { return std::get_if<u64>(&m_data); }
    [[nodiscard]] const f64* getFloat() const noexcept { return std::get_if<f64>(&m_data); }
    [[nodiscard]] f64* getFloat() noexcept { return std::get_if<f64>(&m_data); }
    [[nodiscard]] const std::string* getString() const noexcept { return std::get_if<std::string>(&m_data); }
    [[nodiscard]] std::string* getString() noexcept { return std::get_if<std::string>(&m_data); }
    [[nodiscard]] const Bytes* getBinary() const noexcept { return std::get_if<Bytes>(&m_data); }
    [[nodiscard]] Bytes* getBinary() noexcept { return std::get_if<Bytes>(&m_data); }
    [[nodiscard]] const Array* getArray() const noexcept { return std::get_if<Array>(&m_data); }
    [[nodiscard]] Array* getArray() noexcept { return std::get_if<Array>(&m_data); }
    [[nodiscard]] const Object* getObject() const noexcept { return std::get_if<Object>(&m_data); }
    [[nodiscard]] Object* getObject() noexcept { return std::get_if<Object>(&m_data); }

    // --- Visitor ---------------------------------------------------------------
    template <class Visitor>
    decltype(auto) visit(Visitor&& visitor) const {
        return std::visit(std::forward<Visitor>(visitor), m_data);
    }
    template <class Visitor>
    decltype(auto) visit(Visitor&& visitor) {
        return std::visit(std::forward<Visitor>(visitor), m_data);
    }

    // --- 검색 · 제자리 수정 -----------------------------------------------------
    [[nodiscard]] const Value* find(std::string_view key) const noexcept;
    [[nodiscard]] Value* find(std::string_view key) noexcept;
    [[nodiscard]] const Value* at(usize index) const noexcept;
    [[nodiscard]] Value* at(usize index) noexcept;
    [[nodiscard]] SerializationResult<const Value*> atKey(std::string_view key) const;
    [[nodiscard]] SerializationResult<Value*> atKey(std::string_view key);
    [[nodiscard]] SerializationResult<const Value*> atIndex(usize index) const;
    [[nodiscard]] SerializationResult<Value*> atIndex(usize index);

    // Object / Array 로 제자리 보장 (다른 타입이면 Object / Array 로 교체)
    Object& ensureObject();
    Array& ensureArray();
    // 현재 값이 Object 일 때 키를 설정 (Object 가 아니면 TypeMismatch)
    [[nodiscard]] SerializationResult<Value*> set(std::string key, Value value);
    // 현재 값이 Array 일 때 끝에 추가 (Array 가 아니면 TypeMismatch)
    [[nodiscard]] SerializationResult<Value*> pushBack(Value value);
    // 현재 값이 Object 일 때 키 삭제
    bool erase(std::string_view key);

    // 없으면 Null 값 (읽기 전용 정적 객체)
    [[nodiscard]] const Value& operator[](std::string_view key) const noexcept;
    [[nodiscard]] const Value& operator[](usize index) const noexcept;
    template <std::integral I>
        requires(!std::is_same_v<I, usize> && !std::is_same_v<I, bool>)
    [[nodiscard]] const Value& operator[](I index) const noexcept {
        return index < 0 ? nullValue() : (*this)[static_cast<usize>(index)];
    }
    [[nodiscard]] const Value& operator[](const char* key) const noexcept { return (*this)[std::string_view(key)]; }

    // Array · Object 의 원소 수, String 의 바이트 수, Binary 의 바이트 수, 그 밖 0
    [[nodiscard]] usize size() const noexcept;

    // 모든 깊이의 객체 키를 바이트 순으로 정렬한다 (배열 안의 객체 포함)
    void sortKeysRecursive();

    // 이 Value 가 차지하는 메모리 추정 (sizeof + 힙). 한도 검사 · 진단용
    [[nodiscard]] usize estimatedMemory() const noexcept;

    // 결정론적 FNV-1a 64 해시: Int/UInt 수학적 동치, Object 키 순서 무관, -0.0 == +0.0 정규화.
    // a == b 이면 항상 a.hash() == b.hash() (암호학적 해시가 아니다).
    [[nodiscard]] u64 hash() const noexcept;

    // 의미 비교: Int/UInt 는 수학적 값으로, Object 는 키 순서와 무관하게, Float 은 IEEE == (NaN ≠ NaN)
    friend bool operator==(const Value& a, const Value& b);

    [[nodiscard]] static const Value& nullValue() noexcept;

private:
    std::variant<std::monostate, bool, i64, u64, f64, std::string, Bytes, Array, Object> m_data;
};

[[nodiscard]] inline u64 hashValue(const Value& value) noexcept { return value.hash(); }

inline usize Object::size() const noexcept { return m_members.size(); }
inline bool Object::empty() const noexcept { return m_members.empty(); }
inline void Object::reserve(usize n) { m_members.reserve(n); }
inline void Object::clear() noexcept {
    m_members.clear();
    m_index.clear();
}
inline Object::iterator Object::begin() noexcept { return m_members.begin(); }
inline Object::iterator Object::end() noexcept { return m_members.end(); }
inline Object::const_iterator Object::begin() const noexcept { return m_members.begin(); }
inline Object::const_iterator Object::end() const noexcept { return m_members.end(); }
inline const Member& Object::at(usize index) const { return m_members[index]; }
inline Member& Object::at(usize index) { return m_members[index]; }

} // namespace serivexa

template <>
struct std::hash<serivexa::Value> {
    [[nodiscard]] std::size_t operator()(const serivexa::Value& v) const noexcept {
        return static_cast<std::size_t>(v.hash());
    }
};
