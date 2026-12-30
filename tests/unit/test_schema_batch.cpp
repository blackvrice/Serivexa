// Serivexa v1.0.0 단위 테스트: SchemaRegistry, 양방향 호환성 분석, JobSystem 배치 코덱
#include <doctest/doctest.h>

#include <axiontela/task/JobSystem.hpp>
#include <serivexa/archive/BatchCodec.hpp>
#include <serivexa/archive/SchemaRegistry.hpp>

#include <string>
#include <vector>

using namespace serivexa;

namespace {

struct ItemV1 {
    std::string id;
    i32 count = 0;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id, FieldOptions{.required = true});
        ar.field("count", count, FieldOptions{.required = true});
    }
};

struct ItemV2Compatible {
    std::string id;
    i32 count = 0;
    std::string note = "default";

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id, FieldOptions{.required = true});
        ar.field("count", count, FieldOptions{.required = true});
        ar.field("note", note);
    }
};

struct ItemV2Breaking {
    std::string id;
    std::string count; // 타입 변경 (Integer -> String)
    i32 newRequired = 0;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id, FieldOptions{.required = true});
        ar.field("count", count, FieldOptions{.required = true});
        ar.field("newRequired", newRequired, FieldOptions{.required = true});
    }
};

} // namespace

TEST_CASE("SchemaRegistry: registration, conflict detection, and bidirectional compatibility") {
    SchemaRegistry reg;
    REQUIRE(reg.registerDescribedType<ItemV1>("ItemV1", 1).has_value());
    CHECK(reg.find("ItemV1") != nullptr);
    // 중복 타입 등록 거부
    CHECK_FALSE(reg.registerDescribedType<ItemV1>("ItemV1", 1).has_value());

    // 별칭 충돌 검출
    TypeDescriptor badAlias{"Bad", 1, {
        FieldDescriptor{"a", TypeKind::Integer, false, false, false, false, {"b"}},
        FieldDescriptor{"b", TypeKind::Integer, false, false, false, false, {}},
    }};
    CHECK_FALSE(reg.registerType(badAlias).has_value());

    // 호환 진화 (기본값 있는 새 필드 추가)
    const TypeDescriptor v1{"Item", 1, describeFields<ItemV1>()};
    const TypeDescriptor v2Ok{"Item", 2, describeFields<ItemV2Compatible>()};
    const auto okReport = analyzeCompatibility(v1, v2Ok);
    CHECK(okReport.backwardCompatible);
    CHECK(okReport.forwardCompatible);
    CHECK(okReport.issues.empty());

    // 비호환 진화 (필수 새 필드 추가 + 타입 변경)
    const TypeDescriptor v2Bad{"Item", 2, describeFields<ItemV2Breaking>()};
    const auto badReport = analyzeCompatibility(v1, v2Bad);
    CHECK_FALSE(badReport.backwardCompatible);
    CHECK_FALSE(badReport.forwardCompatible);
    CHECK(badReport.issues.size() >= 3u);
}

TEST_CASE("BatchCodec: deterministic equivalence across 0, 1, and 4 workers + earliest error + cancel") {
    std::vector<i32> inputs(64);
    for (usize i = 0; i < inputs.size(); ++i) inputs[i] = static_cast<i32>(i + 1);

    auto work = [](i32 x) -> SerializationResult<i32> { return x * 3 + 1; };

    const auto seq = runBatchSequential<i32>(inputs, work);
    REQUIRE(seq.ok());

    axiontela::JobSystem jobs0(0);
    axiontela::JobSystem jobs1(1);
    axiontela::JobSystem jobs4(4);

    const auto p0 = runBatchParallel<axiontela::JobSystem, i32>(&jobs0, inputs, work);
    const auto p1 = runBatchParallel<axiontela::JobSystem, i32>(&jobs1, inputs, work);
    const auto p4 = runBatchParallel<axiontela::JobSystem, i32>(&jobs4, inputs, work);

    REQUIRE(p0.ok());
    REQUIRE(p1.ok());
    REQUIRE(p4.ok());
    CHECK(p0.items == seq.items);
    CHECK(p1.items == seq.items);
    CHECK(p4.items == seq.items);

    // 오류 발생 시 가장 작은 인덱스(17) 결정론 반환
    auto failAt17And40 = [](i32 x) -> SerializationResult<i32> {
        if (x == 18 || x == 41) {
            return makeError(SerializationErrorCode::ValidationFailed, "bad item");
        }
        return x;
    };
    const auto errSeq = runBatchSequential<i32>(inputs, failAt17And40);
    const auto errPar = runBatchParallel<axiontela::JobSystem, i32>(&jobs4, inputs, failAt17And40);
    REQUIRE_FALSE(errSeq.ok());
    REQUIRE_FALSE(errPar.ok());
    CHECK(*errSeq.firstErrorIndex == 17u);
    CHECK(*errPar.firstErrorIndex == 17u);

    // 사전 취소
    std::atomic<bool> stopFlag{true};
    BatchOptions opt;
    opt.cancel = CancelToken::fromFlag(stopFlag);
    const auto cancelled = runBatchParallel<axiontela::JobSystem, i32>(&jobs4, inputs, work, opt);
    REQUIRE_FALSE(cancelled.ok());
    CHECK(cancelled.firstError->code == SerializationErrorCode::Cancelled);
}
