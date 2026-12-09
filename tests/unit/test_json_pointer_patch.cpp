#include <doctest/doctest.h>

#include <serivexa/json/JsonPointer.hpp>
#include <serivexa/json/JsonReader.hpp>

using namespace serivexa;
namespace json = serivexa::json;

namespace {

Value J(std::string_view text) {
    auto v = json::parse(text);
    REQUIRE_MESSAGE(v, v.error().describe());
    return *v;
}

} // namespace

TEST_CASE("JsonPointer: RFC 6901 examples") {
    const Value doc = J(R"({"foo":["bar","baz"],"":0,"a/b":1,"c%d":2,"e^f":3,"g|h":4,"i\\j":5,"k\"l":6," ":7,"m~n":8})");
    auto at = [&](std::string_view p) {
        auto ptr = json::JsonPointer::parse(p);
        REQUIRE(ptr);
        const Value* v = ptr->resolve(doc);
        REQUIRE_MESSAGE(v != nullptr, p);
        return *v;
    };
    CHECK(at("") == doc);
    CHECK(at("/foo") == J(R"(["bar","baz"])"));
    CHECK(at("/foo/0") == Value("bar"));
    CHECK(at("/") == Value(0));
    CHECK(at("/a~1b") == Value(1));
    CHECK(at("/c%d") == Value(2));
    CHECK(at("/i\\j") == Value(5));
    CHECK(at("/ ") == Value(7));
    CHECK(at("/m~0n") == Value(8));
}

TEST_CASE("JsonPointer: parsing and errors") {
    CHECK(!json::JsonPointer::parse("foo"));
    CHECK(!json::JsonPointer::parse("/a~2"));
    CHECK(!json::JsonPointer::parse("/a~"));
    auto p = json::JsonPointer::parse("/a~1b/0");
    REQUIRE(p);
    CHECK(p->tokens() == std::vector<std::string>{"a/b", "0"});
    CHECK(p->toString() == "/a~1b/0");
    CHECK(p->parent().toString() == "/a~1b");
    CHECK(p->child("x~").toString() == "/a~1b/0/x~0");
    CHECK(json::JsonPointer{}.isRoot());

    CHECK(json::parseArrayIndex("0") == 0u);
    CHECK(json::parseArrayIndex("12") == 12u);
    CHECK(!json::parseArrayIndex("01"));
    CHECK(!json::parseArrayIndex("-1"));
    CHECK(!json::parseArrayIndex(""));
    CHECK(!json::parseArrayIndex("99999999999999999999999"));

    const Value doc = J(R"({"a":[1]})");
    CHECK(json::JsonPointer::parse("/a/1")->resolve(doc) == nullptr);
    CHECK(json::JsonPointer::parse("/a/-")->resolve(doc) == nullptr);
    auto g = json::JsonPointer::parse("/b/c")->get(doc);
    REQUIRE(!g);
    CHECK(g.error().code == SerializationErrorCode::NotFound);
}

TEST_CASE("JSON Patch: RFC 6902 operations") {
    Value doc = J(R"({"a":{"b":[1,2]},"c":"x"})");
    REQUIRE(json::applyPatch(doc, J(R"([
        {"op":"add","path":"/a/b/1","value":9},
        {"op":"add","path":"/a/b/-","value":3},
        {"op":"remove","path":"/c"},
        {"op":"replace","path":"/a/b/0","value":"r"},
        {"op":"copy","from":"/a/b","path":"/copy"},
        {"op":"move","from":"/a","path":"/moved"},
        {"op":"test","path":"/moved/b","value":["r",9,2,3]},
        {"op":"add","path":"","value":{"root":true}}
    ])")));
    CHECK(doc == J(R"({"root":true})"));

    Value d2 = J(R"({"a":{"b":[1,2]}})");
    REQUIRE(json::applyPatch(d2, J(R"([{"op":"move","from":"/a/b/0","path":"/a/b/1"},{"op":"copy","from":"/a","path":"/z"}])")));
    CHECK(d2 == J(R"({"a":{"b":[2,1]},"z":{"b":[2,1]}})"));
}

TEST_CASE("JSON Patch: failures are atomic and located") {
    Value doc = J(R"({"a":1})");
    const Value before = doc;
    auto r = json::applyPatch(doc, J(R"([{"op":"replace","path":"/a","value":2},{"op":"test","path":"/a","value":3}])"));
    REQUIRE(!r);
    CHECK(r.error().code == SerializationErrorCode::TestFailed);
    CHECK(r.error().fieldPath == "/1");
    CHECK(doc == before);

    CHECK(!json::applyPatch(doc, J(R"([{"op":"remove","path":"/missing"}])")));
    CHECK(!json::applyPatch(doc, J(R"([{"op":"add","path":"/x/y","value":1}])")));
    CHECK(!json::applyPatch(doc, J(R"([{"op":"bogus","path":"/a"}])")));
    CHECK(!json::applyPatch(doc, J(R"([{"path":"/a"}])")));
    CHECK(!json::applyPatch(doc, J(R"({"op":"add"})")));
    Value arr = J("[1,2]");
    CHECK(!json::applyPatch(arr, J(R"([{"op":"add","path":"/5","value":0}])")));
    CHECK(!json::applyPatch(arr, J(R"([{"op":"add","path":"/01","value":0}])")));
    Value nest = J(R"({"a":{"b":1}})");
    CHECK(!json::applyPatch(nest, J(R"([{"op":"move","from":"/a","path":"/a/b/c"}])")));
    CHECK(doc == before);
}

TEST_CASE("JSON Merge Patch: RFC 7386") {
    Value t = J(R"({"title":"Goodbye!","author":{"givenName":"John","familyName":"Doe"},"tags":["example","sample"],"content":"x"})");
    json::applyMergePatch(t, J(R"({"title":"Hello!","phoneNumber":"+01","author":{"familyName":null},"tags":["example"]})"));
    CHECK(t == J(R"({"title":"Hello!","author":{"givenName":"John"},"tags":["example"],"content":"x","phoneNumber":"+01"})"));

    Value s = J(R"({"a":"b"})");
    json::applyMergePatch(s, J(R"("str")"));
    CHECK(s == Value("str"));
    Value n = J("[1]");
    json::applyMergePatch(n, J(R"({"a":{"b":null}})"));
    CHECK(n == J(R"({"a":{}})"));
}

TEST_CASE("JSON Merge Patch: create then apply round-trips") {
    const Value from = J(R"({"a":1,"b":{"c":2,"d":3},"e":[1]})");
    const Value to = J(R"({"a":1,"b":{"c":5},"e":[2],"f":true})");
    auto patch = json::createMergePatch(from, to);
    REQUIRE(patch);
    CHECK(*patch == J(R"({"b":{"c":5,"d":null},"e":[2],"f":true})"));
    Value applied = from;
    json::applyMergePatch(applied, *patch);
    CHECK(applied == to);
    // null 값을 가진 대상은 Merge Patch 로 표현할 수 없다
    CHECK(!json::createMergePatch(from, J(R"({"a":null})")));
}
