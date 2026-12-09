// Sandbox (Genesyra) 의 실제 BinaryCodec.hpp · JsonVisitor.hpp 를 함께 컴파일해 바이트 단위로 비교하는 오라클 테스트.
// -DSERIVEXA_SANDBOX_DIR=<Sandbox 체크아웃> 일 때만 빌드된다 (SBX_USE_AXIONTELA=1 — Sandbox 의 Axiontela 통합 빌드).
#define SERIVEXA_WITH_SANDBOX 1

#include <doctest/doctest.h>

#include "compatibility/GenesyraLikeComponents.hpp"
#include "support/RandomValue.hpp"

#include <serivexa/binary/LegacyCodec.hpp>
#include <serivexa/json/Json.hpp>

#include "core/serialization/BinaryCodec.hpp"
#include "core/serialization/JsonVisitor.hpp"

#include <cmath>
#include <cstdio>

using namespace genesyra_like;
namespace legacy = serivexa::binary::legacy;
namespace sjson = serivexa::json;
using serivexa::test::Rng;
constexpr auto kCompat = sjson::DoubleFormat::NlohmannCompatible;

namespace {

f32 randomF32(Rng& rng, bool finite) {
    if (rng.chance(30)) {
        return static_cast<f32>(static_cast<i64>(rng.below(2001)) - 1000) / 16.0f;
    }
    f32 v = std::bit_cast<f32>(static_cast<u32>(rng.next()));
    if (finite && !std::isfinite(v)) {
        v = 1.5f;
    }
    return v;
}

f64 randomF64(Rng& rng, bool finite) {
    f64 v = std::bit_cast<f64>(rng.next());
    if (finite && !std::isfinite(v)) {
        v = -2.25;
    }
    return v;
}

Body randomBody(Rng& rng, bool finite) {
    Body b;
    b.pos = {randomF32(rng, finite), randomF32(rng, finite)};
    b.vel = {randomF32(rng, finite), randomF32(rng, finite)};
    b.radius = randomF32(rng, finite);
    b.mass = randomF64(rng, finite);
    b.tile = {static_cast<i32>(rng.next()), static_cast<i32>(rng.next() % 100) - 50};
    return b;
}

Genome randomGenome(Rng& rng, bool finite) {
    Genome g;
    std::string s;
    const u64 n = rng.below(33);
    for (u64 i = 0; i < n; ++i) {
        s += static_cast<char>('a' + rng.below(26));
    }
    (void)g.species.assign(s);
    const u64 genes = rng.below(20);
    for (u64 i = 0; i < genes; ++i) {
        g.genes.push_back(static_cast<u8>(rng.next()));
    }
    for (auto& t : g.traits) {
        t = static_cast<i16>(rng.next());
    }
    g.fertile = rng.chance(50);
    g.diet = static_cast<Diet>(rng.below(3));
    g.mood = rng.chance(50) ? Mood::Calm : Mood::Angry;
    g.seed = rng.next();
    g.bornTick = static_cast<i64>(rng.next());
    g.flags = static_cast<u32>(rng.next());
    g.temper = static_cast<i8>(rng.next());
    g.generation = static_cast<u16>(rng.next());
    g.parent.raw = rng.chance(10) ? sbx::ecs::EntityId::kInvalidRaw : rng.next();
    const u64 steps = rng.below(6);
    for (u64 i = 0; i < steps; ++i) {
        g.path.push_back({randomF32(rng, finite), randomF32(rng, finite)});
    }
    return g;
}

template <class T>
std::vector<u8> sandboxBytes(const T& c) {
    std::vector<u8> out;
    sbx::ecs::componentToBinary(c, out, nullptr);
    return out;
}

template <class T>
std::vector<u8> serivexaBytes(const T& c) {
    auto r = legacy::serialize(c);
    REQUIRE_MESSAGE(r, r.error().describe());
    return *r;
}

template <class T>
void checkBinaryAgreement(const T& c) {
    const auto expected = sandboxBytes(c);
    CHECK(serivexaBytes(c) == expected);

    T mine{};
    auto s = legacy::deserializeInto(expected, mine);
    REQUIRE_MESSAGE(s, s.error().describe());
    CHECK(sandboxBytes(mine) == expected); // NaN 비트까지 같은지는 바이트로 비교한다

    T theirs{};
    const auto mineBytes = serivexaBytes(c);
    CHECK(sbx::ecs::componentFromBinary(theirs, mineBytes.data(), mineBytes.size(), nullptr));
    CHECK(sandboxBytes(theirs) == expected);
}

template <class T>
void checkJsonAgreement(const T& c) {
    const sbx::ecs::Json theirs = sbx::ecs::componentToJson(c);
    // Sandbox 는 nlohmann::json (키 정렬 std::map) 으로 dump() / dump(2) 한다
    auto compact = sjson::serialize(c, sjson::WriteOptions{.sortKeys = true, .doubleFormat = kCompat});
    REQUIRE_MESSAGE(compact, compact.error().describe());
    CHECK(*compact == theirs.dump());
    auto pretty = sjson::serialize(c, sjson::WriteOptions{.indent = 2, .sortKeys = true, .doubleFormat = kCompat});
    REQUIRE(pretty);
    CHECK(*pretty == theirs.dump(2));

    // Serivexa 가 Sandbox 출력을 읽고, Sandbox 가 Serivexa 출력을 읽는다
    auto back = sjson::deserialize<T>(theirs.dump(2));
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(sbx::ecs::componentToJson(*back).dump() == theirs.dump());

    T sb{};
    const auto parsed = sbx::ecs::Json::parse(*compact);
    REQUIRE(sbx::ecs::componentFromJson(sb, parsed, "oracle"));
    CHECK(sbx::ecs::componentToJson(sb).dump() == theirs.dump());
}

std::string hex(const std::vector<u8>& bytes) {
    std::string s;
    char buf[3];
    for (u8 b : bytes) {
        std::snprintf(buf, sizeof(buf), "%02x", b);
        s += buf;
    }
    return s;
}

} // namespace

TEST_CASE("Oracle: fixed samples are byte-identical to Sandbox BinaryCodec") {
    checkBinaryAgreement(sampleBody());
    checkBinaryAgreement(sampleGenome());
    // tests/compatibility/test_legacy_golden.cpp 의 golden 값은 이 출력에서 왔다 (Sandbox 가 없어도 형식이 고정되도록)
    MESSAGE("Body golden   = ", hex(sandboxBytes(sampleBody())));
    MESSAGE("Genome golden = ", hex(sandboxBytes(sampleGenome())));
}

TEST_CASE("Oracle: random components are byte-identical (binary)") {
    Rng rng(0x5EED0001);
    for (int i = 0; i < 2000; ++i) {
        checkBinaryAgreement(randomBody(rng, false));
        checkBinaryAgreement(randomGenome(rng, false));
    }
}

TEST_CASE("Oracle: random components match JsonVisitor + nlohmann dump") {
    checkJsonAgreement(sampleBody());
    checkJsonAgreement(sampleGenome());
    Rng rng(0x5EED0002);
    for (int i = 0; i < 1000; ++i) {
        checkJsonAgreement(randomBody(rng, true));
        checkJsonAgreement(randomGenome(rng, true));
    }
}

TEST_CASE("Oracle: accept/reject decisions agree on mutated bytes") {
    Rng rng(0x5EED0003);
    int bothAccepted = 0;
    int bothRejected = 0;
    for (int i = 0; i < 20000; ++i) {
        auto bytes = sandboxBytes(randomGenome(rng, false));
        switch (rng.below(4)) {
        case 0:
            if (!bytes.empty()) {
                bytes[rng.below(bytes.size())] = static_cast<u8>(rng.next());
            }
            break;
        case 1:
            bytes.resize(rng.below(bytes.size() + 1));
            break;
        case 2:
            bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(rng.below(bytes.size() + 1)),
                         static_cast<u8>(rng.next()));
            break;
        default:
            if (!bytes.empty()) {
                bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(rng.below(bytes.size())));
            }
            break;
        }
        Genome theirs{};
        const bool sandboxOk = sbx::ecs::componentFromBinary(theirs, bytes.data(), bytes.size(), nullptr);
        Genome mine{};
        const bool serivexaOk = static_cast<bool>(legacy::deserializeInto(bytes, mine));
        REQUIRE_MESSAGE(sandboxOk == serivexaOk, "input ", hex(bytes));
        if (sandboxOk) {
            CHECK(sandboxBytes(mine) == sandboxBytes(theirs));
            ++bothAccepted;
        } else {
            ++bothRejected;
        }
    }
    MESSAGE("mutations: both accepted ", bothAccepted, ", both rejected ", bothRejected);
    CHECK(bothAccepted > 0);
    CHECK(bothRejected > 0);
}

TEST_CASE("Oracle: missing keys keep defaults, unknown keys are errors (JsonVisitor rules)") {
    const std::string partial = R"({"radius": 2.0, "tile": [1, 2]})";
    Body theirs;
    REQUIRE(sbx::ecs::componentFromJson(theirs, sbx::ecs::Json::parse(partial), "oracle"));
    sjson::ParseOptions genesyra;
    genesyra.serialization.missingFields = serivexa::MissingFieldPolicy::KeepDefault;
    auto mine = sjson::deserialize<Body>(partial, genesyra);
    REQUIRE_MESSAGE(mine, mine.error().describe());
    CHECK(sbx::ecs::componentToJson(*mine).dump() == sbx::ecs::componentToJson(theirs).dump());

    const std::string unknown = R"({"radius": 2.0, "bogus": 1})";
    Body t2;
    CHECK(!sbx::ecs::componentFromJson(t2, sbx::ecs::Json::parse(unknown), "oracle"));
    CHECK(!sjson::deserialize<Body>(unknown, genesyra));
}
