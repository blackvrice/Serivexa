#include <doctest/doctest.h>

#include <serivexa/datamodel/Value.hpp>

using namespace serivexa;

TEST_CASE("Value: type checks and construction") {
    CHECK(Value().isNull());
    CHECK(Value(nullptr).isNull());
    CHECK(Value(true).isBool());
    CHECK(Value(-3).type() == ValueType::Int);
    CHECK(Value(3u).type() == ValueType::UInt);
    CHECK(Value(u64{18446744073709551615ull}).type() == ValueType::UInt);
    CHECK(Value(1.5).isFloat());
    CHECK(Value(1.5f).isFloat());
    CHECK(Value("x").isString());
    CHECK(Value(std::string_view("x")).isString());
    CHECK(Value::binary(std::vector<u8>{1, 2}).isBinary());
    CHECK(Value::array().isArray());
    CHECK(Value::object().isObject());
}

TEST_CASE("Value: safe conversions reject lossy and cross-kind conversions") {
    CHECK(*Value(5).asInt() == 5);
    CHECK(*Value(5u).asInt() == 5);
    CHECK(Value(u64{1} << 63).asInt().error().code == SerializationErrorCode::OutOfRange);
    CHECK(Value(-1).asUInt().error().code == SerializationErrorCode::OutOfRange);
    CHECK(*Value(7).asUInt() == 7u);
    CHECK(Value(1.0).asInt().error().code == SerializationErrorCode::TypeMismatch);
    CHECK(*Value(i64{1} << 53).asDouble() == 9007199254740992.0);
    CHECK(Value((i64{1} << 53) + 1).asDouble().error().code == SerializationErrorCode::PrecisionLoss);
    CHECK(Value(u64{1} << 60).asDouble().error().code == SerializationErrorCode::PrecisionLoss);
    CHECK(Value::binary(std::vector<u8>{65}).asString().error().code == SerializationErrorCode::TypeMismatch);
    CHECK(Value("A").asBinary().error().code == SerializationErrorCode::TypeMismatch);
    CHECK(Value(true).asInt().error().code == SerializationErrorCode::TypeMismatch);
    CHECK(*Value(200).as<u8>() == 200);
    CHECK(Value(300).as<u8>().error().code == SerializationErrorCode::OutOfRange);
    CHECK(Value(-129).as<i8>().error().code == SerializationErrorCode::OutOfRange);
    CHECK(*Value(-128).as<i8>() == -128);
}

TEST_CASE("Value: nested access is safe for missing keys") {
    Value v = Object{{"name", "Player"}, {"level", 10}, {"tags", Array{"a", "b"}}};
    CHECK(*v["name"].asString() == "Player");
    CHECK(*v["level"].asInt() == 10);
    CHECK(*v["tags"][1].asString() == "b");
    CHECK(v["tags"][5].isNull());
    CHECK(v["missing"]["deep"][0].isNull());
    CHECK(v[0].isNull()); // 객체에 인덱스
    CHECK(v["tags"]["x"].isNull());
    CHECK(v.find("level") != nullptr);
    CHECK(v.find("nope") == nullptr);
    CHECK(v.size() == 3);
}

TEST_CASE("Value: object keeps insertion order and rejects duplicate insert") {
    Object o;
    o.set("z", 1);
    o.set("a", 2);
    o.set("z", 3); // 자리 유지
    REQUIRE(o.size() == 2);
    CHECK(o.at(0).first == "z");
    CHECK(*o.at(0).second.asInt() == 3);
    auto dup = o.insert("a", 9);
    CHECK(!dup);
    CHECK(dup.error().code == SerializationErrorCode::DuplicateKey);
    CHECK(o.erase("z"));
    CHECK(!o.erase("z"));
    CHECK(o.size() == 1);
}

TEST_CASE("Value: sortKeys orders by unsigned bytes recursively") {
    Object inner{{"b", 1}, {"a", 2}};
    Object o{{"\xc3\xa9", 1}, {"Z", 2}, {"a", Value(inner)}, {"arr", Array{Value(Object{{"y", 1}, {"x", 2}})}}};
    o.sortKeys(true);
    CHECK(o.at(0).first == "Z");
    CHECK(o.at(1).first == "a");
    CHECK(o.at(2).first == "arr");
    CHECK(o.at(3).first == "\xc3\xa9"); // 0xC3 > 'z' (unsigned)
    CHECK(o.at(1).second.getObject()->at(0).first == "a");
    CHECK(o.at(2).second[0].getObject()->at(0).first == "x");
}

TEST_CASE("Value: semantic equality") {
    CHECK(Value(5) == Value(5u));
    CHECK(!(Value(-1) == Value(u64{18446744073709551615ull})));
    CHECK(!(Value(1) == Value(1.0)));
    CHECK(Value(Object{{"a", 1}, {"b", 2}}) == Value(Object{{"b", 2}, {"a", 1}}));
    CHECK(!(Value(Array{1, 2}) == Value(Array{2, 1})));
    CHECK(!(Value("a") == Value::binary(std::vector<u8>{'a'})));
    const f64 nan = std::numeric_limits<f64>::quiet_NaN();
    CHECK(!(Value(nan) == Value(nan)));
}

TEST_CASE("Value: deep copy and move") {
    Value a = Object{{"list", Array{1, 2, 3}}};
    Value b = a.clone();
    b.getObject()->find("list")->getArray()->push_back(4);
    CHECK(a["list"].size() == 3);
    CHECK(b["list"].size() == 4);
    Value c = std::move(b);
    CHECK(c["list"].size() == 4);
    CHECK(a.estimatedMemory() > sizeof(Value));
}
