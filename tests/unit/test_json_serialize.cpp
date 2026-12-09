#include <doctest/doctest.h>

#include <serivexa/json/Json.hpp>

#include <map>
#include <optional>
#include <variant>

using namespace serivexa;
namespace json = serivexa::json;

namespace {

enum class Mode : u8 { Idle = 0, Run = 2 };

struct Settings {
    std::string name;
    i32 volume = 0;
    f64 scale = 1.0;
    bool fullscreen = false;
    Mode mode = Mode::Idle;
    std::optional<std::string> profile;
    std::vector<i32> slots;
    std::map<std::string, u32> bindings;
    std::variant<i32, std::string> tag;
    template <class A>
    void serialize(A& a) {
        a.field("name", name);
        a.field("volume", volume);
        a.field("scale", scale);
        a.field("fullscreen", fullscreen);
        a.field("mode", mode);
        a.field("profile", profile);
        a.field("slots", slots);
        a.field("bindings", bindings);
        a.field("tag", tag);
    }
    friend bool operator==(const Settings&, const Settings&) = default;
};

struct Lenient {
    i32 a = 0;
    i32 b = 7;
    template <class A>
    void serialize(A& ar) {
        ar.field("a", a);
        ar.fieldOr("b", b, 7);
    }
};

struct WithBlob {
    ByteBuffer data;
    template <class A>
    void serialize(A& ar) {
        ar.field("data", data);
    }
};

Settings sample() {
    return Settings{"main", -3, 0.5, true, Mode::Run, std::nullopt, {1, 2}, {{"jump", 32}, {"fire", 1}},
                    std::string("t")};
}

} // namespace

TEST_CASE("JSON serialize: struct output in field order") {
    auto text = json::serialize(sample());
    REQUIRE(text);
    CHECK(*text == R"({"name":"main","volume":-3,"scale":0.5,"fullscreen":true,"mode":2,"profile":null,)"
                   R"("slots":[1,2],"bindings":{"fire":1,"jump":32},"tag":[1,"t"]})");
    auto sorted = json::serialize(sample(), json::WriteOptions{.sortKeys = true});
    REQUIRE(sorted);
    CHECK(sorted->starts_with(R"({"bindings":)"));
}

TEST_CASE("JSON serialize: round-trip") {
    const Settings s = sample();
    for (int indent : {-1, 2}) {
        auto text = json::serialize(s, json::WriteOptions{.indent = indent});
        REQUIRE(text);
        auto back = json::deserialize<Settings>(*text);
        REQUIRE_MESSAGE(back, back.error().describe());
        CHECK(*back == s);
    }
}

TEST_CASE("JSON deserialize: field policies and paths") {
    auto missing = json::deserialize<Lenient>(R"({"b":1})");
    REQUIRE(!missing);
    CHECK(missing.error().code == SerializationErrorCode::MissingField);
    CHECK(missing.error().fieldPath == "/a");

    auto def = json::deserialize<Lenient>(R"({"a":1})");
    REQUIRE(def);
    CHECK(def->b == 7);

    auto unknown = json::deserialize<Lenient>(R"({"a":1,"zzz":0})");
    REQUIRE(!unknown);
    CHECK(unknown.error().code == SerializationErrorCode::UnknownField);
    json::ParseOptions ignore;
    ignore.serialization.unknownFields = UnknownFieldPolicy::Ignore;
    CHECK(json::deserialize<Lenient>(R"({"a":1,"zzz":0})", ignore));

    auto type = json::deserialize<Settings>(R"({"name":"n","volume":"loud"})");
    REQUIRE(!type);
    CHECK(type.error().code == SerializationErrorCode::TypeMismatch);
    CHECK(type.error().fieldPath == "/volume");

    auto range = json::deserialize<Lenient>(R"({"a":3000000000})");
    REQUIRE(!range);
    CHECK(range.error().code == SerializationErrorCode::OutOfRange);

    auto syntax = json::deserialize<Lenient>(R"({"a":)");
    REQUIRE(!syntax);
    CHECK(syntax.error().code == SerializationErrorCode::UnexpectedEnd);
}

TEST_CASE("JSON serialize: binary fields need an explicit policy") {
    WithBlob b{ByteBuffer{{0, 1, 2}}};
    CHECK(!json::serialize(b));
    auto text = json::serialize(b, json::WriteOptions{.binary = json::BinaryPolicy::Base64String});
    REQUIRE(text);
    CHECK(*text == R"({"data":"AAEC"})");
    CHECK(!json::deserialize<WithBlob>(*text));
    json::ParseOptions o;
    o.acceptBase64Binary = true;
    auto back = json::deserialize<WithBlob>(*text, o);
    REQUIRE(back);
    CHECK(back->data.bytes == std::vector<u8>{0, 1, 2});
}

namespace {
struct Bad {
    f64 v = std::numeric_limits<f64>::infinity();
    template <class A>
    void serialize(A& a) {
        a.field("v", v);
    }
};
} // namespace

TEST_CASE("JSON serialize: failure leaves output untouched") {
    std::string out = "keep";
    CHECK(!json::serializeTo(Bad{}, out));
    CHECK(out == "keep");
}
