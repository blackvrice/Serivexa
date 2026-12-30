#pragma once
// 공통 Value 모델 기반 Delta(차이 계산/적용) 및 증분 스냅샷 (DataModel 모듈, v0.6 / v1.0.0).
//
// - 객체·배열·바이너리·스칼라 차이를 ValueDelta로 계산하고 applyDelta(A, diffValue(A, B)) == B를 보장한다.
// - 기준 해시 불일치, 손상된 패치, 예산 초과 시 원본을 변경하지 않고 오류를 반환한다.
// - IncrementalSnapshot은 패치가 전체 스냅샷보다 크면 Full 스냅샷을 선택할 수 있다.

#include <string>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

enum class DeltaOpKind : u8 {
    Replace = 0, // 전체 값 교체 (스칼라·배열·바이너리·타입 변경)
    ObjectSet,   // 객체 키 추가 또는 갱신
    ObjectRemove // 객체 키 삭제
};

struct DeltaEntry {
    DeltaOpKind op = DeltaOpKind::Replace;
    std::string path; // '/'로 구분된 키 경로 (루트는 "")
    Value value;      // Replace / ObjectSet에서 사용
};

struct ValueDelta {
    u64 baseHash = 0;
    u64 targetHash = 0;
    std::vector<DeltaEntry> ops;
};

struct DeltaOptions {
    bool verifyBaseHash = true;
    usize maxOps = 100'000;
    usize maxDepth = 64;
};

enum class SnapshotMode : u8 {
    Full = 0,
    Incremental = 1,
};

struct IncrementalSnapshot {
    SnapshotMode mode = SnapshotMode::Full;
    u32 baseVersion = 0;
    u32 targetVersion = 0;
    Value fullValue;
    ValueDelta delta;
};

namespace detail {

inline void diffRecursive(const Value& base, const Value& target, const std::string& prefix,
                          std::vector<DeltaEntry>& ops, usize depth, usize maxDepth) {
    if (base == target) {
        return;
    }
    if (depth >= maxDepth || !base.isObject() || !target.isObject()) {
        ops.push_back({DeltaOpKind::Replace, prefix, target});
        return;
    }

    const auto& bo = *base.getObject();
    const auto& to = *target.getObject();

    // 삭제된 키
    for (const auto& [k, _] : bo) {
        if (!to.contains(k)) {
            ops.push_back({DeltaOpKind::ObjectRemove, prefix.empty() ? k : (prefix + "/" + k), Value{}});
        }
    }
    // 추가 또는 수정된 키
    for (const auto& [k, tv] : to) {
        const std::string childPath = prefix.empty() ? k : (prefix + "/" + k);
        const Value* bv = bo.find(k);
        if (bv == nullptr) {
            ops.push_back({DeltaOpKind::ObjectSet, childPath, tv});
        } else if (*bv != tv) {
            if (bv->isObject() && tv.isObject() && depth + 1 < maxDepth) {
                diffRecursive(*bv, tv, childPath, ops, depth + 1, maxDepth);
            } else {
                ops.push_back({DeltaOpKind::ObjectSet, childPath, tv});
            }
        }
    }
}

[[nodiscard]] inline std::vector<std::string_view> splitDeltaPath(std::string_view path) {
    std::vector<std::string_view> segs;
    if (path.empty()) return segs;
    usize pos = 0;
    while (pos <= path.size()) {
        const usize slash = path.find('/', pos);
        if (slash == std::string_view::npos) {
            segs.push_back(path.substr(pos));
            break;
        }
        segs.push_back(path.substr(pos, slash - pos));
        pos = slash + 1;
    }
    return segs;
}

[[nodiscard]] inline usize estimateValueWeight(const Value& v) {
    if (v.isString()) return v.getString()->size() + 8u;
    if (v.isBinary()) return v.getBinary()->size() + 8u;
    if (v.isArray()) {
        usize sum = 8u;
        for (const auto& elem : *v.getArray()) sum += estimateValueWeight(elem);
        return sum;
    }
    if (v.isObject()) {
        usize sum = 8u;
        for (const auto& [k, val] : *v.getObject()) sum += k.size() + estimateValueWeight(val);
        return sum;
    }
    return 8u;
}

} // namespace detail

/// base -> target 차이를 계산한다.
[[nodiscard]] inline ValueDelta diffValue(const Value& base, const Value& target, usize maxDepth = 64) {
    ValueDelta delta;
    delta.baseHash = base.hash();
    delta.targetHash = target.hash();
    detail::diffRecursive(base, target, "", delta.ops, 0, maxDepth);
    return delta;
}

/// base에 delta를 적용한 새 Value를 반환한다. 실패 시 base는 전혀 변경되지 않는다.
[[nodiscard]] inline SerializationResult<Value> applyDelta(
    const Value& base, const ValueDelta& delta, const DeltaOptions& options = {}) {
    if (options.verifyBaseHash && base.hash() != delta.baseHash) {
        return makeError(SerializationErrorCode::ValidationFailed, "applyDelta: base hash mismatch");
    }
    if (delta.ops.size() > options.maxOps) {
        return makeError(SerializationErrorCode::LimitExceeded, "applyDelta: operation count exceeds maxOps");
    }

    Value result = base;
    for (const auto& entry : delta.ops) {
        if (entry.op == DeltaOpKind::Replace && entry.path.empty()) {
            result = entry.value;
            continue;
        }
        const auto segs = detail::splitDeltaPath(entry.path);
        if (segs.empty() || segs.size() > options.maxDepth) {
            return makeError(SerializationErrorCode::InvalidArgument, "applyDelta: invalid or too deep path: " + entry.path);
        }

        Value* cur = &result;
        for (usize i = 0; i + 1 < segs.size(); ++i) {
            auto* obj = cur->getObject();
            if (obj == nullptr) {
                return makeError(SerializationErrorCode::TypeMismatch, "applyDelta: non-object parent: " + entry.path);
            }
            cur = obj->find(segs[i]);
            if (cur == nullptr) {
                return makeError(SerializationErrorCode::MissingField, "applyDelta: missing parent key: " + entry.path);
            }
        }

        auto* parentObj = cur->getObject();
        if (parentObj == nullptr) {
            return makeError(SerializationErrorCode::TypeMismatch, "applyDelta: target parent is not object: " + entry.path);
        }
        const std::string_view leaf = segs.back();

        if (entry.op == DeltaOpKind::ObjectRemove) {
            if (!parentObj->erase(leaf)) {
                return makeError(SerializationErrorCode::MissingField, "applyDelta: key to remove not found: " + entry.path);
            }
        } else {
            parentObj->set(std::string(leaf), entry.value);
        }
    }

    if (options.verifyBaseHash && result.hash() != delta.targetHash) {
        return makeError(SerializationErrorCode::ValidationFailed, "applyDelta: resulting target hash mismatch");
    }
    return result;
}

/// 증분 스냅샷을 생성한다. preferFullIfLarger=true이고 패치가 전체보다 크면 Full 스냅샷을 선택한다.
[[nodiscard]] inline IncrementalSnapshot createIncrementalSnapshot(
    const Value& base, const Value& target, u32 baseVersion, u32 targetVersion, bool preferFullIfLarger = true) {
    IncrementalSnapshot snap;
    snap.baseVersion = baseVersion;
    snap.targetVersion = targetVersion;

    ValueDelta d = diffValue(base, target);
    usize deltaWeight = 16u;
    for (const auto& op : d.ops) {
        deltaWeight += op.path.size() + detail::estimateValueWeight(op.value) + 8u;
    }
    const usize fullWeight = detail::estimateValueWeight(target);

    if (preferFullIfLarger && deltaWeight >= fullWeight) {
        snap.mode = SnapshotMode::Full;
        snap.fullValue = target;
    } else {
        snap.mode = SnapshotMode::Incremental;
        snap.delta = std::move(d);
    }
    return snap;
}

/// 증분 스냅샷으로부터 대상 Value를 복원한다.
[[nodiscard]] inline SerializationResult<Value> restoreIncrementalSnapshot(
    const Value& base, const IncrementalSnapshot& snap, const DeltaOptions& options = {}) {
    if (snap.mode == SnapshotMode::Full) {
        return snap.fullValue;
    }
    return applyDelta(base, snap.delta, options);
}

} // namespace serivexa
