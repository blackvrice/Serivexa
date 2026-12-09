// nlohmann::json 3.12 (Sandbox 가 쓰는 판, tests/third_party/nlohmann — 테스트 전용) 과의 출력 · 해석 호환
#include <doctest/doctest.h>

#include "support/RandomValue.hpp"

#include <serivexa/json/Json.hpp>

#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>

using namespace serivexa;
namespace json = serivexa::json;
using serivexa::test::Rng;
constexpr auto kCompat = json::DoubleFormat::NlohmannCompatible;

namespace {

nlohmann::json toNlohmann(const Value& v) {
    switch (v.type()) {
    case ValueType::Null:
        return nullptr;
    case ValueType::Bool:
        return *v.getBool();
    case ValueType::Int:
        return *v.getInt();
    case ValueType::UInt:
        return *v.getUInt();
    case ValueType::Float:
        return *v.getFloat();
    case ValueType::String:
        return *v.getString();
    case ValueType::Array: {
        nlohmann::json a = nlohmann::json::array();
        for (const Value& e : *v.getArray()) {
            a.push_back(toNlohmann(e));
        }
        return a;
    }
    case ValueType::Object: {
        nlohmann::json o = nlohmann::json::object();
        for (const auto& [k, e] : *v.getObject()) {
            o[k] = toNlohmann(e);
        }
        return o;
    }
    default:
        FAIL("binary has no nlohmann counterpart in this test");
        return nullptr;
    }
}

std::string nlohmannDouble(f64 d) {
    return nlohmann::json(d).dump();
}

std::string ours(f64 d) {
    std::string s;
    json::appendDouble(s, d);
    return s;
}

std::string compat(f64 d) {
    std::string s;
    json::appendDouble(s, d, kCompat);
    return s;
}

} // namespace

TEST_CASE("nlohmann: random documents dump identically (compact and indent 2)") {
    Rng rng(0xA11CE);
    test::RandomValueOptions o;
    o.binary = false;
    for (int i = 0; i < 3000; ++i) {
        const Value v = test::randomValue(rng, o);
        const nlohmann::json n = toNlohmann(v);
        auto compact = json::write(v, json::WriteOptions{.sortKeys = true, .doubleFormat = kCompat});
        REQUIRE_MESSAGE(compact, compact.error().describe());
        CHECK(*compact == n.dump());
        auto pretty = json::write(v, json::WriteOptions{.indent = 2, .sortKeys = true, .doubleFormat = kCompat});
        REQUIRE(pretty);
        CHECK(*pretty == n.dump(2));
        auto ascii = json::write(v, json::WriteOptions{.sortKeys = true, .ensureAscii = true, .doubleFormat = kCompat});
        REQUIRE(ascii);
        CHECK(*ascii == n.dump(-1, ' ', true));
    }
}

TEST_CASE("nlohmann: each parser reads the other's output to the same value") {
    Rng rng(0xB0B);
    test::RandomValueOptions o;
    o.binary = false;
    for (int i = 0; i < 2000; ++i) {
        const Value v = test::randomValue(rng, o);
        const std::string theirs = toNlohmann(v).dump(2);
        auto mine = json::parse(theirs);
        REQUIRE_MESSAGE(mine, mine.error().describe());
        // nlohmann 은 객체 키를 정렬하므로 정렬된 출력끼리 비교한다
        CHECK(*json::write(*mine, json::WriteOptions{.sortKeys = true, .doubleFormat = kCompat}) == nlohmann::json::parse(theirs).dump());
        const std::string text = *json::write(v);
        CHECK(nlohmann::json::parse(text).dump() == *json::write(v, json::WriteOptions{.sortKeys = true, .doubleFormat = kCompat}));
    }
}

TEST_CASE("nlohmann: double formatting over random bit patterns (Shortest vs NlohmannCompatible)") {
    // nlohmann 은 Grisu2 (최단 보장 없음), Serivexa 는 std::to_chars (최단 왕복). 표기 규칙은 같고 자릿수가 다를 수 있다.
    // 둘 다 같은 double 로 돌아오는지 항상 검사하고, 문자열이 다른 경우의 수를 보고한다 (docs/COMPATIBILITY.md).
    Rng rng(0xD0B1E);
    int differ = 0;
    constexpr int kSamples = 200000;
    for (int i = 0; i < kSamples; ++i) {
        f64 d = std::bit_cast<f64>(rng.next());
        if (!std::isfinite(d)) {
            continue;
        }
        if (i % 4 == 0) {
            d = static_cast<f64>(static_cast<f32>(d)); // f32 필드 (Genesyra 는 f32 를 double 로 쓴다)
            if (!std::isfinite(d)) {
                continue;
            }
        }
        const std::string a = ours(d);
        const std::string b = nlohmannDouble(d);
        REQUIRE_MESSAGE(compat(d) == b, "NlohmannCompatible differs for ", b);
        if (a != b) {
            ++differ;
            CHECK(nlohmann::json::parse(a).get<f64>() == d);
            CHECK(a.size() <= b.size()); // 다르면 Serivexa 쪽이 더 짧다 (최단)
        }
        auto back = json::parse(b);
        REQUIRE(back);
        CHECK(back->asDouble() == d);
    }
    MESSAGE("double strings differing from nlohmann: ", differ, " / ", kSamples);
}

TEST_CASE("nlohmann: strict parse agreement on tricky inputs") {
    for (std::string_view text :
         {"-0", "0e0", "1E+2", "1e-7", "[1e308]", "\"\\u0000\"", "\"\\ud834\\udd1e\"", "{\"\":1}", "  [ ] ",
          "1.0000000000000002", "123456789012345678", "-9223372036854775808", "18446744073709551615", "[[],{}]",
          "0.1e1", "5e-324", "\"\x7f\""}) {
        auto mine = json::parse(text);
        REQUIRE_MESSAGE(mine, text);
        const auto n = nlohmann::json::parse(text);
        CHECK_MESSAGE(*json::write(*mine, json::WriteOptions{.doubleFormat = kCompat}) == n.dump(), text);
    }
    for (std::string_view bad : {"01", "1.", "[1,]", "\"\\x\"", "nul", "\"\x01\"", "{\"a\" 1}", "1 2", "", "\"\xff\""}) {
        CHECK_MESSAGE(!json::parse(bad), bad);
        CHECK_MESSAGE(!nlohmann::json::accept(bad), bad);
    }
}
