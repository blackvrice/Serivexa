// 속성 테스트: 무작위 문서에 대해 항상 성립해야 하는 성질
#include <doctest/doctest.h>

#include "support/RandomValue.hpp"

#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

#include <cmath>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;
using serivexa::test::Rng;

namespace {

// NaN 은 자기 자신과 같지 않으므로 비트 비교
bool sameBits(const Value& a, const Value& b) {
    // SVXB 와 JSON 은 0 이상의 정수를 UInt 로 싣는다 — 정수는 값으로 비교 (Value::operator== 와 같은 규칙)
    if (a.isInteger() && b.isInteger()) {
        return a == b;
    }
    if (a.type() != b.type()) {
        return false;
    }
    switch (a.type()) {
    case ValueType::Float:
        return std::bit_cast<u64>(*a.getFloat()) == std::bit_cast<u64>(*b.getFloat());
    case ValueType::Array: {
        const Array& x = *a.getArray();
        const Array& y = *b.getArray();
        if (x.size() != y.size()) {
            return false;
        }
        for (usize i = 0; i < x.size(); ++i) {
            if (!sameBits(x[i], y[i])) {
                return false;
            }
        }
        return true;
    }
    case ValueType::Object: {
        const Object& x = *a.getObject();
        const Object& y = *b.getObject();
        if (x.size() != y.size()) {
            return false;
        }
        auto it = y.begin();
        for (const auto& [k, v] : x) {
            if (it->first != k || !sameBits(v, it->second)) {
                return false;
            }
            ++it;
        }
        return true;
    }
    default:
        return a == b;
    }
}

} // namespace

TEST_CASE("Property: SVXB decode(encode(v)) == v, bit for bit and in key order") {
    Rng rng(1);
    test::RandomValueOptions o;
    o.nonFinite = true;
    for (int i = 0; i < 3000; ++i) {
        const Value v = test::randomValue(rng, o);
        auto bytes = bin::encode(v, bin::WriteOptions{.checksum = (i % 2) == 0});
        REQUIRE(bytes);
        auto back = bin::decode(*bytes);
        REQUIRE_MESSAGE(back, back.error().describe());
        CHECK(sameBits(back->value, v));
    }
}

TEST_CASE("Property: SVXB encoding is canonical — decode then encode reproduces the bytes") {
    Rng rng(2);
    for (int i = 0; i < 2000; ++i) {
        const Value v = test::randomValue(rng);
        auto bytes = bin::encode(v, bin::WriteOptions{.header = false});
        REQUIRE(bytes);
        auto back = bin::decode(*bytes, bin::ReadOptions{.header = false});
        REQUIRE(back);
        CHECK(*bin::encode(back->value, bin::WriteOptions{.header = false}) == *bytes);
    }
}

TEST_CASE("Property: JSON parse(write(v)) == v for finite, binary-free documents") {
    Rng rng(3);
    test::RandomValueOptions o;
    o.binary = false;
    for (int i = 0; i < 3000; ++i) {
        const Value v = test::randomValue(rng, o);
        for (int indent : {-1, 0, 3}) {
            auto text = json::write(v, json::WriteOptions{.indent = indent, .ensureAscii = (i % 3) == 0});
            REQUIRE(text);
            auto back = json::parse(*text);
            REQUIRE_MESSAGE(back, back.error().describe(), " in ", *text);
            CHECK(sameBits(*back, v));
        }
    }
}

TEST_CASE("Property: JSON write is idempotent through parse") {
    Rng rng(4);
    test::RandomValueOptions o;
    o.binary = false;
    for (int i = 0; i < 1000; ++i) {
        const auto first = json::write(test::randomValue(rng, o), json::WriteOptions{.indent = 2});
        REQUIRE(first);
        const auto second = json::write(*json::parse(*first), json::WriteOptions{.indent = 2});
        REQUIRE(second);
        CHECK(*first == *second);
    }
}

TEST_CASE("Property: Base64 round-trips every length") {
    Rng rng(5);
    for (usize n = 0; n < 300; ++n) {
        std::vector<u8> data(n);
        for (u8& b : data) {
            b = static_cast<u8>(rng.next());
        }
        const std::string enc = encodeBase64(data);
        CHECK(enc.size() == (n + 2) / 3 * 4);
        auto dec = decodeBase64(enc);
        REQUIRE(dec);
        CHECK(*dec == data);
    }
}
