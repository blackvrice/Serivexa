#pragma once
// 스키마 마이그레이션 (Archive 모듈) — DataVersion 기반 Value 변환 체인.
//
// SDK 버전과 데이터 버전(DataVersion)을 분리해 관리한다.
// v1 → v2, v1 → v2 → v3 연속 마이그레이션, 중간 단계 누락 검출, 미래 버전 거부, 변환 후 스키마 검증을 지원한다.
//
//   serivexa::MigrationRegistry reg;
//   reg.addStep("Player", {1}, {2}, [](serivexa::Value& v) -> serivexa::Status {
//       if (auto s = serivexa::migration::renameField(v, "name", "displayName"); !s) return s;
//       return serivexa::migration::addFieldWithDefault(v, "experience", 0);
//   });
//   auto status = reg.migrate("Player", doc, {1}, {2});
//
// 스레드 안전: 등록(addStep/setValidator)은 초기화 시 단일 스레드, 등록 완료 후 migrate() 동시 호출은 안전.

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

// 타입별 데이터 버전 메타데이터
struct TypeVersion {
    TypeId typeId{};
    DataVersion version{};
    friend constexpr auto operator<=>(TypeVersion, TypeVersion) noexcept = default;
};

using MigrationFn = std::function<Status(Value&)>;
using PostMigrationValidator = std::function<Status(const Value&)>;

struct MigrationStep {
    DataVersion fromVersion{};
    DataVersion toVersion{};
    MigrationFn fn;
    std::string description;
};

struct MigrationResult {
    DataVersion fromVersion{};
    DataVersion toVersion{};
    usize stepsApplied = 0;
};

// --- 공통 변환 헬퍼 ---------------------------------------------------------------

namespace migration {

// 객체 필드 이름 변경 (oldName → newName). oldName 이 없으면 MissingField, newName 이 이미 있으면 DuplicateKey.
[[nodiscard]] inline Status renameField(Value& doc, std::string_view oldName, std::string newName) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "renameField requires an object value");
    }
    Value* existing = obj->find(oldName);
    if (existing == nullptr) {
        SerializationError e;
        e.code = SerializationErrorCode::MissingField;
        e.message = std::format("field \"{}\" not found for rename", oldName);
        e.fieldPath = std::string("/") + std::string(oldName);
        return std::unexpected(std::move(e));
    }
    if (oldName == newName) {
        return {};
    }
    if (obj->contains(newName)) {
        SerializationError e;
        e.code = SerializationErrorCode::DuplicateKey;
        e.message = std::format("target field \"{}\" already exists", newName);
        e.fieldPath = std::string("/") + newName;
        return std::unexpected(std::move(e));
    }
    Value moved = std::move(*existing);
    obj->erase(oldName);
    obj->set(std::move(newName), std::move(moved));
    return {};
}

// 객체 필드 삭제. requireExists=true 이고 필드가 없으면 MissingField.
[[nodiscard]] inline Status removeField(Value& doc, std::string_view name, bool requireExists = false) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "removeField requires an object value");
    }
    if (!obj->erase(name) && requireExists) {
        SerializationError e;
        e.code = SerializationErrorCode::MissingField;
        e.message = std::format("field \"{}\" not found for removal", name);
        e.fieldPath = std::string("/") + std::string(name);
        return std::unexpected(std::move(e));
    }
    return {};
}

// 객체에 필드가 없을 때 기본값을 삽입한다 (이미 있으면 유지).
[[nodiscard]] inline Status addFieldWithDefault(Value& doc, std::string name, Value defaultValue) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "addFieldWithDefault requires an object value");
    }
    if (!obj->contains(name)) {
        obj->set(std::move(name), std::move(defaultValue));
    }
    return {};
}

// 객체의 특정 필드 값을 사용자 변환 함수로 타입 변환/가공한다.
template <class Fn>
[[nodiscard]] Status convertField(Value& doc, std::string_view name, Fn&& converter) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "convertField requires an object value");
    }
    Value* field = obj->find(name);
    if (field == nullptr) {
        SerializationError e;
        e.code = SerializationErrorCode::MissingField;
        e.message = std::format("field \"{}\" not found for conversion", name);
        e.fieldPath = std::string("/") + std::string(name);
        return std::unexpected(std::move(e));
    }
    Status s = converter(*field);
    if (!s) {
        SerializationError e = std::move(s.error());
        std::string prefix = std::string("/") + std::string(name);
        e.fieldPath = prefix + e.fieldPath;
        return std::unexpected(std::move(e));
    }
    return {};
}

// 중첩 객체 필드에 마이그레이션 함수를 적용한다 (optional=true 면 필드가 없어도 성공).
template <class Fn>
[[nodiscard]] Status migrateNestedObject(Value& doc, std::string_view fieldName, Fn&& fn, bool optional = false) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "migrateNestedObject requires an object value");
    }
    Value* child = obj->find(fieldName);
    if (child == nullptr) {
        if (optional) {
            return {};
        }
        SerializationError e;
        e.code = SerializationErrorCode::MissingField;
        e.message = std::format("nested object field \"{}\" not found", fieldName);
        e.fieldPath = std::string("/") + std::string(fieldName);
        return std::unexpected(std::move(e));
    }
    if (!child->isObject()) {
        SerializationError e;
        e.code = SerializationErrorCode::TypeMismatch;
        e.message = std::format("field \"{}\" is not an object", fieldName);
        e.fieldPath = std::string("/") + std::string(fieldName);
        return std::unexpected(std::move(e));
    }
    Status s = fn(*child);
    if (!s) {
        SerializationError e = std::move(s.error());
        e.fieldPath = std::string("/") + std::string(fieldName) + e.fieldPath;
        return std::unexpected(std::move(e));
    }
    return {};
}

// 배열 필드의 각 원소에 마이그레이션 함수를 적용한다 (optional=true 면 필드가 없어도 성공).
template <class Fn>
[[nodiscard]] Status migrateArrayElements(Value& doc, std::string_view fieldName, Fn&& fn, bool optional = false) {
    Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "migrateArrayElements requires an object value");
    }
    Value* arrVal = obj->find(fieldName);
    if (arrVal == nullptr) {
        if (optional) {
            return {};
        }
        SerializationError e;
        e.code = SerializationErrorCode::MissingField;
        e.message = std::format("array field \"{}\" not found", fieldName);
        e.fieldPath = std::string("/") + std::string(fieldName);
        return std::unexpected(std::move(e));
    }
    Array* arr = arrVal->getArray();
    if (arr == nullptr) {
        SerializationError e;
        e.code = SerializationErrorCode::TypeMismatch;
        e.message = std::format("field \"{}\" is not an array", fieldName);
        e.fieldPath = std::string("/") + std::string(fieldName);
        return std::unexpected(std::move(e));
    }
    for (usize i = 0; i < arr->size(); ++i) {
        Status s = fn((*arr)[i]);
        if (!s) {
            SerializationError e = std::move(s.error());
            e.fieldPath = std::format("/{}/{}{}", fieldName, i, e.fieldPath);
            return std::unexpected(std::move(e));
        }
    }
    return {};
}

// Value 내 버전 필드(예: "version" 또는 "_version")에서 DataVersion 을 감지한다.
[[nodiscard]] inline SerializationResult<DataVersion> detectVersion(const Value& doc,
                                                                    std::string_view versionField = "version",
                                                                    DataVersion defaultVersion = {0}) {
    const Object* obj = doc.getObject();
    if (obj == nullptr) {
        return makeError(SerializationErrorCode::TypeMismatch, "detectVersion requires an object value");
    }
    const Value* v = obj->find(versionField);
    if (v == nullptr) {
        return defaultVersion;
    }
    auto u = v->as<u32>();
    if (!u) {
        SerializationError e = std::move(u.error());
        e.fieldPath = std::string("/") + std::string(versionField);
        return std::unexpected(std::move(e));
    }
    return DataVersion{*u};
}

} // namespace migration

// --- MigrationRegistry ------------------------------------------------------------

class MigrationRegistry {
public:
    // 단계 등록: fromVersion → toVersion (반드시 toVersion > fromVersion).
    [[nodiscard]] Status addStep(TypeId typeId, DataVersion fromVersion, DataVersion toVersion, MigrationFn fn,
                                 std::string description = {}) {
        if (!typeId.valid()) {
            return makeError(SerializationErrorCode::InvalidArgument, "invalid TypeId for migration step");
        }
        if (toVersion <= fromVersion) {
            return makeError(SerializationErrorCode::InvalidArgument,
                             std::format("migration target version {} must be greater than source version {}",
                                         toVersion.value, fromVersion.value));
        }
        if (!fn) {
            return makeError(SerializationErrorCode::InvalidArgument, "migration function must not be empty");
        }
        auto& entry = m_types[typeId.value];
        for (const auto& s : entry.steps) {
            if (s.fromVersion == fromVersion && s.toVersion == toVersion) {
                return makeError(SerializationErrorCode::DuplicateKey,
                                 std::format("duplicate migration step v{} -> v{}", fromVersion.value,
                                             toVersion.value));
            }
        }
        entry.steps.push_back(MigrationStep{fromVersion, toVersion, std::move(fn), std::move(description)});
        return {};
    }

    [[nodiscard]] Status addStep(std::string_view typeName, DataVersion fromVersion, DataVersion toVersion,
                                 MigrationFn fn, std::string description = {}) {
        return addStep(TypeId::fromName(typeName), fromVersion, toVersion, std::move(fn), std::move(description));
    }

    // 특정 타입·버전에 대해 마이그레이션 성공 후 호출할 스키마/유효성 검증기를 등록한다.
    void setValidator(TypeId typeId, DataVersion version, PostMigrationValidator validator) {
        m_types[typeId.value].validators[version.value] = std::move(validator);
    }

    void setValidator(std::string_view typeName, DataVersion version, PostMigrationValidator validator) {
        setValidator(TypeId::fromName(typeName), version, std::move(validator));
    }

    // fromVersion 에서 targetVersion 으로의 변환 체인이 존재하는지 확인한다.
    [[nodiscard]] bool canMigrate(TypeId typeId, DataVersion fromVersion, DataVersion targetVersion) const {
        if (fromVersion == targetVersion) {
            return true;
        }
        if (fromVersion > targetVersion) {
            return false;
        }
        std::vector<const MigrationStep*> chain;
        return findChain(typeId, fromVersion, targetVersion, chain);
    }

    [[nodiscard]] bool canMigrate(std::string_view typeName, DataVersion fromVersion, DataVersion targetVersion) const {
        return canMigrate(TypeId::fromName(typeName), fromVersion, targetVersion);
    }

    // doc 을 fromVersion → targetVersion 으로 변환한다.
    // - fromVersion > targetVersion: 지원하지 않는 미래 버전 → VersionMismatch
    // - 중간 단계 누락: MigrationFailed
    // - 변환 중 오류: 원본 오류 + context ("migrating vX -> vY") 전파
    // - 등록된 postValidator 가 있으면 최종 변환 후 검증 실행
    [[nodiscard]] SerializationResult<MigrationResult> migrate(TypeId typeId, Value& doc, DataVersion fromVersion,
                                                               DataVersion targetVersion) const {
        if (fromVersion > targetVersion) {
            return makeError(SerializationErrorCode::VersionMismatch,
                             std::format("unsupported future data version {} (target {})", fromVersion.value,
                                         targetVersion.value));
        }

        MigrationResult result{fromVersion, targetVersion, 0};

        if (fromVersion < targetVersion) {
            std::vector<const MigrationStep*> chain;
            if (!findChain(typeId, fromVersion, targetVersion, chain)) {
                return makeError(SerializationErrorCode::MigrationFailed,
                                 std::format("no migration path from v{} to v{}", fromVersion.value,
                                             targetVersion.value));
            }
            for (const MigrationStep* step : chain) {
                Status s = step->fn(doc);
                if (!s) {
                    SerializationError e = std::move(s.error());
                    std::string stepCtx = std::format("migrating v{} -> v{}", step->fromVersion.value,
                                                      step->toVersion.value);
                    if (e.context.empty()) {
                        e.context = std::move(stepCtx);
                    } else {
                        e.context = stepCtx + "; " + e.context;
                    }
                    return std::unexpected(std::move(e));
                }
                ++result.stepsApplied;
            }
        }

        // 마이그레이션 완료 후(또는 동일 버전일 때도) 대상 버전 검증기가 등록돼 있으면 실행
        if (auto it = m_types.find(typeId.value); it != m_types.end()) {
            if (auto vit = it->second.validators.find(targetVersion.value);
                vit != it->second.validators.end() && vit->second) {
                Status vs = vit->second(doc);
                if (!vs) {
                    SerializationError e = std::move(vs.error());
                    if (e.context.empty()) {
                        e.context = std::format("post-migration validation for v{}", targetVersion.value);
                    }
                    return std::unexpected(std::move(e));
                }
            }
        }

        return result;
    }

    [[nodiscard]] SerializationResult<MigrationResult> migrate(std::string_view typeName, Value& doc,
                                                               DataVersion fromVersion,
                                                               DataVersion targetVersion) const {
        return migrate(TypeId::fromName(typeName), doc, fromVersion, targetVersion);
    }

private:
    struct TypeEntry {
        std::vector<MigrationStep> steps;
        std::unordered_map<u32, PostMigrationValidator> validators;
    };

    // 최단 단계 경로 탐색 (결정론적 순서: toVersion 오름차순)
    bool findChain(TypeId typeId, DataVersion from, DataVersion target,
                   std::vector<const MigrationStep*>& outChain) const {
        auto it = m_types.find(typeId.value);
        if (it == m_types.end()) {
            return false;
        }
        const auto& steps = it->second.steps;

        // BFS 로 최단 변환 체인 탐색
        std::map<u32, const MigrationStep*> prevStep;
        std::vector<u32> queue;
        queue.push_back(from.value);
        usize head = 0;

        while (head < queue.size()) {
            const u32 cur = queue[head++];
            if (cur == target.value) {
                break;
            }
            // 결정론적 탐색을 위해 현재 버전에서 나가는 step 들을 toVersion 순으로 정렬
            std::vector<const MigrationStep*> outgoing;
            for (const auto& s : steps) {
                if (s.fromVersion.value == cur && s.toVersion.value <= target.value) {
                    outgoing.push_back(&s);
                }
            }
            std::sort(outgoing.begin(), outgoing.end(),
                      [](const MigrationStep* a, const MigrationStep* b) { return a->toVersion < b->toVersion; });
            for (const MigrationStep* s : outgoing) {
                const u32 next = s->toVersion.value;
                if (next != from.value && !prevStep.contains(next)) {
                    prevStep[next] = s;
                    queue.push_back(next);
                }
            }
        }

        if (!prevStep.contains(target.value)) {
            return false;
        }

        outChain.clear();
        u32 cur = target.value;
        while (cur != from.value) {
            const MigrationStep* s = prevStep[cur];
            outChain.push_back(s);
            cur = s->fromVersion.value;
        }
        std::reverse(outChain.begin(), outChain.end());
        return true;
    }

    std::unordered_map<u64, TypeEntry> m_types;
};

} // namespace serivexa
