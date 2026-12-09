// Genesyra 와이어 형식 고정: Sandbox BinaryCodec 이 만든 바이트 (test_sandbox_oracle 의 출력) 를 그대로 담아 두고,
// Sandbox 체크아웃 없이도 Serivexa 의 legacy 코덱이 같은 바이트를 쓰고 읽는지 검사한다.
// 또한 SVXB v1 프레임의 golden 바이트를 고정한다 (docs/FORMAT_SPECIFICATION.md).
#include <doctest/doctest.h>

#include "compatibility/GenesyraLikeComponents.hpp"

#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/LegacyCodec.hpp>
#include <serivexa/json/Json.hpp>

using namespace genesyra_like;
namespace legacy = serivexa::binary::legacy;
namespace bin = serivexa::binary;

namespace {

// Sandbox 1157d83 (SBX_USE_AXIONTELA=1) 의 componentToBinary 출력
constexpr std::string_view kBodyGolden = "00004841000050c0cdcccc3d000000000000403f555555555555e53f0dd804";
constexpr std::string_view kGenomeGolden = "0a65636f2e7261626269740303c8010081020080010102018de0fbd7fcddefd6de01018180808008ff01ffff03aa80808050020000803f00000040000000bf6f12833a";

std::vector<u8> unhex(std::string_view s) {
    std::vector<u8> out;
    auto nib = [](char c) { return static_cast<u8>(c <= '9' ? c - '0' : c - 'a' + 10); };
    for (usize i = 0; i + 1 < s.size(); i += 2) {
        out.push_back(static_cast<u8>((nib(s[i]) << 4) | nib(s[i + 1])));
    }
    return out;
}

} // namespace

TEST_CASE("Legacy golden: Body") {
    const auto golden = unhex(kBodyGolden);
    auto bytes = legacy::serialize(sampleBody());
    REQUIRE(bytes);
    CHECK(*bytes == golden);
    auto back = legacy::deserialize<Body>(golden);
    REQUIRE(back);
    CHECK(*legacy::serialize(*back) == golden);
}

TEST_CASE("Legacy golden: Genome") {
    const auto golden = unhex(kGenomeGolden);
    auto bytes = legacy::serialize(sampleGenome());
    REQUIRE(bytes);
    CHECK(*bytes == golden);
    auto back = legacy::deserialize<Genome>(golden);
    REQUIRE(back);
    CHECK(back->species.view() == "eco.rabbit");
    CHECK(back->parent.raw == ((u64{5} << 32) | 42u));
    CHECK(*legacy::serialize(*back) == golden);
}

TEST_CASE("SVXB golden: struct frame with checksum") {
    // Body 를 SVXB 로: 필드 순서 객체, Vec2 는 [f32, f32] (F32 태그)
    bin::WriteOptions o;
    o.checksum = true;
    o.dataVersion = serivexa::DataVersion{7};
    auto frame = bin::serialize(sampleBody(), o);
    REQUIRE(frame);
    CHECK((*frame)[0] == 'S');
    CHECK((*frame)[4] == 1);    // format version
    CHECK((*frame)[5] == 0x01); // checksum flag
    CHECK((*frame)[6] == 7);    // dataVersion
    constexpr std::string_view kFrameGolden = "53565842010107480a0503706f730902060000484106000050c00376656c090206cdcccc3d060000000006726164697573060000403f046d61737305555555555555e53f0474696c650902030604ac0250f08c7268c3a117";
    CHECK(*frame == unhex(kFrameGolden));
    auto back = bin::deserialize<Body>(*frame);
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(*bin::serialize(*back, o) == *frame);
}

TEST_CASE("JSON golden: Genome (Sandbox JsonVisitor + nlohmann dump layout)") {
    auto text = serivexa::json::serialize(sampleGenome(), serivexa::json::WriteOptions{.sortKeys = true});
    REQUIRE(text);
    CHECK(*text == R"({"bornTick":-1,"diet":2,"fertile":true,"flags":2147483649,"generation":65535,"genes":[3,200,0],"mood":-1,"parent":21474836522,"path":[[1.0,2.0],[-0.5,0.0010000000474974513]],"seed":16045690984503111693,"species":"eco.rabbit","temper":-128,"traits":[-129,0,64]})");
}
