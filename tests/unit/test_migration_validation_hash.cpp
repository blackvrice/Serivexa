#include <doctest/doctest.h>

#include <array>
#include <deque>
#include <list>
#include <string>

#include <axiontela/collections/FlatMap.hpp>
#include <axiontela/collections/FlatSet.hpp>
#include <axiontela/collections/StaticVector.hpp>

#include <serivexa/archive/FieldDescriptor.hpp>
#include <serivexa/archive/HashSink.hpp>
#include <serivexa/archive/Migration.hpp>
#include <serivexa/archive/Validation.hpp>
#include <serivexa/archive/ValueArchive.hpp>

using namespace serivexa;

namespace {

enum class Role : u8 { Guest = 0, User = 1, Admin = 2 };

struct ExtendedContainers {
    std::list<i32> items;
    std::deque<std::string> queue;
    axiontela::StaticVector<i32, 4> fixedCap;
    axiontela::FlatMap<std::string, i32> scores;
    axiontela::FlatSet<i32> tags;

    template <class A>
    void serialize(A& ar) {
        ar.field("items", items);
        ar.field("queue", queue);
        ar.field("fixedCap", fixedCap);
        ar.field("scores", scores);
        ar.field("tags", tags);
    }
};

struct AliasedProfile {
    static constexpr std::array<std::string_view, 1> kNameAliases{"name"};

    std::string displayName;
    i32 level = 1;
    std::string legacyNote;

    template <class A>
    void serialize(A& ar) {
        ar.field("displayName", displayName, FieldOptions{.required = true, .aliases = kNameAliases});
        ar.fieldOr("level", level, 1);
        ar.field("legacyNote", legacyNote, FieldOptions{.optional = true, .deprecated = true});
    }
};

struct StateA {
    i32 a = 1;
    i32 b = 2;
    f64 x = 1.00001;
    template <class A>
    void serialize(A& ar) {
        ar.field("a", a);
        ar.field("b", b);
        ar.field("x", x);
    }
};

struct StateB {
    i32 b = 2;
    i32 a = 1;
    f64 x = 1.00002;
    template <class A>
    void serialize(A& ar) {
        ar.field("b", b);
        ar.field("a", a);
        ar.field("x", x);
    }
};

} // namespace

TEST_CASE("Archive v0.2: list, deque, StaticVector, FlatMap, FlatSet round-trip") {
    ExtendedContainers src;
    src.items = {1, 2, 3};
    src.queue = {"alpha", "beta"};
    REQUIRE(src.fixedCap.tryPushBack(10));
    REQUIRE(src.fixedCap.tryPushBack(20));
    src.scores.tryEmplace(std::string("alice"), 100);
    src.scores.tryEmplace(std::string("bob"), 200);
    src.tags.insert(5);
    src.tags.insert(2);

    auto val = toValue(src);
    REQUIRE(val.has_value());

    auto dst = fromValue<ExtendedContainers>(*val);
    REQUIRE(dst.has_value());
    CHECK(dst->items == src.items);
    CHECK(dst->queue == src.queue);
    CHECK(dst->fixedCap.size() == 2);
    CHECK(dst->fixedCap[0] == 10);
    CHECK(dst->fixedCap[1] == 20);
    CHECK(dst->scores.size() == 2);
    REQUIRE(dst->scores.find("alice") != nullptr);
    CHECK(*dst->scores.find("alice") == 100);
    CHECK(dst->tags == src.tags);

    // StaticVector 용량 초과 오류 검사
    Value overflow = *val;
    overflow.find("fixedCap")->ensureArray() = Array{1, 2, 3, 4, 5};
    auto fail = fromValue<ExtendedContainers>(overflow);
    REQUIRE_FALSE(fail.has_value());
    CHECK(fail.error().code == SerializationErrorCode::OutOfRange);
}

TEST_CASE("Archive v0.2: FieldOptions aliases, required, deprecated, and describeFields") {
    // 별칭("name")으로 "displayName" 읽기
    Value v1 = Object{{"name", "PlayerOne"}, {"level", 7}};
    auto p = fromValue<AliasedProfile>(v1);
    REQUIRE(p.has_value());
    CHECK(p->displayName == "PlayerOne");
    CHECK(p->level == 7);

    // required 필드는 MissingFieldPolicy::KeepDefault 여도 오류
    Value vMissing = Object{{"level", 5}};
    SerializationOptions keepDefault;
    keepDefault.missingFields = MissingFieldPolicy::KeepDefault;
    auto missing = fromValue<AliasedProfile>(vMissing, keepDefault);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == SerializationErrorCode::MissingField);

    // FieldDescriptor 메타데이터
    auto fields = describeFields<AliasedProfile>();
    REQUIRE(fields.size() == 3);
    CHECK(fields[0].required);
    REQUIRE(fields[0].aliases.size() == 1);
    CHECK(fields[0].aliases[0] == "name");
    CHECK(fields[2].deprecated);
}

TEST_CASE("Archive v0.2: Schema Migration v1 -> v2 -> v3, gaps, future version, validation") {
    MigrationRegistry reg;
    REQUIRE(reg.addStep("Player", {1}, {2}, [](Value& doc) -> Status {
                   if (auto s = migration::renameField(doc, "name", "displayName"); !s) {
                       return s;
                   }
                   return migration::addFieldWithDefault(doc, "experience", 0);
               })
                .has_value());

    REQUIRE(reg.addStep("Player", {2}, {3}, [](Value& doc) -> Status {
                   return migration::convertField(doc, "level", [](Value& v) -> Status {
                       auto lv = v.asInt();
                       if (!lv) {
                           return std::unexpected(std::move(lv.error()));
                       }
                       v = *lv * 10;
                       return {};
                   });
               })
                .has_value());

    // v3 후행 검증기
    reg.setValidator("Player", {3}, [](const Value& doc) -> Status {
        ValueValidator schema;
        schema.required("displayName").fieldType("displayName", ValueType::String).stringLength("displayName", 1, 64);
        schema.required("level").numericRange("level", 10.0, 1000.0);
        schema.required("experience").numericRange("experience", 0.0, 1e9);
        return schema.validateStatus(doc);
    });

    // v1 -> v2
    Value d1 = Object{{"name", "Player"}, {"level", 10}};
    auto r12 = reg.migrate("Player", d1, {1}, {2});
    REQUIRE(r12.has_value());
    CHECK(r12->stepsApplied == 1);
    CHECK(*d1["displayName"].asString() == "Player");
    CHECK(*d1["experience"].asInt() == 0);
    CHECK(d1.find("name") == nullptr);

    // v1 -> v2 -> v3
    Value d13 = Object{{"name", "Hero"}, {"level", 5}};
    auto r13 = reg.migrate("Player", d13, {1}, {3});
    REQUIRE(r13.has_value());
    CHECK(r13->stepsApplied == 2);
    CHECK(*d13["level"].asInt() == 50);

    // 미래 버전 거부
    auto fut = reg.migrate("Player", d13, {4}, {3});
    REQUIRE_FALSE(fut.has_value());
    CHECK(fut.error().code == SerializationErrorCode::VersionMismatch);

    // 중간 단계 누락
    MigrationRegistry gapped;
    REQUIRE(gapped.addStep("Item", {1}, {2}, [](Value&) -> Status { return {}; }).has_value());
    REQUIRE(gapped.addStep("Item", {3}, {4}, [](Value&) -> Status { return {}; }).has_value());
    Value item = Object{};
    auto gapRes = gapped.migrate("Item", item, {1}, {4});
    REQUIRE_FALSE(gapRes.has_value());
    CHECK(gapRes.error().code == SerializationErrorCode::MigrationFailed);

    // 변환 후 스키마 검증 실패
    Value bad = Object{{"name", ""}, {"level", 5}};
    auto badRes = reg.migrate("Player", bad, {1}, {3});
    REQUIRE_FALSE(badRes.has_value());
    CHECK(badRes.error().code == SerializationErrorCode::ValidationFailed);
    CHECK(badRes.error().fieldPath == "/displayName");
}

TEST_CASE("Archive v0.2: Field Validation (range, stringLength, arrayLength, enum, nested, ValueValidator)") {
    std::string name = "";
    i32 level = 150;
    Role role = static_cast<Role>(99);
    std::vector<i32> scores = {10, -5, 200};

    auto report = validate([&](ObjectValidator& v) {
        v.field("name", name, validators::stringLength(1, 32));
        v.field("level", level, validators::range(1, 100));
        v.field("role", role, validators::enumIn({Role::Guest, Role::User, Role::Admin}));
        v.field("scores", scores, validators::arrayLength(1, 10));
        v.each("scores", scores, [](ObjectValidator& ev, i32 s) {
            if (auto r = validators::range(0, 100)(s); !r) {
                ev.addIssue(r.error().message, "range");
            }
        });
    });

    CHECK_FALSE(report.ok());
    REQUIRE(report.issues.size() == 5);
    CHECK(report.issues[0].fieldPath == "/name");
    CHECK(report.issues[1].fieldPath == "/level");
    CHECK(report.issues[2].fieldPath == "/role");
    CHECK(report.issues[3].fieldPath == "/scores/1");
    CHECK(report.issues[4].fieldPath == "/scores/2");
}

TEST_CASE("Archive v0.2: Deterministic HashSink (canonical field order & float quantization)") {
    StateA a;
    StateB b;

    // 양자화(step=1e-3): 필드 선언 순서가 다르고 1e-5 차이가 있어도 같은 해시
    HashOptions qopts;
    qopts.floatPolicy = FloatHashPolicy::Quantized;
    qopts.quantizeStep = 1e-3;
    qopts.canonicalFieldOrder = true;

    auto ha = hashObject(a, qopts);
    auto hb = hashObject(b, qopts);
    REQUIRE(ha.has_value());
    REQUIRE(hb.has_value());
    CHECK(*ha == *hb);

    // Exact/Canonical 모드에서는 1.00001 != 1.00002 이므로 다른 해시
    auto haExact = hashObject(a);
    auto hbExact = hashObject(b);
    REQUIRE(haExact.has_value());
    REQUIRE(hbExact.has_value());
    CHECK(*haExact != *hbExact);

    // -0.0 과 +0.0 정규화
    auto hPos = hashObject(0.0);
    auto hNeg = hashObject(-0.0);
    REQUIRE(hPos.has_value());
    REQUIRE(hNeg.has_value());
    CHECK(*hPos == *hNeg);
}
