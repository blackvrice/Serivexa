#include <doctest/doctest.h>

#include <serivexa/json/JsonWriter.hpp>

#include <cmath>

using namespace serivexa;
namespace json = serivexa::json;

namespace {

std::string dbl(f64 v) {
    std::string s;
    json::appendDouble(s, v);
    return s;
}

template <class R>
SerializationErrorCode codeOf(const R& r) {
    return r ? SerializationErrorCode::Unknown : r.error().code;
}

std::string w(const Value& v, const json::WriteOptions& o = {}) {
    auto r = json::write(v, o);
    REQUIRE_MESSAGE(r, r.error().describe());
    return *r;
}

} // namespace

TEST_CASE("JSON write: double formatting matches nlohmann") {
    CHECK(dbl(0.0) == "0.0");
    CHECK(dbl(-0.0) == "-0.0");
    CHECK(dbl(1.0) == "1.0");
    CHECK(dbl(0.1) == "0.1");
    CHECK(dbl(1.5) == "1.5");
    CHECK(dbl(100.0) == "100.0");
    CHECK(dbl(1e14) == "100000000000000.0"); // nlohmann: 정수부 15자리까지 고정 소수점
    CHECK(dbl(1e15) == "1e+15");
    CHECK(dbl(1e16) == "1e+16");
    CHECK(dbl(1.5e17) == "1.5e+17");
    CHECK(dbl(0.0001) == "0.0001");
    CHECK(dbl(0.00001) == "1e-05");
    CHECK(dbl(1.25e-7) == "1.25e-07");
    CHECK(dbl(1e100) == "1e+100");
    CHECK(dbl(5e-324) == "5e-324");
    CHECK(dbl(1.7976931348623157e308) == "1.7976931348623157e+308");
    CHECK(dbl(3.141592653589793) == "3.141592653589793");
    CHECK(dbl(123456.789) == "123456.789");
    CHECK(dbl(static_cast<f64>(0.1f)) == "0.10000000149011612");
}

TEST_CASE("JSON write: string escaping") {
    std::string s;
    REQUIRE(json::appendQuoted(s, "a\"\\/\b\f\n\r\t\x01\x1f\x7f", false));
    CHECK(s == "\"a\\\"\\\\/\\b\\f\\n\\r\\t\\u0001\\u001f\x7f\"");
    s.clear();
    REQUIRE(json::appendQuoted(s, "\xc3\xa9\xf0\x9f\x98\x80", true));
    CHECK(s == "\"\\u00e9\\ud83d\\ude00\"");
    s.clear();
    CHECK(json::appendQuoted(s, "\xff", false).error().code == SerializationErrorCode::InvalidUtf8);
}

TEST_CASE("JSON write: compact and pretty layouts") {
    Value v = Object{{"b", Array{1, -2, true}}, {"a", Object{}}, {"c", Array{}}, {"d", nullptr}, {"e", "x"}};
    CHECK(w(v) == R"({"b":[1,-2,true],"a":{},"c":[],"d":null,"e":"x"})");
    CHECK(w(v, json::WriteOptions{.sortKeys = true}) == R"({"a":{},"b":[1,-2,true],"c":[],"d":null,"e":"x"})");
    CHECK(w(v, json::WriteOptions{.indent = 2}) ==
          "{\n  \"b\": [\n    1,\n    -2,\n    true\n  ],\n  \"a\": {},\n  \"c\": [],\n  \"d\": null,\n  \"e\": \"x\"\n}");
    CHECK(w(Array{Object{{"k", 1}}}, json::WriteOptions{.indent = 0}) == "[\n{\n\"k\": 1\n}\n]");
    CHECK(w(Array{1}, json::WriteOptions{.indent = 1, .indentChar = '\t'}) == "[\n\t1\n]");
    CHECK(w(Value(std::numeric_limits<u64>::max())) == "18446744073709551615");
    CHECK(w(Value(std::numeric_limits<i64>::min())) == "-9223372036854775808");
}

TEST_CASE("JSON write: sortKeys is recursive through arrays") {
    Value v = Array{Object{{"z", 1}, {"a", Array{Object{{"y", 1}, {"b", 2}}}}}};
    CHECK(w(v, json::WriteOptions{.sortKeys = true}) == R"([{"a":[{"b":2,"y":1}],"z":1}])");
}

TEST_CASE("JSON write: policies") {
    const Value nan = std::numeric_limits<f64>::quiet_NaN();
    CHECK(codeOf(json::write(nan)) == SerializationErrorCode::NonFiniteNumber);
    CHECK(w(Array{nan, std::numeric_limits<f64>::infinity()}, json::WriteOptions{.nonFinite = json::NonFinitePolicy::Null}) ==
          "[null,null]");
    const Value bytes = Value::binary(std::vector<u8>{'h', 'i', '!'});
    CHECK(codeOf(json::write(bytes)) == SerializationErrorCode::Unsupported);
    CHECK(w(bytes, json::WriteOptions{.binary = json::BinaryPolicy::Base64String}) == "\"aGkh\"");
    json::WriteOptions small;
    small.serialization.limits.maxOutputBytes = 3;
    CHECK(codeOf(json::write(Value("long string"), small)) == SerializationErrorCode::LimitExceeded);
    json::WriteOptions shallow;
    shallow.serialization.limits.maxDepth = 2;
    CHECK(codeOf(json::write(Array{Value(Array{Value(Array{})})}, shallow)) == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("JSON write: writeTo appends and rolls back") {
    std::string out = "prefix:";
    REQUIRE(json::writeTo(out, Value(Array{1})));
    CHECK(out == "prefix:[1]");
    CHECK(!json::writeTo(out, Value(Array{1, std::numeric_limits<f64>::quiet_NaN()})));
    CHECK(out == "prefix:[1]");
}
