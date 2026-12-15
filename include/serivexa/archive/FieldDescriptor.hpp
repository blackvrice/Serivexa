#pragma once
// 구조체 필드 목록 (Archive 모듈) — serialize() 를 값 없이 한 번 순회해 이름 · 타입 종류 · 옵션을 모은다.
// Genesyra FieldListVisitor 와 같은 역할 (Inspector · 스키마 검사 · 문서화). 명시적 타입 등록 (TypeRegistry) 은
// Reflection 모듈 [계획] v0.2.
//
//   for (const auto& f : serivexa::describeFields<Player>()) { std::println("{} {}", f.name, int(f.kind)); }

#include <string_view>
#include <vector>

#include <serivexa/archive/Archive.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

struct FieldDescriptor {
    std::string_view name; // serialize() 가 넘긴 이름 (보통 문자열 리터럴 — 정적 수명)
    TypeKind kind = TypeKind::Unsupported;
    bool optional = false;
    bool required = false;
    bool deprecated = false;
    bool hasDefault = false;
    std::vector<std::string_view> aliases;
    FieldId id{};
};

class FieldListArchive {
public:
    static constexpr bool kIsInput = false;
    static constexpr bool kIsOutput = true;

    template <class F>
    FieldListArchive& field(std::string_view name, const F&, const FieldOptions& options = {}) {
        FieldDescriptor desc;
        desc.name = name;
        desc.kind = SerializationTraits<F>::kind;
        desc.optional = options.optional;
        desc.required = options.required;
        desc.deprecated = options.deprecated;
        desc.hasDefault = false;
        desc.aliases.assign(options.aliases.begin(), options.aliases.end());
        desc.id = options.id;
        m_fields.push_back(std::move(desc));
        return *this;
    }
    template <class F, class D>
    FieldListArchive& fieldOr(std::string_view name, const F&, const D&, const FieldOptions& options = {}) {
        FieldDescriptor desc;
        desc.name = name;
        desc.kind = SerializationTraits<F>::kind;
        desc.optional = true;
        desc.required = false;
        desc.deprecated = options.deprecated;
        desc.hasDefault = true;
        desc.aliases.assign(options.aliases.begin(), options.aliases.end());
        desc.id = options.id;
        m_fields.push_back(std::move(desc));
        return *this;
    }
    [[nodiscard]] std::vector<FieldDescriptor> take() noexcept { return std::move(m_fields); }

private:
    std::vector<FieldDescriptor> m_fields;
};

// 기본 생성한 T 의 serialize() 로 필드 목록을 만든다 (필드 이름이 정적 수명이어야 뷰가 유효하다)
template <class T>
[[nodiscard]] std::vector<FieldDescriptor> describeFields() {
    static_assert(detail::HasMemberSerialize<T> || detail::HasFreeSerialize<T>,
                  "describeFields<T>: T has no serialize()");
    T probe{};
    FieldListArchive archive;
    detail::invokeSerialize(archive, probe);
    return archive.take();
}

} // namespace serivexa
