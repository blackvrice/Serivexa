#pragma once
// 타입 분류 · 사용자 정의 지점 (Archive 모듈). docs/API.md "Archive".
//
// 사용자 타입을 직렬화하는 방법 (위에서부터 먼저 찾는다):
//   1. CustomSerializer<T> 특수화      — static Status write(OutputArchive&, const T&) · read(InputArchive&, T&)
//   2. TypeAdapter<T> 특수화           — using Surrogate = …; toSurrogate(const T&) · fromSurrogate(Surrogate&&)
//   3. 멤버 template <class A> void serialize(A& archive)   — 필드를 archive.field("name", member) 로
//   4. 자유 함수 template <class A> void serialize(A& archive, T& value)  (ADL)
// 쓰기 Archive 는 serialize() 를 const 객체에 부른다 (const_cast) — 쓰기 Archive 는 값을 바꾸지 않는다는 계약
// (Genesyra visitConst 와 같다). 읽기 · 쓰기를 나눠야 하면 Archive::kIsInput 으로 분기한다.
//
// 지원하지 않는 것: 원시 포인터 · 스마트 포인터 (객체 그래프 — [계획] 별도 선택 기능), char (부호가 플랫폼마다 다르다 —
// i8/u8 이나 std::string 을 쓴다), 구조체 메모리 배치 그대로 저장.

#include <array>
#include <cstddef>
#include <deque>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include <axiontela/collections/FixedString.hpp>
#include <axiontela/collections/FlatMap.hpp>
#include <axiontela/collections/FlatSet.hpp>
#include <axiontela/collections/SmallVector.hpp>
#include <axiontela/collections/StaticVector.hpp>

#include <serivexa/base/Error.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

class Value;

// 사용자 정의 지점 — 특수화해서 쓴다
template <class T>
struct CustomSerializer;
template <class T>
struct TypeAdapter;

// Binary (바이트열) 로 직렬화되는 값. std::vector<u8> 은 정수 배열이다 (Legacy 호환 · 모호함 방지) — 바이트열은 이것이나
// std::vector<std::byte> 로 표시한다.
struct ByteBuffer {
    std::vector<u8> bytes;
    friend bool operator==(const ByteBuffer&, const ByteBuffer&) = default;
};

// 객체의 종류: 구조체 (필드 이름이 코드에 고정) · 맵 (키가 데이터)
enum class ObjectKind : u8 { Struct = 0, Map };
// 배열의 종류: 동적 (개수를 싣는다) · 고정 (std::array · tuple — 개수가 타입에 있다)
enum class ArrayKind : u8 { Dynamic = 0, Fixed };

namespace detail {

template <class T>
struct IsStdArray : std::false_type {};
template <class T, usize N>
struct IsStdArray<std::array<T, N>> : std::true_type {};

template <class T>
struct IsVector : std::false_type {};
template <class T, class A>
struct IsVector<std::vector<T, A>> : std::true_type {};

template <class T>
struct IsList : std::false_type {};
template <class T, class A>
struct IsList<std::list<T, A>> : std::true_type {};

template <class T>
struct IsDeque : std::false_type {};
template <class T, class A>
struct IsDeque<std::deque<T, A>> : std::true_type {};

template <class T>
struct IsSmallVector : std::false_type {};
template <class T, usize N>
struct IsSmallVector<axiontela::SmallVector<T, N>> : std::true_type {};

template <class T>
struct IsStaticVector : std::false_type {};
template <class T, usize N>
struct IsStaticVector<axiontela::StaticVector<T, N>> : std::true_type {};

template <class T>
struct IsFixedString : std::false_type {};
template <usize N>
struct IsFixedString<axiontela::FixedString<N>> : std::true_type {};

template <class T>
struct IsOptional : std::false_type {};
template <class T>
struct IsOptional<std::optional<T>> : std::true_type {};

template <class T>
struct IsVariant : std::false_type {};
template <class... T>
struct IsVariant<std::variant<T...>> : std::true_type {};

template <class T>
struct IsPair : std::false_type {};
template <class A, class B>
struct IsPair<std::pair<A, B>> : std::true_type {};

template <class T>
struct IsTuple : std::false_type {};
template <class... T>
struct IsTuple<std::tuple<T...>> : std::true_type {};

template <class T>
struct IsMap : std::false_type {};
template <class K, class V, class C, class A>
struct IsMap<std::map<K, V, C, A>> : std::true_type {};
template <class K, class V, class H, class E, class A>
struct IsMap<std::unordered_map<K, V, H, E, A>> : std::true_type {};
template <class K, class V, class C>
struct IsMap<axiontela::FlatMap<K, V, C>> : std::true_type {};

template <class T>
struct IsFlatMap : std::false_type {};
template <class K, class V, class C>
struct IsFlatMap<axiontela::FlatMap<K, V, C>> : std::true_type {};

template <class T>
struct IsUnorderedMap : std::false_type {};
template <class K, class V, class H, class E, class A>
struct IsUnorderedMap<std::unordered_map<K, V, H, E, A>> : std::true_type {};

template <class T>
struct IsSet : std::false_type {};
template <class K, class C, class A>
struct IsSet<std::set<K, C, A>> : std::true_type {};
template <class K, class H, class E, class A>
struct IsSet<std::unordered_set<K, H, E, A>> : std::true_type {};
template <class K, class C>
struct IsSet<axiontela::FlatSet<K, C>> : std::true_type {};

template <class T>
struct IsUnorderedSet : std::false_type {};
template <class K, class H, class E, class A>
struct IsUnorderedSet<std::unordered_set<K, H, E, A>> : std::true_type {};

template <class T>
struct IsSpan : std::false_type {};
template <class T, usize E>
struct IsSpan<std::span<T, E>> : std::true_type {};

template <class T>
inline constexpr bool kIsCharType = std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
                                    std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> ||
                                    std::is_same_v<T, char32_t>;

template <class T>
inline constexpr bool kIsInteger = std::is_integral_v<T> && !std::is_same_v<T, bool> && !kIsCharType<T>;

// 사용자 정의 지점 감지 (archive 타입과 무관하게 — 아무 archive 나 받는 템플릿이면 된다)
struct ProbeArchive {
    static constexpr bool kIsInput = false;
    static constexpr bool kIsOutput = true;
    template <class F>
    ProbeArchive& field(std::string_view, F&) {
        return *this;
    }
    template <class F, class O>
    ProbeArchive& field(std::string_view, F&, const O&) {
        return *this;
    }
};

template <class T>
concept HasMemberSerialize = requires(T& t, ProbeArchive& a) { t.serialize(a); };

template <class T>
concept HasFreeSerialize = requires(T& t, ProbeArchive& a) { serialize(a, t); };

template <class T>
concept HasCustomSerializer = requires { sizeof(CustomSerializer<T>); };

template <class T>
concept HasTypeAdapter = requires { typename TypeAdapter<T>::Surrogate; };

} // namespace detail

// 타입이 어떤 규칙으로 직렬화되는가 (진단 · 문서용 질의)
enum class TypeKind : u8 {
    Unsupported = 0,
    Custom,
    Adapter,
    Bool,
    Integer,
    Enum,
    Float,
    String,
    StringView,
    Binary,
    Optional,
    Variant,
    Tuple,
    FixedArray,
    DynamicArray,
    Set,
    StringMap,
    PairMap,
    Struct,
    DataValue,
    Null, // std::monostate (variant 의 빈 대안)
};

template <class T>
struct SerializationTraits {
    // 템플릿 람다 — 가지가 U 에 의존해야 버려진 가지 (U::key_type 등) 가 인스턴스화되지 않는다
    static constexpr TypeKind kind = []<class U>() {
        if constexpr (detail::HasCustomSerializer<U>) {
            return TypeKind::Custom;
        } else if constexpr (detail::HasTypeAdapter<U>) {
            return TypeKind::Adapter;
        } else if constexpr (std::is_same_v<U, Value>) {
            return TypeKind::DataValue;
        } else if constexpr (std::is_same_v<U, std::monostate>) {
            return TypeKind::Null;
        } else if constexpr (std::is_same_v<U, bool>) {
            return TypeKind::Bool;
        } else if constexpr (detail::kIsInteger<U>) {
            return TypeKind::Integer;
        } else if constexpr (std::is_enum_v<U>) {
            return TypeKind::Enum;
        } else if constexpr (std::is_same_v<U, f32> || std::is_same_v<U, f64>) {
            return TypeKind::Float;
        } else if constexpr (std::is_same_v<U, std::string> || detail::IsFixedString<U>::value) {
            return TypeKind::String;
        } else if constexpr (std::is_same_v<U, std::string_view>) {
            return TypeKind::StringView;
        } else if constexpr (std::is_same_v<U, ByteBuffer> || std::is_same_v<U, std::vector<std::byte>>) {
            return TypeKind::Binary;
        } else if constexpr (detail::IsOptional<U>::value) {
            return TypeKind::Optional;
        } else if constexpr (detail::IsVariant<U>::value) {
            return TypeKind::Variant;
        } else if constexpr (detail::IsPair<U>::value || detail::IsTuple<U>::value) {
            return TypeKind::Tuple;
        } else if constexpr (detail::IsStdArray<U>::value) {
            return TypeKind::FixedArray;
        } else if constexpr (detail::IsVector<U>::value || detail::IsList<U>::value || detail::IsDeque<U>::value ||
                             detail::IsSmallVector<U>::value || detail::IsStaticVector<U>::value ||
                             detail::IsSpan<U>::value) {
            return TypeKind::DynamicArray;
        } else if constexpr (detail::IsSet<U>::value) {
            return TypeKind::Set;
        } else if constexpr (detail::IsMap<U>::value) {
            if constexpr (std::is_same_v<typename U::key_type, std::string>) {
                return TypeKind::StringMap;
            } else {
                return TypeKind::PairMap;
            }
        } else if constexpr (detail::HasMemberSerialize<U> || detail::HasFreeSerialize<U>) {
            return TypeKind::Struct;
        } else {
            return TypeKind::Unsupported;
        }
    }.template operator()<std::remove_cv_t<T>>();
};

template <class T>
concept Serializable = SerializationTraits<T>::kind != TypeKind::Unsupported;

} // namespace serivexa
