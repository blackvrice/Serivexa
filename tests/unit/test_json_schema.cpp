#include <doctest/doctest.h>

#include <serivexa/json/JsonReader.hpp>
#include <serivexa/json/JsonSchema.hpp>

#include <string>
#include <vector>

using namespace serivexa;

namespace {
struct SchemaSamplePlayer {
    std::string name;
    i32 level = 1;
    f64 score = 0.0;
    bool active = true;
    std::vector<i32> tags;
    std::string legacyId;

    template <class A>
    void serialize(A& a) {
        a.field("name", name, {.required = true});
        a.fieldOr("level", level, 1);
        a.field("score", score);
        a.field("active", active);
        a.field("tags", tags);
        static constexpr std::array<std::string_view, 1> kLegacyAliases{"old_id"};
        a.field("legacyId", legacyId, {.optional = true, .deprecated = true, .aliases = kLegacyAliases});
    }
};
} // namespace

TEST_CASE("JsonSchema: generate Draft 2020-12 schema from struct fields") {
    const Value schema = json::jsonSchemaForType<SchemaSamplePlayer>("Player");
    CHECK(schema["$schema"].asString().value() == "https://json-schema.org/draft/2020-12/schema");
    CHECK(schema["title"].asString().value() == "Player");
    CHECK(schema["type"].asString().value() == "object");
    CHECK(schema["additionalProperties"].asBool().value() == false);

    const Value& props = schema["properties"];
    CHECK(props["name"]["type"].asString().value() == "string");
    CHECK(props["level"]["type"].asString().value() == "integer");
    CHECK(props["score"]["type"].asString().value() == "number");
    CHECK(props["active"]["type"].asString().value() == "boolean");
    CHECK(props["tags"]["type"].asString().value() == "array");
    CHECK(props["legacyId"]["deprecated"].asBool().value() == true);
    CHECK(props["legacyId"]["x-aliases"][0].asString().value() == "old_id");

    // required 목록: name, score, active, tags (level 은 fieldOr, legacyId 는 deprecated+optional)
    REQUIRE(schema["required"].isArray());
    CHECK(schema["required"].size() == 4);

    // 문자열 출력 후 다시 JSON 파싱 검증
    auto text = json::jsonSchemaStringForType<SchemaSamplePlayer>("Player");
    REQUIRE(text.has_value());
    auto reparsed = json::parse(*text);
    REQUIRE(reparsed.has_value());
    CHECK(*reparsed == schema);
}
