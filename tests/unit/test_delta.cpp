// Serivexa v1.0.0 단위 테스트: 공통 Value Delta / Patch / IncrementalSnapshot
#include <doctest/doctest.h>

#include <serivexa/datamodel/Delta.hpp>

using namespace serivexa;

TEST_CASE("Delta: diffValue, applyDelta roundtrip, error preservation, and IncrementalSnapshot") {
    Object aObj;
    aObj.set("name", "Hero");
    aObj.set("hp", i64{100});
    aObj.set("legacy", true);
    Object nestedA;
    nestedA.set("x", i64{1});
    nestedA.set("y", i64{2});
    aObj.set("pos", Value(std::move(nestedA)));
    aObj.set("blob", Bytes{u8{1}, u8{2}, u8{3}});
    const Value a(std::move(aObj));

    Object bObj;
    bObj.set("name", "Hero");
    bObj.set("hp", i64{85});
    bObj.set("mp", i64{40});
    Object nestedB;
    nestedB.set("x", i64{1});
    nestedB.set("y", i64{9});
    bObj.set("pos", Value(std::move(nestedB)));
    bObj.set("blob", Bytes{u8{1}, u8{2}, u8{3}, u8{4}});
    const Value b(std::move(bObj));

    // 1. apply(A, diff(A, B)) == B
    const ValueDelta delta = diffValue(a, b);
    CHECK_FALSE(delta.ops.empty());
    auto applied = applyDelta(a, delta);
    REQUIRE(applied.has_value());
    CHECK(*applied == b);

    // 2. 기준 해시 불일치 시 오류 반환 및 원본 유지
    Value mutated = a;
    mutated.getObject()->set("hp", i64{999});
    auto badHash = applyDelta(mutated, delta);
    REQUIRE_FALSE(badHash.has_value());
    CHECK(badHash.error().code == SerializationErrorCode::ValidationFailed);
    CHECK(mutated.getObject()->find("hp")->asInt() == 999);

    // 3. 연산 예산 초과 거부
    DeltaOptions tightOpt;
    tightOpt.maxOps = 1;
    auto overBudget = applyDelta(a, delta, tightOpt);
    REQUIRE_FALSE(overBudget.has_value());
    CHECK(overBudget.error().code == SerializationErrorCode::LimitExceeded);

    // 4. IncrementalSnapshot: 작은 변경 -> Incremental, 큰 변경 -> Full 자동 선택
    const auto incSnap = createIncrementalSnapshot(a, b, 1, 2, true);
    auto restored1 = restoreIncrementalSnapshot(a, incSnap);
    REQUIRE(restored1.has_value());
    CHECK(*restored1 == b);

    const Value tinyTarget(i64{7});
    const auto fullSnap = createIncrementalSnapshot(a, tinyTarget, 1, 2, true);
    CHECK(fullSnap.mode == SnapshotMode::Full);
    auto restored2 = restoreIncrementalSnapshot(a, fullSnap);
    REQUIRE(restored2.has_value());
    CHECK(*restored2 == tinyTarget);
}
