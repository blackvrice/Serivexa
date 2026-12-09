// SerializationLimits 의 각 상한이 Binary · JSON · 객체 매핑 모두에서 지켜지는지
#include <doctest/doctest.h>

#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;

namespace {

SerializationErrorCode binCode(const std::vector<u8>& bytes, const SerializationLimits& limits) {
    bin::ReadOptions o;
    o.serialization.limits = limits;
    auto r = bin::decode(bytes, o);
    return r ? SerializationErrorCode::Unknown : r.error().code;
}

SerializationErrorCode jsonCode(std::string_view text, const SerializationLimits& limits) {
    json::ParseOptions o;
    o.serialization.limits = limits;
    auto r = json::parse(text, o);
    return r ? SerializationErrorCode::Unknown : r.error().code;
}

std::vector<u8> frame(const Value& v) {
    auto r = bin::encode(v);
    REQUIRE(r);
    return *r;
}

struct Items {
    std::vector<std::string> items;
    template <class A>
    void serialize(A& a) {
        a.field("items", items);
    }
};

} // namespace

TEST_CASE("Limits: defaults are finite and trusted() lifts them") {
    const SerializationLimits d;
    CHECK(d.maxInputBytes == 64ull << 20);
    CHECK(d.maxDepth == 128);
    const SerializationLimits t = SerializationLimits::trusted();
    CHECK(t.maxInputBytes > d.maxInputBytes);
    CHECK(t.maxDepth >= d.maxDepth);
}

TEST_CASE("Limits: each limit applies to Binary and JSON alike") {
    const Value doc = Object{{"s", "hello"}, {"a", Array{1, 2, 3}}, {"b", Value::binary(std::vector<u8>{1, 2, 3, 4})}};
    const auto bytes = frame(doc);
    const std::string text = R"({"s":"hello","a":[1,2,3],"o":{"x":1,"y":2}})";

    SerializationLimits l;
    l.maxStringBytes = 4;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxArrayElements = 2;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxObjectMembers = 2;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxBinaryBytes = 3;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxInputBytes = 8;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxDepth = 1;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    l = {};
    l.maxTotalAllocation = 16;
    CHECK(binCode(bytes, l) == SerializationErrorCode::LimitExceeded);
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);

    // 상한 정확히 = 통과
    l = {};
    l.maxStringBytes = 5;
    l.maxArrayElements = 4;
    l.maxObjectMembers = 3;
    CHECK(binCode(bytes, l) == SerializationErrorCode::Unknown);
}

TEST_CASE("Limits: total allocation budget spans many small strings") {
    std::string text = "[";
    for (int i = 0; i < 2000; ++i) {
        text += "\"0123456789abcdef\",";
    }
    text += "\"\"]";
    SerializationLimits l;
    l.maxTotalAllocation = 16 * 1024;
    CHECK(jsonCode(text, l) == SerializationErrorCode::LimitExceeded);
    l.maxTotalAllocation = 1 << 20;
    CHECK(jsonCode(text, l) == SerializationErrorCode::Unknown);
}

TEST_CASE("Limits: object mapping honours limits on deserialize") {
    Items many;
    many.items.assign(100, "x");
    auto text = json::serialize(many);
    REQUIRE(text);
    json::ParseOptions o;
    o.serialization.limits.maxArrayElements = 10;
    auto r = json::deserialize<Items>(*text, o);
    REQUIRE(!r);
    CHECK(r.error().code == SerializationErrorCode::LimitExceeded);

    auto data = bin::serialize(many);
    REQUIRE(data);
    bin::ReadOptions bo;
    bo.serialization.limits.maxArrayElements = 10;
    CHECK(bin::deserialize<Items>(*data, bo).error().code == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("Limits: output size is bounded when writing") {
    Items many;
    many.items.assign(1000, "0123456789");
    json::WriteOptions jo;
    jo.serialization.limits.maxOutputBytes = 1000;
    CHECK(json::serialize(many, jo).error().code == SerializationErrorCode::LimitExceeded);
    bin::WriteOptions bo;
    bo.serialization.limits.maxOutputBytes = 1000;
    CHECK(bin::serialize(many, bo).error().code == SerializationErrorCode::LimitExceeded);
}
