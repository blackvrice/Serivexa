#include <doctest/doctest.h>

#include <serivexa/json/JsonReader.hpp>

#include <cmath>

using namespace serivexa;
namespace json = serivexa::json;

namespace {

SerializationErrorCode errorOf(std::string_view text, const json::ParseOptions& o = {}) {
    auto r = json::parse(text, o);
    REQUIRE_MESSAGE(!r, "expected failure: ", text);
    return r.error().code;
}

} // namespace

TEST_CASE("JSON parse: scalars") {
    CHECK(json::parse("null")->isNull());
    CHECK(json::parse("true")->asBool() == true);
    CHECK(json::parse(" false ")->asBool() == false);
    CHECK(json::parse("0")->asUInt() == 0u);
    CHECK(json::parse("-0")->asInt() == 0); // nlohmann 과 같이 -0 은 정수 0
    CHECK(json::parse("-5")->asInt() == -5);
    CHECK(json::parse("18446744073709551615")->asUInt() == std::numeric_limits<u64>::max());
    CHECK(json::parse("-9223372036854775808")->asInt() == std::numeric_limits<i64>::min());
    CHECK(json::parse("1.5e3")->asDouble() == 1500.0);
    CHECK(json::parse("1E-2")->asDouble() == 0.01);
    CHECK(json::parse("1e-400")->asDouble() == 0.0);
    CHECK(json::parse(R"("a\"b\\c\/\b\f\n\r\t")")->asString() == "a\"b\\c/\b\f\n\r\t");
    CHECK(json::parse(R"("é😀")")->asString() == "\xc3\xa9\xf0\x9f\x98\x80");
    CHECK(json::parse("\"\xed\x95\x9c\"")->asString() == "\xed\x95\x9c");
}

TEST_CASE("JSON parse: containers keep order") {
    auto v = json::parse(R"({"b":[1,{"c":null}],"a":{}})");
    REQUIRE(v);
    const Object* o = v->getObject();
    REQUIRE(o != nullptr);
    CHECK(o->begin()->first == "b");
    CHECK((*v)["b"][1]["c"].isNull());
    CHECK((*v)["a"].isObject());
    CHECK(json::parse("[]")->getArray()->empty());
}

TEST_CASE("JSON parse: strict grammar") {
    for (std::string_view bad : {"", " ", "01", "1.", ".5", "+1", "1e", "-", "tru", "nul", "[1,]", "{\"a\":1,}",
                                 "{a:1}", "'a'", "[1 2]", "{\"a\" 1}", "[", "{", "\"abc", "NaN", "Infinity",
                                 "// c\n1", "/* c */1", "0x10"}) {
        auto r = json::parse(bad);
        CHECK_MESSAGE(!r, "accepted: ", bad);
    }
    CHECK(errorOf("1 2") == SerializationErrorCode::TrailingData);
    CHECK(errorOf("\"\x01\"") == SerializationErrorCode::InvalidSyntax);
    CHECK(errorOf(R"("\x")") == SerializationErrorCode::InvalidEscape);
    CHECK(errorOf(R"("\uD800")") == SerializationErrorCode::InvalidEscape);
    CHECK(errorOf(R"("\uDC00")") == SerializationErrorCode::InvalidEscape);
    CHECK(errorOf("\"\xff\"") == SerializationErrorCode::InvalidUtf8);
    CHECK(errorOf("\"\xc0\xaf\"") == SerializationErrorCode::InvalidUtf8);
    CHECK(errorOf("1e999") == SerializationErrorCode::NonFiniteNumber);
    CHECK(errorOf("18446744073709551616") == SerializationErrorCode::OutOfRange);
    CHECK(errorOf("-9223372036854775809") == SerializationErrorCode::OutOfRange);
    CHECK(errorOf("\xEF\xBB\xBF{}") != SerializationErrorCode::Unknown);
}

TEST_CASE("JSON parse: error location") {
    auto r = json::parse("{\n  \"a\": [1,\n   x]\n}", json::ParseOptions{.serialization = {.source = "cfg.json"}});
    REQUIRE(!r);
    CHECK(r.error().line == 3);
    CHECK(r.error().column == 4);
    CHECK(r.error().byteOffset == 16);
    CHECK(r.error().fieldPath == "/a/1");
    CHECK(r.error().describe().find("cfg.json:3:4") != std::string::npos);
}

TEST_CASE("JSON parse: options") {
    auto j = json::parse("// head\n{\"a\": [1, 2,], /* x */ \"b\": 1,}", json::ParseOptions::jsonc());
    REQUIRE_MESSAGE(j, j.error().describe());
    CHECK((*j)["a"].size() == 2);
    CHECK(errorOf("/* open", json::ParseOptions::jsonc()) == SerializationErrorCode::UnexpectedEnd);

    json::ParseOptions bom;
    bom.allowByteOrderMark = true;
    CHECK(json::parse("\xEF\xBB\xBF[1]", bom));

    CHECK(errorOf(R"({"a":1,"a":2})") == SerializationErrorCode::DuplicateKey);
    json::ParseOptions first;
    first.duplicateKeys = json::DuplicateKeyPolicy::FirstWins;
    CHECK((*json::parse(R"({"a":1,"a":2})", first))["a"].asUInt() == 1u);
    json::ParseOptions last;
    last.duplicateKeys = json::DuplicateKeyPolicy::LastWins;
    auto lw = json::parse(R"({"a":1,"b":0,"a":2})", last);
    CHECK((*lw)["a"].asUInt() == 2u);
    CHECK(lw->size() == 2);

    json::ParseOptions big;
    big.bigIntegers = json::BigIntegerPolicy::AsDouble;
    CHECK(json::parse("18446744073709551616", big)->asDouble() == 18446744073709551616.0);
}

TEST_CASE("JSON parse: duplicate detection on large objects") {
    std::string text = "{";
    for (int i = 0; i < 100; ++i) {
        text += "\"k" + std::to_string(i) + "\":" + std::to_string(i) + ",";
    }
    text += "\"k42\":0}";
    CHECK(errorOf(text) == SerializationErrorCode::DuplicateKey);
}

TEST_CASE("JSON parse: limits") {
    json::ParseOptions o;
    o.serialization.limits.maxDepth = 3;
    CHECK(json::parse("[[[1]]]", o));
    CHECK(errorOf("[[[[1]]]]", o) == SerializationErrorCode::LimitExceeded);
    o = {};
    o.serialization.limits.maxStringBytes = 3;
    CHECK(errorOf(R"("abcd")", o) == SerializationErrorCode::LimitExceeded);
    o = {};
    o.serialization.limits.maxArrayElements = 2;
    CHECK(errorOf("[1,2,3]", o) == SerializationErrorCode::LimitExceeded);
    o = {};
    o.serialization.limits.maxObjectMembers = 1;
    CHECK(errorOf(R"({"a":1,"b":2})", o) == SerializationErrorCode::LimitExceeded);
    o = {};
    o.serialization.limits.maxInputBytes = 4;
    CHECK(errorOf("[1,2]", o) == SerializationErrorCode::LimitExceeded);
    // 깊이 100000 은 스택을 넘기지 않고 거절
    CHECK(errorOf(std::string(100000, '[')) == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("JSON parse: SAX handler") {
    struct Counter final : json::JsonHandler {
        int scalars = 0;
        int keys = 0;
        usize lastArray = 0;
        Status onNull() override { return ++scalars, Status{}; }
        Status onBool(bool) override { return ++scalars, Status{}; }
        Status onInt(i64) override { return ++scalars, Status{}; }
        Status onUInt(u64) override { return ++scalars, Status{}; }
        Status onDouble(f64) override { return ++scalars, Status{}; }
        Status onString(std::string_view) override { return ++scalars, Status{}; }
        Status onBeginObject() override { return {}; }
        Status onKey(std::string_view) override { return ++keys, Status{}; }
        Status onEndObject(usize) override { return {}; }
        Status onBeginArray() override { return {}; }
        Status onEndArray(usize n) override {
            lastArray = n;
            if (n > 3) {
                return makeError(SerializationErrorCode::InvalidValue, "too many");
            }
            return {};
        }
    } c;
    REQUIRE(json::parse(R"({"a":[1,-2,3.5],"b":"s","c":null})", c));
    CHECK(c.scalars == 5);
    CHECK(c.keys == 3);
    CHECK(c.lastArray == 3);
    auto stop = json::parse("[1,2,3,4]", c);
    REQUIRE(!stop);
    CHECK(stop.error().code == SerializationErrorCode::InvalidValue);
}
