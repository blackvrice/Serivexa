// 결정론: 같은 논리 값 → 같은 바이트 (해시 맵 순서 · 삽입 순서 · 실행마다 무관). 리플레이 · 해시 비교의 전제.
#include <doctest/doctest.h>

#include "support/RandomValue.hpp"

#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

#include <axiontela/utility/Fnv1a.hpp>

#include <unordered_map>
#include <unordered_set>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;
using serivexa::test::Rng;

namespace {

struct Registry {
    std::unordered_map<std::string, i32> byName;
    std::unordered_set<i64> live;
    template <class A>
    void serialize(A& a) {
        a.field("byName", byName);
        a.field("live", live);
    }
};

Registry build(u64 seed, usize buckets) {
    Registry r;
    r.byName.reserve(buckets);
    r.live.reserve(buckets);
    std::vector<int> order(50);
    for (int i = 0; i < 50; ++i) {
        order[static_cast<usize>(i)] = i;
    }
    Rng rng(seed); // 삽입 순서를 섞는다
    for (usize i = order.size(); i > 1; --i) {
        std::swap(order[i - 1], order[rng.below(i)]);
    }
    for (int i : order) {
        r.byName.emplace("entity" + std::to_string(i), i * 3);
        r.live.insert(static_cast<i64>(i) * 1000 - 7);
    }
    return r;
}

Value shuffledKeys(const Value& v, Rng& rng) {
    if (const Object* o = v.getObject()) {
        std::vector<std::pair<std::string, Value>> members;
        for (const auto& [k, e] : *o) {
            members.emplace_back(k, shuffledKeys(e, rng));
        }
        for (usize i = members.size(); i > 1; --i) {
            std::swap(members[i - 1], members[rng.below(i)]);
        }
        Object out;
        for (auto& [k, e] : members) {
            out.appendUnchecked(std::move(k), std::move(e));
        }
        return Value(std::move(out));
    }
    if (const Array* a = v.getArray()) {
        Array out;
        for (const Value& e : *a) {
            out.push_back(shuffledKeys(e, rng));
        }
        return Value(std::move(out));
    }
    return v;
}

} // namespace

TEST_CASE("Determinism: hash containers serialize in key order regardless of insertion and buckets") {
    const auto ref = bin::serialize(build(1, 8));
    REQUIRE(ref);
    const auto refJson = json::serialize(build(1, 8));
    REQUIRE(refJson);
    for (u64 seed = 2; seed < 20; ++seed) {
        const Registry r = build(seed, static_cast<usize>(seed * 37));
        CHECK(*bin::serialize(r) == *ref);
        CHECK(*json::serialize(r) == *refJson);
    }
    CHECK(refJson->starts_with(R"({"byName":{"entity0":0,"entity1":3,"entity10":30,)"));
}

TEST_CASE("Determinism: deterministic mode makes object key order irrelevant") {
    Rng rng(42);
    test::RandomValueOptions o;
    bin::WriteOptions bo;
    bo.serialization.deterministic = true;
    json::WriteOptions jo;
    jo.serialization.deterministic = true;
    jo.binary = json::BinaryPolicy::Base64String;
    for (int i = 0; i < 500; ++i) {
        const Value v = test::randomValue(rng, o);
        const Value w = shuffledKeys(v, rng);
        CHECK(*bin::encode(v, bo) == *bin::encode(w, bo));
        CHECK(*json::write(v, jo) == *json::write(w, jo));
    }
}

TEST_CASE("Determinism: frozen digest of a canonical document") {
    // 플랫폼 · 컴파일러가 바뀌어도 이 값이 바뀌면 형식이 바뀐 것이다 (CI 의 Linux · macOS 에서도 같은 값)
    Rng rng(7);
    Value doc = test::randomValue(rng, test::RandomValueOptions{.maxDepth = 6, .maxWidth = 8});
    bin::WriteOptions bo;
    bo.serialization.deterministic = true;
    auto bytes = bin::encode(doc, bo);
    REQUIRE(bytes);
    json::WriteOptions jo;
    jo.sortKeys = true;
    jo.binary = json::BinaryPolicy::Base64String;
    auto text = json::write(doc, jo);
    REQUIRE(text);
    const u64 binDigest = axiontela::fnv1a64(std::span<const u8>(*bytes));
    const u64 jsonDigest = axiontela::fnv1a64(std::span<const u8>(reinterpret_cast<const u8*>(text->data()), text->size()));
    MESSAGE("SVXB digest ", binDigest, " size ", bytes->size(), ", JSON digest ", jsonDigest, " size ", text->size());
    CHECK(binDigest == 14619285943207931342ull);
    CHECK(jsonDigest == 11705600367147911929ull);
}
