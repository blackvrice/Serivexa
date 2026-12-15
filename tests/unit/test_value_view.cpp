#include <doctest/doctest.h>

#include <string>
#include <unordered_set>

#include <serivexa/datamodel/Value.hpp>
#include <serivexa/datamodel/ValueView.hpp>

using namespace serivexa;

TEST_CASE("DataModel v0.2: Object hash index (>= 16 keys) preserves order and correctness") {
    Object obj;
    for (int i = 0; i < 64; ++i) {
        obj.set("key_" + std::to_string(i), i * 10);
    }
    CHECK(obj.size() == 64);
    // 삽입 순서 보존
    CHECK(obj.at(0).first == "key_0");
    CHECK(obj.at(63).first == "key_63");

    // 조회 · 수정 · 중복 삽입
    for (int i = 0; i < 64; ++i) {
        const Value* v = obj.find("key_" + std::to_string(i));
        REQUIRE(v != nullptr);
        CHECK(*v->asInt() == i * 10);
    }
    CHECK(obj.find("missing_key") == nullptr);

    auto dup = obj.insert("key_10", 999);
    REQUIRE_FALSE(dup.has_value());
    CHECK(dup.error().code == SerializationErrorCode::DuplicateKey);

    // 삭제 후에도 나머지 키 색인 정상 동작
    CHECK(obj.erase("key_0"));
    CHECK(obj.erase("key_31"));
    CHECK_FALSE(obj.erase("key_31"));
    CHECK(obj.size() == 62);
    CHECK(obj.find("key_0") == nullptr);
    CHECK(obj.find("key_31") == nullptr);
    REQUIRE(obj.find("key_32") != nullptr);
    CHECK(*obj.find("key_32")->asInt() == 320);

    // 정렬 후에도 색인 정상 동작
    obj.sortKeys(false);
    REQUIRE(obj.find("key_63") != nullptr);
    CHECK(*obj.find("key_63")->asInt() == 630);
}

TEST_CASE("DataModel v0.2: Value visitor, in-place modification, and deterministic hash") {
    Value doc = Value::object();
    REQUIRE(doc.set("a", 42).has_value());
    REQUIRE(doc.set("b", "hello").has_value());
    CHECK(doc.atKey("a").has_value());
    CHECK_FALSE(doc.atKey("nope").has_value());

    // Visitor
    std::string visitedType;
    doc["a"].visit([&](const auto& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, i64>) {
            visitedType = "i64";
        }
    });
    CHECK(visitedType == "i64");

    // Hash: Int/UInt 수학적 동치, Object 키 순서 무관, -0.0 == +0.0
    Value vSigned(i64{100});
    Value vUnsigned(u64{100});
    CHECK(vSigned == vUnsigned);
    CHECK(vSigned.hash() == vUnsigned.hash());

    Value vPosZero(0.0);
    Value vNegZero(-0.0);
    CHECK(vPosZero.hash() == vNegZero.hash());

    Value o1 = Object{{"x", 1}, {"y", 2}};
    Value o2 = Object{{"y", u64{2}}, {"x", i64{1}}};
    CHECK(o1 == o2);
    CHECK(o1.hash() == o2.hash());

    std::unordered_set<Value> set;
    set.insert(o1);
    CHECK(set.contains(o2));
}

TEST_CASE("DataModel v0.2: ConstValueView and MutableValueView") {
    Value doc = Object{
        {"player", Object{{"name", "Hero"}, {"hp", 100}}},
        {"scores", Array{10, 20, 30}},
    };

    ConstValueView view(doc);
    CHECK(view.valid());
    CHECK(*view["player"]["name"].asString() == "Hero");
    CHECK(*view["scores"][1].asInt() == 20);
    CHECK(view["missing"]["deep"].isNull());
    CHECK_FALSE(view["missing"].valid());

    // 소유권 복사 구분
    Value owned = view["player"].toOwned();
    CHECK(owned == doc["player"]);

    // MutableValueView 제자리 수정
    MutableValueView mview(doc);
    auto playerView = mview.find("player");
    REQUIRE(playerView.valid());
    REQUIRE(playerView.set("hp", 250).has_value());
    CHECK(*doc["player"]["hp"].asInt() == 250);

    auto scoresView = mview.find("scores");
    REQUIRE(scoresView.pushBack(40).has_value());
    CHECK(doc["scores"].size() == 4);
}
