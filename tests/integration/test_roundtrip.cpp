// 같은 객체를 Value · JSON · SVXB · legacy 로 오가도 값이 보존되는지 (포맷 간 변환 포함)
#include <doctest/doctest.h>

#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <variant>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;

namespace {

enum class Kind : i8 { A = -1, B = 1 };

struct Inner {
    std::string label;
    std::array<f32, 3> v{};
    template <class Ar>
    void serialize(Ar& a) {
        a.field("label", label);
        a.field("v", v);
    }
    friend bool operator==(const Inner&, const Inner&) = default;
};

struct Save {
    u32 version = 0;
    Kind kind = Kind::A;
    std::vector<Inner> inners;
    std::map<std::string, i64> counters;
    std::unordered_map<std::string, bool> flags;
    std::set<u16> ids;
    std::optional<f64> best;
    std::variant<std::monostate, i32, std::string> extra;
    std::pair<i32, std::string> pair;
    std::tuple<bool, u8, f64> tup;
    ByteBuffer raw;
    template <class Ar>
    void serialize(Ar& a) {
        a.field("version", version);
        a.field("kind", kind);
        a.field("inners", inners);
        a.field("counters", counters);
        a.field("flags", flags);
        a.field("ids", ids);
        a.field("best", best);
        a.field("extra", extra);
        a.field("pair", pair);
        a.field("tup", tup);
        a.field("raw", raw);
    }
    friend bool operator==(const Save&, const Save&) = default;
};

Save sample() {
    Save s;
    s.version = 3;
    s.kind = Kind::B;
    s.inners = {Inner{"one", {1.f, 0.1f, -2.5f}}, Inner{"\xed\x95\x9c", {}}};
    s.counters = {{"kills", -4}, {"max", std::numeric_limits<i64>::max()}};
    s.flags = {{"x", true}, {"y", false}, {"z", true}};
    s.ids = {1, 7, 65535};
    s.best = 0.3;
    s.extra = std::string("bonus");
    s.pair = {-1, "p"};
    s.tup = {true, 255, 1e-300};
    s.raw = ByteBuffer{{0, 128, 255}};
    return s;
}

} // namespace

TEST_CASE("Round-trip: SVXB") {
    const Save s = sample();
    for (bool checksum : {false, true}) {
        auto data = bin::serialize(s, bin::WriteOptions{.checksum = checksum});
        REQUIRE(data);
        auto back = bin::deserialize<Save>(*data);
        REQUIRE_MESSAGE(back, back.error().describe());
        CHECK(*back == s);
    }
}

TEST_CASE("Round-trip: JSON with base64 binary") {
    const Save s = sample();
    auto text = json::serialize(s, json::WriteOptions{.indent = 4, .binary = json::BinaryPolicy::Base64String});
    REQUIRE(text);
    json::ParseOptions po;
    po.acceptBase64Binary = true;
    auto back = json::deserialize<Save>(*text, po);
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(*back == s);
}

TEST_CASE("Round-trip: Value as the bridge between formats") {
    const Save s = sample();
    auto v = toValue(s);
    REQUIRE(v);
    // Value → SVXB → Value → JSON(base64) → Value(base64 허용) → 객체
    auto bytes = bin::encode(*v);
    REQUIRE(bytes);
    auto decoded = bin::decode(*bytes);
    REQUIRE(decoded);
    CHECK(decoded->value == *v);
    auto text = json::write(decoded->value, json::WriteOptions{.binary = json::BinaryPolicy::Base64String});
    REQUIRE(text);
    auto parsed = json::parse(*text);
    REQUIRE(parsed);
    Save back;
    REQUIRE(fromValue(*parsed, back, {}, ValueReadOptions{.allowBorrowedStrings = false, .acceptBase64Binary = true}));
    CHECK(back == s);
}

TEST_CASE("Round-trip: SVXB and JSON produce the same Value") {
    const Save s = sample();
    auto viaBin = bin::decode(*bin::serialize(s));
    REQUIRE(viaBin);
    auto viaJson = json::parse(*json::serialize(s, json::WriteOptions{.binary = json::BinaryPolicy::Base64String}));
    REQUIRE(viaJson);
    // JSON 은 binary 를 문자열로, f32 를 double 로 싣는다. 그 둘을 빼면 같은 트리다.
    Value a = viaBin->value;
    Value b = *viaJson;
    a.getObject()->erase("raw");
    b.getObject()->erase("raw");
    for (Value* doc : {&a, &b}) {
        for (Value& inner : *(*doc->getObject()).find("inners")->getArray()) {
            inner.getObject()->erase("v");
        }
    }
    a.sortKeysRecursive();
    b.sortKeysRecursive();
    CHECK(a == b);
}
