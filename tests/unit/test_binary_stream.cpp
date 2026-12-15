#include <doctest/doctest.h>

#include <atomic>
#include <string>
#include <vector>

#include <serivexa/binary/BinaryStream.hpp>

using namespace serivexa;

namespace {

struct PlayerV1 {
    std::string name;
    i32 level = 0;
    template <class A>
    void serialize(A& ar) {
        ar.field("name", name);
        ar.field("level", level);
    }
};

struct PlayerV2 {
    std::string displayName;
    i32 level = 0;
    i32 experience = 0;
    template <class A>
    void serialize(A& ar) {
        ar.field("displayName", displayName);
        ar.field("level", level);
        ar.field("experience", experience);
    }
};

} // namespace

TEST_CASE("Binary v0.2: stream write/read multiple consecutive SVXB frames") {
    std::vector<u8> wire;
    MemoryOutputStream out(wire);

    PlayerV1 p1{"Alice", 10};
    PlayerV1 p2{"Bob", 25};

    binary::WriteOptions wopts;
    wopts.checksum = true;
    wopts.dataVersion = {1};
    REQUIRE(binary::serializeStream(out, p1, wopts).has_value());
    REQUIRE(binary::serializeStream(out, p2, wopts).has_value());

    MemoryInputStream in(wire);
    binary::ReadOptions ropts;
    ropts.requireChecksum = true;

    auto r1 = binary::deserializeStream<PlayerV1>(in, ropts);
    REQUIRE(r1.has_value());
    CHECK(r1->name == "Alice");
    CHECK(r1->level == 10);

    auto r2 = binary::deserializeStream<PlayerV1>(in, ropts);
    REQUIRE(r2.has_value());
    CHECK(r2->name == "Bob");
    CHECK(r2->level == 25);
    CHECK(in.remaining() == 0);
}

TEST_CASE("Binary v0.2: deserializeMigrated using SVXB dataVersion") {
    PlayerV1 old{"Hero", 12};
    binary::WriteOptions wopts;
    wopts.dataVersion = {1};
    auto bytes = binary::serialize(old, wopts);
    REQUIRE(bytes.has_value());

    MigrationRegistry reg;
    REQUIRE(reg.addStep("Player", {1}, {2}, [](Value& doc) -> Status {
                   if (auto s = migration::renameField(doc, "name", "displayName"); !s) {
                       return s;
                   }
                   return migration::addFieldWithDefault(doc, "experience", 100);
               })
                .has_value());

    auto upgraded = binary::deserializeMigrated<PlayerV2>(*bytes, reg, "Player", {2});
    REQUIRE(upgraded.has_value());
    CHECK(upgraded->displayName == "Hero");
    CHECK(upgraded->level == 12);
    CHECK(upgraded->experience == 100);
}

TEST_CASE("Binary v0.2: BinaryValueView zero-copy lookup") {
    Value doc = Object{
        {"title", "Serivexa"},
        {"count", i64{-42}},
        {"items", Array{10, 20, 30}},
        {"raw", Value::binary(std::vector<u8>{1, 2, 3, 4})},
    };
    auto bytes = binary::encode(doc);
    REQUIRE(bytes.has_value());

    auto root = binary::BinaryValueView::fromFrame(*bytes);
    REQUIRE(root.has_value());

    auto title = root->find("title");
    REQUIRE(title.has_value());
    CHECK(*title->asString() == "Serivexa");

    auto count = root->find("count");
    REQUIRE(count.has_value());
    CHECK(*count->asInt() == -42);

    auto items = root->find("items");
    REQUIRE(items.has_value());
    auto second = items->at(1);
    REQUIRE(second.has_value());
    CHECK(*second->asInt() == 20);

    auto raw = root->find("raw");
    REQUIRE(raw.has_value());
    auto span = raw->asBinary();
    REQUIRE(span.has_value());
    CHECK(span->size() == 4);
    CHECK((*span)[3] == 4);
}
