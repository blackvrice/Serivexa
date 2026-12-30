#pragma once
// 스키마 레지스트리 및 양방향 스키마 호환성 분석기 (Archive 모듈, v0.4 / v1.0.0).
//
// - describeFields<T>()가 수집한 FieldDescriptor를 TypeDescriptor로 등록·조회한다.
// - 중복 타입명, 중복 필드명, 별칭 충돌을 등록 시점에 검출한다.
// - analyzeCompatibility(oldSchema, newSchema)는 구 리더(Forward)와 신 리더(Backward) 방향별로
//   호환 여부와 비호환 원인 경로를 반환한다.

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <serivexa/archive/FieldDescriptor.hpp>
#include <serivexa/base/Error.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

struct TypeDescriptor {
    std::string name;
    u32 schemaVersion = 1;
    std::vector<FieldDescriptor> fields;
};

enum class CompatibilityDirection : u8 {
    BackwardReadOldWithNew = 0, // 신 스키마 리더가 구 데이터를 읽을 때
    ForwardReadNewWithOld = 1,  // 구 스키마 리더가 신 데이터를 읽을 때
};

struct CompatibilityIssue {
    CompatibilityDirection direction = CompatibilityDirection::BackwardReadOldWithNew;
    std::string fieldPath;
    std::string reason;
};

struct CompatibilityReport {
    bool backwardCompatible = true;
    bool forwardCompatible = true;
    std::vector<CompatibilityIssue> issues;
};

/// 스키마 내부의 중복 필드명 및 별칭 충돌을 검증한다.
[[nodiscard]] inline Status validateTypeDescriptor(const TypeDescriptor& desc) {
    if (desc.name.empty()) {
        return makeError(SerializationErrorCode::InvalidArgument, "TypeDescriptor: empty type name");
    }
    std::unordered_set<std::string_view> seenNames;
    for (const auto& f : desc.fields) {
        if (f.name.empty()) {
            return makeError(SerializationErrorCode::ValidationFailed, "TypeDescriptor: empty field name: " + desc.name);
        }
        if (!seenNames.insert(f.name).second) {
            return makeError(SerializationErrorCode::ValidationFailed,
                             "TypeDescriptor: duplicate field or alias name: " + desc.name + "." + std::string(f.name));
        }
        for (const auto alias : f.aliases) {
            if (alias.empty()) {
                return makeError(SerializationErrorCode::ValidationFailed,
                                 "TypeDescriptor: empty alias: " + desc.name + "." + std::string(f.name));
            }
            if (!seenNames.insert(alias).second) {
                return makeError(SerializationErrorCode::ValidationFailed,
                                 "TypeDescriptor: alias collides with existing field or alias: " + desc.name + "." + std::string(alias));
            }
        }
    }
    return {};
}

class SchemaRegistry {
public:
    [[nodiscard]] Status registerType(TypeDescriptor desc) {
        if (auto st = validateTypeDescriptor(desc); !st) {
            return st;
        }
        if (m_index.contains(desc.name)) {
            return makeError(SerializationErrorCode::ValidationFailed,
                             "SchemaRegistry: duplicate type name: " + desc.name);
        }
        m_index.emplace(desc.name, m_types.size());
        m_types.push_back(std::move(desc));
        return {};
    }

    template <class T>
    [[nodiscard]] Status registerDescribedType(std::string name, u32 schemaVersion = 1) {
        return registerType(TypeDescriptor{std::move(name), schemaVersion, describeFields<T>()});
    }

    [[nodiscard]] const TypeDescriptor* find(std::string_view name) const {
        auto it = m_index.find(std::string(name));
        return it == m_index.end() ? nullptr : &m_types[it->second];
    }

    [[nodiscard]] std::vector<std::string_view> listTypeNames() const {
        std::vector<std::string_view> out;
        out.reserve(m_types.size());
        for (const auto& t : m_types) {
            out.emplace_back(t.name);
        }
        return out;
    }

    [[nodiscard]] usize size() const noexcept { return m_types.size(); }

private:
    std::vector<TypeDescriptor> m_types;
    std::unordered_map<std::string, usize> m_index;
};

/// 구 스키마와 신 스키마 사이의 Backward/Forward 호환성을 분석한다.
[[nodiscard]] inline CompatibilityReport analyzeCompatibility(
    const TypeDescriptor& oldSchema, const TypeDescriptor& newSchema) {
    CompatibilityReport report;

    std::unordered_map<std::string_view, const FieldDescriptor*> oldByName;
    for (const auto& f : oldSchema.fields) {
        oldByName.emplace(f.name, &f);
    }

    std::unordered_map<std::string_view, const FieldDescriptor*> newByName;
    for (const auto& f : newSchema.fields) {
        newByName.emplace(f.name, &f);
        for (const auto alias : f.aliases) {
            newByName.emplace(alias, &f);
        }
    }

    // 1. 신 스키마 필드 점검 (Backward: 신 리더가 구 데이터를 읽을 수 있는가)
    for (const auto& nf : newSchema.fields) {
        const FieldDescriptor* matchedOld = nullptr;
        if (auto it = oldByName.find(nf.name); it != oldByName.end()) {
            matchedOld = it->second;
        } else {
            for (const auto alias : nf.aliases) {
                if (auto it2 = oldByName.find(alias); it2 != oldByName.end()) {
                    matchedOld = it2->second;
                    break;
                }
            }
        }

        const std::string path = newSchema.name + "." + std::string(nf.name);
        if (matchedOld == nullptr) {
            // 구 데이터에 없는 새 필드가 필수이고 기본값/optional이 아니면 Backward 비호환
            if (nf.required && !nf.optional && !nf.hasDefault) {
                report.backwardCompatible = false;
                report.issues.push_back({CompatibilityDirection::BackwardReadOldWithNew, path,
                                         "new required field without default value"});
            }
        } else if (matchedOld->kind != nf.kind) {
            // 타입 변경(축소 포함)은 양방향 비호환
            report.backwardCompatible = false;
            report.forwardCompatible = false;
            report.issues.push_back({CompatibilityDirection::BackwardReadOldWithNew, path,
                                     "field type kind changed"});
            report.issues.push_back({CompatibilityDirection::ForwardReadNewWithOld, path,
                                     "field type kind changed"});
        }
    }

    // 2. 구 스키마 필드 점검 (Forward: 구 리더가 신 데이터를 읽을 수 있는가)
    for (const auto& of : oldSchema.fields) {
        if (newByName.find(of.name) == newByName.end()) {
            const std::string path = oldSchema.name + "." + std::string(of.name);
            if (of.required && !of.optional && !of.hasDefault) {
                report.forwardCompatible = false;
                report.issues.push_back({CompatibilityDirection::ForwardReadNewWithOld, path,
                                         "required field removed in new schema"});
            }
        }
    }

    return report;
}

} // namespace serivexa
